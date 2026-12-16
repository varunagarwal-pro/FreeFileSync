// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 file_traverser           *
// * Zone-3 Sovereign Extension (FindFirstFileExW + Large Fetch + Long Paths)  *
// *****************************************************************************
#include <zen/file_traverser.h>
#include <zen/file_path.h>
#include "win32_common.h"

using namespace zen;

void zen::traverseFolder(const Zstring& dirPath,
                         const std::function<void(const FileInfo&    fi)>& onFile,
                         const std::function<void(const FolderInfo&  fi)>& onFolder,
                         const std::function<void(const SymlinkInfo& si)>& onSymlink)
{
    std::wstring searchPattern = ffs_win32::toAlwaysExtendedWin32Path(dirPath);
    if (!searchPattern.empty() && searchPattern.back() != L'\\')
        searchPattern += L'\\';
    searchPattern += L'*';

    WIN32_FIND_DATAW findData{};
    HANDLE hFind = ::FindFirstFileExW(searchPattern.c_str(),
                                      FindExInfoBasic,
                                      &findData,
                                      FindExSearchNameMatch,
                                      nullptr,
                                      FIND_FIRST_EX_LARGE_FETCH);
    if (hFind == INVALID_HANDLE_VALUE)
    {
        const DWORD ec = ::GetLastError();
        if (ec == ERROR_FILE_NOT_FOUND || ec == ERROR_NO_MORE_FILES)
            return;
        throw FileError(replaceCpy(_("Cannot open directory %x."), L"%x", fmtPath(dirPath)),
                        formatSystemError("FindFirstFileExW", ec));
    }
    ZEN_ON_SCOPE_EXIT(::FindClose(hFind));

    do
    {
        const wchar_t* name = findData.cFileName;
        if ((name[0] == L'.' && name[1] == L'\0') ||
            (name[0] == L'.' && name[1] == L'.' && name[2] == L'\0'))
            continue;

        const Zstring itemName = ffs_win32::wideToZstring(name);
        const Zstring itemPath = appendPath(dirPath, itemName);
        const DWORD attrs = findData.dwFileAttributes;

        const bool isSymlink = (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0 &&
                               (findData.dwReserved0 == IO_REPARSE_TAG_SYMLINK ||
                                findData.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);

        if (isSymlink)
        {
            if (onSymlink)
                onSymlink({itemName, itemPath, ffs_win32::fileTimeToTimeT(findData.ftLastWriteTime)});
        }
        else if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
        {
            if (onFolder)
                onFolder({itemName, itemPath});
        }
        else
        {
            if (onFile)
            {
                const uint64_t fsize = (static_cast<uint64_t>(findData.nFileSizeHigh) << 32) | findData.nFileSizeLow;
                onFile({itemName, itemPath, fsize, ffs_win32::fileTimeToTimeT(findData.ftLastWriteTime)});
            }
        }
    } while (::FindNextFileW(hFind, &findData));

    const DWORD ec = ::GetLastError();
    if (ec != ERROR_NO_MORE_FILES)
        throw FileError(replaceCpy(_("Cannot read directory %x."), L"%x", fmtPath(dirPath)),
                        formatSystemError("FindNextFileW", ec));
}
