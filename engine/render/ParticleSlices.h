#pragma once

// Where every particle emitter's particles live in the one GPU particle pool (gpu/ParticleRenderer.h), decided on
// the CPU. An emitter has a slice only while it is drawn: a hidden template, or an emitter that appears late,
// takes no room before. A new emitter (or a new size) gets the best fitting free range (freed ranges merge); it
// is `fresh` until its first simulation, which clears it. When no free range is large enough, the live slices are
// repacked in a row (closing the gaps) and the pool grows only if they do not fit even then; when the slices use
// at most a quarter of the pool, they are repacked into a smaller one. Repacking only plans: TakeRelocation tells
// the renderer once per frame which pool to make and which ranges to copy into it from the old one.

#include <optional>
#include <unordered_map>
#include <vector>

#include "core/Base.h"
#include "core/memory/RangeAllocator.h"

namespace vt {

class ParticleSlices {
public:
    struct Slice {
        u32 first = 0;     // in particles, in the pool after the pending relocation
        u32 capacity = 0;
        bool fresh = true; // not simulated yet (the range may hold another emitter's particles)
    };
    struct Copy {
        u32 from = 0; // in the old pool
        u32 to = 0;   // in the new pool
        u32 count = 0;
    };

    ParticleSlices(u32 minCapacity, u32 maxTotal) : m_minCapacity(minCapacity), m_maxTotal(maxTotal) {}

    // One frame: Begin, Keep for every drawn emitter, DropUnkept, Acquire for every drawn emitter, Trim.
    void Begin() { ++m_frame; }
    void Keep(u64 key, u32 capacity);  // an emitter that keeps its size keeps its slice
    void DropUnkept();                 // frees the slices of the emitters not kept (gone, hidden, resized)
    // The emitter's slice (its own, or a new one); null if the particles of all emitters would pass maxTotal.
    // The pointer stays valid until the slice is dropped; its `first` may change until the frame's Trim.
    Slice* Acquire(u64 key, u32 capacity);
    void Trim(); // a smaller pool when the slices use at most a quarter of it

    // True when the pool must be made anew with Capacity() particles (or released, when it is 0): `copies` gets
    // the ranges to copy from the old pool (fresh slices are not copied). Then the pool is as planned.
    bool TakeRelocation(std::vector<Copy>& copies);
    void MarkSimulated(); // every slice was simulated: none is fresh
    void Clear();         // no slice and no pool

    u32 Capacity() const { return static_cast<u32>(m_ranges.Capacity()); }
    u32 Used() const { return static_cast<u32>(m_ranges.UsedBytes()); }
    usize Count() const { return m_slots.size(); }
    const Slice* Find(u64 key) const;

private:
    struct Slot {
        Slice slice;
        std::optional<u32> placed; // where its particles are in the current GPU pool (none: fresh there)
        u64 frame = 0;
    };
    void Repack(u32 capacity);

    u32 m_minCapacity;
    u32 m_maxTotal;
    RangeAllocator m_ranges; // in particles
    std::unordered_map<u64, Slot> m_slots;
    u64 m_frame = 0;
    bool m_relocate = false;
};

} // namespace vt
