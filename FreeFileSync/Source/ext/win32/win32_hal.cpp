#ifdef _WIN32

#include "win32_hal.h"
#include "vss_snapshot.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>
#include <chrono>
#include <zen/file_error.h>
#include <zen/file_path.h>
#include <zen/i18n.h>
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

using namespace zen;
using namespace fff;

namespace
{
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

    struct ProgressCtx
    {
        const IoCallback* cb;
        int64_t lastReported = 0;
        bool aborted = false;
    } ctx{&notifyUnbufferedIO, 0, false};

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
                p->aborted = true;
                return PROGRESS_CANCEL;
            }
        }
        return PROGRESS_CONTINUE;
    };

    BOOL ok = ::CopyFileExW(srcW.c_str(), dstW.c_str(), progressCb, &ctx, nullptr, COPY_FILE_FAIL_IF_EXISTS);
    if (!ok)
    {
        const DWORD err = ::GetLastError();
        if (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION)
        {
            if (const auto shadowSrc = VssSnapshotManager::instance().resolveShadowPath(srcW))
            {
                ctx.lastReported = 0;
                ok = ::CopyFileExW(shadowSrc->c_str(), dstW.c_str(), progressCb, &ctx, nullptr, COPY_FILE_FAIL_IF_EXISTS);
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
        const bool isDir       = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const time_t modTime   = fileTimeToUnixTime(fd.ftLastWriteTime);

        if (isReparse)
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
