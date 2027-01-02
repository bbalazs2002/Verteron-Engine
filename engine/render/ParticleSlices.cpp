#include "render/ParticleSlices.h"

#include <algorithm>
#include <bit>

#include "core/Assert.h"

namespace vt {

void ParticleSlices::Keep(u64 key, u32 capacity) {
    const auto it = m_slots.find(key);
    if (it != m_slots.end() && it->second.slice.capacity == capacity) {
        it->second.frame = m_frame;
    }
}

void ParticleSlices::DropUnkept() {
    for (auto it = m_slots.begin(); it != m_slots.end();) {
        if (it->second.frame != m_frame) {
            m_ranges.Free(it->second.slice.first, it->second.slice.capacity);
            it = m_slots.erase(it);
        } else {
            ++it;
        }
    }
}

ParticleSlices::Slice* ParticleSlices::Acquire(u64 key, u32 capacity) {
    if (capacity == 0) {
        return nullptr;
    }
    if (const auto it = m_slots.find(key); it != m_slots.end()) {
        it->second.frame = m_frame;
        return &it->second.slice;
    }
    if (u64{Used()} + capacity > m_maxTotal) {
        return nullptr;
    }
    std::optional<u64> first = m_ranges.Allocate(capacity);
    if (!first) {
        // No free range is large enough: close the gaps, and grow only if the particles do not fit even then.
        const u64 needed = u64{Used()} + capacity;
        const u64 size = needed <= m_ranges.Capacity()
                             ? m_ranges.Capacity()
                             : std::max<u64>({m_minCapacity, m_ranges.Capacity() * 2, std::bit_ceil(needed)});
        Repack(static_cast<u32>(std::min<u64>(size, std::max<u64>(m_maxTotal, needed))));
        first = m_ranges.Allocate(capacity);
        VT_VERIFY(first.has_value(), "particle pool allocation failed after repacking");
    }
    Slot& slot = m_slots[key];
    slot.slice = Slice{static_cast<u32>(*first), capacity, true};
    slot.placed.reset();
    slot.frame = m_frame;
    return &slot.slice;
}

void ParticleSlices::Trim() {
    const u64 used = Used();
    if (m_ranges.Capacity() > m_minCapacity && used * 4 <= m_ranges.Capacity()) {
        Repack(static_cast<u32>(std::max<u64>(m_minCapacity, std::bit_ceil(std::max<u64>(used * 2, 1)))));
    }
}

void ParticleSlices::Repack(u32 capacity) {
    RangeAllocator ranges(capacity);
    for (auto& [key, slot] : m_slots) {
        slot.slice.first = static_cast<u32>(*ranges.Allocate(slot.slice.capacity)); // in a row from 0
    }
    m_ranges = std::move(ranges);
    m_relocate = true;
}

bool ParticleSlices::TakeRelocation(std::vector<Copy>& copies) {
    copies.clear();
    bool moved = m_relocate;
    for (const auto& [key, slot] : m_slots) {
        moved |= slot.placed.has_value() && *slot.placed != slot.slice.first;
    }
    if (!moved) {
        return false;
    }
    for (auto& [key, slot] : m_slots) {
        if (slot.placed && !slot.slice.fresh) {
            copies.push_back({*slot.placed, slot.slice.first, slot.slice.capacity});
            slot.placed = slot.slice.first;
        } else {
            slot.placed.reset(); // fresh: cleared by its first simulation wherever it is
        }
    }
    std::sort(copies.begin(), copies.end(), [](const Copy& a, const Copy& b) { return a.to < b.to; });
    m_relocate = false;
    return true;
}

void ParticleSlices::MarkSimulated() {
    for (auto& [key, slot] : m_slots) {
        slot.slice.fresh = false;
        slot.placed = slot.slice.first;
    }
}

void ParticleSlices::Clear() {
    m_slots.clear();
    m_ranges = RangeAllocator();
    m_relocate = true;
}

const ParticleSlices::Slice* ParticleSlices::Find(u64 key) const {
    const auto it = m_slots.find(key);
    return it != m_slots.end() ? &it->second.slice : nullptr;
}

} // namespace vt
