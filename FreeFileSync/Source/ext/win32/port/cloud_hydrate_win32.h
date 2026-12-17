// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Windows Cloud Files On-Demand Hydrate *
// * Zone-3 Sovereign Extension (cldapi.dll dynamic load + stall timeout)      *
// *****************************************************************************
#pragma once

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <chrono>
#include <string>
#include <zen/scope_guard.h>
#include <zen/serialize.h>
#include <zen/string_tools.h>
#include <zen/sys_error.h>

#ifndef FILE_FLAG_OPEN_NO_RECALL
#define FILE_FLAG_OPEN_NO_RECALL 0x00100000
#endif

namespace ffs_win32
{
inline bool hydrateCloudPlaceholderW(const std::wstring& wPath,
                                     const zen::IoCallback& notifyUnbufferedIO,
                                     std::wstring& outFailReason)
{
    using PFN_CfHydratePlaceholder = HRESULT (WINAPI*)(HANDLE, LARGE_INTEGER, LARGE_INTEGER, DWORD, LPOVERLAPPED);

    static const PFN_CfHydratePlaceholder pCfHydrate = []() -> PFN_CfHydratePlaceholder
    {
        HMODULE hMod = ::LoadLibraryW(L"cldapi.dll");
        if (!hMod)
            return nullptr;
        return reinterpret_cast<PFN_CfHydratePlaceholder>(::GetProcAddress(hMod, "CfHydratePlaceholder"));
    }();

    if (!pCfHydrate)
    {
        outFailReason = L"OneDrive / cloud-only placeholder is not downloaded to this device (Windows Cloud Files API unavailable). Right-click the file in Explorer and choose \"Always keep on this device\".";
        return false;
    }

    HANDLE hFile = ::CreateFileW(wPath.c_str(),
                                 FILE_READ_DATA | FILE_READ_ATTRIBUTES,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr,
                                 OPEN_EXISTING,
                                 FILE_FLAG_OVERLAPPED | FILE_FLAG_OPEN_NO_RECALL,
                                 nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        const DWORD ec = ::GetLastError();
        outFailReason = L"Cannot open cloud placeholder for download: " + zen::formatSystemError("CreateFileW", ec);
        return false;
    }
    ZEN_ON_SCOPE_EXIT(::CloseHandle(hFile));

    HANDLE hEvent = ::CreateEventW(nullptr, TRUE /*manual reset*/, FALSE, nullptr);
    if (!hEvent)
    {
        outFailReason = L"Cannot create wait event for cloud file hydration.";
        return false;
    }
    ZEN_ON_SCOPE_EXIT(::CloseHandle(hEvent));

    auto getAllocatedBytes = [hFile]() -> LONGLONG
    {
        FILE_STANDARD_INFO fsi = {};
        if (::GetFileInformationByHandleEx(hFile, FileStandardInfo, &fsi, sizeof(fsi)))
            return fsi.AllocationSize.QuadPart;
        return -1;
    };

    OVERLAPPED ovl = {};
    ovl.hEvent = hEvent;

    LARGE_INTEGER startOff{};
    startOff.QuadPart = 0;
    LARGE_INTEGER length{};
    length.QuadPart = -1; // hydrate entire file

    const HRESULT hr = pCfHydrate(hFile, startOff, length, 0 /*CF_HYDRATE_FLAG_NONE*/, &ovl);
    if (SUCCEEDED(hr))
        return true;

    if (hr != HRESULT_FROM_WIN32(ERROR_IO_PENDING))
    {
        outFailReason = L"OneDrive failed to download this cloud-only file (HRESULT " +
                        zen::numberTo<std::wstring>(static_cast<unsigned long>(hr)) +
                        L"). Ensure OneDrive is running and online, or right-click and choose \"Always keep on this device\".";
        return false;
    }

    bool ioPending = true;
    ZEN_ON_SCOPE_EXIT(
        if (ioPending)
        {
            if (::CancelIoEx(hFile, &ovl) || ::GetLastError() != ERROR_NOT_FOUND)
            {
                // Bounded wait prevents hanging forever if the cloud sync filter is wedged
                if (::WaitForSingleObject(hEvent, 2000) == WAIT_OBJECT_0)
                {
                    DWORD dummy = 0;
                    ::GetOverlappedResult(hFile, &ovl, &dummy, FALSE /*bWait*/);
                }
            }
        }
    );

    LONGLONG lastAllocBytes = getAllocatedBytes();
    auto lastProgressTime = std::chrono::steady_clock::now();
    constexpr auto kStallTimeout = std::chrono::seconds(90);

    for (;;)
    {
        const DWORD wr = ::WaitForSingleObject(hEvent, 200);
        if (wr == WAIT_OBJECT_0)
        {
            DWORD transferred = 0;
            ioPending = false;
            if (::GetOverlappedResult(hFile, &ovl, &transferred, FALSE))
                return true;
            const DWORD ec = ::GetLastError();
            outFailReason = L"OneDrive download failed: " + zen::formatSystemError("CfHydratePlaceholder", ec);
            return false;
        }
        if (wr != WAIT_TIMEOUT)
        {
            const DWORD ec = ::GetLastError();
            outFailReason = L"Waiting for OneDrive download failed: " + zen::formatSystemError("WaitForSingleObject", ec);
            return false;
        }

        // Allow user to cancel cleanly during hydration (may throw ThreadStopRequest)
        if (notifyUnbufferedIO)
            notifyUnbufferedIO(0);

        const LONGLONG curAllocBytes = getAllocatedBytes();
        if (curAllocBytes > lastAllocBytes)
        {
            lastAllocBytes = curAllocBytes;
            lastProgressTime = std::chrono::steady_clock::now();
        }
        else if (std::chrono::steady_clock::now() - lastProgressTime >= kStallTimeout)
        {
            outFailReason = L"OneDrive download stalled with no progress for 90 seconds. Check your internet connection or mark the folder \"Always keep on this device\".";
            return false;
        }
    }
}
} // namespace ffs_win32
#endif
