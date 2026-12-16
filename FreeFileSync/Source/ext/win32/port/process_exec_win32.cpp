// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 process_exec             *
// * Zone-3 Sovereign Extension (CreateProcessW + Pipe Capture + ShellExecute) *
// *****************************************************************************
#include <zen/process_exec.h>
#include <zen/string_tools.h>
#include "win32_common.h"
#include <shellapi.h>

using namespace zen;

Zstring zen::escapeCommandArg(const Zstring& arg)
{
    if (arg.empty())
        return Zstr("\"\"");

    const ZstringView argSv(arg.data(), arg.size());
    const bool needsQuotes = argSv.find_first_of(Zstr(" \t\n\v\"")) != ZstringView::npos;
    if (!needsQuotes)
        return arg;

    Zstring out = Zstr("\"");
    auto appendBackslashes = [&](size_t count)
    {
        for (size_t i = 0; i < count; ++i)
            out.push_back('\\');
    };
    size_t backslashes = 0;
    for (Zchar c : arg)
    {
        if (c == '\\')
        {
            ++backslashes;
        }
        else if (c == '"')
        {
            appendBackslashes(backslashes * 2 + 1);
            out.push_back('"');
            backslashes = 0;
        }
        else
        {
            appendBackslashes(backslashes);
            backslashes = 0;
            out.push_back(c);
        }
    }
    appendBackslashes(backslashes * 2);
    out.push_back('"');
    return out;
}

std::pair<int, Zstring> zen::consoleExecute(const Zstring& cmdLine, std::optional<int> timeoutMs)
{
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE hReadPipe = nullptr;
    HANDLE hWritePipe = nullptr;
    if (!::CreatePipe(&hReadPipe, &hWritePipe, &sa, 0))
        THROW_LAST_SYS_ERROR("CreatePipe");
    ZEN_ON_SCOPE_EXIT(::CloseHandle(hReadPipe));

    if (!::SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0))
    {
        ::CloseHandle(hWritePipe);
        THROW_LAST_SYS_ERROR("SetHandleInformation");
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWritePipe;
    si.hStdError  = hWritePipe;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi{};
    std::wstring wCmd = L"cmd.exe /C " + ffs_win32::utf8ToWide(std::string_view(cmdLine.data(), cmdLine.size()));
    std::vector<wchar_t> cmdBuf(wCmd.begin(), wCmd.end());
    cmdBuf.push_back(L'\0');

    const BOOL created = ::CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE,
                                          CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    ::CloseHandle(hWritePipe); // Close parent's write end so ReadFile reaches EOF when child exits
    if (!created)
        THROW_LAST_SYS_ERROR("CreateProcessW");

    ZEN_ON_SCOPE_EXIT(::CloseHandle(pi.hThread));
    ZEN_ON_SCOPE_EXIT(::CloseHandle(pi.hProcess));

    std::string output;
    const DWORD deadline = timeoutMs ? (::GetTickCount() + static_cast<DWORD>(*timeoutMs)) : 0;

    char buf[4096];
    for (;;)
    {
        DWORD avail = 0;
        if (::PeekNamedPipe(hReadPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0)
        {
            DWORD bytesRead = 0;
            if (::ReadFile(hReadPipe, buf, sizeof(buf), &bytesRead, nullptr) && bytesRead > 0)
                output.append(buf, bytesRead);
            continue;
        }

        const DWORD waitState = ::WaitForSingleObject(pi.hProcess, 15);
        if (waitState == WAIT_OBJECT_0)
        {
            // Drain any remaining pipe data
            DWORD bytesRead = 0;
            while (::ReadFile(hReadPipe, buf, sizeof(buf), &bytesRead, nullptr) && bytesRead > 0)
                output.append(buf, bytesRead);
            break;
        }

        if (timeoutMs && static_cast<int32_t>(::GetTickCount() - deadline) >= 0)
        {
            ::TerminateProcess(pi.hProcess, 1);
            throw SysErrorTimeOut(replaceCpy(_("Command %x timed out."), L"%x", fmtPath(cmdLine)));
        }
    }

    DWORD exitCode = 0;
    if (!::GetExitCodeProcess(pi.hProcess, &exitCode))
        THROW_LAST_SYS_ERROR("GetExitCodeProcess");

    return {static_cast<int>(exitCode), Zstring(output.data(), output.size())};
}

void zen::openWithDefaultApp(const Zstring& itemPath)
{
    const std::wstring wPath = ffs_win32::utf8ToWide(std::string_view(itemPath.data(), itemPath.size()));
    const HINSTANCE rv = ::ShellExecuteW(nullptr, L"open", wPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(rv) <= 32)
        throw FileError(replaceCpy(_("Cannot open file %x."), L"%x", fmtPath(itemPath)),
                        formatSystemError("ShellExecuteW", static_cast<ErrorCode>(reinterpret_cast<INT_PTR>(rv))));
}
