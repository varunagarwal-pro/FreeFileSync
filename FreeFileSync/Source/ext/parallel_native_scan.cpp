#include "parallel_native_scan.h"
#include "parallel_sync.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>
#include <zen/file_error.h>
#include <zen/file_path.h>
#include <zen/i18n.h>
#include <zen/scope_guard.h>
#include <zen/sys_error.h>
#include <zen/thread.h>

#ifdef _WIN32
#include "win32/win32_hal.h"
#else
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace zen;
using namespace fff;
using AFS = AbstractFileSystem;

namespace
{
struct ScanWorkItem
{
    Zstring dirPath;
    std::shared_ptr<AFS::TraverserCallback> cb;
};

class ParallelScanCoordinator
{
public:
    ParallelScanCoordinator(
        const std::vector<std::pair<Zstring, std::shared_ptr<AFS::TraverserCallback>>>& initialWorkload,
        size_t workerCount)
    {
        for (const auto& [dirPath, cb] : initialWorkload)
            queue_.push_back({dirPath, cb});

        const size_t nThreads = std::clamp<size_t>(workerCount, 1, 16);
        std::vector<InterruptibleThread> workers;
        workers.reserve(nThreads);

        ZEN_ON_SCOPE_EXIT(
            {
                std::lock_guard lk(mtx_);
                stopRequested_ = true;
                cv_.notify_all();
            }
            for (auto& w : workers) w.requestStop();
            for (auto& w : workers) w.join();
        );

        for (size_t i = 0; i < nThreads; ++i)
        {
            workers.emplace_back([this, i]
            {
                setCurrentThreadName(Zstr("ParallelScan[") + numberTo<Zstring>(i + 1) + Zstr("]"));
                workerLoop();
            });
        }

        // Wait for all workers to drain the queue or throw
        std::unique_lock lk(mtx_);
        interruptibleWait(cv_, lk, [this] { return (queue_.empty() && activeWorkers_ == 0) || firstException_ != nullptr; });

        if (firstException_)
            std::rethrow_exception(firstException_);
    }

private:
    void workerLoop()
    {
        for (;;)
        {
            ScanWorkItem item;
            {
                std::unique_lock lk(mtx_);
                interruptibleWait(cv_, lk, [this] { return stopRequested_ || firstException_ || !queue_.empty() || activeWorkers_ == 0; });

                if (stopRequested_ || firstException_ || (queue_.empty() && activeWorkers_ == 0))
                    return;

                item = std::move(queue_.front());
                queue_.pop_front();
                ++activeWorkers_;
            }

            try
            {
                interruptionPoint();
                scanSingleDir(item.dirPath, *item.cb);
            }
            catch (...)
            {
                std::lock_guard lk(mtx_);
                if (!firstException_)
                    firstException_ = std::current_exception();
                --activeWorkers_;
                cv_.notify_all();
                return;
            }

            {
                std::lock_guard lk(mtx_);
                --activeWorkers_;
                if (queue_.empty() && activeWorkers_ == 0)
                    cv_.notify_all();
            }
        }
    }

    void pushSubDir(Zstring subPath, std::shared_ptr<AFS::TraverserCallback> subCb)
    {
        std::lock_guard lk(mtx_);
        queue_.push_back({std::move(subPath), std::move(subCb)});
        cv_.notify_one();
    }

