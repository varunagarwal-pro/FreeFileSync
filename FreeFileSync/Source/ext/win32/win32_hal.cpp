#ifdef _WIN32

#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0602
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#include "win32_hal.h"
#include "vss_snapshot.h"
#include "port/cloud_hydrate_win32.h"
#include "port/win32_common.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>
#include <dwmapi.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <exception>
#include <limits>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <zen/file_error.h>
#include <zen/file_path.h>
#include <zen/i18n.h>
#include <zen/scope_guard.h>
#include <zen/sys_error.h>
#include <zen/sys_version.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_OPEN
#define FILE_ATTRIBUTE_RECALL_ON_OPEN 0x00040000
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
#define FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS 0x00400000
#endif
#ifndef FILE_FLAG_OPEN_NO_RECALL
#define FILE_FLAG_OPEN_NO_RECALL 0x00100000
#endif
#ifndef IO_REPARSE_TAG_SYMLINK
#define IO_REPARSE_TAG_SYMLINK 0xA000000CL
#endif
#ifndef IO_REPARSE_TAG_MOUNT_POINT
#define IO_REPARSE_TAG_MOUNT_POINT 0xA0000003L
#endif
#ifndef COPY_FILE_NO_BUFFERING
#define COPY_FILE_NO_BUFFERING 0x00001000
#endif
#ifndef COPY_FILE_REQUEST_COMPRESSED_TRAFFIC
#define COPY_FILE_REQUEST_COMPRESSED_TRAFFIC 0x10000000
#endif

using namespace zen;
using namespace fff;

namespace
{
constexpr ULONGLONG UNBUFFERED_FILE_THRESHOLD = 256ULL * 1024 * 1024; // 256 MiB
constexpr DWORD     SMB_COMPRESSION_MIN_BUILD = 22621;                 // Windows 11 22H2

constexpr std::array<std::wstring_view, 47> kPackedExtensions = {
    L"7z", L"aac", L"apk", L"avi", L"avif", L"br", L"bz2", L"cab", L"docx", L"epub",
    L"flac", L"gif", L"gz", L"heic", L"heif", L"jar", L"jpeg", L"jpg", L"jxl", L"lz4",
    L"lzma", L"m4a", L"m4v", L"mkv", L"mov", L"mp3", L"mp4", L"msi", L"odp", L"ods",
    L"odt", L"ogg", L"opus", L"pdf", L"png", L"pptx", L"rar", L"tgz", L"webm", L"webp",
    L"whl", L"wma", L"wmv", L"xlsx", L"xz", L"zip", L"zst"
};

constexpr wchar_t asciiLowerW(wchar_t ch) noexcept
{
    return (ch >= L'A' && ch <= L'Z') ? static_cast<wchar_t>(ch - L'A' + L'a') : ch;
}

constexpr wchar_t asciiUpperW(wchar_t ch) noexcept
{
    return (ch >= L'a' && ch <= L'z') ? static_cast<wchar_t>(ch - L'a' + L'A') : ch;
}

std::wstring normalizeSlashesW(std::wstring s)
{
    for (wchar_t& ch : s)
        if (ch == L'/')
            ch = L'\\';
    return s;
}

DWORD getWindowsBuildNumber() noexcept
{
    static const DWORD build = []() noexcept -> DWORD
    {
        try
        {
            const std::wstring& raw = zen::getOsVersion().osVersionRaw; // e.g. L"10.0.22621"
            const size_t dot1 = raw.find(L'.');
            if (dot1 == std::wstring::npos)
                return 0;
            const size_t dot2 = raw.find(L'.', dot1 + 1);
            if (dot2 == std::wstring::npos || dot2 + 1 >= raw.size())
                return 0;
            DWORD parsed = 0;
            for (size_t i = dot2 + 1; i < raw.size() && raw[i] >= L'0' && raw[i] <= L'9'; ++i)
                parsed = parsed * 10 + static_cast<DWORD>(raw[i] - L'0');
            return parsed;
        }
        catch (...)
        {
            return 0;
        }
    }();
    return build;
}

constexpr bool startsWithInsensitiveW(std::wstring_view s, std::wstring_view prefix) noexcept
{
    if (s.size() < prefix.size())
        return false;
    for (size_t i = 0; i < prefix.size(); ++i)
        if (asciiLowerW(s[i]) != asciiLowerW(prefix[i]))
            return false;
    return true;
}

std::wstring extractVolumeKeyW(const std::wstring& rawPath)
{
    const std::wstring pathW = normalizeSlashesW(rawPath);
    if (pathW.empty())
        return {};

    // Shadow-copy device paths cannot be queried via drive-letter IOCTL or treated as UNC.
    if (startsWithInsensitiveW(pathW, L"\\\\?\\GLOBALROOT\\") ||
        startsWithInsensitiveW(pathW, L"\\\\.\\GLOBALROOT\\"))
        return {};

    // Volume GUID path: \\?\Volume{...}\...
    if (startsWithInsensitiveW(pathW, L"\\\\?\\Volume{"))
    {
        const size_t endBrace = pathW.find(L'}', 11);
        if (endBrace != std::wstring::npos)
        {
            std::wstring key = pathW.substr(0, endBrace + 1);
            key.push_back(L'\\');
            for (wchar_t& ch : key)
                ch = asciiUpperW(ch);
            return key;
        }
        return {};
    }

    // UNC share path: \\?\UNC\server\share\... or \\server\share\...
    const bool isExtendedUnc = startsWithInsensitiveW(pathW, L"\\\\?\\UNC\\");
    const bool isPlainUnc    = pathW.starts_with(L"\\\\") &&
                               !pathW.starts_with(L"\\\\?\\") &&
                               !pathW.starts_with(L"\\\\.\\");
    if (isExtendedUnc || isPlainUnc)
    {
        std::wstring_view sv(pathW);
        sv.remove_prefix(isExtendedUnc ? 8 : 2);
        const size_t slash1 = sv.find(L'\\');
        if (slash1 == std::wstring_view::npos || slash1 == 0 || slash1 + 1 >= sv.size())
            return {};
        const size_t slash2 = sv.find(L'\\', slash1 + 1);
        const std::wstring_view share = slash2 == std::wstring_view::npos ? sv : sv.substr(0, slash2);
        std::wstring key(L"\\\\");
        for (wchar_t ch : share)
            key.push_back(asciiUpperW(ch));
        return key;
    }

    // Resolve NTFS volume mount points / drive letters via GetVolumePathNameW with dynamic buffer.
    size_t bufLen = std::max<size_t>(MAX_PATH, pathW.size() + 2);
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        std::wstring volPath(bufLen, L'\0');
        if (::GetVolumePathNameW(pathW.c_str(), volPath.data(), static_cast<DWORD>(volPath.size())))
        {
            volPath.resize(std::wcslen(volPath.c_str()));
            if (startsWithInsensitiveW(volPath, L"\\\\?\\") && volPath.size() >= 6 && volPath[5] == L':')
                volPath.erase(0, 4);
            if (!volPath.empty() && volPath.back() != L'\\')
                volPath.push_back(L'\\');
            for (wchar_t& ch : volPath)
                ch = asciiUpperW(ch);
            return volPath;
        }
        const DWORD err = ::GetLastError();
        if (err != ERROR_MORE_DATA && err != ERROR_FILENAME_EXCED_RANGE)
            break;
        bufLen *= 2;
    }

