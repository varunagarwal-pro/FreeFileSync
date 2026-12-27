// *****************************************************************************
// * This file is part of the FreeFileSync project. It is distributed under    *
// * GNU General Public License: https://www.gnu.org/licenses/gpl-3.0          *
// * Copyright (C) Zenju (zenju AT freefilesync DOT org) - All Rights Reserved *
// *****************************************************************************
#pragma once

#include "file_error.h"
#include "file_path.h"

#ifdef _WIN32
    #include <winioctl.h>
#else
    #include <unistd.h>
    #include <stdlib.h> //realpath
#endif

namespace zen
{

struct SymlinkRawContent
{
    Zstring targetPath;
};
SymlinkRawContent getSymlinkRawContent(const Zstring& linkPath); //throw FileError

Zstring getSymlinkResolvedPath(const Zstring& linkPath); //throw FileError
}









//################################ implementation ################################


namespace zen
{
namespace
{
//retrieve raw target data of symlink or junction
SymlinkRawContent getSymlinkRawContent_impl(const Zstring& linkPath) //throw SysError
{
#ifdef _WIN32
    const std::wstring wLink = utfTo<std::wstring>(linkPath);
    HANDLE hLink = ::CreateFileW(wLink.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (hLink == INVALID_HANDLE_VALUE)
        THROW_LAST_SYS_ERROR("CreateFileW");
    ZEN_ON_SCOPE_EXIT(::CloseHandle(hLink));

    struct ReparseDataBuf {
        ULONG  ReparseTag;
        USHORT ReparseDataLength;
        USHORT Reserved;
        union {
            struct { USHORT SubstituteNameOffset; USHORT SubstituteNameLength; USHORT PrintNameOffset; USHORT PrintNameLength; ULONG Flags; WCHAR PathBuffer[1]; } SymbolicLinkReparseBuffer;
            struct { USHORT SubstituteNameOffset; USHORT SubstituteNameLength; USHORT PrintNameOffset; USHORT PrintNameLength; WCHAR PathBuffer[1]; } MountPointReparseBuffer;
        };
    };
    std::vector<BYTE> rawBuf(MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
    DWORD bytesReturned = 0;
    if (!::DeviceIoControl(hLink, FSCTL_GET_REPARSE_POINT, nullptr, 0, rawBuf.data(), static_cast<DWORD>(rawBuf.size()), &bytesReturned, nullptr))
        THROW_LAST_SYS_ERROR("DeviceIoControl(FSCTL_GET_REPARSE_POINT)");

    if (bytesReturned < offsetof(ReparseDataBuf, SymbolicLinkReparseBuffer))
        throw SysError(formatSystemError("FSCTL_GET_REPARSE_POINT", L"", L"Truncated reparse point buffer."));

    const auto* rdb = reinterpret_cast<const ReparseDataBuf*>(rawBuf.data());
    std::wstring targetW;
    if (rdb->ReparseTag == IO_REPARSE_TAG_SYMLINK)
    {
        constexpr size_t pathBufOffset = offsetof(ReparseDataBuf, SymbolicLinkReparseBuffer) +
                                         offsetof(decltype(rdb->SymbolicLinkReparseBuffer), PathBuffer);
        if (bytesReturned < pathBufOffset)
            throw SysError(formatSystemError("FSCTL_GET_REPARSE_POINT", L"", L"Truncated symlink reparse buffer."));
        const auto& sl = rdb->SymbolicLinkReparseBuffer;
        const size_t off = sl.PrintNameLength ? sl.PrintNameOffset : sl.SubstituteNameOffset;
        const size_t len = sl.PrintNameLength ? sl.PrintNameLength : sl.SubstituteNameLength;
        const size_t avail = bytesReturned - pathBufOffset;
        if (off % sizeof(WCHAR) != 0 || len % sizeof(WCHAR) != 0 || off > avail || len > avail - off)
            throw SysError(formatSystemError("FSCTL_GET_REPARSE_POINT", L"", L"Invalid symlink reparse buffer bounds."));
        targetW.assign(sl.PathBuffer + off / sizeof(WCHAR), len / sizeof(WCHAR));
    }
    else if (rdb->ReparseTag == IO_REPARSE_TAG_MOUNT_POINT)
    {
        constexpr size_t pathBufOffset = offsetof(ReparseDataBuf, MountPointReparseBuffer) +
                                         offsetof(decltype(rdb->MountPointReparseBuffer), PathBuffer);
        if (bytesReturned < pathBufOffset)
            throw SysError(formatSystemError("FSCTL_GET_REPARSE_POINT", L"", L"Truncated mount-point reparse buffer."));
        const auto& mp = rdb->MountPointReparseBuffer;
        const size_t off = mp.PrintNameLength ? mp.PrintNameOffset : mp.SubstituteNameOffset;
        const size_t len = mp.PrintNameLength ? mp.PrintNameLength : mp.SubstituteNameLength;
        const size_t avail = bytesReturned - pathBufOffset;
        if (off % sizeof(WCHAR) != 0 || len % sizeof(WCHAR) != 0 || off > avail || len > avail - off)
            throw SysError(formatSystemError("FSCTL_GET_REPARSE_POINT", L"", L"Invalid mount-point reparse buffer bounds."));
        targetW.assign(mp.PathBuffer + off / sizeof(WCHAR), len / sizeof(WCHAR));
    }
    else
        throw SysError(formatSystemError("FSCTL_GET_REPARSE_POINT", L"", L"Unsupported reparse point tag."));

    if (targetW.rfind(L"\\??\\", 0) == 0)
        targetW.erase(0, 4);
    return {.targetPath = utfTo<Zstring>(targetW)};
#else
    const size_t bufSize = 10000;
    std::vector<char> buf(bufSize);

    const ssize_t bytesWritten = ::readlink(linkPath.c_str(), buf.data(), bufSize);
    if (bytesWritten < 0)
        THROW_LAST_SYS_ERROR("readlink");

    ASSERT_SYSERROR(makeUnsigned(bytesWritten) <= bufSize); //better safe than sorry

    if (makeUnsigned(bytesWritten) == bufSize) //detect truncation; not an error for readlink!
        throw SysError(formatSystemError("readlink", L"", L"Buffer truncated."));

    return {.targetPath = Zstring(buf.data(), bytesWritten)}; //readlink does not append 0-termination!
#endif
}


Zstring getSymlinkResolvedPath_impl(const Zstring& linkPath) //throw SysError
{
#ifdef _WIN32
    const std::wstring wLink = utfTo<std::wstring>(linkPath);
    HANDLE hFile = ::CreateFileW(wLink.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
        THROW_LAST_SYS_ERROR("CreateFileW");
    ZEN_ON_SCOPE_EXIT(::CloseHandle(hFile));

    const DWORD needed = ::GetFinalPathNameByHandleW(hFile, nullptr, 0, FILE_NAME_NORMALIZED);
    if (needed == 0)
        THROW_LAST_SYS_ERROR("GetFinalPathNameByHandleW");
    std::wstring buf(needed, L'\0');
    const DWORD written = ::GetFinalPathNameByHandleW(hFile, buf.data(), needed, FILE_NAME_NORMALIZED);
    if (written == 0 || written >= needed)
        THROW_LAST_SYS_ERROR("GetFinalPathNameByHandleW");
    buf.resize(written);
    if (buf.rfind(L"\\\\?\\UNC\\", 0) == 0)
        buf = L"\\\\" + buf.substr(8);
    else if (buf.rfind(L"\\\\?\\", 0) == 0)
        buf.erase(0, 4);
    return utfTo<Zstring>(buf);
#else
    char* targetPath = ::realpath(linkPath.c_str(), nullptr /*resolved_path*/);
    if (!targetPath)
        THROW_LAST_SYS_ERROR("realpath");
    ZEN_ON_SCOPE_EXIT(::free(targetPath));
    return targetPath;
#endif
}
}


inline
SymlinkRawContent getSymlinkRawContent(const Zstring& linkPath)
{
    try
    {
        return getSymlinkRawContent_impl(linkPath); //throw SysError
    }
    catch (const SysError& e) { throw FileError(replaceCpy(_("Cannot resolve symbolic link %x."), L"%x", fmtPath(linkPath)), e.toString()); }
}


inline
Zstring getSymlinkResolvedPath(const Zstring& linkPath)
{
    try
    {
        return getSymlinkResolvedPath_impl(linkPath); //throw SysError
    }
    catch (const SysError& e) { throw FileError(replaceCpy(_("Cannot determine final path for %x."), L"%x", fmtPath(linkPath)), e.toString()); }
}

}