    void scanSingleDir(const Zstring& dirPath, AFS::TraverserCallback& cb)
    {
#ifdef _WIN32
        std::vector<ext::win32::Win32ScanSubDir> discoveredDirs;
        ext::win32::scanDirectoryFastW(dirPath, cb, cbMtx_, discoveredDirs);
        for (auto& sub : discoveredDirs)
            pushSubDir(std::move(sub.dirPath), std::move(sub.cb));
#else
        struct RawEntry
        {
            Zstring name;
            struct stat st = {};
            bool isSymlink = false;
            bool isDir     = false;
            bool statOk    = false;
            int  statErr   = 0;
        };

        std::vector<RawEntry> entries;
        for (size_t retry = 0;; ++retry)
        {
            entries.clear();
            const int dirFd = ::open(dirPath.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            if (dirFd == -1)
            {
                const int ec = errno;
                const FileError err(replaceCpy(_("Cannot open directory %x."), L"%x", fmtPath(dirPath)),
                                    formatSystemError("open", ec));
                std::lock_guard cbLk(cbMtx_);
                if (cb.reportDirError({err.toString(), std::chrono::steady_clock::now(), retry}) == AFS::TraverserCallback::HandleError::retry)
                    continue;
                return;
            }

            DIR* dirHandle = ::fdopendir(dirFd); // Takes ownership of dirFd
            if (!dirHandle)
            {
                const int ec = errno;
                ::close(dirFd);
                const FileError err(replaceCpy(_("Cannot open directory %x."), L"%x", fmtPath(dirPath)),
                                    formatSystemError("fdopendir", ec));
                std::lock_guard cbLk(cbMtx_);
                if (cb.reportDirError({err.toString(), std::chrono::steady_clock::now(), retry}) == AFS::TraverserCallback::HandleError::retry)
                    continue;
                return;
            }
            ZEN_ON_SCOPE_EXIT(::closedir(dirHandle));

            bool readError = false;
            int readErrno  = 0;
            for (;;)
            {
                errno = 0;
                const dirent* de = ::readdir(dirHandle);
                if (!de)
                {
                    if (errno != 0)
                    {
                        readError = true;
                        readErrno = errno;
                    }
                    break;
                }

                const char* nameRaw = de->d_name;
                if (nameRaw[0] == '.' && (nameRaw[1] == '\0' || (nameRaw[1] == '.' && nameRaw[2] == '\0')))
                    continue;

                RawEntry re;
                re.name = nameRaw;
                if (::fstatat(dirFd, nameRaw, &re.st, AT_SYMLINK_NOFOLLOW) == 0)
                {
                    re.statOk    = true;
                    re.isSymlink = S_ISLNK(re.st.st_mode);
                    re.isDir     = S_ISDIR(re.st.st_mode);
                }
                else
                {
                    re.statErr = errno;
                }
                entries.push_back(std::move(re));
            }

            if (readError)
            {
                const FileError err(replaceCpy(_("Cannot read directory %x."), L"%x", fmtPath(dirPath)),
                                    formatSystemError("readdir", readErrno));
                std::lock_guard cbLk(cbMtx_);
                if (cb.reportDirError({err.toString(), std::chrono::steady_clock::now(), retry}) == AFS::TraverserCallback::HandleError::retry)
                    continue;
                return;
            }
            break;
        }

        // Dispatch collected entries to callback (serialized only around callback state)
        for (const RawEntry& re : entries)
        {
            interruptionPoint();
            const Zstring itemPath = appendPath(dirPath, re.name);

            if (!re.statOk)
            {
                bool skip = false;
                for (size_t retry = 0;; ++retry)
                {
                    struct stat retrySt = {};
                    if (::lstat(itemPath.c_str(), &retrySt) == 0)
                    {
                        std::lock_guard cbLk(cbMtx_);
                        if (S_ISLNK(retrySt.st_mode))
                            (void)cb.onSymlink({re.name, retrySt.st_mtime});
                        else if (S_ISDIR(retrySt.st_mode))
                        {
                            if (auto subCb = cb.onFolder({re.name, false}))
                                pushSubDir(itemPath, std::move(subCb));
                        }
                        else
                            cb.onFile({re.name, makeUnsigned(retrySt.st_size), retrySt.st_mtime, static_cast<AFS::FingerPrint>(retrySt.st_ino), false});
                        skip = true;
                        break;
                    }
                    const int ec = errno;
                    const FileError err(replaceCpy(_("Cannot read file attributes of %x."), L"%x", fmtPath(itemPath)),
                                        formatSystemError("fstatat", ec));
                    std::lock_guard cbLk(cbMtx_);
                    if (cb.reportItemError({err.toString(), std::chrono::steady_clock::now(), retry}, re.name) == AFS::TraverserCallback::HandleError::ignore)
                    {
                        skip = true;
                        break;
                    }
                }
                if (skip) continue;
            }

            if (re.isSymlink)
            {
                AFS::TraverserCallback::HandleLink hl;
                {
                    std::lock_guard cbLk(cbMtx_);
                    hl = cb.onSymlink({re.name, re.st.st_mtime});
                }
                if (hl == AFS::TraverserCallback::HandleLink::follow)
                {
                    struct stat targetSt = {};
                    bool resolved = false;
                    for (size_t retry = 0;; ++retry)
                    {
                        if (::stat(itemPath.c_str(), &targetSt) == 0)
                        {
                            resolved = true;
                            break;
                        }
                        const int ec = errno;
                        const FileError err(replaceCpy(_("Cannot resolve symbolic link %x."), L"%x", fmtPath(itemPath)),
                                            formatSystemError("stat", ec));
                        std::lock_guard cbLk(cbMtx_);
                        if (cb.reportItemError({err.toString(), std::chrono::steady_clock::now(), retry}, re.name) == AFS::TraverserCallback::HandleError::ignore)
                            break;
                    }
                    if (resolved)
                    {
                        std::lock_guard cbLk(cbMtx_);
                        if (S_ISDIR(targetSt.st_mode))
                        {
                            if (auto subCb = cb.onFolder({re.name, true}))
                                pushSubDir(itemPath, std::move(subCb));
                        }
                        else
                        {
                            cb.onFile({re.name, makeUnsigned(targetSt.st_size), targetSt.st_mtime, static_cast<AFS::FingerPrint>(targetSt.st_ino), true});
                        }
                    }
                }
            }
            else if (re.isDir)
            {
                std::shared_ptr<AFS::TraverserCallback> subCb;
                {
                    std::lock_guard cbLk(cbMtx_);
                    subCb = cb.onFolder({re.name, false});
                }
                if (subCb)
                    pushSubDir(itemPath, std::move(subCb));
            }
            else
            {
                std::lock_guard cbLk(cbMtx_);
                cb.onFile({re.name, makeUnsigned(re.st.st_size), re.st.st_mtime, static_cast<AFS::FingerPrint>(re.st.st_ino), false});
            }
        }
#endif
    }

    std::mutex mtx_;
    std::mutex cbMtx_;
    std::condition_variable cv_;
    std::deque<ScanWorkItem> queue_;
    size_t activeWorkers_ = 0;
    bool stopRequested_   = false;
    std::exception_ptr firstException_;
};
} // namespace

void ext::traverseFolderRecursiveParallel(
    const std::vector<std::pair<Zstring, std::shared_ptr<AFS::TraverserCallback>>>& workload,
    size_t parallelOps)
{
    if (workload.empty())
        return;

    ext::VolumeType volType = ext::VolumeType::Unknown;
#ifdef _WIN32
    for (const auto& [dirPath, cb] : workload)
    {
        (void)cb;
        volType = ext::mergeVolumeType(volType, ext::win32::getVolumeType(dirPath));
    }
#endif
    const size_t effectiveOps = getEffectiveParallelOps(parallelOps, true, volType);
    ParallelScanCoordinator coordinator(workload, effectiveOps);
}