    std::wstring_view sv(pathW);
    if (sv.starts_with(L"\\\\?\\"))
        sv.remove_prefix(4);
    if (sv.size() >= 2 && sv[1] == L':')
    {
        std::wstring key;
        key.push_back(asciiUpperW(sv[0]));
        key.append(L":\\");
        return key;
    }
    return {};
}

bool isRemoteKeyW(const std::wstring& volKey) noexcept
{
    if (volKey.empty())
        return false;
    if (volKey.starts_with(L"\\\\") && !startsWithInsensitiveW(volKey, L"\\\\?\\"))
        return true;
    if (volKey.size() == 3 && volKey[1] == L':')
        return ::GetDriveTypeW(volKey.c_str()) == DRIVE_REMOTE;
    return false;
}

bool isRemotePathW(const std::wstring& rawPath)
{
    const std::wstring pathW = normalizeSlashesW(rawPath);
    if (startsWithInsensitiveW(pathW, L"\\\\?\\UNC\\"))
        return true;
    if (pathW.starts_with(L"\\\\") && !pathW.starts_with(L"\\\\?\\") && !pathW.starts_with(L"\\\\.\\"))
        return true;
    return isRemoteKeyW(extractVolumeKeyW(pathW));
}

ext::VolumeType queryVolumeTypeW(const std::wstring& rawPath)
{
    const std::wstring pathW = normalizeSlashesW(rawPath);
    if (isRemotePathW(pathW))
        return ext::VolumeType::Remote;

    const std::wstring root = extractVolumeKeyW(pathW);
    if (root.empty())
        return ext::VolumeType::Hdd;

    static std::mutex cacheMtx;
    static std::unordered_map<std::wstring, ext::VolumeType> cache;
    {
        std::lock_guard<std::mutex> lock(cacheMtx);
        if (const auto it = cache.find(root); it != cache.end())
            return it->second;
    }

    ext::VolumeType result = ext::VolumeType::Hdd;
    std::wstring volDev;
    if (root.size() == 3 && root[1] == L':')
    {
        volDev = L"\\\\.\\" + root.substr(0, 2);
    }
    else if (startsWithInsensitiveW(root, L"\\\\?\\VOLUME{"))
    {
        volDev = root;
        if (!volDev.empty() && volDev.back() == L'\\')
            volDev.pop_back();
    }
    else
    {
        // NTFS volume mount point (e.g. C:\NvmeMount\) -> resolve to \\?\Volume{GUID}\.
        wchar_t guidBuf[64]{};
        if (::GetVolumeNameForVolumeMountPointW(root.c_str(), guidBuf, 64))
        {
            volDev = guidBuf;
            if (!volDev.empty() && volDev.back() == L'\\')
                volDev.pop_back();
        }
    }

    if (!volDev.empty())
    {
        const HANDLE hVol = ::CreateFileW(volDev.c_str(), 0,
                                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                          nullptr, OPEN_EXISTING, 0, nullptr);
        if (hVol != INVALID_HANDLE_VALUE)
        {
            STORAGE_PROPERTY_QUERY query{};
            query.PropertyId = StorageDeviceSeekPenaltyProperty;
            query.QueryType  = PropertyStandardQuery;
            DEVICE_SEEK_PENALTY_DESCRIPTOR desc{};
            DWORD bytesRet = 0;
            if (::DeviceIoControl(hVol, IOCTL_STORAGE_QUERY_PROPERTY,
                                  &query, sizeof(query),
                                  &desc, sizeof(desc),
                                  &bytesRet, nullptr) &&
                bytesRet >= sizeof(desc))
            {
                result = desc.IncursSeekPenalty ? ext::VolumeType::Hdd : ext::VolumeType::Ssd;
            }
            ::CloseHandle(hVol);
        }
    }

    {
        std::lock_guard<std::mutex> lock(cacheMtx);
        cache[root] = result;
    }
    return result;
}

// Tracks per-flag refusal of optional CopyFile2 flags independently:
//   - noBuffering is keyed by (srcVolKey, dstVolKey) so a virtual/FAT source
//     cannot poison a healthy NVMe destination.
//   - compressed is keyed by the remote volume key.
struct RefusedFlagsCache
{
    std::mutex mtx;
    std::unordered_set<std::wstring> noBufferingPairs;
    std::unordered_set<std::wstring> compressedVolumes;

