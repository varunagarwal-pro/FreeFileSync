#include "../FreeFileSync/Source/ext/contiguous_watermark.h"
#include "../FreeFileSync/Source/ext/parallel_sync.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <stdexcept>

// Always active even when compiled with -DNDEBUG (unlike <cassert>).
#define CHECK(expr)                                                               \
    do                                                                            \
    {                                                                             \
        if (!(expr))                                                              \
        {                                                                         \
            std::fprintf(stderr, "CHECK FAILED at %s:%d: %s\n",                   \
                         __FILE__, __LINE__, #expr);                              \
            return 1;                                                             \
        }                                                                         \
    } while (false)

int main()
{
    // 1. In-order writes
    {
        ext::ContiguousWatermark wm;
        wm.foldCompletedWrite(0, 100);
        wm.foldCompletedWrite(100, 200);
        CHECK(wm.contiguousOffset() == 300);
        CHECK(wm.pendingExtentCount() == 0);
    }

    // 2. Out-of-order writes with gap bridging and multi-merge
    {
        ext::ContiguousWatermark wm;
        wm.foldCompletedWrite(200, 100); // hole [0, 200)
        wm.foldCompletedWrite(100, 100); // adjacent to [200, 300) -> coalesced to [100, 300)
        CHECK(wm.contiguousOffset() == 0);
        CHECK(wm.pendingExtentCount() == 1);

        wm.foldCompletedWrite(0, 100); // bridges all
        CHECK(wm.contiguousOffset() == 300);
        CHECK(wm.pendingExtentCount() == 0);
    }

    // 3. Zero-length, duplicate, and overlapping extents (both below watermark and above hole)
    {
        ext::ContiguousWatermark wm;
        wm.foldCompletedWrite(0, 0);
        CHECK(wm.contiguousOffset() == 0);

        // Duplicates & overlaps above a hole must coalesce (never grow unboundedly)
        wm.foldCompletedWrite(500, 100);
        wm.foldCompletedWrite(520, 40);  // strictly inside [500, 600)
        wm.foldCompletedWrite(500, 100); // exact duplicate
        wm.foldCompletedWrite(550, 150); // extends to [500, 700)
        wm.foldCompletedWrite(450, 60);  // extends left to [450, 700)
        CHECK(wm.contiguousOffset() == 0);
        CHECK(wm.pendingExtentCount() == 1);

        wm.foldCompletedWrite(0, 450);
        CHECK(wm.contiguousOffset() == 700);
        CHECK(wm.pendingExtentCount() == 0);

        // Overlaps at/behind watermark
        wm.foldCompletedWrite(50, 30);
        wm.foldCompletedWrite(650, 100); // extends to 750
        CHECK(wm.contiguousOffset() == 750);
        CHECK(wm.pendingExtentCount() == 0);
    }

    // 4. Bridging multiple disjoint pending intervals in a single write
    {
        ext::ContiguousWatermark wm;
        wm.foldCompletedWrite(100, 50);
        wm.foldCompletedWrite(200, 50);
        wm.foldCompletedWrite(300, 50);
        CHECK(wm.pendingExtentCount() == 3);

        wm.foldCompletedWrite(80, 240); // spans [100,150), [200,250), into [300,350)
        CHECK(wm.pendingExtentCount() == 1);
        CHECK(wm.contiguousOffset() == 0);

        wm.foldCompletedWrite(0, 80);
        CHECK(wm.contiguousOffset() == 350);
        CHECK(wm.pendingExtentCount() == 0);

        // Existing-key mergedStart merge erasing multiple trailing intervals
        wm.reset(0);
        wm.foldCompletedWrite(100, 50); // [100, 150)
        wm.foldCompletedWrite(200, 50); // [200, 250)
        wm.foldCompletedWrite(300, 50); // [300, 350)
        wm.foldCompletedWrite(100, 200); // exact existing key 100 -> merges all three into [100, 350)
        CHECK(wm.pendingExtentCount() == 1);
        CHECK(wm.contiguousOffset() == 0);
        wm.foldCompletedWrite(0, 100);
        CHECK(wm.contiguousOffset() == 350);
        CHECK(wm.pendingExtentCount() == 0);
    }

    // 5. Reset clears non-empty pending_
    {
        ext::ContiguousWatermark wm;
        wm.foldCompletedWrite(1024, 512);
        CHECK(wm.pendingExtentCount() == 1);
        wm.reset(512);
        CHECK(wm.pendingExtentCount() == 0);
        CHECK(wm.contiguousOffset() == 512);
        wm.foldCompletedWrite(512, 256);
        CHECK(wm.contiguousOffset() == 768);
    }

    // 6. uint64_t overflow guard (must throw, never wrap)
    {
        ext::ContiguousWatermark wm;
        bool threw = false;
        try
        {
            wm.foldCompletedWrite(std::numeric_limits<uint64_t>::max() - 10, 20);
        }
        catch (const std::overflow_error&)
        {
            threw = true;
        }
        CHECK(threw);
        CHECK(wm.contiguousOffset() == 0);
        CHECK(wm.pendingExtentCount() == 0);
    }

    // 7. Large reverse-order completion stress test (verifies O(N log N) scaling)
    {
        ext::ContiguousWatermark wm;
        constexpr uint64_t kCount = 50000;
        constexpr uint64_t kChunk = 4096;
        for (uint64_t i = kCount; i-- > 0;)
            wm.foldCompletedWrite(i * kChunk, kChunk);
        CHECK(wm.contiguousOffset() == kCount * kChunk);
        CHECK(wm.pendingExtentCount() == 0);
    }

    // 8. mergeVolumeType conservative precedence
    {
        CHECK(ext::mergeVolumeType(ext::VolumeType::Ssd, ext::VolumeType::Hdd) == ext::VolumeType::Hdd);
        CHECK(ext::mergeVolumeType(ext::VolumeType::Hdd, ext::VolumeType::Remote) == ext::VolumeType::Hdd);
        CHECK(ext::mergeVolumeType(ext::VolumeType::Ssd, ext::VolumeType::Remote) == ext::VolumeType::Remote);
        CHECK(ext::mergeVolumeType(ext::VolumeType::Unknown, ext::VolumeType::Ssd) == ext::VolumeType::Ssd);
        CHECK(ext::mergeVolumeType(ext::VolumeType::Unknown, ext::VolumeType::Unknown) == ext::VolumeType::Unknown);
    }

    // 9. Adaptive parallel ops cap matrix (including boundary values)
    {
        CHECK(ext::getEffectiveParallelOps(0, true, ext::VolumeType::Hdd) == 1);
        CHECK(ext::getEffectiveParallelOps(1, true, ext::VolumeType::Hdd) == 1);
        CHECK(ext::getEffectiveParallelOps(1, false, ext::VolumeType::Ssd) == 1);
        CHECK(ext::getEffectiveParallelOps(6, true, ext::VolumeType::Hdd) == 6);
        CHECK(ext::getEffectiveParallelOps(100, true, ext::VolumeType::Ssd) == 32);

        const size_t remoteOps = ext::getEffectiveParallelOps(1, true, ext::VolumeType::Remote);
        CHECK(remoteOps >= 1 && remoteOps <= 4);

        const size_t ssdOps = ext::getEffectiveParallelOps(1, true, ext::VolumeType::Ssd);
        CHECK(ssdOps >= 2 && ssdOps <= 8);

        const size_t unkOps = ext::getEffectiveParallelOps(1, true, ext::VolumeType::Unknown);
        CHECK(unkOps >= 2 && unkOps <= 8);
    }

    std::puts("OK: All ContiguousWatermark and parallel_sync checks passed.");
    return 0;
}
