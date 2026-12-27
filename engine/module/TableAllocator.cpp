#include "module/TableAllocator.h"

#include <algorithm>

#include "core/Assert.h"

namespace vt {

u32 TableAllocator::Allocate(u32 count, u32 alignmentLog2) {
    if (count == 0) {
        return 0;
    }
    const u32 alignment = 1u << alignmentLog2;
    for (usize i = 0; i < m_free.size(); ++i) {
        Range& range = m_free[i];
        const u32 first = (range.first + alignment - 1) & ~(alignment - 1);
        const u32 padding = first - range.first;
        if (range.count < padding || range.count - padding < count) {
            continue;
        }
        const Range tail{first + count, range.count - padding - count};
        if (padding > 0) {
            range.count = padding;
            if (tail.count > 0) {
                m_free.insert(m_free.begin() + static_cast<std::ptrdiff_t>(i) + 1, tail);
            }
        } else if (tail.count > 0) {
            range = tail;
        } else {
            m_free.erase(m_free.begin() + static_cast<std::ptrdiff_t>(i));
        }
        return first;
    }

    // No free range fits: grow the table (padding for alignment becomes a free range).
    const u32 size = m_table.Size();
    const u32 first = (size + alignment - 1) & ~(alignment - 1);
    const u32 grown = m_table.Grow(first - size + count);
    VT_VERIFY(grown == size, "function table grew at an unexpected index");
    if (first > size) {
        Release(size, first - size);
    }
    return first;
}

void TableAllocator::Release(u32 first, u32 count) {
    if (count == 0) {
        return;
    }
    m_table.Clear(first, count);
    auto it = std::lower_bound(m_free.begin(), m_free.end(), first,
                               [](const Range& range, u32 value) { return range.first < value; });
    VT_ASSERT(it == m_free.end() || first + count <= it->first, "table range released twice");
    it = m_free.insert(it, Range{first, count});
    // Coalesce with the next and the previous range.
    if (auto next = it + 1; next != m_free.end() && it->first + it->count == next->first) {
        it->count += next->count;
        m_free.erase(next);
    }
    if (it != m_free.begin()) {
        auto previous = it - 1;
        if (previous->first + previous->count == it->first) {
            previous->count += it->count;
            m_free.erase(it);
        }
    }
}

} // namespace vt
