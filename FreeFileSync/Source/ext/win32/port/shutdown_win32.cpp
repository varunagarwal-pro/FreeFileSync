// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 shutdown implementation  *
// * Zone-3 Sovereign Extension                                                *
// *****************************************************************************
#include <zen/shutdown.h>
#include <zen/thread.h>
#include <zen/file_error.h>
#include <zen/globals.h>
#include "win32_common.h"
#include <powrprof.h>

using namespace zen;

namespace
{
void enableShutdownPrivilege()
{
    HANDLE hToken = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken))
        THROW_LAST_SYS_ERROR("OpenProcessToken");
    ZEN_ON_SCOPE_EXIT(::CloseHandle(hToken));

    TOKEN_PRIVILEGES tkp{};
    if (!::LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &tkp.Privileges[0].Luid))
        THROW_LAST_SYS_ERROR("LookupPrivilegeValueW");

    tkp.PrivilegeCount = 1;
    tkp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    ::SetLastError(ERROR_SUCCESS);
    if (!::AdjustTokenPrivileges(hToken, FALSE, &tkp, 0, nullptr, nullptr) ||
        ::GetLastError() != ERROR_SUCCESS)
        THROW_LAST_SYS_ERROR("AdjustTokenPrivileges");
}

using ShutdownTaskList = std::vector<std::weak_ptr<const std::function<void()>>>;
constinit Global<ShutdownTaskList> globalShutdownTasks;
GLOBAL_RUN_ONCE(globalShutdownTasks.set(std::make_unique<ShutdownTaskList>()));
} // namespace

void zen::shutdownSystem()
{
    assert(runningOnMainThread());
    if (runningOnMainThread())
        onSystemShutdownRunTasks();

    try
    {
        enableShutdownPrivilege();
        if (!::ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF, SHTDN_REASON_MAJOR_APPLICATION | SHTDN_REASON_FLAG_PLANNED))
            THROW_LAST_SYS_ERROR("ExitWindowsEx");
    }
    catch (const SysError& e)
    {
        throw FileError(_("Unable to shut down the system."), e.toString());
    }
}

void zen::suspendSystem()
{
    try
    {
        enableShutdownPrivilege();
        if (!::SetSuspendState(FALSE, FALSE, FALSE))
            THROW_LAST_SYS_ERROR("SetSuspendState");
    }
    catch (const SysError& e)
    {
        throw FileError(_("Unable to shut down the system."), e.toString());
    }
}

void zen::terminateProcess(int exitCode)
{
    ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(exitCode));
    for (;;)
        *reinterpret_cast<volatile int*>(0) = 0;
}

void zen::onSystemShutdownRegister(const SharedRef<std::function<void()>>& task)
{
    assert(runningOnMainThread());
    const auto& tasks = globalShutdownTasks.get();
    assert(tasks);
    if (tasks)
        tasks->push_back(task.ptr());
}

void zen::onSystemShutdownRunTasks()
{
    assert(runningOnMainThread());
    const auto& tasks = globalShutdownTasks.get();
    assert(tasks);
    if (tasks)
        for (const std::weak_ptr<const std::function<void()>>& taskWeak : *tasks)
            if (const std::shared_ptr<const std::function<void()>>& task = taskWeak.lock())
                try { (*task)(); }
                catch (...) { assert(false); }

    globalShutdownTasks.set(nullptr);
}
