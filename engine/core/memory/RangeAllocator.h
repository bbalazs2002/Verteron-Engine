#pragma once

// Allocates ranges [offset, offset + size) inside a fixed-capacity address space - typically one large
// GPU buffer (mesh pool, object buffer). It never touches the memory itself.
//
// Best fit with immediate coalescing of neighbouring free ranges, O(log n) per operation. Best fit keeps
// fragmentation low in long-running programs; LargestFreeRange() and Fragmentation() expose the state so
// that the owner can decide to grow or compact (Architecture 5.2.1).

#include <map>
#include <optional>
#include <set>

#include "core/Base.h"

namespace vt {

class RangeAllocator {
public:
    explicit RangeAllocator(u64 capacity = 0);

    // Returns the offset of a range of `size` bytes aligned to `alignment` (power of two), or nullopt.
    std::optional<u64> Allocate(u64 size, u64 alignment = 1);
    // Frees a range returned by Allocate (offset and size as allocated).
    void Free(u64 offset, u64 size);
    // Adds `extra` bytes at the end of the address space (after the owner grew the buffer).
    void Grow(u64 extra);

    u64 Capacity() const { return m_capacity; }
    u64 UsedBytes() const { return m_used; }
    u64 FreeBytes() const { return m_capacity - m_used; }
    u64 LargestFreeRange() const;
    usize FreeRangeCount() const { return m_byOffset.size(); }
    // 1 - largest free range / free bytes: 0 when all free space is contiguous.
    double Fragmentation() const;

private:
    void Insert(u64 offset, u64 size);
    void Erase(std::map<u64, u64>::iterator it);

    u64 m_capacity = 0;
    u64 m_used = 0;
    std::map<u64, u64> m_byOffset;             // offset -> size
    std::set<std::pair<u64, u64>> m_bySize;    // (size, offset)
};

} // namespace vt
