#ifdef _WIN32

#include "vss_snapshot.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <oleauto.h>
#include <wbemidl.h>
#include <cwctype>

namespace
{
struct ComInitGuard
{
    HRESULT hr = E_FAIL;
    ComInitGuard() { hr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED); }
    ~ComInitGuard()
    {
        if (hr == S_OK || hr == S_FALSE)
            ::CoUninitialize();
    }
    bool ok() const { return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE; }
};

std::wstring stripLongPathPrefix(const std::wstring& rawPath)
{
    std::wstring path = rawPath;
    for (wchar_t& c : path) if (c == L'/') c = L'\\';
    if (path.starts_with(L"\\\\?\\UNC\\"))
        return L"\\\\" + path.substr(8);
    if (path.starts_with(L"\\\\?\\"))
        return path.substr(4);
    return path;
}

// Extracts drive root "C:\" from a local Windows path; returns empty for UNC paths
std::wstring extractDriveRoot(const std::wstring& normalizedPath)
{
    if (normalizedPath.size() >= 3 &&
        std::iswalpha(normalizedPath[0]) &&
        normalizedPath[1] == L':' &&
        normalizedPath[2] == L'\\')
    {
        std::wstring root;
        root.push_back(static_cast<wchar_t>(std::towupper(normalizedPath[0])));
        root.append(L":\\");
        return root;
    }
    return {};
}

IWbemServices* connectCimV2()
{
    IWbemLocator* locator = nullptr;
    HRESULT hr = ::CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_IWbemLocator, reinterpret_cast<void**>(&locator));
    if (FAILED(hr) || !locator)
        return nullptr;

    IWbemServices* services = nullptr;
    BSTR ns = ::SysAllocString(L"ROOT\\CIMV2");
    hr = locator->ConnectServer(ns, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &services);
    ::SysFreeString(ns);
    locator->Release();

    if (FAILED(hr) || !services)
        return nullptr;

    hr = ::CoSetProxyBlanket(services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                             RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE,
                             nullptr, EOAC_NONE);
    if (FAILED(hr))
    {
        services->Release();
        return nullptr;
    }
    return services;
}
} // namespace

ext::win32::VssSnapshotManager& ext::win32::VssSnapshotManager::instance()
{
    static VssSnapshotManager mgr;
    return mgr;
}

ext::win32::VssSnapshotManager::~VssSnapshotManager()
{
    // Do NOT invoke COM/WMI calls during late static/CRT teardown (loader-lock / RPC deadlock hazard).
    // Call releaseAllSnapshots() explicitly before process exit when cleanup is needed.
}

bool ext::win32::VssSnapshotManager::isProcessElevated()
{
    HANDLE hToken = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &hToken))
        return false;

    TOKEN_ELEVATION elev = {};
    DWORD cbSize = sizeof(TOKEN_ELEVATION);
    const BOOL ok = ::GetTokenInformation(hToken, TokenElevation, &elev, sizeof(elev), &cbSize);
    ::CloseHandle(hToken);
    return ok && elev.TokenIsElevated != 0;
}

std::optional<ext::win32::VssSnapshotManager::SnapshotEntry>
ext::win32::VssSnapshotManager::createVolumeSnapshot(const std::wstring& volumeRoot)
{
    if (!isProcessElevated())
        return std::nullopt;

    ComInitGuard com;
    if (!com.ok())
        return std::nullopt;

    IWbemServices* svc = connectCimV2();
    if (!svc)
        return std::nullopt;

    std::optional<SnapshotEntry> result;

    BSTR className  = ::SysAllocString(L"Win32_ShadowCopy");
    BSTR methodName = ::SysAllocString(L"Create");
    IWbemClassObject* cls = nullptr;

    if (SUCCEEDED(svc->GetObject(className, 0, nullptr, &cls, nullptr)) && cls)
    {
        IWbemClassObject* inParamsDef = nullptr;
        if (SUCCEEDED(cls->GetMethod(methodName, 0, &inParamsDef, nullptr)) && inParamsDef)
        {
            IWbemClassObject* inParams = nullptr;
            if (SUCCEEDED(inParamsDef->SpawnInstance(0, &inParams)) && inParams)
            {
                VARIANT vVol, vCtx;
                ::VariantInit(&vVol);
                ::VariantInit(&vCtx);
                vVol.vt = VT_BSTR;
                vVol.bstrVal = ::SysAllocString(volumeRoot.c_str());
                vCtx.vt = VT_BSTR;
                vCtx.bstrVal = ::SysAllocString(L"ClientAccessible");

                inParams->Put(L"Volume", 0, &vVol, 0);
                inParams->Put(L"Context", 0, &vCtx, 0);

                IWbemClassObject* outParams = nullptr;
                HRESULT hr = svc->ExecMethod(className, methodName, 0, nullptr, inParams, &outParams, nullptr);
                if (SUCCEEDED(hr) && outParams)
                {
                    VARIANT vRet, vId;
                    ::VariantInit(&vRet);
                    ::VariantInit(&vId);
                    if (SUCCEEDED(outParams->Get(L"ReturnValue", 0, &vRet, nullptr, nullptr)) &&
                        vRet.vt == VT_I4 && vRet.lVal == 0 &&
                        SUCCEEDED(outParams->Get(L"ShadowID", 0, &vId, nullptr, nullptr)) &&
                        vId.vt == VT_BSTR && vId.bstrVal)
                    {
                        const std::wstring shadowId(vId.bstrVal);
                        const std::wstring objPath = L"Win32_ShadowCopy.ID=\"" + shadowId + L"\"";
                        BSTR bObjPath = ::SysAllocString(objPath.c_str());
                        IWbemClassObject* shadowObj = nullptr;
                        if (SUCCEEDED(svc->GetObject(bObjPath, 0, nullptr, &shadowObj, nullptr)) && shadowObj)
                        {
                            VARIANT vDev;
                            ::VariantInit(&vDev);
                            if (SUCCEEDED(shadowObj->Get(L"DeviceObject", 0, &vDev, nullptr, nullptr)) &&
                                vDev.vt == VT_BSTR && vDev.bstrVal)
                            {
                                result = SnapshotEntry{shadowId, std::wstring(vDev.bstrVal)};
                            }
                            ::VariantClear(&vDev);
                            shadowObj->Release();
                        }
                        ::SysFreeString(bObjPath);
                    }
                    ::VariantClear(&vRet);
                    ::VariantClear(&vId);
                    outParams->Release();
                }

                ::VariantClear(&vVol);
                ::VariantClear(&vCtx);
                inParams->Release();
            }
            inParamsDef->Release();
        }
        cls->Release();
    }

    ::SysFreeString(methodName);
    ::SysFreeString(className);
    svc->Release();
    return result;
}

