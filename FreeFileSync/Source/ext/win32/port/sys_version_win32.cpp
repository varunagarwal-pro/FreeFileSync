// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 sys_version              *
// * Zone-3 Sovereign Extension (Accurate RtlGetVersion for Win 10/11)         *
// *****************************************************************************
#include <zen/sys_version.h>
#include "win32_common.h"

using namespace zen;

OsVersionDetail impl::getOsVersionRaw()
{
    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);

    RTL_OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof(info);

    HMODULE hNtdll = ::GetModuleHandleW(L"ntdll.dll");
    if (hNtdll)
    {
        auto fn = reinterpret_cast<RtlGetVersionFn>(::GetProcAddress(hNtdll, "RtlGetVersion"));
        if (fn && fn(&info) == 0)
        {
            const bool isWin11 = (info.dwMajorVersion == 10 && info.dwBuildNumber >= 22000);
            std::wstring osName = isWin11 ? L"Windows 11"
                                          : (info.dwMajorVersion == 10 ? L"Windows 10" : L"Windows");
            std::wstring rawVer = numberTo<std::wstring>(info.dwMajorVersion) + L'.' +
                                  numberTo<std::wstring>(info.dwMinorVersion) + L'.' +
                                  numberTo<std::wstring>(info.dwBuildNumber);
            return {
                .version      = {static_cast<int>(info.dwMajorVersion), static_cast<int>(info.dwMinorVersion)},
                .osVersionRaw = rawVer,
                .osName       = osName,
            };
        }
    }

    return {
        .version      = {10, 0},
        .osVersionRaw = L"10.0",
        .osName       = L"Windows",
    };
}

OsVersionDetail zen::getOsVersion()
{
    static const OsVersionDetail verDetail = []
    {
        try
        {
            return impl::getOsVersionRaw();
        }
        catch (const SysError& e)
        {
            throw std::runtime_error(std::string(__FILE__) + '[' + numberTo<std::string>(__LINE__) +
                                     "] Failed to determine OS version.\n\n" + utfTo<std::string>(e.toString()));
        }
    }();
    return verDetail;
}