    static std::wstring makePairKey(const std::wstring& srcKey, const std::wstring& dstKey)
    {
        return srcKey + L"|" + dstKey;
    }

    DWORD filter(const std::wstring& srcKey, const std::wstring& dstKey, const std::wstring& remoteKey, DWORD flags)
    {
        if (flags == 0)
            return 0;
        std::lock_guard<std::mutex> lock(mtx);
        if ((flags & COPY_FILE_NO_BUFFERING) != 0 && !srcKey.empty() && !dstKey.empty() &&
            noBufferingPairs.contains(makePairKey(srcKey, dstKey)))
        {
            flags &= ~COPY_FILE_NO_BUFFERING;
        }
        if ((flags & COPY_FILE_REQUEST_COMPRESSED_TRAFFIC) != 0 && !remoteKey.empty() &&
            compressedVolumes.contains(remoteKey))
        {
            flags &= ~COPY_FILE_REQUEST_COMPRESSED_TRAFFIC;
        }
        return flags;
    }

    void refuseNoBuffering(const std::wstring& srcKey, const std::wstring& dstKey)
    {
        if (srcKey.empty() || dstKey.empty())
            return;
        std::lock_guard<std::mutex> lock(mtx);
        noBufferingPairs.insert(makePairKey(srcKey, dstKey));
    }

    void refuseCompressed(const std::wstring& remoteKey)
    {
        if (remoteKey.empty())
            return;
        std::lock_guard<std::mutex> lock(mtx);
        compressedVolumes.insert(remoteKey);
    }
};

RefusedFlagsCache& getRefusedFlagsCache()
{
    static RefusedFlagsCache cache;
    return cache;
}

bool isFlagRefusalHresult(HRESULT hr) noexcept
{
    if (HRESULT_FACILITY(hr) != FACILITY_WIN32)
        return false;
    const DWORD err = HRESULT_CODE(hr);
    return err == ERROR_INVALID_PARAMETER ||
           err == ERROR_NOT_SUPPORTED ||
           err == ERROR_INVALID_FUNCTION;
}

constexpr bool isCloudOnlyPlaceholder(DWORD attrs) noexcept
{
    return (attrs & (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS |
                     FILE_ATTRIBUTE_RECALL_ON_OPEN |
                     FILE_ATTRIBUTE_OFFLINE)) != 0;
}

std::wstring utf8ToWide(std::string_view s)
{
    if (s.empty())
        return {};
    const int needed = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0)
        return {};
    std::wstring w(static_cast<size_t>(needed), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), needed);
    return w;
}

