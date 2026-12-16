// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 process_priority         *
// * Zone-3 Sovereign Extension (Process Priority + Prevent System Sleep)      *
// *****************************************************************************
#include <zen/process_priority.h>
#include "win32_common.h"

using namespace zen;

struct SetProcessPriority::Impl
{
    bool bgModeEnabled = false;
    DWORD prevPriorityClass = NORMAL_PRIORITY_CLASS;

    explicit Impl(ProcessPriority prio)
    {
        // Prevent system sleep while sync is running
        ::SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);

        if (prio == ProcessPriority::background)
        {
            prevPriorityClass = ::GetPriorityClass(::GetCurrentProcess());
            if (::SetPriorityClass(::GetCurrentProcess(), PROCESS_MODE_BACKGROUND_BEGIN))
            {
                bgModeEnabled = true;
            }
            else
            {
                ::SetPriorityClass(::GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
            }
        }
    }

    ~Impl()
    {
        if (bgModeEnabled)
            ::SetPriorityClass(::GetCurrentProcess(), PROCESS_MODE_BACKGROUND_END);
        else if (prevPriorityClass != 0)
            ::SetPriorityClass(::GetCurrentProcess(), prevPriorityClass);

        ::SetThreadExecutionState(ES_CONTINUOUS);
    }
};

SetProcessPriority::SetProcessPriority(ProcessPriority prio) :
    pimpl_(std::make_unique<Impl>(prio)) {}

SetProcessPriority::~SetProcessPriority() = default;
