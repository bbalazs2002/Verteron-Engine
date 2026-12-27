#pragma once

// Hands out contiguous ranges of function-table slots to modules and reuses released ranges.
// A WebAssembly table can grow but never shrink, so reuse is what keeps it at a plateau across
// hundreds of hot reloads.

#include <vector>

#include "core/Base.h"

namespace vt {

// The real function table (web: the main module's table, grown through JS). Replaceable for tests.
class IFunctionTable {
public:
    virtual ~IFunctionTable() = default;
    virtual u32 Size() const = 0;
    // Grows by `count` null slots; returns the index of the first new slot.
    virtual u32 Grow(u32 count) = 0;
    // Sets `count` slots starting at `first` to null (drops the references to module functions).
    virtual void Clear(u32 first, u32 count) = 0;
};

class TableAllocator {
public:
    explicit TableAllocator(IFunctionTable& table) : m_table(table) {}

    // Returns the first slot of a range of `count` slots aligned to 2^alignmentLog2.
    u32 Allocate(u32 count, u32 alignmentLog2 = 0);
    // Clears the slots and makes the range reusable.
    void Release(u32 first, u32 count);

    usize FreeRangeCount() const { return m_free.size(); }
    const IFunctionTable& Table() const { return m_table; }

private:
    struct Range {
        u32 first;
        u32 count;
    };

    IFunctionTable& m_table;
    std::vector<Range> m_free; // sorted by first, coalesced
};

} // namespace vt
