#include "fast_copy.h"

#ifdef _WIN32
#include "win32/win32_hal.h"
#else
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <linux/falloc.h>
#include <linux/fs.h>
#include <memory>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zen/file_error.h>
#include <zen/i18n.h>
#include <zen/sys_error.h>
#include <zen/file_io.h>
#include <zen/scope_guard.h>
#endif

using namespace zen;

#ifndef _WIN32
namespace
{
constexpr size_t ZERO_COPY_CHUNK_SIZE = 8 * 1024 * 1024;  // 8 MiB chunks keep progress & cancellation snappy
constexpr size_t FALLBACK_BUF_SIZE    = 2 * 1024 * 1024;  // 2 MiB aligned userspace buffer
constexpr off_t  FADV_DONTNEED_THRESH = 32 * 1024 * 1024; // Evict page cache on files >= 32 MiB

bool tryFiclone(int fdSrc, int fdDst) noexcept
{
#ifdef FICLONE
    return ::ioctl(fdDst, FICLONE, fdSrc) == 0;
#else
    (void)fdSrc;
    (void)fdDst;
    return false;
#endif
}

ssize_t safeCopyFileRange(int fdIn, int fdOut, size_t len) noexcept
{
    for (;;)
    {
        const ssize_t n = ::copy_file_range(fdIn, nullptr, fdOut, nullptr, len, 0);
        if (n < 0 && errno == EINTR)
            continue;
        return n;
    }
}
} // namespace
#endif

