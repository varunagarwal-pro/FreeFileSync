// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 sys_info implementation  *
// * Zone-3 Sovereign Extension                                                *
// *****************************************************************************
#include <zen/sys_info.h>
#include <zen/sys_version.h>
#include "win32_common.h"
#include <shlobj.h>
#include <knownfolders.h>
#include <lmcons.h>

using namespace zen;

namespace
{
Zstring getKnownFolderUtf8(REFKNOWNFOLDERID rfid, const char* fnName)
{
    PWSTR path = nullptr;
    const HRESULT hr = ::SHGetKnownFolderPath(rfid, KF_FLAG_DEFAULT, nullptr, &path);
    if (FAILED(hr) || !path)
        throw FileError(replaceCpy(_("Cannot determine directory path."), L"%x", utfTo<std::wstring>(fnName)),
                        formatSystemError(fnName, static_cast<ErrorCode>(hr)));
    ZEN_ON_SCOPE_EXIT(::CoTaskMemFree(path));
    return ffs_win32::wideToZstring(path);
}

std::wstring readRegString(HKEY root, const wchar_t* subKey, const wchar_t* valueName)
{
    HKEY hKey = nullptr;
    if (::RegOpenKeyExW(root, subKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return {};
    ZEN_ON_SCOPE_EXIT(::RegCloseKey(hKey));

    DWORD type = 0;
    DWORD cbData = 0;
    if (::RegQueryValueExW(hKey, valueName, nullptr, &type, nullptr, &cbData) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || cbData == 0)
        return {};

    std::wstring buf((cbData + sizeof(wchar_t) - 1) / sizeof(wchar_t), L'\0');
    DWORD bufBytes = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
    if (::RegQueryValueExW(hKey, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &bufBytes) != ERROR_SUCCESS)
        return {};

    while (!buf.empty() && buf.back() == L'\0')
        buf.pop_back();
    trim(buf);
    return buf;
}
} // namespace

Zstring zen::getLoginUser()
{
    wchar_t buf[UNLEN + 1] = {};
    DWORD len = UNLEN + 1;
    if (!::GetUserNameW(buf, &len))
        THROW_LAST_FILE_ERROR(_("Cannot determine user name."), "GetUserNameW");
    return ffs_win32::wideToZstring(buf);
}

Zstring zen::getHostName()
{
    DWORD len = 0;
    ::GetComputerNameExW(ComputerNameDnsHostname, nullptr, &len);
    if (len == 0)
        THROW_LAST_FILE_ERROR(_("Cannot determine host name."), "GetComputerNameExW");

    std::wstring buf(len, L'\0');
    if (!::GetComputerNameExW(ComputerNameDnsHostname, buf.data(), &len))
        THROW_LAST_FILE_ERROR(_("Cannot determine host name."), "GetComputerNameExW");
    buf.resize(len);
    return ffs_win32::wideToZstring(buf);
}

ComputerModel zen::getComputerModel()
{
    const wchar_t* biosKey = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
    return {
        .model  = readRegString(HKEY_LOCAL_MACHINE, biosKey, L"SystemProductName"),
        .vendor = readRegString(HKEY_LOCAL_MACHINE, biosKey, L"SystemManufacturer"),
    };
}

std::wstring zen::getOsDescription()
{
    const OsVersionDetail ver = getOsVersion();
    std::wstring descr = ver.osName;
    if (!ver.osVersionRaw.empty())
        descr += L' ' + ver.osVersionRaw;
    descr += L" (64-bit)";
    return descr;
}

Zstring zen::getProcessPath()
{
    std::wstring buf(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD copied = ::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (copied == 0)
            THROW_LAST_FILE_ERROR(_("Cannot determine process path."), "GetModuleFileNameW");
        if (copied < buf.size() - 1)
        {
            buf.resize(copied);
            return ffs_win32::wideToZstring(buf);
        }
        buf.resize(buf.size() * 2);
        if (buf.size() > 65536)
            throw FileError(_("Cannot determine process path."), L"Path exceeds 64 KiB.");
    }
}

Zstring zen::getUserDownloadsPath()
{
    return getKnownFolderUtf8(FOLDERID_Downloads, "SHGetKnownFolderPath(Downloads)");
}

Zstring zen::getUserDataPath()
{
    return getKnownFolderUtf8(FOLDERID_RoamingAppData, "SHGetKnownFolderPath(RoamingAppData)");
}

Zstring zen::getUserHome()
{
    return getKnownFolderUtf8(FOLDERID_Profile, "SHGetKnownFolderPath(Profile)");
}

bool zen::runningElevated()
{
    HANDLE hToken = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &hToken))
        THROW_LAST_FILE_ERROR(_("Cannot determine process elevation."), "OpenProcessToken");
    ZEN_ON_SCOPE_EXIT(::CloseHandle(hToken));

    TOKEN_ELEVATION elev{};
    DWORD retLen = 0;
    if (!::GetTokenInformation(hToken, TokenElevation, &elev, sizeof(elev), &retLen))
        THROW_LAST_FILE_ERROR(_("Cannot determine process elevation."), "GetTokenInformation");

    return elev.TokenIsElevated != 0;
}