Zstring wideToZstring(const wchar_t* w, int len = -1)
{
    if (!w || len == 0)
        return {};
    const int needed = ::WideCharToMultiByte(CP_UTF8, 0, w, len, nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
        return {};
    std::string s(static_cast<size_t>(needed), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w, len, s.data(), needed, nullptr, nullptr);
    if (len == -1 && !s.empty() && s.back() == '\0')
        s.pop_back();
    return Zstring(s.data(), s.size());
}

time_t fileTimeToUnixTime(const FILETIME& ft)
{
    return ffs_win32::fileTimeToTimeT(ft);
}

time_t largeIntToUnixTime(const LARGE_INTEGER& li)
{
    FILETIME ft{};
    ft.dwLowDateTime  = static_cast<DWORD>(li.LowPart);
    ft.dwHighDateTime = static_cast<DWORD>(li.HighPart);
    return ffs_win32::fileTimeToTimeT(ft);
}

zen::FileIndex getFileIndexFromHandle(HANDLE h) noexcept
{
    BY_HANDLE_FILE_INFORMATION bhfi = {};
    if (!::GetFileInformationByHandle(h, &bhfi))
        return 0;
    return (static_cast<uint64_t>(bhfi.nFileIndexHigh) << 32) | bhfi.nFileIndexLow;
}

zen::FileIndex getFileIndexNoRecall(const std::wstring& wPath) noexcept
{
    HANDLE h = ::CreateFileW(wPath.c_str(),
                             0, // metadata-only access; never triggers cloud recall
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr,
                             OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_NO_RECALL,
                             nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    const zen::FileIndex idx = getFileIndexFromHandle(h);
    ::CloseHandle(h);
    return idx;
}

bool isSymlinkReparseTag(const std::wstring& itemW) noexcept
{
    WIN32_FIND_DATAW fd = {};
    HANDLE h = ::FindFirstFileW(itemW.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    ::FindClose(h);
    return fd.dwReserved0 == IO_REPARSE_TAG_SYMLINK ||
           fd.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT;
}

void handleSymlinkEntry(const Zstring& itemName,
                        const Zstring& itemPath,
                        time_t modTime,
                        AbstractFileSystem::TraverserCallback& cb,
                        std::mutex& cbMtx,
                        std::vector<ext::win32::Win32ScanSubDir>& outSubDirs)
{
    AbstractFileSystem::TraverserCallback::HandleLink hl;
    {
        std::lock_guard lk(cbMtx);
        hl = cb.onSymlink({itemName, modTime});
    }
    if (hl != AbstractFileSystem::TraverserCallback::HandleLink::follow)
        return;

    const std::wstring targetW = ext::win32::toWin32LongPath(itemPath);
    BY_HANDLE_FILE_INFORMATION bhfi = {};
    bool resolved = false;
    for (size_t retry = 0;; ++retry)
    {
        HANDLE hTarget = ::CreateFileW(targetW.c_str(),
                                       0, // metadata-only access
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       nullptr,
                                       OPEN_EXISTING,
                                       FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_NO_RECALL,
                                       nullptr);
        if (hTarget != INVALID_HANDLE_VALUE)
        {
            const BOOL ok = ::GetFileInformationByHandle(hTarget, &bhfi);
            const DWORD ec = ok ? ERROR_SUCCESS : ::GetLastError();
            ::CloseHandle(hTarget);
            if (ok)
            {
                resolved = true;
                break;
            }
            const FileError err(replaceCpy(_("Cannot resolve symbolic link %x."), L"%x", fmtPath(itemPath)),
                                formatSystemError("GetFileInformationByHandle", ec));
            std::lock_guard lk(cbMtx);
            if (cb.reportItemError({err.toString(), std::chrono::steady_clock::now(), retry}, itemName) ==
                AbstractFileSystem::TraverserCallback::HandleError::ignore)
                break;
        }
        else
        {
            const DWORD ec = ::GetLastError();
            const FileError err(replaceCpy(_("Cannot resolve symbolic link %x."), L"%x", fmtPath(itemPath)),
                                formatSystemError("CreateFileW", ec));
            std::lock_guard lk(cbMtx);
            if (cb.reportItemError({err.toString(), std::chrono::steady_clock::now(), retry}, itemName) ==
                AbstractFileSystem::TraverserCallback::HandleError::ignore)
                break;
        }
    }

    if (!resolved)
        return;

    const bool targetIsDir = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    std::lock_guard lk(cbMtx);
    if (targetIsDir)
    {
        if (auto subCb = cb.onFolder({itemName, true}))
            outSubDirs.push_back({itemPath, std::move(subCb)});
    }
    else
    {
        const uint64_t targetSize = (static_cast<uint64_t>(bhfi.nFileSizeHigh) << 32) | bhfi.nFileSizeLow;
        const time_t targetModTime = fileTimeToUnixTime(bhfi.ftLastWriteTime);
        const auto targetFileId = static_cast<AbstractFileSystem::FingerPrint>(
            (static_cast<uint64_t>(bhfi.nFileIndexHigh) << 32) | bhfi.nFileIndexLow);
        cb.onFile({itemName, targetSize, targetModTime, targetFileId, true});
    }
}

// Chunked no-recall copy for locally hydrated OneDrive / Cloud Filter reparse files.
// Avoids CopyFileExW stalls on cldflt.sys reparse/metadata hooks and checks cancel on every 2 MiB chunk.
bool copyCloudSafeStreamW(const Zstring& sourceFile,
                          const Zstring& targetFile,
                          const std::wstring& srcW,
                          const std::wstring& dstW,
                          const WIN32_FILE_ATTRIBUTE_DATA& srcFad,
                          const IoCallback& notifyUnbufferedIO,
                          FileCopyResult& outResult)
{
    HANDLE hSrc = ::CreateFileW(srcW.c_str(),
                                GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr,
                                OPEN_EXISTING,
                                FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_NO_RECALL,
                                nullptr);
    if (hSrc == INVALID_HANDLE_VALUE)
    {
        const DWORD err = ::GetLastError();
        if (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION)
        {
            if (const auto shadowSrc = ext::win32::VssSnapshotManager::instance().resolveShadowPath(srcW))
            {
                hSrc = ::CreateFileW(shadowSrc->c_str(),
                                     GENERIC_READ,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     nullptr,
                                     OPEN_EXISTING,
                                     FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_NO_RECALL,
                                     nullptr);
            }
        }
        if (hSrc == INVALID_HANDLE_VALUE)
            return false;
    }
    ZEN_ON_SCOPE_EXIT(::CloseHandle(hSrc));

    HANDLE hDst = ::CreateFileW(dstW.c_str(),
                                GENERIC_WRITE,
                                FILE_SHARE_READ,
                                nullptr,
                                CREATE_NEW,
                                FILE_FLAG_SEQUENTIAL_SCAN,
                                nullptr);
    if (hDst == INVALID_HANDLE_VALUE)
        return false;

    bool finalized = false;
    ZEN_ON_SCOPE_EXIT(
        ::CloseHandle(hDst);
        if (!finalized)
            ::DeleteFileW(dstW.c_str());
    );

    constexpr DWORD kBufSize = 2 * 1024 * 1024; // 2 MiB chunks
    const auto buf = std::make_unique<std::byte[]>(kBufSize);
    uint64_t totalCopied = 0;

    for (;;)
    {
        DWORD bytesRead = 0;
        if (!::ReadFile(hSrc, buf.get(), kBufSize, &bytesRead, nullptr))
        {
            const DWORD ec = ::GetLastError();
            throw FileError(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(sourceFile)),
                            formatSystemError("ReadFile", ec));
        }
        if (bytesRead == 0)
            break;

        DWORD offset = 0;
        while (offset < bytesRead)
        {
            DWORD bytesWritten = 0;
            if (!::WriteFile(hDst, buf.get() + offset, bytesRead - offset, &bytesWritten, nullptr))
            {
                const DWORD ec = ::GetLastError();
                throw FileError(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(targetFile)),
                                formatSystemError("WriteFile", ec));
            }
            if (bytesWritten == 0)
                throw FileError(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(targetFile)),
                                L"Zero-byte write returned by WriteFile.");
            offset += bytesWritten;
        }

        totalCopied += bytesRead;
        if (notifyUnbufferedIO)
            notifyUnbufferedIO(static_cast<int64_t>(bytesRead)); // may throw user cancel (X)
    }

    {
        ULARGE_INTEGER expectedSz;
        expectedSz.LowPart  = srcFad.nFileSizeLow;
        expectedSz.HighPart = srcFad.nFileSizeHigh;
        if (totalCopied != expectedSz.QuadPart)
            throw FileError(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(sourceFile)),
                            L"Copied byte count does not match source file size.");
    }

    if (!::SetFileTime(hDst, nullptr, nullptr, &srcFad.ftLastWriteTime))
    {
        const DWORD ec = ::GetLastError();
        outResult.errorModTime = FileError(L"Cannot set modification time", formatSystemError("SetFileTime", ec));
    }

    finalized = true;
    outResult.fileSize = totalCopied;
    outResult.sourceModTime = ffs_win32::fileTimeToTimespec(srcFad.ftLastWriteTime);
    outResult.sourceFileIdx = getFileIndexFromHandle(hSrc);
    outResult.targetFileIdx = getFileIndexFromHandle(hDst);
    return true;
}
} // namespace

