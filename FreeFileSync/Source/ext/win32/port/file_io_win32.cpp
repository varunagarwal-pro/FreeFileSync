// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 file_io implementation   *
// * Zone-3 Sovereign Extension (CreateFileW, Long Paths, VSS Locked Fallback) *
// *****************************************************************************
#include <limits>
#include <zen/file_io.h>
#include "win32_common.h"
#include "../vss_snapshot.h"
#include "cloud_hydrate_win32.h"

using namespace zen;

namespace
{
FileStatWin32 queryHandleStat(HANDLE hFile, const Zstring& filePath)
{
    BY_HANDLE_FILE_INFORMATION bhfi{};
    if (!::GetFileInformationByHandle(hFile, &bhfi))
        THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot read file attributes of %x."), L"%x", fmtPath(filePath)),
                              "GetFileInformationByHandle");

    FileStatWin32 st{};
    st.st_size    = (static_cast<int64_t>(bhfi.nFileSizeHigh) << 32) | bhfi.nFileSizeLow;
    st.st_ino     = ffs_win32::makeFileIndex(bhfi.nFileIndexHigh, bhfi.nFileIndexLow);
    st.st_mtim    = ffs_win32::fileTimeToTimespec(bhfi.ftLastWriteTime);
    st.st_blksize = static_cast<int64_t>(FileBase::defaultBlockSize);
    return st;
}
} // namespace

size_t FileBase::getBlockSize()
{
    if (blockSizeBuf_ == 0)
        blockSizeBuf_ = defaultBlockSize;
    return blockSizeBuf_;
}

const FileStatWin32& FileBase::getStatBuffered()
{
    if (!statBuf_)
    {
        if (hFile_ == invalidFileHandle)
            throw FileError(replaceCpy(_("Cannot read file attributes of %x."), L"%x", fmtPath(filePath_)),
                            L"Contract error: getStatBuffered() called after close().");
        statBuf_ = queryHandleStat(static_cast<HANDLE>(hFile_), filePath_);
    }
    return *statBuf_;
}

FileBase::~FileBase()
{
    if (hFile_ != invalidFileHandle)
        ::CloseHandle(static_cast<HANDLE>(hFile_));
}

void FileBase::close()
{
    if (hFile_ == invalidFileHandle)
        throw FileError(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(filePath_)),
                        L"Contract error: close() called more than once.");

    const HANDLE raw = static_cast<HANDLE>(hFile_);
    hFile_ = invalidFileHandle;
    if (!::CloseHandle(raw))
        THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(filePath_)), "CloseHandle");
}

//-----------------------------------------------------------------------------------------------

namespace
{
#ifndef FILE_ATTRIBUTE_RECALL_ON_OPEN
#define FILE_ATTRIBUTE_RECALL_ON_OPEN 0x00040000
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
#define FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS 0x00400000
#endif
#ifndef FILE_FLAG_OPEN_NO_RECALL
#define FILE_FLAG_OPEN_NO_RECALL 0x00100000
#endif

std::pair<FileBase::FileHandle, FileStatWin32> openHandleForRead(const Zstring& filePath)
{
    const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(filePath);

    WIN32_FILE_ATTRIBUTE_DATA cloudFad = {};
    if (::GetFileAttributesExW(wPath.c_str(), GetFileExInfoStandard, &cloudFad))
    {
        if ((cloudFad.dwFileAttributes & (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS |
                                          FILE_ATTRIBUTE_RECALL_ON_OPEN |
                                          FILE_ATTRIBUTE_OFFLINE)) != 0)
        {
            std::wstring failReason;
            if (!ffs_win32::hydrateCloudPlaceholderW(wPath, nullptr, failReason))
                throw FileError(replaceCpy(_("Cannot open file %x."), L"%x", fmtPath(filePath)), failReason);
        }
    }

    HANDLE hFile = ::CreateFileW(wPath.c_str(),
                                 GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr,
                                 OPEN_EXISTING,
                                 FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_NO_RECALL,
                                 nullptr);

    if (hFile == INVALID_HANDLE_VALUE)
    {
        const DWORD ec = ::GetLastError();
        if (ffs_win32::isLockedWin32Error(ec))
        {
            // Phase-2 VSS fallback: if running elevated, transparently open from shadow snapshot
            if (auto shadowPath = ext::win32::VssSnapshotManager::instance().resolveShadowPath(wPath))
            {
                hFile = ::CreateFileW(shadowPath->c_str(),
                                      GENERIC_READ,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr,
                                      OPEN_EXISTING,
                                      FILE_FLAG_SEQUENTIAL_SCAN,
                                      nullptr);
            }
            if (hFile == INVALID_HANDLE_VALUE)
                throw ErrorFileLocked(replaceCpy(_("Cannot open file %x."), L"%x", fmtPath(filePath)),
                                      formatSystemError("CreateFileW", ec));
        }
        else
        {
            throw FileError(replaceCpy(_("Cannot open file %x."), L"%x", fmtPath(filePath)),
                            formatSystemError("CreateFileW", ec));
        }
    }

    try
    {
        FileStatWin32 st = queryHandleStat(hFile, filePath);
        return {hFile, st};
    }
    catch (...)
    {
        ::CloseHandle(hFile);
        throw;
    }
}
} // namespace

FileInputPlain::FileInputPlain(const Zstring& filePath) :
    FileInputPlain(openHandleForRead(filePath), filePath) {}

