#pragma once

#include <cstdint>
#include <functional>
#include <zen/file_access.h>
#include <zen/zstring.h>

namespace ext
{
// High-performance 64-bit native file copy:
//   Linux:
//     1. Instant CoW reflink via ioctl(FICLONE) on Btrfs/XFS/bcachefs
//     2. Optional fallocate(FALLOC_FL_KEEP_SIZE) preallocation on non-sparse files
//     3. Zero-copy in-kernel copy_file_range() in 8 MiB chunks (responsive progress & cancel)
//     4. Adaptive 2 MiB userspace read/write fallback with POSIX_FADV_DONTNEED for large files
//   Windows 64-bit:
//     Native CopyFile2 with \\?\ long-path support, COPY_FILE_NO_BUFFERING (>= 256 MiB),
//     COPY_FILE_REQUEST_COMPRESSED_TRAFFIC (Win 11 22H2+ SMB), per-flag fallback cache,
//     Cloud Filter no-recall bypass, and VSS retry on sharing/lock violations
//
// Returns true if handled completely by fastCopyFile(), or false to fall back
// to standard zen::copyNewFile() if an unsupported edge case occurs.
bool tryFastCopyFile(const Zstring& sourceFile,
                     const Zstring& targetFile,
                     const zen::IoCallback& notifyUnbufferedIO,
                     zen::FileCopyResult& outResult);
} // namespace ext