std::wstring ext::win32::toWin32LongPath(const Zstring& utf8Path)
{
    std::wstring w = utf8ToWide(std::string_view(utf8Path.data(), utf8Path.size()));
    for (wchar_t& c : w)
        if (c == L'/') c = L'\\';

    if (w.size() >= 240 && !w.starts_with(L"\\\\?\\"))
    {
        if (w.starts_with(L"\\\\"))
            w = L"\\\\?\\UNC\\" + w.substr(2);
        else
            w = L"\\\\?\\" + w;
    }
    return w;
}

bool ext::win32::isPackedExtensionW(std::wstring_view path) noexcept
{
    const size_t slash = path.find_last_of(L"\\/");
    const std::wstring_view name = slash == std::wstring_view::npos ? path : path.substr(slash + 1);
    const size_t dot = name.rfind(L'.');
    if (dot == std::wstring_view::npos || dot + 1 >= name.size())
        return false;

    const std::wstring_view extView = name.substr(dot + 1);
    if (extView.size() > 8)
        return false;

    wchar_t lower[8]{};
    for (size_t i = 0; i < extView.size(); ++i)
        lower[i] = asciiLowerW(extView[i]);
    const std::wstring_view lowered(lower, extView.size());

    for (std::wstring_view packed : kPackedExtensions)
        if (lowered == packed)
            return true;
    return false;
}

ext::VolumeType ext::win32::getVolumeType(const Zstring& path)
{
    return queryVolumeTypeW(utf8ToWide(path));
}

