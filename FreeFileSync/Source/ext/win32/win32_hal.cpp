#ifdef _WIN32

#include "win32_hal.h"
#include "vss_snapshot.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <memory>
#include <zen/file_error.h>
#include <zen/file_path.h>
#include <zen/i18n.h>
#include <zen/scope_guard.h>
#include <zen/sys_error.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_OPEN
#define FILE_ATTRIBUTE_RECALL_ON_OPEN 0x00040000
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
#define FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS 0x00400000
#endif
#ifndef FILE_FLAG_OPEN_NO_RECALL
#define FILE_FLAG_OPEN_NO_RECALL 0x00100000
#endif
#ifndef IO_REPARSE_TAG_SYMLINK
#define IO_REPARSE_TAG_SYMLINK 0xA000000CL
#endif
#ifndef IO_REPARSE_TAG_MOUNT_POINT
#define IO_REPARSE_TAG_MOUNT_POINT 0xA0000003L
#endif

using namespace zen;
using namespace fff;

namespace
{
constexpr bool isCloudOnlyPlaceholder(DWORD attrs) noexcept
{
    return (attrs & (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS |
                     FILE_ATTRIBUTE_RECALL_ON_OPEN |
                     FILE_ATTRIBUTE_OFFLINE)) != 0;
}

std::wstring utf8ToWide(std::string_view s)
{
    if (s.empty())
        return {};
    const int needed = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0)
        return {};
    std::wstring w(static_cast<size_t>(needed), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), needed);
    return w;
}

Zstring wideToZstring(const wchar_t* w, int len = -1)
{
    if (!w || len == 0)
        return {};
    const int needed = ::WideCharToMultiByte(CP_UTF8, 0, w, len, nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
        return {};
    std::string s(static_cast<size_t>(needed), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w, len, s.data(), needed, nullptr, nullptr);
    if (len == -1 && !s.empty() && s.back() == '\0')
        s.pop_back();
    return Zstring(s.data(), s.size());
}

time_t fileTimeToUnixTime(const FILETIME& ft)
{
    ULARGE_INTEGER uli;
    uli.LowPart  = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    constexpr uint64_t WINDOWS_TICK = 10000000ULL;
    constexpr uint64_t SEC_TO_UNIX_EPOCH = 11644473600ULL;
    return static_cast<time_t>(uli.QuadPart / WINDOWS_TICK - SEC_TO_UNIX_EPOCH);
}

// Chunked no-recall copy for locally hydrated OneDrive / Cloud Filter reparse files.
// Avoids CopyFileExW stalls on cldflt.sys reparse/metadata hooks and checks cancel on every 2 MiB chunk.
bool copyCloudSafeStreamW(const Zstring& sourceFile,
                          const Zstring& targetFile,
                          const std::wstring& srcW,
                          const std::wstring& dstW,
                          const WIN32_FILE_ATTRIBUTE_DATA& srcFad,
                          const IoCallback& notifyUnbufferedIO,
                          FileCopyResult& outResult)
{
    HANDLE hSrc = ::CreateFileW(srcW.c_str(),
                                GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr,
                                OPEN_EXISTING,
                                FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_NO_RECALL,
                                nullptr);
    if (hSrc == INVALID_HANDLE_VALUE)
    {
        const DWORD err = ::GetLastError();
        if (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION)
        {
            if (const auto shadowSrc = ext::win32::VssSnapshotManager::instance().resolveShadowPath(srcW))
            {
                hSrc = ::CreateFileW(shadowSrc->c_str(),
                                     GENERIC_READ,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     nullptr,
                                     OPEN_EXISTING,
                                     FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_NO_RECALL,
                                     nullptr);
            }
        }
        if (hSrc == INVALID_HANDLE_VALUE)
            return false;
    }
    ZEN_ON_SCOPE_EXIT(::CloseHandle(hSrc));

    HANDLE hDst = ::CreateFileW(dstW.c_str(),
                                GENERIC_WRITE,
                                FILE_SHARE_READ,
                                nullptr,
                                CREATE_NEW,
                                FILE_FLAG_SEQUENTIAL_SCAN,
                                nullptr);
    if (hDst == INVALID_HANDLE_VALUE)
        return false;

    bool finalized = false;
    ZEN_ON_SCOPE_EXIT(
        ::CloseHandle(hDst);
        if (!finalized)
            ::DeleteFileW(dstW.c_str());
    );

    constexpr DWORD kBufSize = 2 * 1024 * 1024; // 2 MiB chunks
    const auto buf = std::make_unique<std::byte[]>(kBufSize);
    uint64_t totalCopied = 0;

    for (;;)
    {
        DWORD bytesRead = 0;
        if (!::ReadFile(hSrc, buf.get(), kBufSize, &bytesRead, nullptr))
        {
            const DWORD ec = ::GetLastError();
            throw FileError(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(sourceFile)),
                            formatSystemError("ReadFile", ec));
        }
        if (bytesRead == 0)
            break;

        DWORD offset = 0;
        while (offset < bytesRead)
        {
            DWORD bytesWritten = 0;
            if (!::WriteFile(hDst, buf.get() + offset, bytesRead - offset, &bytesWritten, nullptr))
            {
                const DWORD ec = ::GetLastError();
                throw FileError(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(targetFile)),
                                formatSystemError("WriteFile", ec));
            }
            offset += bytesWritten;
        }

        totalCopied += bytesRead;
        if (notifyUnbufferedIO)
            notifyUnbufferedIO(static_cast<int64_t>(bytesRead)); // may throw user cancel (X)
    }

    if (!::SetFileTime(hDst, nullptr, nullptr, &srcFad.ftLastWriteTime))
    {
        const DWORD ec = ::GetLastError();
        outResult.errorModTime = FileError(L"Cannot set modification time", formatSystemError("SetFileTime", ec));
    }

    finalized = true;
    outResult.fileSize = totalCopied;
    outResult.sourceModTime = {.tv_sec = fileTimeToUnixTime(srcFad.ftLastWriteTime), .tv_nsec = 0};
    return true;
}
} // namespace