FileInputPlain::FileInputPlain(const std::pair<FileBase::FileHandle, FileStatWin32>& fileDetails, const Zstring& filePath) :
    FileBase(fileDetails.first, filePath)
{
    setStatBuffered(fileDetails.second);
}

FileInputPlain::FileInputPlain(FileHandle handle, const Zstring& filePath) :
    FileBase(handle, filePath) {}

size_t FileInputPlain::tryRead(void* buffer, size_t bytesToRead)
{
    if (bytesToRead == 0)
        throw std::logic_error("FileInputPlain::tryRead contract violation: bytesToRead == 0");

    const DWORD chunk = static_cast<DWORD>(std::min<size_t>(bytesToRead, 64 * 1024 * 1024));
    DWORD bytesRead = 0;
    if (!::ReadFile(static_cast<HANDLE>(getHandle()), buffer, chunk, &bytesRead, nullptr))
    {
        const DWORD ec = ::GetLastError();
        if (ffs_win32::isLockedWin32Error(ec))
            throw ErrorFileLocked(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(getFilePath())),
                                  formatSystemError("ReadFile", ec));
        throw FileError(replaceCpy(_("Cannot read file %x."), L"%x", fmtPath(getFilePath())),
                        formatSystemError("ReadFile", ec));
    }
    return static_cast<size_t>(bytesRead);
}

//-----------------------------------------------------------------------------------------------

namespace
{
FileBase::FileHandle openHandleForWrite(const Zstring& filePath)
{
    const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(filePath);
    HANDLE hFile = ::CreateFileW(wPath.c_str(),
                                 GENERIC_WRITE,
                                 FILE_SHARE_READ,
                                 nullptr,
                                 CREATE_NEW,
                                 FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
                                 nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        const DWORD ec = ::GetLastError();
        if (ffs_win32::isTargetExistingWin32Error(ec))
            throw ErrorTargetExisting(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(filePath)),
                                      formatSystemError("CreateFileW", ec));
        throw FileError(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(filePath)),
                        formatSystemError("CreateFileW", ec));
    }
    return hFile;
}
} // namespace

FileOutputPlain::FileOutputPlain(const Zstring& filePath) :
    FileBase(openHandleForWrite(filePath), filePath) {}

FileOutputPlain::FileOutputPlain(FileHandle handle, const Zstring& filePath) :
    FileBase(handle, filePath) {}

FileOutputPlain::~FileOutputPlain()
{
    if (getHandle() != invalidFileHandle)
    {
        const HANDLE raw = static_cast<HANDLE>(getHandle());
        resetHandle();
        ::CloseHandle(raw);
        const std::wstring wPath = ffs_win32::toAlwaysExtendedWin32Path(getFilePath());
        ::DeleteFileW(wPath.c_str());
    }
}

void FileOutputPlain::reserveSpace(uint64_t expectedSize)
{
    if (expectedSize == 0 || expectedSize > static_cast<uint64_t>(std::numeric_limits<LONGLONG>::max()))
        return;

    LARGE_INTEGER li{};
    li.QuadPart = static_cast<LONGLONG>(expectedSize);
    if (::SetFilePointerEx(static_cast<HANDLE>(getHandle()), li, nullptr, FILE_BEGIN))
    {
        if (!::SetEndOfFile(static_cast<HANDLE>(getHandle())))
            THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(getFilePath())), "SetEndOfFile");
        LARGE_INTEGER zero{};
        if (!::SetFilePointerEx(static_cast<HANDLE>(getHandle()), zero, nullptr, FILE_BEGIN))
            THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(getFilePath())), "SetFilePointerEx");
    }
}

size_t FileOutputPlain::tryWrite(const void* buffer, size_t bytesToWrite)
{
    if (bytesToWrite == 0)
        throw std::logic_error("FileOutputPlain::tryWrite contract violation: bytesToWrite == 0");

    const DWORD chunk = static_cast<DWORD>(std::min<size_t>(bytesToWrite, 64 * 1024 * 1024));
    DWORD bytesWritten = 0;
    if (!::WriteFile(static_cast<HANDLE>(getHandle()), buffer, chunk, &bytesWritten, nullptr))
        THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot write file %x."), L"%x", fmtPath(getFilePath())), "WriteFile");

    return static_cast<size_t>(bytesWritten);
}

//-----------------------------------------------------------------------------------------------

std::string zen::getFileContent(const Zstring& filePath, const IoCallback& notifyUnbufferedIO)
{
    FileInputPlain fileIn(filePath);
    return unbufferedLoad<std::string>(impl::makeTryRead(fileIn, notifyUnbufferedIO), fileIn.getBlockSize());
}

void zen::setFileContent(const Zstring& filePath, const std::string_view bytes, const IoCallback& notifyUnbufferedIO)
{
    const Zstring tmpFilePath = getPathWithTempName(filePath);
    {
        FileOutputPlain fileOut(tmpFilePath);
        if (!bytes.empty())
        {
            fileOut.reserveSpace(bytes.size());
            unbufferedSave(bytes, impl::makeTryWrite(fileOut, notifyUnbufferedIO), fileOut.getBlockSize());
        }
        fileOut.close();
    }
    try
    {
        moveAndRenameItem(tmpFilePath, filePath, true /*replaceExisting*/);
    }
    catch (...)
    {
        try { removeFilePlain(tmpFilePath); } catch (const FileError&) {}
        throw;
    }
}