bool ext::win32::fastCopyFileW(const Zstring& sourceFile,
                               const Zstring& targetFile,
                               const IoCallback& notifyUnbufferedIO,
                               FileCopyResult& outResult)
{
    const std::wstring srcW = toWin32LongPath(sourceFile);
    const std::wstring dstW = toWin32LongPath(targetFile);

    ULONGLONG srcSize = 0;
    bool haveSrcStat = false;
    WIN32_FILE_ATTRIBUTE_DATA srcFad = {};
    if (::GetFileAttributesExW(srcW.c_str(), GetFileExInfoStandard, &srcFad))
    {
        if (isCloudOnlyPlaceholder(srcFad.dwFileAttributes))
        {
            std::wstring failReason;
            if (!ffs_win32::hydrateCloudPlaceholderW(srcW, notifyUnbufferedIO, failReason))
                throw FileError(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(sourceFile)), failReason);
            if (::GetFileAttributesExW(srcW.c_str(), GetFileExInfoStandard, &srcFad))
                haveSrcStat = true;
        }
        else
        {
            haveSrcStat = true;
        }

        // Locally hydrated OneDrive / Cloud Filter files carry IO_REPARSE_TAG_CLOUD*.
        // Use a direct no-recall stream copy ONLY for cloud filter placeholders (not arbitrary reparse points).
        if (haveSrcStat && (srcFad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
        {
            WIN32_FIND_DATAW fdTag{};
            bool isCloudReparse = false;
            if (HANDLE hFind = ::FindFirstFileW(srcW.c_str(), &fdTag); hFind != INVALID_HANDLE_VALUE)
            {
                ::FindClose(hFind);
                // IO_REPARSE_TAG_CLOUD = 0x9000001A .. _F = 0x9000F01A
                isCloudReparse = (fdTag.dwReserved0 & 0xFFFF0FFFU) == 0x9000001AU;
            }
            if (isCloudReparse)
                return copyCloudSafeStreamW(sourceFile, targetFile, srcW, dstW, srcFad, notifyUnbufferedIO, outResult);
        }

        if (haveSrcStat)
        {
            ULARGE_INTEGER sz;
            sz.LowPart  = srcFad.nFileSizeLow;
            sz.HighPart = srcFad.nFileSizeHigh;
            srcSize = sz.QuadPart;
        }
    }

    struct ProgressCtx
    {
        const IoCallback* cb;
        int64_t maxReported = 0; // Cross-retry high-water mark prevents double-reporting
        std::exception_ptr abortException;
    } ctx{&notifyUnbufferedIO, 0, nullptr};

    auto progressRoutine = [](const COPYFILE2_MESSAGE* pMessage, PVOID pvCallbackContext) -> COPYFILE2_MESSAGE_ACTION
    {
        if (!pMessage || pMessage->Type != COPYFILE2_CALLBACK_CHUNK_FINISHED)
            return COPYFILE2_PROGRESS_CONTINUE;

        auto* p = static_cast<ProgressCtx*>(pvCallbackContext);
        const ULONGLONG rawTransferred = pMessage->Info.ChunkFinished.uliTotalBytesTransferred.QuadPart;
        const int64_t totalTransferred = rawTransferred > static_cast<ULONGLONG>(std::numeric_limits<int64_t>::max())
                                             ? std::numeric_limits<int64_t>::max()
                                             : static_cast<int64_t>(rawTransferred);
        const int64_t delta = totalTransferred - p->maxReported;
        if (delta > 0 && p->cb && *p->cb)
        {
            try
            {
                (*p->cb)(delta);
                p->maxReported = totalTransferred;
            }
            catch (...)
            {
                p->abortException = std::current_exception();
                return COPYFILE2_PROGRESS_CANCEL;
            }
        }
        return COPYFILE2_PROGRESS_CONTINUE;
    };

    // Extract each volume key once (avoids redundant GetVolumePathNameW syscalls).
    const std::wstring srcVolKey = extractVolumeKeyW(srcW);
    const std::wstring dstVolKey = extractVolumeKeyW(dstW);
    const bool srcIsRemote = isRemoteKeyW(srcVolKey);
    const bool dstIsRemote = isRemoteKeyW(dstVolKey);
    const std::wstring remoteVolKey = (srcIsRemote == dstIsRemote)
                                          ? std::wstring{}
                                          : (dstIsRemote ? dstVolKey : srcVolKey);

    // Record whether destination already existed so cleanupPartialDst never deletes a pre-existing file.
    // Treat ambiguous errors (e.g. ERROR_ACCESS_DENIED, ERROR_SHARING_VIOLATION) conservatively as existing.
    bool dstExistedBefore = true;
    if (::GetFileAttributesW(dstW.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        const DWORD attrErr = ::GetLastError();
        if (attrErr == ERROR_FILE_NOT_FOUND || attrErr == ERROR_PATH_NOT_FOUND)
            dstExistedBefore = false;
    }

    DWORD extraFlags = 0;
    if (haveSrcStat && srcSize >= UNBUFFERED_FILE_THRESHOLD)
        extraFlags |= COPY_FILE_NO_BUFFERING;
    if (getWindowsBuildNumber() >= SMB_COMPRESSION_MIN_BUILD &&
        (srcIsRemote || dstIsRemote) &&
        !isPackedExtensionW(srcW))
    {
        extraFlags |= COPY_FILE_REQUEST_COMPRESSED_TRAFFIC;
    }
    extraFlags = getRefusedFlagsCache().filter(srcVolKey, dstVolKey, remoteVolKey, extraFlags);

    auto cleanupPartialDst = [&](HRESULT failHr) noexcept
    {
        if (dstExistedBefore)
            return;
        if (HRESULT_FACILITY(failHr) == FACILITY_WIN32)
        {
            const DWORD err = HRESULT_CODE(failHr);
            if (err == ERROR_FILE_EXISTS || err == ERROR_ALREADY_EXISTS)
                return;
        }
        (void)::DeleteFileW(dstW.c_str());
    };

    auto invokeCopyFile2 = [&](const std::wstring& fromPath, DWORD flags) -> HRESULT
    {
        ctx.abortException = nullptr;
        COPYFILE2_EXTENDED_PARAMETERS params{};
        params.dwSize            = sizeof(params);
        params.dwCopyFlags       = COPY_FILE_FAIL_IF_EXISTS | flags;
        params.pProgressRoutine  = progressRoutine;
        params.pvCallbackContext = &ctx;
        return ::CopyFile2(fromPath.c_str(), dstW.c_str(), &params);
    };

    // Strip optional flags one at a time so refusing one never poisons the other.
    auto runWithFallback = [&](const std::wstring& fromPath, bool isShadowSource) -> HRESULT
    {
        DWORD activeFlags = extraFlags;
        HRESULT hr = invokeCopyFile2(fromPath, activeFlags);
        if (ctx.abortException)
        {
            cleanupPartialDst(hr);
            std::rethrow_exception(ctx.abortException);
        }

        if (FAILED(hr) && (activeFlags & COPY_FILE_REQUEST_COMPRESSED_TRAFFIC) != 0 && isFlagRefusalHresult(hr))
        {
            cleanupPartialDst(hr);
            activeFlags &= ~COPY_FILE_REQUEST_COMPRESSED_TRAFFIC;
            hr = invokeCopyFile2(fromPath, activeFlags);
            if (ctx.abortException)
            {
                cleanupPartialDst(hr);
                std::rethrow_exception(ctx.abortException);
            }
            if (SUCCEEDED(hr))
                getRefusedFlagsCache().refuseCompressed(remoteVolKey);
        }

        if (FAILED(hr) && (activeFlags & COPY_FILE_NO_BUFFERING) != 0 && isFlagRefusalHresult(hr))
        {
            cleanupPartialDst(hr);
            activeFlags &= ~COPY_FILE_NO_BUFFERING;
            hr = invokeCopyFile2(fromPath, activeFlags);
            if (ctx.abortException)
            {
                cleanupPartialDst(hr);
                std::rethrow_exception(ctx.abortException);
            }
            if (SUCCEEDED(hr) && !isShadowSource)
                getRefusedFlagsCache().refuseNoBuffering(srcVolKey, dstVolKey);
        }
        return hr;
    };

    HRESULT hr = runWithFallback(srcW, false /*isShadowSource*/);
    if (FAILED(hr) && HRESULT_FACILITY(hr) == FACILITY_WIN32)
    {
        const DWORD err = HRESULT_CODE(hr);
        if (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION)
        {
            if (const auto shadowSrc = VssSnapshotManager::instance().resolveShadowPath(srcW))
            {
                cleanupPartialDst(hr);
                hr = runWithFallback(*shadowSrc, true /*isShadowSource*/);
            }
        }
    }
    if (FAILED(hr))
    {
        cleanupPartialDst(hr);
        // If progress bytes were already reported, throw FileError instead of returning false
        // so afs/native.cpp does not re-copy via zen::copyNewFile() and double-count bytes.
        if (ctx.maxReported > 0)
        {
            const DWORD ec = HRESULT_FACILITY(hr) == FACILITY_WIN32 ? HRESULT_CODE(hr) : static_cast<DWORD>(hr);
            throw FileError(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(targetFile)),
                            formatSystemError("CopyFile2", ec));
        }
        return false;
    }

    WIN32_FILE_ATTRIBUTE_DATA dstFad = {};
    if (::GetFileAttributesExW(dstW.c_str(), GetFileExInfoStandard, &dstFad))
    {
        ULARGE_INTEGER sz;
        sz.LowPart  = dstFad.nFileSizeLow;
        sz.HighPart = dstFad.nFileSizeHigh;
        outResult.fileSize = sz.QuadPart;
    }
    else if (haveSrcStat)
    {
        outResult.fileSize = srcSize;
    }
    else
    {
        const DWORD ec = ::GetLastError();
        if (!dstExistedBefore)
            (void)::DeleteFileW(dstW.c_str());
        if (ctx.maxReported > 0)
            throw FileError(replaceCpy(_("Cannot read file attributes of %x."), L"%x", fmtPath(targetFile)),
                            formatSystemError("GetFileAttributesExW", ec));
        return false;
    }

    // Preserve authoritative source modification time (100ns precision, signed pre-1970 safe).
    if (haveSrcStat)
        outResult.sourceModTime = ffs_win32::fileTimeToTimespec(srcFad.ftLastWriteTime);
    else if (::GetFileAttributesExW(srcW.c_str(), GetFileExInfoStandard, &srcFad))
        outResult.sourceModTime = ffs_win32::fileTimeToTimespec(srcFad.ftLastWriteTime);

    outResult.sourceFileIdx = getFileIndexNoRecall(srcW);
    outResult.targetFileIdx = getFileIndexNoRecall(dstW);
    return true;
}

void ext::win32::applyDwmTheme(void* hwndRaw, bool isDark)
{
    if (!hwndRaw)
        return;
    HWND hwnd = static_cast<HWND>(hwndRaw);
    const BOOL darkVal = isDark ? TRUE : FALSE;
    (void)::DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkVal, sizeof(darkVal));
    const int cornerPref = DWMWCP_ROUND;
    (void)::DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
}