void ext::win32::VssSnapshotManager::deleteVolumeSnapshot(const std::wstring& shadowId)
{
    ComInitGuard com;
    if (!com.ok())
        return;

    IWbemServices* svc = connectCimV2();
    if (!svc)
        return;

    const std::wstring objPath = L"Win32_ShadowCopy.ID=\"" + shadowId + L"\"";
    BSTR bObjPath = ::SysAllocString(objPath.c_str());
    (void)svc->DeleteInstance(bObjPath, 0, nullptr, nullptr);
    ::SysFreeString(bObjPath);
    svc->Release();
}

std::optional<std::wstring> ext::win32::VssSnapshotManager::resolveShadowPath(const std::wstring& win32Path)
{
    const std::wstring plain = stripLongPathPrefix(win32Path);
    const std::wstring root  = extractDriveRoot(plain);
    if (root.empty())
        return std::nullopt; // VSS applies to local NTFS/ReFS volumes only

    // plain is "C:\dir\file.dat"; strip "C:" -> "\dir\file.dat"
    const std::wstring relWithSlash = plain.substr(2);

    std::optional<SnapshotEntry> cached;
    {
        std::lock_guard lk(mtx_);
        if (auto it = volumeCache_.find(root); it != volumeCache_.end())
            cached = it->second;
    }

    // Verify cached shadow copy is still alive (Windows may evict it under low disk space or vssadmin)
    if (cached)
    {
        const std::wstring probeRoot = cached->deviceObject + L"\\";
        if (::GetFileAttributesW(probeRoot.c_str()) != INVALID_FILE_ATTRIBUTES)
            return cached->deviceObject + relWithSlash;

        std::lock_guard lk(mtx_);
        if (auto it = volumeCache_.find(root); it != volumeCache_.end() && it->second.shadowId == cached->shadowId)
            volumeCache_.erase(it);
    }

    // Serialize snapshot creation per volume root so N parallel workers hitting locked files
    // on the same drive create exactly one snapshot instead of racing N WMI Create calls.
    std::shared_ptr<std::mutex> createLk;
    {
        std::lock_guard lk(mtx_);
        auto& slot = volumeCreateMtx_[root];
        if (!slot)
            slot = std::make_shared<std::mutex>();
        createLk = slot;
    }

    std::lock_guard volGuard(*createLk);
    {
        std::lock_guard lk(mtx_);
        if (auto it = volumeCache_.find(root); it != volumeCache_.end())
            return it->second.deviceObject + relWithSlash;
    }

    // Run slow COM/WMI snapshot creation OUTSIDE mtx_ so other volumes are never blocked
    auto created = createVolumeSnapshot(root);
    if (!created)
        return std::nullopt;

    std::optional<SnapshotEntry> duplicate;
    std::wstring chosenDevice;
    {
        std::lock_guard lk(mtx_);
        auto [it, inserted] = volumeCache_.emplace(root, *created);
        chosenDevice = it->second.deviceObject;
        if (!inserted)
            duplicate = std::move(*created);
    }

    if (duplicate)
        deleteVolumeSnapshot(duplicate->shadowId);

    return chosenDevice + relWithSlash;
}

void ext::win32::VssSnapshotManager::releaseAllSnapshots()
{
    std::unordered_map<std::wstring, SnapshotEntry> toDelete;
    {
        std::lock_guard lk(mtx_);
        toDelete.swap(volumeCache_);
    }
    for (const auto& [vol, entry] : toDelete)
        deleteVolumeSnapshot(entry.shadowId);
}

#endif
