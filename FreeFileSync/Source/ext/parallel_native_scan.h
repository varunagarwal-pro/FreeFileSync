#pragma once

#include <memory>
#include <utility>
#include <vector>
#include <zen/zstring.h>
#include "../afs/abstract.h"

namespace ext
{
// Multi-threaded native folder traversal using a work-stealing directory queue.
// - Linux: openat() + fstatat(AT_SYMLINK_NOFOLLOW) to minimize VFS path walks.
// - Windows 64-bit: FindFirstFileExW(FindExInfoBasic, FIND_FIRST_EX_LARGE_FETCH).
// Thread-safe: all AFS::TraverserCallback invocations are serialized per root
// workload while kernel directory/stat I/O executes concurrently across parallelOps threads.
void traverseFolderRecursiveParallel(
    const std::vector<std::pair<Zstring, std::shared_ptr<fff::AbstractFileSystem::TraverserCallback>>>& workload,
    size_t parallelOps);
} // namespace ext