std::wstring ext::win32::toWin32LongPath(const Zstring& utf8Path)
{
    std::wstring w = utf8ToWide(std::string_view(utf8Path.data(), utf8Path.size()));
    for (wchar_t& c : w)
        if (c == L'/') c = L'\\';

    if (w.size() >= 240 && !w.starts_with(L"\\\\?\\"))
    {
        if (w.starts_with(L"\\\\"))
            w = L"\\\\?\\UNC\\" + w.substr(2);
        else
            w = L"\\\\?\\" + w;
    }
    return w;
}

bool ext::win32::fastCopyFileW(const Zstring& sourceFile,
                               const Zstring& targetFile,
                               const IoCallback& notifyUnbufferedIO,
                               FileCopyResult& outResult)
{
    const std::wstring srcW = toWin32LongPath(sourceFile);
    const std::wstring dstW = toWin32LongPath(targetFile);

    WIN32_FILE_ATTRIBUTE_DATA srcFad = {};
    if (::GetFileAttributesExW(srcW.c_str(), GetFileExInfoStandard, &srcFad))
    {
        if (isCloudOnlyPlaceholder(srcFad.dwFileAttributes))
            throw FileError(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(sourceFile)),
                            L"OneDrive / cloud-only placeholder is not downloaded to this device. Right-click the file or folder in Explorer and choose \"Always keep on this device\" to sync it.");

        // Locally hydrated OneDrive / Cloud Filter files carry FILE_ATTRIBUTE_REPARSE_POINT.
        // Use a direct no-recall stream copy to avoid CopyFileExW stalls on cldflt.sys.
        if ((srcFad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            return copyCloudSafeStreamW(sourceFile, targetFile, srcW, dstW, srcFad, notifyUnbufferedIO, outResult);
    }

    struct ProgressCtx
    {
        const IoCallback* cb;
        int64_t lastReported = 0;
        std::exception_ptr abortException;
    } ctx{&notifyUnbufferedIO, 0, nullptr};

    auto progressCb = [](LARGE_INTEGER /*totalSize*/,
                         LARGE_INTEGER totalTransferred,
                         LARGE_INTEGER /*streamSize*/,
                         LARGE_INTEGER /*streamTransferred*/,
                         DWORD /*streamNumber*/,
                         DWORD /*callbackReason*/,
                         HANDLE /*srcFile*/,
                         HANDLE /*dstFile*/,
                         LPVOID lpData) -> DWORD
    {
        auto* p = static_cast<ProgressCtx*>(lpData);
        const int64_t delta = totalTransferred.QuadPart - p->lastReported;
        if (delta > 0 && p->cb && *p->cb)
        {
            try
            {
                (*p->cb)(delta);
                p->lastReported = totalTransferred.QuadPart;
            }
            catch (...)
            {
                p->abortException = std::current_exception();
                return PROGRESS_CANCEL;
            }
        }
        return PROGRESS_CONTINUE;
    };

    BOOL ok = ::CopyFileExW(srcW.c_str(), dstW.c_str(), progressCb, &ctx, nullptr, COPY_FILE_FAIL_IF_EXISTS);
    if (ctx.abortException)
        std::rethrow_exception(ctx.abortException);

    if (!ok)
    {
        const DWORD err = ::GetLastError();
        if (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION)
        {
            if (const auto shadowSrc = VssSnapshotManager::instance().resolveShadowPath(srcW))
            {
                ctx.lastReported = 0;
                ok = ::CopyFileExW(shadowSrc->c_str(), dstW.c_str(), progressCb, &ctx, nullptr, COPY_FILE_FAIL_IF_EXISTS);
                if (ctx.abortException)
                    std::rethrow_exception(ctx.abortException);
            }
        }
    }
    if (!ok)
        return false;

    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (::GetFileAttributesExW(dstW.c_str(), GetFileExInfoStandard, &fad))
    {
        ULARGE_INTEGER sz;
        sz.LowPart  = fad.nFileSizeLow;
        sz.HighPart = fad.nFileSizeHigh;
        outResult.fileSize = sz.QuadPart;
        outResult.sourceModTime = {.tv_sec = fileTimeToUnixTime(fad.ftLastWriteTime), .tv_nsec = 0};
    }
    return true;
}

void ext::win32::applyDwmTheme(void* hwndRaw, bool isDark)
{
    if (!hwndRaw)
        return;
    HWND hwnd = static_cast<HWND>(hwndRaw);
    const BOOL darkVal = isDark ? TRUE : FALSE;
    (void)::DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkVal, sizeof(darkVal));
    const int cornerPref = DWMWCP_ROUND;
    (void)::DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
}

