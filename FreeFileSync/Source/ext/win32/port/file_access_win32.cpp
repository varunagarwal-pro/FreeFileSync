// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 file_access              *
// * Zone-3 Sovereign Extension (Long Paths, Full ACLs, Symlinks, Copy+VSS)    *
// * Copyright (C) Varun Agarwal - Licensed under GNU AGPLv3                   *
// *****************************************************************************
#include <zen/file_access.h>
#include <zen/file_io.h>
#include <zen/file_traverser.h>
#include <zen/symlink_target.h>
#include "win32_common.h"
#include <aclapi.h>

using namespace zen;

namespace
{
bool isSymlinkReparsePoint(const std::wstring& wPath, DWORD attrs)
{
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) == 0)
        return false;

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = ::FindFirstFileW(wPath.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE)
        return false;
    ::FindClose(hFind);

    return fd.dwReserved0 == IO_REPARSE_TAG_SYMLINK ||
           fd.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT;
}
} // namespace

ItemType zen::getItemType(const Zstring& itemPath)
{
    const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(itemPath);
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!::GetFileAttributesExW(wPath.c_str(), GetFileExInfoStandard, &fad))
        THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot read file attributes of %x."), L"%x", fmtPath(itemPath)), "GetFileAttributesExW");

    if (isSymlinkReparsePoint(wPath, fad.dwFileAttributes))
        return ItemType::symlink;
    if ((fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        return ItemType::folder;
    return ItemType::file;
}

std::optional<ItemType> zen::getItemTypeIfExists(const Zstring& itemPath)
{
    const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(itemPath);
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!::GetFileAttributesExW(wPath.c_str(), GetFileExInfoStandard, &fad))
    {
        const DWORD ec = ::GetLastError();
        // Strictly distinguish true non-existence from access/device/network failures
        if (ec == ERROR_FILE_NOT_FOUND || ec == ERROR_PATH_NOT_FOUND || ec == ERROR_INVALID_NAME)
            return std::nullopt;
        throw FileError(replaceCpy(_("Cannot read file attributes of %x."), L"%x", fmtPath(itemPath)),
                        formatSystemError("GetFileAttributesExW", ec));
    }

    if (isSymlinkReparsePoint(wPath, fad.dwFileAttributes))
        return ItemType::symlink;
    if ((fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        return ItemType::folder;
    return ItemType::file;
}

void zen::setFileTime(const Zstring& filePath, time_t modTime, ProcSymlink procSl)
{
    const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(filePath);
    DWORD flags = FILE_FLAG_BACKUP_SEMANTICS;
    if (procSl == ProcSymlink::asLink)
        flags |= FILE_FLAG_OPEN_REPARSE_POINT;

    HANDLE hFile = ::CreateFileW(wPath.c_str(),
                                 FILE_WRITE_ATTRIBUTES,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr,
                                 OPEN_EXISTING,
                                 flags,
                                 nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
        THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot write modification time of %x."), L"%x", fmtPath(filePath)), "CreateFileW");
    ZEN_ON_SCOPE_EXIT(::CloseHandle(hFile));

    const FILETIME ft = ffs_win32::timeTToFileTime(modTime);
    if (!::SetFileTime(hFile, nullptr, nullptr, &ft))
        THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot write modification time of %x."), L"%x", fmtPath(filePath)), "SetFileTime");
}

int64_t zen::getFreeDiskSpace(const Zstring& folderPath)
{
    Zstring probe = folderPath;
    for (;;)
    {
        const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(probe);
        ULARGE_INTEGER freeBytesAvail{};
        if (::GetDiskFreeSpaceExW(wPath.c_str(), &freeBytesAvail, nullptr, nullptr))
            return static_cast<int64_t>(freeBytesAvail.QuadPart);

        const auto parent = getParentFolderPath(probe);
        if (!parent || *parent == probe)
            return -1;
        probe = *parent;
    }
}

uint64_t zen::getFileSize(const Zstring& filePath)
{
    const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(filePath);
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!::GetFileAttributesExW(wPath.c_str(), GetFileExInfoStandard, &fad))
        THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot read file attributes of %x."), L"%x", fmtPath(filePath)), "GetFileAttributesExW");

    return (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
}

Zstring zen::getTempFolderPath()
{
    std::wstring buf(MAX_PATH + 1, L'\0');
    for (;;)
    {
        const DWORD len = ::GetTempPathW(static_cast<DWORD>(buf.size()), buf.data());
        if (len == 0)
            THROW_LAST_FILE_ERROR(_("Cannot determine temporary folder path."), "GetTempPathW");
        if (len < buf.size())
        {
            buf.resize(len);
            break;
        }
        buf.resize(static_cast<size_t>(len) + 1);
    }
    while (buf.size() > 3 && buf.back() == L'\\')
        buf.pop_back();
    return ffs_win32::wideToZstring(buf);
}

void zen::removeFilePlain(const Zstring& filePath)
{
    const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(filePath);
    if (!::DeleteFileW(wPath.c_str()))
    {
        const DWORD ec = ::GetLastError();
        if (ec == ERROR_ACCESS_DENIED)
        {
            const DWORD attrs = ::GetFileAttributesW(wPath.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY))
            {
                ::SetFileAttributesW(wPath.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
                if (::DeleteFileW(wPath.c_str()))
                    return;
            }
        }
        throw FileError(replaceCpy(_("Cannot delete file %x."), L"%x", fmtPath(filePath)),
                        formatSystemError("DeleteFileW", ec));
    }
}

void zen::removeSymlinkPlain(const Zstring& linkPath)
{
    const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(linkPath);
    const DWORD attrs = ::GetFileAttributesW(wPath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
        THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot delete symbolic link %x."), L"%x", fmtPath(linkPath)), "GetFileAttributesW");

    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        if (!::RemoveDirectoryW(wPath.c_str()))
            THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot delete symbolic link %x."), L"%x", fmtPath(linkPath)), "RemoveDirectoryW");
    }
    else
    {
        if (!::DeleteFileW(wPath.c_str()))
            THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot delete symbolic link %x."), L"%x", fmtPath(linkPath)), "DeleteFileW");
    }
}

void zen::removeDirectoryPlain(const Zstring& dirPath)
{
    const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(dirPath);
    if (!::RemoveDirectoryW(wPath.c_str()))
    {
        const DWORD ec = ::GetLastError();
        if (ec == ERROR_ACCESS_DENIED)
        {
            const DWORD attrs = ::GetFileAttributesW(wPath.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY))
            {
                ::SetFileAttributesW(wPath.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
                if (::RemoveDirectoryW(wPath.c_str()))
                    return;
            }
        }
        throw FileError(replaceCpy(_("Cannot delete directory %x."), L"%x", fmtPath(dirPath)),
                        formatSystemError("RemoveDirectoryW", ec));
    }
}

void zen::removeDirectoryPlainRecursion(const Zstring& dirPath)
{
    traverseFolder(dirPath,
                   [](const FileInfo&    fi) { removeFilePlain(fi.fullPath); },
                   [](const FolderInfo&  fi) { removeDirectoryPlainRecursion(fi.fullPath); },
                   [](const SymlinkInfo& si) { removeSymlinkPlain(si.fullPath); });
    removeDirectoryPlain(dirPath);
}

void zen::moveAndRenameItem(const Zstring& pathFrom, const Zstring& pathTo, bool replaceExisting)
{
    const std::wstring wFrom = ffs_win32::toAlwaysExtendedWin32Path(pathFrom);
    const std::wstring wTo   = ffs_win32::toAlwaysExtendedWin32Path(pathTo);

    DWORD flags = replaceExisting ? MOVEFILE_REPLACE_EXISTING : 0;
    if (!::MoveFileExW(wFrom.c_str(), wTo.c_str(), flags))
    {
        const DWORD ec = ::GetLastError();
        if (ec == ERROR_NOT_SAME_DEVICE)
            throw ErrorMoveUnsupported(replaceCpy(replaceCpy(_("Cannot move file %x to %y."), L"%x", fmtPath(pathFrom)), L"%y", fmtPath(pathTo)),
                                       formatSystemError("MoveFileExW", ec));
        if (!replaceExisting && ffs_win32::isTargetExistingWin32Error(ec))
            throw ErrorTargetExisting(replaceCpy(replaceCpy(_("Cannot move file %x to %y."), L"%x", fmtPath(pathFrom)), L"%y", fmtPath(pathTo)),
                                      formatSystemError("MoveFileExW", ec));
        throw FileError(replaceCpy(replaceCpy(_("Cannot move file %x to %y."), L"%x", fmtPath(pathFrom)), L"%y", fmtPath(pathTo)),
                        formatSystemError("MoveFileExW", ec));
    }
}

bool zen::supportsPermissions(const Zstring& dirPath)
{
    const auto comp = parsePathComponents(dirPath);
    if (!comp)
        return false;
    const std::wstring wRoot = ffs_win32::utf8ToWide(std::string_view(comp->rootPath.data(), comp->rootPath.size()));
    DWORD fsFlags = 0;
    if (!::GetVolumeInformationW(wRoot.c_str(), nullptr, 0, nullptr, nullptr, &fsFlags, nullptr, 0))
        return false;
    return (fsFlags & FILE_PERSISTENT_ACLS) != 0;
}

void zen::copyItemPermissions(const Zstring& sourcePath, const Zstring& targetPath, ProcSymlink /*procSl*/)
{
    const std::wstring wSrc = ffs_win32::toAlwaysExtendedWin32Path(sourcePath);
    const std::wstring wDst = ffs_win32::toAlwaysExtendedWin32Path(targetPath);

    PSID pOwner = nullptr;
    PSID pGroup = nullptr;
    PACL pDacl  = nullptr;
    PSECURITY_DESCRIPTOR pSd = nullptr;

    const SECURITY_INFORMATION readInfo = OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
    const DWORD rvGet = ::GetNamedSecurityInfoW(wSrc.c_str(), SE_FILE_OBJECT, readInfo,
                                                &pOwner, &pGroup, &pDacl, nullptr, &pSd);
    if (rvGet != ERROR_SUCCESS)
        throw FileError(replaceCpy(_("Cannot read permissions of %x."), L"%x", fmtPath(sourcePath)),
                        formatSystemError("GetNamedSecurityInfoW", rvGet));
    ZEN_ON_SCOPE_EXIT(::LocalFree(pSd));

    SECURITY_DESCRIPTOR_CONTROL ctrl = 0;
    DWORD rev = 0;
    SECURITY_INFORMATION daclProtection = 0;
    if (::GetSecurityDescriptorControl(pSd, &ctrl, &rev))
    {
        if (ctrl & SE_DACL_PROTECTED)
            daclProtection = PROTECTED_DACL_SECURITY_INFORMATION;
        else
            daclProtection = UNPROTECTED_DACL_SECURITY_INFORMATION;
    }

    std::wstring dstMut = wDst;
    // Try full Owner + Group + DACL (succeeds when elevated with SeRestorePrivilege/SeTakeOwnershipPrivilege)
    DWORD rvSet = ::SetNamedSecurityInfoW(dstMut.data(), SE_FILE_OBJECT, readInfo | daclProtection,
                                          pOwner, pGroup, pDacl, nullptr);
    if (rvSet != ERROR_SUCCESS)
    {
        // Standard-user fallback: copy DACL + inheritance protection without changing Owner/Group
        rvSet = ::SetNamedSecurityInfoW(dstMut.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | daclProtection,
                                        nullptr, nullptr, pDacl, nullptr);
    }
    if (rvSet != ERROR_SUCCESS)
        throw FileError(replaceCpy(_("Cannot write permissions of %x."), L"%x", fmtPath(targetPath)),
                        formatSystemError("SetNamedSecurityInfoW", rvSet));
}

void zen::createDirectory(const Zstring& dirPath)
{
    const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(dirPath);
    if (!::CreateDirectoryW(wPath.c_str(), nullptr))
    {
        const DWORD ec = ::GetLastError();
        if (ffs_win32::isTargetExistingWin32Error(ec))
            throw ErrorTargetExisting(replaceCpy(_("Cannot create directory %x."), L"%x", fmtPath(dirPath)),
                                      formatSystemError("CreateDirectoryW", ec));
        throw FileError(replaceCpy(_("Cannot create directory %x."), L"%x", fmtPath(dirPath)),
                        formatSystemError("CreateDirectoryW", ec));
    }
}

void zen::createDirectoryIfMissingRecursion(const Zstring& dirPath)
{
    try
    {
        createDirectory(dirPath);
    }
    catch (const ErrorTargetExisting&)
    {
        return;
    }
    catch (const FileError&)
    {
        const auto parent = getParentFolderPath(dirPath);
        if (!parent || *parent == dirPath)
            throw;
        createDirectoryIfMissingRecursion(*parent);
        try
        {
            createDirectory(dirPath);
        }
        catch (const ErrorTargetExisting&) {}
    }
}

void zen::copyDirectoryAttributes(const Zstring& sourcePath, const Zstring& targetPath)
{
    const std::wstring wSrc = ffs_win32::toAlwaysExtendedWin32Path(sourcePath);
    const std::wstring wDst = ffs_win32::toAlwaysExtendedWin32Path(targetPath);

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (::GetFileAttributesExW(wSrc.c_str(), GetFileExInfoStandard, &fad))
    {
        const DWORD mask = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM |
                           FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED;
        ::SetFileAttributesW(wDst.c_str(), fad.dwFileAttributes & mask);

        // Preserve directory modification and creation timestamps
        HANDLE hDst = ::CreateFileW(wDst.c_str(), FILE_WRITE_ATTRIBUTES,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (hDst != INVALID_HANDLE_VALUE)
        {
            ::SetFileTime(hDst, &fad.ftCreationTime, nullptr, &fad.ftLastWriteTime);
            ::CloseHandle(hDst);
        }
    }
}

void zen::copySymlink(const Zstring& sourcePath, const Zstring& targetPath)
{
    const SymlinkRawContent raw = getSymlinkRawContent(sourcePath);
    const std::wstring wSrc = ffs_win32::toAlwaysExtendedWin32Path(sourcePath);
    const std::wstring wDst = ffs_win32::toAlwaysExtendedWin32Path(targetPath);
    const std::wstring wTgt = ffs_win32::utf8ToWide(std::string_view(raw.targetPath.data(), raw.targetPath.size()));

    const DWORD srcAttrs = ::GetFileAttributesW(wSrc.c_str());
    DWORD flags = SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
    if (srcAttrs != INVALID_FILE_ATTRIBUTES && (srcAttrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
        flags |= SYMBOLIC_LINK_FLAG_DIRECTORY;

    if (!::CreateSymbolicLinkW(wDst.c_str(), wTgt.c_str(), flags))
    {
        flags &= ~SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
        if (!::CreateSymbolicLinkW(wDst.c_str(), wTgt.c_str(), flags))
            THROW_LAST_FILE_ERROR(replaceCpy(replaceCpy(_("Cannot copy symbolic link %x to %y."),
                                                        L"%x", fmtPath(sourcePath)), L"%y", fmtPath(targetPath)),
                                  "CreateSymbolicLinkW");
    }
}

FileCopyResult zen::copyNewFile(const Zstring& sourceFile, const Zstring& targetFile, const IoCallback& notifyUnbufferedIO)
{
    FileCopyResult result{};
    // Stream copy through FileInputPlain (with VSS) -> FileOutputPlain.
    // Callers (afs/native.cpp) already attempt ext::tryFastCopyFile() first; avoid retrying fastCopyFileW here.
    FileInputPlain fileIn(sourceFile);
    const FileStatWin32& srcStat = fileIn.getStatBuffered();

    FileOutputPlain fileOut(targetFile);
    if (srcStat.st_size > 0)
        fileOut.reserveSpace(static_cast<uint64_t>(srcStat.st_size));

    const uint64_t bytesCopied = unbufferedStreamCopy(
        impl::makeTryRead(fileIn, notifyUnbufferedIO), fileIn.getBlockSize(),
        impl::makeTryWrite(fileOut, nullptr), fileOut.getBlockSize());

    if (srcStat.st_size >= 0 && bytesCopied != static_cast<uint64_t>(srcStat.st_size))
        throw FileError(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(sourceFile)),
                        L"Copied byte count does not match source file size.");

    const FileIndex targetIdx = fileOut.getStatBuffered().st_ino;
    fileOut.close();

    result.fileSize      = bytesCopied;
    result.sourceModTime = srcStat.st_mtim;
    result.sourceFileIdx = srcStat.st_ino;
    result.targetFileIdx = targetIdx;

    try
    {
        setFileTime(targetFile, nativeFileTimeToTimeT(srcStat.st_mtim), ProcSymlink::follow);
    }
    catch (const FileError& e)
    {
        result.errorModTime = e;
    }

    return result;
}
