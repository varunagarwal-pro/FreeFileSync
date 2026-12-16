// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 sys_error implementation *
// * Zone-3 Sovereign Extension                                                *
// *****************************************************************************
#include <zen/sys_error.h>
#include "win32_common.h"
#include <zen/string_tools.h>

using namespace zen;

std::wstring zen::getSystemErrorDescription(ErrorCode ec)
{
    wchar_t* msgBuf = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER |
                        FORMAT_MESSAGE_FROM_SYSTEM |
                        FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD len = ::FormatMessageW(flags, nullptr, static_cast<DWORD>(ec),
                                       MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                                       reinterpret_cast<LPWSTR>(&msgBuf), 0, nullptr);
    if (len == 0 || !msgBuf)
        return {};

    ZEN_ON_SCOPE_EXIT(::LocalFree(msgBuf));
    std::wstring msg(msgBuf, len);
    trim(msg);
    return msg;
}

std::wstring zen::formatSystemError(const std::string& functionName, const std::wstring& errorCode, const std::wstring& errorMsg)
{
    std::wstring output = errorCode;
    if (!errorMsg.empty())
    {
        if (!output.empty())
            output += L": ";
        output += errorMsg;
    }
    if (!functionName.empty())
    {
        if (!output.empty())
            output += L' ';
        output += L'[' + utfTo<std::wstring>(functionName) + L']';
    }
    return output;
}

std::wstring zen::formatSystemError(const std::string& functionName, ErrorCode ec)
{
    return formatSystemError(functionName,
                             replaceCpy(_("Error code %x"), L"%x", numberTo<std::wstring>(static_cast<unsigned long>(ec))),
                             getSystemErrorDescription(ec));
}
