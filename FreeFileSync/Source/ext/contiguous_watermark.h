#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <map>
#include <stdexcept>

namespace ext
{
// Tracks the highest contiguous byte offset [0, N) safely written when async
// destination writes may complete out of order.
//
// Disjoint, coalesced intervals strictly above contiguous_ are kept in a map
// for O(log N) insertion/merging and amortized O(1) advancement when gaps fill.
// NOT internally synchronized; callers must serialize access externally.
// Adapted from UltraCopier's pipeline/ContiguousWatermark.h (GPL-3).
class ContiguousWatermark
{
public:
    void reset(uint64_t startOffset = 0) noexcept
    {
        contiguous_ = startOffset;
        pending_.clear();
    }

    // Folds a completed write extent [offset, offset + length) into the
    // contiguous low-water mark. Duplicate/overlapping extents are coalesced
    // or ignored safely. Throws std::overflow_error if offset + length wraps uint64_t.
    void foldCompletedWrite(uint64_t offset, uint64_t length)
    {
        if (length == 0)
            return;

        if (offset > std::numeric_limits<uint64_t>::max() - length)
            throw std::overflow_error("ContiguousWatermark extent overflows uint64_t");

        const uint64_t end = offset + length;
        if (end <= contiguous_)
            return;

        if (offset <= contiguous_)
        {
            contiguous_ = end;
            collapsePending();
            return;
        }

        // Insert/coalesce [offset, end) into disjoint pending_ intervals strictly > contiguous_.
        uint64_t mergedStart = offset;
        uint64_t mergedEnd   = end;

        auto it = pending_.lower_bound(mergedStart);
        if (it != pending_.begin())
        {
            auto prev = std::prev(it);
            if (prev->second >= mergedStart)
                it = prev;
        }

        while (it != pending_.end() && it->first <= mergedEnd)
        {
            mergedStart = std::min(mergedStart, it->first);
            mergedEnd   = std::max(mergedEnd, it->second);
            ++it;
        }

        // Insert/update before erasing merged nodes (strong exception safety if emplace throws).
        // mergedStart is guaranteed <= every overlapping/adjacent node's key, so any remaining
        // nodes to erase strictly follow inserted.first.
        auto inserted = pending_.emplace(mergedStart, mergedEnd);
        inserted.first->second = std::max(inserted.first->second, mergedEnd);
        auto eraseIt = std::next(inserted.first);
        while (eraseIt != pending_.end() && eraseIt->first <= mergedEnd)
            eraseIt = pending_.erase(eraseIt);
    }

    uint64_t contiguousOffset() const noexcept { return contiguous_; }
    size_t pendingExtentCount() const noexcept { return pending_.size(); }

private:
    void collapsePending()
    {
        while (!pending_.empty())
        {
            auto it = pending_.begin();
            if (it->first > contiguous_)
                break;
            contiguous_ = std::max(contiguous_, it->second);
            pending_.erase(it);
        }
    }

    uint64_t contiguous_ = 0;
    std::map<uint64_t, uint64_t> pending_; // start -> end, invariant: start > contiguous_ and disjoint/non-adjacent
};
} // namespace ext
