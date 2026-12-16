#pragma once

#include <algorithm>
#include <cstddef>
#include <thread>

namespace ext
{
// Returns the effective worker count for parallel scan/compare/sync operations.
// When the user leaves deviceParallelOps at the default (1), auto-tunes to
// hardware concurrency (clamped to [2, 8]) for local filesystems so multi-core
// NVMe/SSD systems automatically benefit without overwhelming HDDs or network shares.
inline size_t getEffectiveParallelOps(size_t configuredOps, bool isLocalNative = true)
{
    if (configuredOps > 1)
        return std::min<size_t>(configuredOps, 32);

    if (!isLocalNative)
        return 1;

    const unsigned int hw = std::thread::hardware_concurrency();
    const size_t autoOps = hw > 0 ? std::clamp<size_t>(hw / 2, 2, 8) : 4;
    return autoOps;
}
} // namespace ext
