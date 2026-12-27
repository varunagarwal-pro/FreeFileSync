#pragma once

#include <algorithm>
#include <cstddef>
#include <thread>

namespace ext
{
enum class VolumeType
{
    Unknown,
    Hdd,
    Ssd,
    Remote
};

// Returns the more conservative of two VolumeType values for a paired operation:
// Hdd (1 thread) > Remote (up to 4) > Ssd (up to 8) > Unknown.
inline VolumeType mergeVolumeType(VolumeType a, VolumeType b) noexcept
{
    if (a == VolumeType::Hdd || b == VolumeType::Hdd)
        return VolumeType::Hdd;
    if (a == VolumeType::Remote || b == VolumeType::Remote)
        return VolumeType::Remote;
    if (a == VolumeType::Ssd || b == VolumeType::Ssd)
        return VolumeType::Ssd;
    return VolumeType::Unknown;
}

// Returns the effective worker count for parallel scan/compare/sync operations.
// When the user leaves deviceParallelOps at the default (1), auto-tunes by
// storage type:
//   - Ssd / Unknown local: clamp(hw / 2, 2, 8)
//   - Remote (SMB/NAS):    min(4, max(1, hw / 2))
//   - Hdd (seek penalty):  1 (avoids head thrashing)
inline size_t getEffectiveParallelOps(size_t configuredOps,
                                      bool isLocalNative = true,
                                      VolumeType volumeType = VolumeType::Unknown)
{
    if (configuredOps > 1)
        return std::min<size_t>(configuredOps, 32);

    if (!isLocalNative)
        return 1;

    if (volumeType == VolumeType::Hdd)
        return 1;

    const unsigned int hw = std::thread::hardware_concurrency();
    if (volumeType == VolumeType::Remote)
        return hw > 0 ? std::clamp<size_t>(hw / 2, 1, 4) : 4;

    const size_t autoOps = hw > 0 ? std::clamp<size_t>(hw / 2, 2, 8) : 4;
    return autoOps;
}
} // namespace ext
