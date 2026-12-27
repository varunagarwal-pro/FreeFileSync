// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 dir_watcher              *
// * Zone-3 Sovereign Extension (ReadDirectoryChangesW Overlapped I/O)         *
// *****************************************************************************
#include <zen/dir_watcher.h>
#include <zen/file_path.h>
#include "win32_common.h"

using namespace zen;

struct DirWatcher::Impl
{
    HANDLE hDir   = INVALID_HANDLE_VALUE;
    HANDLE hEvent = nullptr;
    OVERLAPPED ovl{};
    std::vector<BYTE> buffer;
    bool pending = false;

    explicit Impl(const Zstring& dirPath) : buffer(64 * 1024)
    {
        const std::wstring wDir = ffs_win32::toAlwaysExtendedWin32Path(dirPath);
        hDir = ::CreateFileW(wDir.c_str(),
                             FILE_LIST_DIRECTORY,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr,
                             OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
                             nullptr);
        if (hDir == INVALID_HANDLE_VALUE)
            THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot monitor directory %x."), L"%x", fmtPath(dirPath)), "CreateFileW");

        hEvent = ::CreateEventW(nullptr, TRUE /*manual reset*/, FALSE, nullptr);
        if (!hEvent)
        {
            const DWORD ec = ::GetLastError();
            ::CloseHandle(hDir);
            hDir = INVALID_HANDLE_VALUE;
            throw FileError(replaceCpy(_("Cannot monitor directory %x."), L"%x", fmtPath(dirPath)),
                            formatSystemError("CreateEventW", ec));
        }
        ovl.hEvent = hEvent;
        armWatch(dirPath);
    }

    ~Impl()
    {
        if (hDir != INVALID_HANDLE_VALUE)
        {
            if (pending)
            {
                if (::CancelIoEx(hDir, &ovl) || ::GetLastError() != ERROR_NOT_FOUND)
                {
                    DWORD bytesTransferred = 0;
                    ::GetOverlappedResult(hDir, &ovl, &bytesTransferred, TRUE /*bWait*/);
                }
                pending = false;
            }
            ::CloseHandle(hDir);
        }
        if (hEvent)
            ::CloseHandle(hEvent);
    }

    void armWatch(const Zstring& dirPath)
    {
        ::ResetEvent(hEvent);
        ovl = {};
        ovl.hEvent = hEvent;
        const DWORD notifyFilter = FILE_NOTIFY_CHANGE_FILE_NAME |
                                   FILE_NOTIFY_CHANGE_DIR_NAME  |
                                   FILE_NOTIFY_CHANGE_SIZE      |
                                   FILE_NOTIFY_CHANGE_LAST_WRITE;
        if (!::ReadDirectoryChangesW(hDir,
                                     buffer.data(),
                                     static_cast<DWORD>(buffer.size()),
                                     TRUE /*bWatchSubtree*/,
                                     notifyFilter,
                                     nullptr,
                                     &ovl,
                                     nullptr))
        {
            const DWORD ec = ::GetLastError();
            if (ec != ERROR_IO_PENDING)
                throw FileError(replaceCpy(_("Cannot monitor directory %x."), L"%x", fmtPath(dirPath)),
                                formatSystemError("ReadDirectoryChangesW", ec));
        }
        pending = true;
    }
};

DirWatcher::DirWatcher(const Zstring& dirPath) :
    baseDirPath_(dirPath),
    pimpl_(std::make_unique<Impl>(dirPath)) {}

DirWatcher::~DirWatcher() = default;

std::vector<DirWatcher::Change> DirWatcher::fetchChanges(const std::function<void()>& requestUiUpdate,
                                                         std::chrono::milliseconds cbInterval)
{
    std::vector<Change> changes;

    // Check base folder availability
    const std::wstring wDir = ffs_win32::toAlwaysExtendedWin32Path(baseDirPath_);
    const DWORD attrs = ::GetFileAttributesW(wDir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
    {
        changes.push_back({ChangeType::baseFolderUnavailable, baseDirPath_});
        return changes;
    }

    if (!pimpl_->pending)
        pimpl_->armWatch(baseDirPath_);

    const DWORD waitMs = static_cast<DWORD>(std::max<int64_t>(10, cbInterval.count()));
    const DWORD waitRes = ::WaitForSingleObject(pimpl_->hEvent, waitMs);

    if (requestUiUpdate)
        requestUiUpdate();

    if (waitRes == WAIT_TIMEOUT)
        return changes;

    if (waitRes != WAIT_OBJECT_0)
        THROW_LAST_FILE_ERROR(replaceCpy(_("Cannot monitor directory %x."), L"%x", fmtPath(baseDirPath_)), "WaitForSingleObject");

    DWORD bytesTransferred = 0;
    if (!::GetOverlappedResult(pimpl_->hDir, &pimpl_->ovl, &bytesTransferred, FALSE))
    {
        const DWORD ec = ::GetLastError();
        pimpl_->pending = false;
        if (ec == ERROR_ACCESS_DENIED || ec == ERROR_INVALID_HANDLE || ec == ERROR_NOTIFY_CLEANUP)
        {
            changes.push_back({ChangeType::baseFolderUnavailable, baseDirPath_});
            return changes;
        }
        throw FileError(replaceCpy(_("Cannot monitor directory %x."), L"%x", fmtPath(baseDirPath_)),
                        formatSystemError("GetOverlappedResult", ec));
    }

    pimpl_->pending = false;

    if (bytesTransferred > 0)
    {
        const BYTE* ptr = pimpl_->buffer.data();
        const BYTE* end = ptr + bytesTransferred;
        while (static_cast<size_t>(end - ptr) >= sizeof(FILE_NOTIFY_INFORMATION))
        {
            const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(ptr);
            const size_t maxNameBytes = static_cast<size_t>(end - reinterpret_cast<const BYTE*>(info->FileName));
            if (info->FileNameLength > maxNameBytes)
                break;
            const std::wstring_view relW(info->FileName, info->FileNameLength / sizeof(wchar_t));
            const Zstring fullPath = appendPath(baseDirPath_, ffs_win32::wideToZstring(relW));

            ChangeType ct = ChangeType::update;
            switch (info->Action)
            {
                case FILE_ACTION_ADDED:
                case FILE_ACTION_RENAMED_NEW_NAME:
                    ct = ChangeType::create;
                    break;
                case FILE_ACTION_REMOVED:
                case FILE_ACTION_RENAMED_OLD_NAME:
                    ct = ChangeType::remove;
                    break;
                default:
                    ct = ChangeType::update;
                    break;
            }
            changes.push_back({ct, fullPath});

            if (info->NextEntryOffset == 0 || info->NextEntryOffset > static_cast<size_t>(end - ptr))
                break;
            ptr += info->NextEntryOffset;
        }
    }

    pimpl_->armWatch(baseDirPath_);
    return changes;
}