void ext::win32::scanDirectoryFastW(const Zstring& dirPath,
                                    AbstractFileSystem::TraverserCallback& cb,
                                    std::mutex& cbMtx,
                                    std::vector<Win32ScanSubDir>& outSubDirs)
{
    const std::wstring pattern = toWin32LongPath(appendPath(dirPath, Zstr("*")));
    WIN32_FIND_DATAW fd = {};
    HANDLE hFind = ::FindFirstFileExW(pattern.c_str(),
                                      FindExInfoBasic,
                                      &fd,
                                      FindExSearchNameMatch,
                                      nullptr,
                                      FIND_FIRST_EX_LARGE_FETCH);
    if (hFind == INVALID_HANDLE_VALUE)
    {
        const DWORD err = ::GetLastError();
        if (err == ERROR_FILE_NOT_FOUND)
            return;
        std::lock_guard lk(cbMtx);
        (void)cb.reportDirError({replaceCpy(_("Cannot open directory %x."), L"%x", fmtPath(dirPath)),
                                 std::chrono::steady_clock::now(), 0});
        return;
    }

    do
    {
        if (fd.cFileName[0] == L'.' &&
            (fd.cFileName[1] == L'\0' || (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0')))
            continue;

        const Zstring itemName = wideToZstring(fd.cFileName);
        const Zstring itemPath = appendPath(dirPath, itemName);
        const bool isReparse   = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        const bool isSymlink   = isReparse &&
                                 (fd.dwReserved0 == IO_REPARSE_TAG_SYMLINK ||
                                  fd.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
        const bool isDir       = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const time_t modTime   = fileTimeToUnixTime(fd.ftLastWriteTime);

        if (isSymlink)
        {
            AbstractFileSystem::TraverserCallback::HandleLink hl;
            {
                std::lock_guard lk(cbMtx);
                hl = cb.onSymlink({itemName, modTime});
            }
            if (hl == AbstractFileSystem::TraverserCallback::HandleLink::follow && isDir)
            {
                std::lock_guard lk(cbMtx);
                if (auto subCb = cb.onFolder({itemName, true}))
                    outSubDirs.push_back({itemPath, std::move(subCb)});
            }
        }
        else if (isDir)
        {
            std::lock_guard lk(cbMtx);
            if (auto subCb = cb.onFolder({itemName, false}))
                outSubDirs.push_back({itemPath, std::move(subCb)});
        }
        else
        {
            ULARGE_INTEGER sz;
            sz.LowPart  = fd.nFileSizeLow;
            sz.HighPart = fd.nFileSizeHigh;
            std::lock_guard lk(cbMtx);
            cb.onFile({itemName, sz.QuadPart, modTime, 0, false});
        }
    } while (::FindNextFileW(hFind, &fd));

    ::FindClose(hFind);
}

#endif
