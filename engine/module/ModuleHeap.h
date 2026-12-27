#pragma once

// General-purpose heap (malloc/free semantics) that owns every allocation of one user module.
//
// The module's malloc/free/operator new/delete are bound to its ModuleHeap, so the module may allocate
// and free freely while it runs, and unloading releases everything it still holds in one step - even
// memory the user code leaked. All memory comes from the parent allocator in 64 KB-aligned pages:
// - small requests (<= 2 KB) use segregated size classes; each page serves one class and is returned to
//   the parent as soon as it becomes empty (beyond one cached page per class);
// - larger requests get a dedicated 64 KB-aligned block.
// Every block header sits at the start of its 64 KB-aligned region, so Free() finds it with a mask.
//
// Thread-safe (module systems may run on job workers).

#include <array>
#include <mutex>

#include "core/Base.h"
#include "core/memory/Allocator.h"

namespace vt {

struct ModuleHeapStats {
    usize reservedBytes = 0;    // bytes taken from the parent (pages + large blocks)
    usize requestedBytes = 0;   // bytes currently handed out to the module (rounded to size classes)
    usize liveAllocations = 0;
    usize smallPages = 0;
    usize largeBlocks = 0;
    usize peakReservedBytes = 0;

    // Fraction of reserved memory not used by live allocations (0 = none); a fragmentation metric.
    double Waste() const {
        return reservedBytes == 0 ? 0.0
                                  : 1.0 - static_cast<double>(requestedBytes) / static_cast<double>(reservedBytes);
    }
};

class ModuleHeap {
public:
    static constexpr usize kRegionAlignment = 64 * 1024;
    static constexpr usize kMaxSmallSize = 2048;
    static constexpr usize kMaxAlignment = 4096;

    explicit ModuleHeap(IAllocator& parent);
    ~ModuleHeap(); // releases everything (same as ReleaseAll)
    VT_NON_MOVABLE(ModuleHeap);

    // malloc-like: returns nullptr for size 0 or on failure. alignment: power of two <= kMaxAlignment.
    [[nodiscard]] void* Allocate(usize size, usize alignment = 16);
    // free-like: accepts nullptr; the pointer must come from this heap.
    void Free(void* pointer);
    // realloc-like.
    [[nodiscard]] void* Reallocate(void* pointer, usize size);
    usize UsableSize(const void* pointer) const;
    bool Owns(const void* pointer) const;

    // Releases every page and block at once, whatever the module still holds.
    void ReleaseAll();

    ModuleHeapStats Stats() const;

private:
    static constexpr usize kClassCount = 8; // 16, 32, ..., 2048
    static constexpr u32 kSmallMagic = 0x534D4C4Bu; // "SMLK"
    static constexpr u32 kLargeMagic = 0x4C524745u; // "LRGE"

    struct FreeNode {
        FreeNode* next;
    };
    struct RegionHeader {
        u32 magic;
        u32 sizeClass; // small: class index; large: unused
        RegionHeader* previous;
        RegionHeader* next;
        usize regionSize;   // bytes taken from the parent
        usize payloadSize;  // large: requested size; small: block size
        usize used;         // small: live blocks
        usize capacity;     // small: blocks per page
        usize neverUsed;    // small: first never-handed-out slot
        usize firstOffset;  // small: offset of slot 0; large: offset of the payload
        FreeNode* freeList; // small only
    };

    static usize ClassIndex(usize size);
    static usize ClassSize(usize index) { return usize{16} << index; }
    static RegionHeader* HeaderOf(const void* pointer);

    void* AllocateSmall(usize classIndex);
    void* AllocateLarge(usize size, usize alignment);
    RegionHeader* NewRegion(usize regionSize);
    void ReleaseRegion(RegionHeader* region);
    void Link(RegionHeader*& list, RegionHeader* region);
    void Unlink(RegionHeader*& list, RegionHeader* region);
    void FreeLocked(void* pointer);

    IAllocator& m_parent;
    mutable std::mutex m_mutex;
    std::array<RegionHeader*, kClassCount> m_partial{}; // pages of the class with a free slot
    std::array<RegionHeader*, kClassCount> m_full{};
    std::array<RegionHeader*, kClassCount> m_cachedEmpty{}; // at most one empty page per class
    RegionHeader* m_large = nullptr;
    ModuleHeapStats m_stats;
};

} // namespace vt