void ext::win32::scanDirectoryFastW(const Zstring& dirPath,
                                    AbstractFileSystem::TraverserCallback& cb,
                                    std::mutex& cbMtx,
                                    std::vector<Win32ScanSubDir>& outSubDirs)
{
    // Primary path: GetFileInformationByHandleEx(FileIdBothDirectoryInfo) yields persistent NTFS/ReFS
    // 64-bit File IDs in a single batched directory read (enabling "Detect Moved Files" without per-file opens).
    const std::wstring dirW = toWin32LongPath(dirPath);
    HANDLE hDir = ::CreateFileW(dirW.c_str(),
                                FILE_LIST_DIRECTORY,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr,
                                OPEN_EXISTING,
                                FILE_FLAG_BACKUP_SEMANTICS,
                                nullptr);
    if (hDir != INVALID_HANDLE_VALUE)
    {
        ZEN_ON_SCOPE_EXIT(::CloseHandle(hDir));

        constexpr DWORD kDirBufSize = 64 * 1024;
        const auto buf = std::make_unique<std::byte[]>(kDirBufSize);
        bool firstCall = true;
        bool fallbackToFindFile = false;

        for (;;)
        {
            if (!::GetFileInformationByHandleEx(hDir, FileIdBothDirectoryInfo, buf.get(), kDirBufSize))
            {
                const DWORD ec = ::GetLastError();
                if (ec == ERROR_NO_MORE_FILES || ec == ERROR_FILE_NOT_FOUND)
                    return;
                if (firstCall && (ec == ERROR_INVALID_PARAMETER || ec == ERROR_NOT_SUPPORTED ||
                                  ec == ERROR_INVALID_FUNCTION  || ec == ERROR_INVALID_LEVEL))
                {
                    fallbackToFindFile = true;
                    break;
                }
                std::lock_guard lk(cbMtx);
                (void)cb.reportDirError({replaceCpy(_("Cannot read directory %x."), L"%x", fmtPath(dirPath)) + L"\n\n" +
                                         formatSystemError("GetFileInformationByHandleEx", ec),
                                         std::chrono::steady_clock::now(), 0});
                return;
            }
            firstCall = false;

            const std::byte* ptr = buf.get();
            for (;;)
            {
                const auto* info = reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(ptr);
                const size_t nameChars = info->FileNameLength / sizeof(wchar_t);
                const bool isDot = (nameChars == 1 && info->FileName[0] == L'.') ||
                                   (nameChars == 2 && info->FileName[0] == L'.' && info->FileName[1] == L'.');
                if (!isDot && nameChars > 0)
                {
                    const Zstring itemName = wideToZstring(info->FileName, static_cast<int>(nameChars));
                    const Zstring itemPath = appendPath(dirPath, itemName);
                    const bool isReparse   = (info->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
                    const bool isSymlink   = isReparse && isSymlinkReparseTag(toWin32LongPath(itemPath));
                    const bool isDir       = (info->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    const time_t modTime   = largeIntToUnixTime(info->LastWriteTime);

                    if (isSymlink)
                    {
                        handleSymlinkEntry(itemName, itemPath, modTime, cb, cbMtx, outSubDirs);
                    }
                    else if (isDir)
                    {
                        std::lock_guard lk(cbMtx);
                        if (auto subCb = cb.onFolder({itemName, false}))
                            outSubDirs.push_back({itemPath, std::move(subCb)});
                    }
                    else
                    {
                        const uint64_t fsize = static_cast<uint64_t>(info->EndOfFile.QuadPart);
                        const auto fileId    = static_cast<AbstractFileSystem::FingerPrint>(info->FileId.QuadPart);
                        std::lock_guard lk(cbMtx);
                        cb.onFile({itemName, fsize, modTime, fileId, false});
                    }
                }

                if (info->NextEntryOffset == 0)
                    break;
                ptr += info->NextEntryOffset;
            }
        }

        if (!fallbackToFindFile)
            return;
    }

    // Fallback path: FindFirstFileExW for filesystems that do not support FileIdBothDirectoryInfo (e.g. FAT32 / legacy NAS)
    const std::wstring pattern = toWin32LongPath(appendPath(dirPath, Zstr("*")));
    WIN32_FIND_DATAW fd = {};
    HANDLE hFind = ::FindFirstFileExW(pattern.c_str(),
                                      FindExInfoBasic,
                                      &fd,
                                      FindExSearchNameMatch,
                                      nullptr,
                                      FIND_FIRST_EX_LARGE_FETCH);
    if (hFind == INVALID_HANDLE_VALUE)
    {
        const DWORD err = ::GetLastError();
        if (err == ERROR_FILE_NOT_FOUND)
            return;
        std::lock_guard lk(cbMtx);
        (void)cb.reportDirError({replaceCpy(_("Cannot open directory %x."), L"%x", fmtPath(dirPath)) + L"\n\n" +
                                 formatSystemError("FindFirstFileExW", err),
                                 std::chrono::steady_clock::now(), 0});
        return;
    }
    ZEN_ON_SCOPE_EXIT(::FindClose(hFind));

    do
    {
        if (fd.cFileName[0] == L'.' &&
            (fd.cFileName[1] == L'\0' || (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0')))
            continue;

        const Zstring itemName = wideToZstring(fd.cFileName);
        const Zstring itemPath = appendPath(dirPath, itemName);
        const bool isReparse   = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        const bool isSymlink   = isReparse &&
                                 (fd.dwReserved0 == IO_REPARSE_TAG_SYMLINK ||
                                  fd.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
        const bool isDir       = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const time_t modTime   = fileTimeToUnixTime(fd.ftLastWriteTime);

        if (isSymlink)
        {
            handleSymlinkEntry(itemName, itemPath, modTime, cb, cbMtx, outSubDirs);
        }
        else if (isDir)
        {
            std::lock_guard lk(cbMtx);
            if (auto subCb = cb.onFolder({itemName, false}))
                outSubDirs.push_back({itemPath, std::move(subCb)});
        }
        else
        {
            ULARGE_INTEGER sz;
            sz.LowPart  = fd.nFileSizeLow;
            sz.HighPart = fd.nFileSizeHigh;
            std::lock_guard lk(cbMtx);
            cb.onFile({itemName, sz.QuadPart, modTime, 0, false});
        }
    } while (::FindNextFileW(hFind, &fd));
}

namespace
{
wchar_t g_crashLogPath[MAX_PATH * 2] = {};
char    g_crashBuf[1024] = {};

size_t crashAppendStr(char* dst, size_t cap, size_t pos, const char* s) noexcept
{
    while (*s && pos < cap)
        dst[pos++] = *s++;
    return pos;
}

size_t crashAppendHex(char* dst, size_t cap, size_t pos, uint64_t val, int digits) noexcept
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (int shift = (digits - 1) * 4; shift >= 0 && pos < cap; shift -= 4)
        dst[pos++] = kHex[(val >> shift) & 0xFU];
    return pos;
}

LONG WINAPI ffsUnhandledExceptionFilter(EXCEPTION_POINTERS* ep)
{
    if (!ep || !ep->ExceptionRecord || g_crashLogPath[0] == L'\0')
        return EXCEPTION_CONTINUE_SEARCH;

    // Avoid CRT formatting and loader-lock-acquiring APIs (GetModuleHandleExA/GetModuleFileNameA)
    // inside the unhandled exception filter to prevent deadlocks and stack-overflow double-faults.
    HANDLE hFile = ::CreateFileW(g_crashLogPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile != INVALID_HANDLE_VALUE)
    {
        size_t pos = 0;
        const size_t cap = sizeof(g_crashBuf);
        pos = crashAppendStr(g_crashBuf, cap, pos, "\r\n=== FreeFileSync Crash ===\r\nExceptionCode: 0x");
        pos = crashAppendHex(g_crashBuf, cap, pos, static_cast<uint64_t>(ep->ExceptionRecord->ExceptionCode), 8);
        pos = crashAppendStr(g_crashBuf, cap, pos, " Flags: 0x");
        pos = crashAppendHex(g_crashBuf, cap, pos, static_cast<uint64_t>(ep->ExceptionRecord->ExceptionFlags), 8);
        pos = crashAppendStr(g_crashBuf, cap, pos, " Address: 0x");
        pos = crashAppendHex(g_crashBuf, cap, pos, reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress), 16);
        pos = crashAppendStr(g_crashBuf, cap, pos, "\r\n");

        DWORD written = 0;
        ::WriteFile(hFile, g_crashBuf, static_cast<DWORD>(pos), &written, nullptr);

        void* frames[32] = {};
        const USHORT nFrames = ::CaptureStackBackTrace(0, 32, frames, nullptr);
        for (USHORT i = 0; i < nFrames; ++i)
        {
            size_t fpos = 0;
            fpos = crashAppendStr(g_crashBuf, cap, fpos, "  #0x");
            fpos = crashAppendHex(g_crashBuf, cap, fpos, static_cast<uint64_t>(i), 2);
            fpos = crashAppendStr(g_crashBuf, cap, fpos, " 0x");
            fpos = crashAppendHex(g_crashBuf, cap, fpos, reinterpret_cast<uintptr_t>(frames[i]), 16);
            fpos = crashAppendStr(g_crashBuf, cap, fpos, "\r\n");
            ::WriteFile(hFile, g_crashBuf, static_cast<DWORD>(fpos), &written, nullptr);
        }
        ::CloseHandle(hFile);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
} // namespace

void ext::win32::installCrashHandler(const Zstring& logDir)
{
    std::wstring wdir = toWin32LongPath(logDir);
    // Strip \?\ prefix for simple CreateFileW path if short enough
    if (wdir.starts_with(L"\\\\?\\") && wdir.size() < MAX_PATH)
        wdir.erase(0, 4);
    if (!wdir.empty() && wdir.back() != L'\\')
        wdir.push_back(L'\\');
    wdir += L"crash.log";

    const size_t n = std::min(wdir.size(), std::size(g_crashLogPath) - 1);
    std::wmemcpy(g_crashLogPath, wdir.data(), n);
    g_crashLogPath[n] = L'\0';

    ::SetUnhandledExceptionFilter(ffsUnhandledExceptionFilter);
}

#endif
