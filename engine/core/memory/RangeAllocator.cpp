#include "core/memory/RangeAllocator.h"

#include "core/Assert.h"

namespace vt {

RangeAllocator::RangeAllocator(u64 capacity) : m_capacity(capacity) {
    if (capacity > 0) {
        Insert(0, capacity);
    }
}

void RangeAllocator::Insert(u64 offset, u64 size) {
    m_byOffset.emplace(offset, size);
    m_bySize.emplace(size, offset);
}

void RangeAllocator::Erase(std::map<u64, u64>::iterator it) {
    m_bySize.erase({it->second, it->first});
    m_byOffset.erase(it);
}

std::optional<u64> RangeAllocator::Allocate(u64 size, u64 alignment) {
    VT_ASSERT(alignment != 0 && (alignment & (alignment - 1)) == 0, "alignment must be a power of two");
    if (size == 0) {
        return std::nullopt;
    }
    // Smallest free range that can hold the request including alignment padding.
    for (auto it = m_bySize.lower_bound({size, 0}); it != m_bySize.end(); ++it) {
        const u64 rangeOffset = it->second;
        const u64 rangeSize = it->first;
        const u64 aligned = (rangeOffset + alignment - 1) & ~(alignment - 1);
        const u64 padding = aligned - rangeOffset;
        if (rangeSize < padding + size) {
            continue;
        }
        Erase(m_byOffset.find(rangeOffset));
        if (padding > 0) {
            Insert(rangeOffset, padding);
        }
        const u64 tail = rangeSize - padding - size;
        if (tail > 0) {
            Insert(aligned + size, tail);
        }
        m_used += size;
        return aligned;
    }
    return std::nullopt;
}

void RangeAllocator::Free(u64 offset, u64 size) {
    VT_ASSERT(offset + size <= m_capacity, "range outside the allocator");
    VT_ASSERT(size <= m_used, "freeing more than allocated");
    m_used -= size;
    u64 start = offset;
    u64 end = offset + size;
    auto next = m_byOffset.lower_bound(offset);
    VT_ASSERT(next == m_byOffset.end() || next->first >= end, "range freed twice (overlaps a free range)");
    if (next != m_byOffset.end() && next->first == end) {
        end += next->second;
        auto toErase = next++;
        Erase(toErase);
    }
    if (next != m_byOffset.begin()) {
        auto previous = std::prev(next);
        VT_ASSERT(previous->first + previous->second <= start, "range freed twice (overlaps a free range)");
        if (previous->first + previous->second == start) {
            start = previous->first;
            Erase(previous);
        }
    }
    Insert(start, end - start);
}

void RangeAllocator::Grow(u64 extra) {
    if (extra == 0) {
        return;
    }
    const u64 oldCapacity = m_capacity;
    m_capacity += extra;
    m_used += extra; // Free() below subtracts it again and coalesces with a trailing free range
    Free(oldCapacity, extra);
}

u64 RangeAllocator::LargestFreeRange() const {
    return m_bySize.empty() ? 0 : m_bySize.rbegin()->first;
}

double RangeAllocator::Fragmentation() const {
    const u64 free = FreeBytes();
    return free == 0 ? 0.0 : 1.0 - static_cast<double>(LargestFreeRange()) / static_cast<double>(free);
}

} // namespace vt