bool ext::tryFastCopyFile(const Zstring& sourceFile,
                          const Zstring& targetFile,
                          const IoCallback& notifyUnbufferedIO,
                          FileCopyResult& outResult)
{
#ifdef _WIN32
    return ext::win32::fastCopyFileW(sourceFile, targetFile, notifyUnbufferedIO, outResult);
#else
    // Open first with O_NONBLOCK and inspect via fstat() to avoid stat()->open() TOCTOU / FIFO block.
    const int fdSrc = ::open(sourceFile.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fdSrc == -1)
        return false;
    ZEN_ON_SCOPE_EXIT(::close(fdSrc));

    struct stat srcStat = {};
    if (::fstat(fdSrc, &srcStat) != 0)
        return false;

    if (!S_ISREG(srcStat.st_mode))
        return false; // Pipes, sockets, etc. handled by standard path

    (void)::posix_fadvise(fdSrc, 0, 0, POSIX_FADV_SEQUENTIAL);

    const mode_t mode = (srcStat.st_mode & (S_IRWXU | S_IRWXG | S_IRWXO)) | S_IWUSR;
    const int fdDst = ::open(targetFile.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, mode);
    if (fdDst == -1)
        return false; // Let standard path handle EEXIST / EINVAL / FileError consistently

    bool finalized = false;
    ZEN_ON_SCOPE_EXIT(
        ::close(fdDst);
        if (!finalized)
            (void)::unlink(targetFile.c_str());
    );

    if (srcStat.st_size < 0)
        return false;
    const uint64_t totalSize = static_cast<uint64_t>(srcStat.st_size);
    uint64_t copiedBytes = 0;

    // Tier 1: Instant Copy-on-Write reflink (Btrfs / XFS / bcachefs)
    if (totalSize > 0 && tryFiclone(fdSrc, fdDst))
    {
        copiedBytes = totalSize;
        if (notifyUnbufferedIO)
            notifyUnbufferedIO(static_cast<int64_t>(totalSize));
    }
    else
    {
#ifdef FALLOC_FL_KEEP_SIZE
        // Preallocate extent space without silent zero-fill fallback (never posix_fallocate).
        // Skip sparse source files so fallocate does not materialize holes into physical blocks.
        const uint64_t expectedBlocks = (totalSize / 512ULL) + (totalSize % 512ULL != 0 ? 1ULL : 0ULL);
        const bool isSparse = srcStat.st_blocks >= 0 &&
                              static_cast<uint64_t>(srcStat.st_blocks) < expectedBlocks;
        if (totalSize > 0 && !isSparse)
            (void)::fallocate(fdDst, FALLOC_FL_KEEP_SIZE, 0, static_cast<off_t>(totalSize));
#endif

        // Tier 2: In-kernel zero-copy via copy_file_range() in 8 MiB chunks
        bool useUserspaceFallback = false;
        while (copiedBytes < totalSize)
        {
            const size_t chunk = static_cast<size_t>(std::min<uint64_t>(ZERO_COPY_CHUNK_SIZE, totalSize - copiedBytes));
            const ssize_t n = safeCopyFileRange(fdSrc, fdDst, chunk);
            if (n > 0)
            {
                copiedBytes += static_cast<uint64_t>(n);
                if (notifyUnbufferedIO)
                    notifyUnbufferedIO(n); // May throw ThreadStopRequest (X)
            }
            else if (n == 0)
            {
                // Unexpected early EOF (source truncated or shrunk mid-copy)
                if (copiedBytes < totalSize)
                {
                    if (copiedBytes > 0)
                        throw FileError(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(sourceFile)), L"Unexpected end of file during copy.");
                    return false;
                }
                break;
            }
            else
            {
                if (errno == EXDEV || errno == EOPNOTSUPP || errno == ENOSYS || errno == EINVAL)
                {
                    useUserspaceFallback = true;
                    break;
                }
                const int ec = errno;
                if (copiedBytes > 0)
                    throw FileError(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(targetFile)), formatSystemError("copy_file_range", ec));
                return false;
            }
        }

        // Tier 3: Adaptive 2 MiB userspace read/write fallback (preserving current offsets)
        if (useUserspaceFallback)
        {
            const auto buf = std::make_unique<std::byte[]>(FALLBACK_BUF_SIZE);
            while (copiedBytes < totalSize)
            {
                ssize_t r = 0;
                do { r = ::read(fdSrc, buf.get(), FALLBACK_BUF_SIZE); }
                while (r < 0 && errno == EINTR);

                if (r <= 0)
                {
                    if (r == 0)
                    {
                        if (copiedBytes < totalSize)
                        {
                            if (copiedBytes > 0)
                                throw FileError(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(sourceFile)), L"Unexpected end of file during copy.");
                            return false;
                        }
                        break;
                    }
                    const int ec = errno;
                    if (copiedBytes > 0)
                        throw FileError(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(sourceFile)), formatSystemError("read", ec));
                    return false;
                }

                size_t written = 0;
                while (written < static_cast<size_t>(r))
                {
                    ssize_t w = ::write(fdDst, buf.get() + written, static_cast<size_t>(r) - written);
                    if (w < 0)
                    {
                        const int ec = errno;
                        if (ec == EINTR) continue;
                        if (copiedBytes > 0)
                            throw FileError(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(targetFile)), formatSystemError("write", ec));
                        return false;
                    }
                    if (w == 0)
                    {
                        if (copiedBytes > 0)
                            throw FileError(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(targetFile)), L"Zero-byte write returned.");
                        return false;
                    }
                    written += static_cast<size_t>(w);
                }

                copiedBytes += written;
                if (notifyUnbufferedIO)
                    notifyUnbufferedIO(static_cast<int64_t>(written));
            }
        }
    }

    // Evict page cache on large sequential copies to avoid starving desktop RAM
    if (srcStat.st_size >= FADV_DONTNEED_THRESH)
    {
        (void)::posix_fadvise(fdSrc, 0, 0, POSIX_FADV_DONTNEED);
        (void)::posix_fadvise(fdDst, 0, 0, POSIX_FADV_DONTNEED);
    }

    // Preserve modification time with nanosecond precision
    struct timespec times[2] = {};
    times[0] = srcStat.st_atim;
    times[1] = srcStat.st_mtim;
    if (::futimens(fdDst, times) != 0)
    {
        const int ec = errno;
        outResult.errorModTime = FileError(L"Cannot set modification time", formatSystemError("futimens", ec));
    }

    // Ensure exact target permissions regardless of process umask
    (void)::fchmod(fdDst, mode);

    struct stat dstStat = {};
    if (::fstat(fdDst, &dstStat) != 0)
    {
        const int ec = errno;
        if (copiedBytes > 0)
            throw FileError(replaceCpy(_("Cannot read file attributes of %x."), L"%x", fmtPath(targetFile)), formatSystemError("fstat", ec));
        return false;
    }

    if (static_cast<uint64_t>(dstStat.st_size) != copiedBytes || copiedBytes < totalSize)
    {
        if (copiedBytes > 0)
            throw FileError(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(targetFile)), L"Copied file size does not match source size.");
        return false;
    }

    finalized = true;
    outResult.fileSize      = static_cast<uint64_t>(dstStat.st_size);
    outResult.sourceModTime = srcStat.st_mtim;
    outResult.sourceFileIdx = static_cast<FileIndex>(srcStat.st_ino);
    outResult.targetFileIdx = static_cast<FileIndex>(dstStat.st_ino);
    return true;
#endif
}
