// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 Portability Layer        *
// * Zone-3 Sovereign Extension (Zero Upstream Conflict)                       *
// *****************************************************************************
#pragma once

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <ctime>
#include <string>
#include <string_view>
#include <zen/zstring.h>

namespace ffs_win32
{

inline std::wstring utf8ToWide(std::string_view utf8)
{
    if (utf8.empty())
        return {};
    const int len = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0)
        return {};
    std::wstring wide(static_cast<size_t>(len), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), len);
    return wide;
}

inline std::string wideToUtf8(std::wstring_view wide)
{
    if (wide.empty())
        return {};
    const int len = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0)
        return {};
    std::string utf8(static_cast<size_t>(len), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), len, nullptr, nullptr);
    return utf8;
}

inline Zstring wideToZstring(std::wstring_view wide)
{
    const std::string s = wideToUtf8(wide);
    return Zstring(s.data(), s.size());
}

// Converts a UTF-8 path to a Win32 UTF-16 path with normalized backslashes and
// automatic \\?\ (or \\?\UNC\) long-path prefixing for paths > 240 chars or
// paths ending in spaces/dots.
inline std::wstring toExtendedWin32Path(const Zstring& utf8Path)
{
    std::wstring w = utf8ToWide(std::string_view(utf8Path.data(), utf8Path.size()));
    if (w.empty())
        return w;

    for (wchar_t& ch : w)
        if (ch == L'/')
            ch = L'\\';

    // Already an extended or device path
    if (w.size() >= 4 && w[0] == L'\\' && w[1] == L'\\' && (w[2] == L'?' || w[2] == L'.') && w[3] == L'\\')
        return w;

    const bool isUnc = w.size() >= 2 && w[0] == L'\\' && w[1] == L'\\';
    const bool isDrive = w.size() >= 3 && ((w[0] >= L'A' && w[0] <= L'Z') || (w[0] >= L'a' && w[0] <= L'z')) &&
                         w[1] == L':' && w[2] == L'\\';
    const bool needsPrefix = w.size() >= 240 || (!w.empty() && (w.back() == L' ' || w.back() == L'.'));

    if (!needsPrefix)
        return w;

    if (isUnc)
        return L"\\\\?\\UNC\\" + w.substr(2);
    if (isDrive)
        return L"\\\\?\\" + w;
    return w;
}

// Always returns a \\?\ extended path for absolute drive/UNC paths (useful for
// APIs like CreateFileW / FindFirstFileExW / DeleteFileW / RemoveDirectoryW).
inline std::wstring toAlwaysExtendedWin32Path(const Zstring& utf8Path)
{
    std::wstring w = utf8ToWide(std::string_view(utf8Path.data(), utf8Path.size()));
    if (w.empty())
        return w;

    for (wchar_t& ch : w)
        if (ch == L'/')
            ch = L'\\';

    if (w.size() >= 4 && w[0] == L'\\' && w[1] == L'\\' && (w[2] == L'?' || w[2] == L'.') && w[3] == L'\\')
        return w;

    if (w.size() >= 2 && w[0] == L'\\' && w[1] == L'\\')
        return L"\\\\?\\UNC\\" + w.substr(2);

    if (w.size() >= 3 && ((w[0] >= L'A' && w[0] <= L'Z') || (w[0] >= L'a' && w[0] <= L'z')) &&
        w[1] == L':' && w[2] == L'\\')
        return L"\\\\?\\" + w;

    return w;
}

inline std::wstring stripExtendedPrefix(std::wstring w)
{
    if (w.rfind(L"\\\\?\\UNC\\", 0) == 0)
        return L"\\\\" + w.substr(8);
    if (w.rfind(L"\\\\?\\", 0) == 0)
        return w.substr(4);
    return w;
}

constexpr int64_t WIN_EPOCH_DIFF_SEC = 11644473600LL; // Seconds between 1601-01-01 and 1970-01-01
constexpr int64_t TICKS_PER_SEC      = 10000000LL;    // 100-nanosecond intervals per second

inline timespec fileTimeToTimespec(const FILETIME& ft)
{
    ULARGE_INTEGER uli{};
    uli.LowPart  = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    const uint64_t ticks = uli.QuadPart;
    const uint64_t secU  = ticks / static_cast<uint64_t>(TICKS_PER_SEC);
    const uint64_t remU  = ticks % static_cast<uint64_t>(TICKS_PER_SEC);
    const int64_t  sec   = static_cast<int64_t>(secU) - WIN_EPOCH_DIFF_SEC;
    return {.tv_sec = static_cast<time_t>(sec), .tv_nsec = static_cast<long>(remU * 100ULL)};
}

inline time_t fileTimeToTimeT(const FILETIME& ft)
{
    return fileTimeToTimespec(ft).tv_sec;
}

inline FILETIME timeTToFileTime(time_t utcSec)
{
    const int64_t ticks = (static_cast<int64_t>(utcSec) + WIN_EPOCH_DIFF_SEC) * TICKS_PER_SEC;
    ULARGE_INTEGER uli{};
    uli.QuadPart = static_cast<ULONGLONG>(ticks > 0 ? ticks : 0);
    FILETIME ft{};
    ft.dwLowDateTime  = uli.LowPart;
    ft.dwHighDateTime = uli.HighPart;
    return ft;
}

inline FILETIME timespecToFileTime(const timespec& ts)
{
    const int64_t ticks = (static_cast<int64_t>(ts.tv_sec) + WIN_EPOCH_DIFF_SEC) * TICKS_PER_SEC + (ts.tv_nsec / 100LL);
    ULARGE_INTEGER uli{};
    uli.QuadPart = static_cast<ULONGLONG>(ticks > 0 ? ticks : 0);
    FILETIME ft{};
    ft.dwLowDateTime  = uli.LowPart;
    ft.dwHighDateTime = uli.HighPart;
    return ft;
}

inline uint64_t makeFileIndex(DWORD high, DWORD low)
{
    return (static_cast<uint64_t>(high) << 32) | static_cast<uint64_t>(low);
}

inline bool isLockedWin32Error(DWORD ec)
{
    return ec == ERROR_SHARING_VIOLATION || ec == ERROR_LOCK_VIOLATION;
}

inline bool isTargetExistingWin32Error(DWORD ec)
{
    return ec == ERROR_FILE_EXISTS || ec == ERROR_ALREADY_EXISTS;
}

inline bool isNotFoundWin32Error(DWORD ec)
{
    return ec == ERROR_FILE_NOT_FOUND || ec == ERROR_PATH_NOT_FOUND ||
           ec == ERROR_INVALID_NAME || ec == ERROR_BAD_NETPATH || ec == ERROR_DEV_NOT_EXIST;
}

} // namespace ffs_win32
#endif
