// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 icon_loader              *
// * Zone-3 Sovereign Extension (SHGetFileInfoW + IShellItemImageFactory)      *
// * Copyright (C) Varun Agarwal - Licensed under GNU AGPLv3                   *
// *****************************************************************************
#include <base/icon_loader.h>
#include <zen/file_path.h>
#include "win32_common.h"
#include <objbase.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <vector>

using namespace zen;
using namespace fff;

namespace
{
ImageHolder hbitmapToImageHolder(HBITMAP hBmp)
{
    if (!hBmp)
        return {};

    BITMAP bm{};
    if (!::GetObjectW(hBmp, sizeof(bm), &bm))
        return {};

    const int w = bm.bmWidth;
    const int h = bm.bmHeight;
    if (w <= 0 || h <= 0)
        return {};

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h; // top-down 32-bit BGRA DIB
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    std::vector<BYTE> bgra(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    HDC hDC = ::GetDC(nullptr);
    if (!hDC)
        return {};
    ZEN_ON_SCOPE_EXIT(::ReleaseDC(nullptr, hDC));

    if (::GetDIBits(hDC, hBmp, 0, static_cast<UINT>(h), bgra.data(), &bmi, DIB_RGB_COLORS) == 0)
        return {};

    bool hasAlpha = false;
    for (size_t i = 3; i < bgra.size(); i += 4)
        if (bgra[i] != 0)
        {
            hasAlpha = true;
            break;
        }

    ImageHolder ih(w, h, true);
    unsigned char* rgb   = ih.getRgb();
    unsigned char* alpha = ih.getAlpha();

    for (int i = 0; i < w * h; ++i)
    {
        const BYTE b = bgra[static_cast<size_t>(i) * 4 + 0];
        const BYTE g = bgra[static_cast<size_t>(i) * 4 + 1];
        const BYTE r = bgra[static_cast<size_t>(i) * 4 + 2];
        const BYTE a = hasAlpha ? bgra[static_cast<size_t>(i) * 4 + 3] : 255;

        rgb[i * 3 + 0] = r;
        rgb[i * 3 + 1] = g;
        rgb[i * 3 + 2] = b;
        alpha[i]       = a;
    }
    return ih;
}

ImageHolder hiconToImageHolder(HICON hIcon)
{
    if (!hIcon)
        return {};

    ICONINFO iconInfo{};
    if (!::GetIconInfo(hIcon, &iconInfo))
        return {};
    ZEN_ON_SCOPE_EXIT(if (iconInfo.hbmColor) ::DeleteObject(iconInfo.hbmColor));
    ZEN_ON_SCOPE_EXIT(if (iconInfo.hbmMask)  ::DeleteObject(iconInfo.hbmMask));

    return hbitmapToImageHolder(iconInfo.hbmColor);
}

FileIconHolder loadShellIcon(const std::wstring& pathOrExt, DWORD fileAttrs, int maxSize)
{
    SHFILEINFOW sfi{};
    UINT flags = SHGFI_ICON | SHGFI_USEFILEATTRIBUTES;
    flags |= (maxSize <= 16) ? SHGFI_SMALLICON : SHGFI_LARGEICON;

    if (!::SHGetFileInfoW(pathOrExt.c_str(), fileAttrs, &sfi, sizeof(sfi), flags) || !sfi.hIcon)
        return {};
    ZEN_ON_SCOPE_EXIT(::DestroyIcon(sfi.hIcon));

    return FileIconHolder(hiconToImageHolder(sfi.hIcon), maxSize);
}

FileIconHolder loadStockIcon(SHSTOCKICONID siid, int maxSize)
{
    SHSTOCKICONINFO sii{};
    sii.cbSize = sizeof(sii);
    UINT flags = SHGSI_ICON | ((maxSize <= 16) ? SHGSI_SMALLICON : SHGSI_LARGEICON);
    if (FAILED(::SHGetStockIconInfo(siid, flags, &sii)) || !sii.hIcon)
        return {};
    ZEN_ON_SCOPE_EXIT(::DestroyIcon(sii.hIcon));
    return FileIconHolder(hiconToImageHolder(sii.hIcon), maxSize);
}
} // namespace

FileIconHolder fff::getIconByTemplatePath(const Zstring& templatePath, int maxSize)
{
    const Zstring ext = getFileExtension(templatePath);
    std::wstring query = ext.empty() ? L"file" : (L"." + ffs_win32::utf8ToWide(std::string_view(ext.data(), ext.size())));
    return loadShellIcon(query, FILE_ATTRIBUTE_NORMAL, maxSize);
}

FileIconHolder fff::genericFileIcon(int maxSize)
{
    if (auto ic = loadStockIcon(SIID_DOCNOASSOC, maxSize))
        return ic;
    return loadShellIcon(L"file", FILE_ATTRIBUTE_NORMAL, maxSize);
}

FileIconHolder fff::genericDirIcon(int maxSize)
{
    if (auto ic = loadStockIcon(SIID_FOLDER, maxSize))
        return ic;
    return loadShellIcon(L"folder", FILE_ATTRIBUTE_DIRECTORY, maxSize);
}

FileIconHolder fff::getTrashIcon(int maxSize)
{
    return loadStockIcon(SIID_RECYCLER, maxSize);
}

FileIconHolder fff::getFileManagerIcon(int maxSize)
{
    return loadStockIcon(SIID_FOLDEROPEN, maxSize);
}

FileIconHolder fff::getFileIcon(const Zstring& filePath, int maxSize)
{
    const std::wstring wPath = ffs_win32::stripExtendedPrefix(ffs_win32::utf8ToWide(std::string_view(filePath.data(), filePath.size())));
    SHFILEINFOW sfi{};
    UINT flags = SHGFI_ICON | ((maxSize <= 16) ? SHGFI_SMALLICON : SHGFI_LARGEICON);
    if (::SHGetFileInfoW(wPath.c_str(), 0, &sfi, sizeof(sfi), flags) && sfi.hIcon)
    {
        ZEN_ON_SCOPE_EXIT(::DestroyIcon(sfi.hIcon));
        return FileIconHolder(hiconToImageHolder(sfi.hIcon), maxSize);
    }
    return getIconByTemplatePath(filePath, maxSize);
}

ImageHolder fff::getThumbnailImage(const Zstring& filePath, int maxSize)
{
    // Real Windows Explorer thumbnail extraction via IShellItemImageFactory
    const HRESULT hrCom = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool needUninit = (hrCom == S_OK || hrCom == S_FALSE);
    ZEN_ON_SCOPE_EXIT(if (needUninit) ::CoUninitialize());

    if (SUCCEEDED(hrCom) || hrCom == RPC_E_CHANGED_MODE)
    {
        const std::wstring wPath = ffs_win32::stripExtendedPrefix(ffs_win32::utf8ToWide(std::string_view(filePath.data(), filePath.size())));
        IShellItemImageFactory* pFactory = nullptr;
        if (SUCCEEDED(::SHCreateItemFromParsingName(wPath.c_str(), nullptr, IID_PPV_ARGS(&pFactory))) && pFactory)
        {
            ZEN_ON_SCOPE_EXIT(pFactory->Release());
            const int sz = std::max(16, maxSize);
            SIZE reqSize{sz, sz};
            HBITMAP hBmp = nullptr;
            if (SUCCEEDED(pFactory->GetImage(reqSize, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &hBmp)) && hBmp)
            {
                ZEN_ON_SCOPE_EXIT(::DeleteObject(hBmp));
                if (ImageHolder ih = hbitmapToImageHolder(hBmp))
                    return ih;
            }
        }
    }

    // Fallback to shell file icon if no thumbnail handler exists for this file type
    FileIconHolder fih = getFileIcon(filePath, maxSize);
    return std::move(fih.image);
}

wxImage fff::extractWxImage(ImageHolder&& ih)
{
    if (!ih)
        return wxNullImage;

    wxImage img(ih.getWidth(), ih.getHeight(), ih.releaseRgb(), false /*static_data*/);
    if (unsigned char* alpha = ih.releaseAlpha())
        img.SetAlpha(alpha, false /*static_data*/);
    return img;
}

wxImage fff::extractWxImage(FileIconHolder&& fih)
{
    if (!fih)
        return wxNullImage;

    wxImage img = extractWxImage(std::move(fih.image));
    if (img.IsOk() && fih.maxSize > 0 && (img.GetWidth() > fih.maxSize || img.GetHeight() > fih.maxSize))
        img.Rescale(fih.maxSize, fih.maxSize, wxIMAGE_QUALITY_HIGH);
    return img;
}
