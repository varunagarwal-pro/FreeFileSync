// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 thread implementation    *
// * Zone-3 Sovereign Extension                                                *
// *****************************************************************************
#include <zen/thread.h>
#include <zen/globals.h>
#include "win32_common.h"

using namespace zen;

void zen::setCurrentThreadName(const Zstring& threadName)
{
    using SetThreadDescriptionFn = HRESULT(WINAPI*)(HANDLE, PCWSTR);
    static const auto fn = []() -> SetThreadDescriptionFn
    {
        HMODULE hKernel = ::GetModuleHandleW(L"kernel32.dll");
        return hKernel ? reinterpret_cast<SetThreadDescriptionFn>(::GetProcAddress(hKernel, "SetThreadDescription")) : nullptr;
    }();

    if (fn)
    {
        const std::wstring wideName = ffs_win32::utf8ToWide(std::string_view(threadName.data(), threadName.size()));
        fn(::GetCurrentThread(), wideName.c_str());
    }
}

namespace
{
constinit Global<const std::thread::id> globalMainThreadId;
GLOBAL_RUN_ONCE(globalMainThreadId.set(std::make_unique<std::thread::id>(std::this_thread::get_id())));
}

bool zen::runningOnMainThread()
{
    if (const auto globalTId = globalMainThreadId.get())
        return std::this_thread::get_id() == *globalTId;
    return true;
}
