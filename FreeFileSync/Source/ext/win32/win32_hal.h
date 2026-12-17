#pragma once

#ifdef _WIN32
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <zen/file_access.h>
#include <zen/zstring.h>
#include "../../afs/abstract.h"

namespace ext::win32
{
struct Win32ScanSubDir
{
    Zstring dirPath;
    std::shared_ptr<fff::AbstractFileSystem::TraverserCallback> cb;
};

// Converts UTF-8 Zstring to UTF-16 with \\?\ long-path prefix when needed (> 240 chars)
std::wstring toWin32LongPath(const Zstring& utf8Path);

// High-speed Windows 64-bit file copy via CopyFileExW with progress, cancellation,
// and automatic Volume Shadow Copy (VSS) fallback on ERROR_SHARING_VIOLATION / ERROR_LOCK_VIOLATION.
bool fastCopyFileW(const Zstring& sourceFile,
                   const Zstring& targetFile,
                   const zen::IoCallback& notifyUnbufferedIO,
                   zen::FileCopyResult& outResult);

// Fast parallel directory enumeration using FindFirstFileExW(FindExInfoBasic, FIND_FIRST_EX_LARGE_FETCH)
void scanDirectoryFastW(const Zstring& dirPath,
                        fff::AbstractFileSystem::TraverserCallback& cb,
                        std::mutex& cbMtx,
                        std::vector<Win32ScanSubDir>& outSubDirs);

// Applies Windows 11 DWM dark title bar + rounded corners to an HWND
void applyDwmTheme(void* hwnd, bool isDark);

// Installs a lightweight Windows unhandled-exception logger writing crash.log
// into the given directory (e.g. portable Data/ folder) on fatal SEH crashes.
void installCrashHandler(const Zstring& logDir);
} // namespace ext::win32
#endif
