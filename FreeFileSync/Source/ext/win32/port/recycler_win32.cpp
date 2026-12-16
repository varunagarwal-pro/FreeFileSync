// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 recycler implementation  *
// * Zone-3 Sovereign Extension (Modern Vista+ COM IFileOperation + Fallback)  *
// * Copyright (C) Varun Agarwal - Licensed under GNU AGPLv3                   *
// *****************************************************************************
#include <zen/recycler.h>
#include "win32_common.h"
#include <objbase.h>
#include <shobjidl.h>
#include <shellapi.h>

using namespace zen;

namespace
{
bool tryMoveViaIFileOperation(const std::wstring& winPath, HRESULT& outHr)
{
    const HRESULT hrCom = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool needUninit = (hrCom == S_OK || hrCom == S_FALSE);
    ZEN_ON_SCOPE_EXIT(if (needUninit) ::CoUninitialize());

    if (FAILED(hrCom) && hrCom != RPC_E_CHANGED_MODE)
    {
        outHr = hrCom;
        return false;
    }

    IFileOperation* pfo = nullptr;
    outHr = ::CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&pfo));
    if (FAILED(outHr) || !pfo)
        return false;
    ZEN_ON_SCOPE_EXIT(pfo->Release());

    DWORD flags = FOF_ALLOWUNDO | FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI;
#ifdef FOFX_RECYCLEONDELETE
    flags |= FOFX_RECYCLEONDELETE;
#endif
#ifdef FOFX_EARLYFAILURE
    flags |= FOFX_EARLYFAILURE;
#endif
    outHr = pfo->SetOperationFlags(flags);
    if (FAILED(outHr))
        return false;

    IShellItem* psi = nullptr;
    outHr = ::SHCreateItemFromParsingName(winPath.c_str(), nullptr, IID_PPV_ARGS(&psi));
    if (FAILED(outHr) || !psi)
        return false;
    ZEN_ON_SCOPE_EXIT(psi->Release());

    outHr = pfo->DeleteItem(psi, nullptr);
    if (FAILED(outHr))
        return false;

    outHr = pfo->PerformOperations();
    if (FAILED(outHr))
        return false;

    BOOL aborted = FALSE;
    if (SUCCEEDED(pfo->GetAnyOperationsAborted(&aborted)) && aborted)
    {
        outHr = E_ABORT;
        return false;
    }
    return true;
}
} // namespace

void zen::moveToRecycleBin(const Zstring& itemPath)
{
    std::wstring wPath = ffs_win32::utf8ToWide(std::string_view(itemPath.data(), itemPath.size()));
    for (wchar_t& c : wPath)
        if (c == L'/')
            c = L'\\';

    const std::wstring extPath = ffs_win32::toAlwaysExtendedWin32Path(itemPath);
    if (::GetFileAttributesW(extPath.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        const DWORD ec = ::GetLastError();
        throw FileError(replaceCpy(_("Cannot move file %x to the recycle bin."), L"%x", fmtPath(itemPath)),
                        formatSystemError("GetFileAttributesW", ec));
    }

    // Prefer modern COM IFileOperation (supports long paths & Win10/11 Recycle Bin)
    HRESULT hr = E_FAIL;
    if (tryMoveViaIFileOperation(ffs_win32::stripExtendedPrefix(wPath), hr))
        return;

    // Fallback to SHFileOperationW if COM is unavailable in a restricted context
    std::wstring cleanPath = ffs_win32::stripExtendedPrefix(std::move(wPath));
    cleanPath.push_back(L'\0');
    cleanPath.push_back(L'\0');

    SHFILEOPSTRUCTW fileOp{};
    fileOp.wFunc  = FO_DELETE;
    fileOp.pFrom  = cleanPath.c_str();
    fileOp.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;

    const int rv = ::SHFileOperationW(&fileOp);
    if (rv != 0 || fileOp.fAnyOperationsAborted)
    {
        if (rv == 0x78 /*DE_ACCESSDENIEDSRC*/ || rv == 0x7C /*DE_INVALIDFILES*/ ||
            rv == ERROR_NOT_SUPPORTED || hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED))
            throw RecycleBinUnavailable(replaceCpy(_("The recycle bin is not available for %x."), L"%x", fmtPath(itemPath)),
                                        formatSystemError("IFileOperation/SHFileOperationW", static_cast<ErrorCode>(rv)));

        throw FileError(replaceCpy(_("Cannot move file %x to the recycle bin."), L"%x", fmtPath(itemPath)),
                        formatSystemError("IFileOperation/SHFileOperationW", static_cast<ErrorCode>(rv)));
    }
}
