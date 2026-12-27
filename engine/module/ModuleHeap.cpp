#include "module/ModuleHeap.h"

#include <algorithm>
#include <cstring>

#include "core/Assert.h"

namespace vt {

ModuleHeap::ModuleHeap(IAllocator& parent) : m_parent(parent) {}

ModuleHeap::~ModuleHeap() {
    ReleaseAll();
}

usize ModuleHeap::ClassIndex(usize size) {
    usize index = 0;
    while (ClassSize(index) < size) {
        ++index;
    }
    return index;
}

ModuleHeap::RegionHeader* ModuleHeap::HeaderOf(const void* pointer) {
    const auto address = reinterpret_cast<uintptr_t>(pointer);
    return reinterpret_cast<RegionHeader*>(address & ~(uintptr_t{kRegionAlignment} - 1));
}

void ModuleHeap::Link(RegionHeader*& list, RegionHeader* region) {
    region->previous = nullptr;
    region->next = list;
    if (list != nullptr) {
        list->previous = region;
    }
    list = region;
}

void ModuleHeap::Unlink(RegionHeader*& list, RegionHeader* region) {
    if (region->previous != nullptr) {
        region->previous->next = region->next;
    } else {
        list = region->next;
    }
    if (region->next != nullptr) {
        region->next->previous = region->previous;
    }
    region->previous = nullptr;
    region->next = nullptr;
}

ModuleHeap::RegionHeader* ModuleHeap::NewRegion(usize regionSize) {
    void* memory = m_parent.Allocate(regionSize, kRegionAlignment);
    if (memory == nullptr) {
        return nullptr;
    }
    auto* region = new (memory) RegionHeader{};
    region->regionSize = regionSize;
    m_stats.reservedBytes += regionSize;
    m_stats.peakReservedBytes = std::max(m_stats.peakReservedBytes, m_stats.reservedBytes);
    return region;
}

void ModuleHeap::ReleaseRegion(RegionHeader* region) {
    m_stats.reservedBytes -= region->regionSize;
    const usize size = region->regionSize;
    region->magic = 0;
    m_parent.Deallocate(region, size, kRegionAlignment);
}

void* ModuleHeap::AllocateSmall(usize classIndex) {
    RegionHeader* page = m_partial[classIndex];
    if (page == nullptr) {
        page = m_cachedEmpty[classIndex];
        if (page != nullptr) {
            m_cachedEmpty[classIndex] = nullptr;
        } else {
            page = NewRegion(kRegionAlignment);
            if (page == nullptr) {
                return nullptr;
            }
            const usize blockSize = ClassSize(classIndex);
            page->magic = kSmallMagic;
            page->sizeClass = static_cast<u32>(classIndex);
            page->payloadSize = blockSize;
            page->firstOffset = AlignUp(sizeof(RegionHeader), blockSize); // natural alignment per class
            page->capacity = (kRegionAlignment - page->firstOffset) / blockSize;
            ++m_stats.smallPages;
        }
        Link(m_partial[classIndex], page);
    }

    void* block = nullptr;
    if (page->freeList != nullptr) {
        block = page->freeList;
        page->freeList = page->freeList->next;
    } else {
        block = reinterpret_cast<u8*>(page) + page->firstOffset + page->neverUsed * page->payloadSize;
        ++page->neverUsed;
    }
    ++page->used;
    if (page->used == page->capacity) {
        Unlink(m_partial[classIndex], page);
        Link(m_full[classIndex], page);
    }
    m_stats.requestedBytes += page->payloadSize;
    ++m_stats.liveAllocations;
    return block;
}

void* ModuleHeap::AllocateLarge(usize size, usize alignment) {
    const usize payloadOffset = AlignUp(sizeof(RegionHeader), std::max<usize>(alignment, 64));
    const usize regionSize = AlignUp(payloadOffset + size, 4096);
    RegionHeader* region = NewRegion(regionSize);
    if (region == nullptr) {
        return nullptr;
    }
    region->magic = kLargeMagic;
    region->payloadSize = size;
    region->firstOffset = payloadOffset;
    Link(m_large, region);
    ++m_stats.largeBlocks;
    m_stats.requestedBytes += size;
    ++m_stats.liveAllocations;
    return reinterpret_cast<u8*>(region) + payloadOffset;
}

void* ModuleHeap::Allocate(usize size, usize alignment) {
    if (size == 0 || !IsPowerOfTwo(alignment) || alignment > kMaxAlignment) {
        return nullptr;
    }
    std::lock_guard lock(m_mutex);
    const usize effective = std::max(size, alignment); // size classes are naturally aligned
    if (effective <= kMaxSmallSize) {
        return AllocateSmall(ClassIndex(effective));
    }
    return AllocateLarge(size, alignment);
}

void ModuleHeap::FreeLocked(void* pointer) {
    RegionHeader* region = HeaderOf(pointer);
    if (region->magic == kLargeMagic) {
        VT_ASSERT(reinterpret_cast<u8*>(region) + region->firstOffset == pointer, "invalid pointer passed to free");
        m_stats.requestedBytes -= region->payloadSize;
        --m_stats.liveAllocations;
        --m_stats.largeBlocks;
        Unlink(m_large, region);
        ReleaseRegion(region);
        return;
    }
    VT_VERIFY(region->magic == kSmallMagic, "free of a pointer that does not belong to the module heap");
    const usize classIndex = region->sizeClass;
    if (region->used == region->capacity) {
        Unlink(m_full[classIndex], region);
        Link(m_partial[classIndex], region);
    }
    auto* node = static_cast<FreeNode*>(pointer);
    node->next = region->freeList;
    region->freeList = node;
    --region->used;
    m_stats.requestedBytes -= region->payloadSize;
    --m_stats.liveAllocations;

    if (region->used == 0) {
        Unlink(m_partial[classIndex], region);
        region->freeList = nullptr;
        region->neverUsed = 0;
        if (m_cachedEmpty[classIndex] == nullptr) {
            m_cachedEmpty[classIndex] = region;
        } else {
            --m_stats.smallPages;
            ReleaseRegion(region);
        }
    }
}

void ModuleHeap::Free(void* pointer) {
    if (pointer == nullptr) {
        return;
    }
    std::lock_guard lock(m_mutex);
    FreeLocked(pointer);
}

usize ModuleHeap::UsableSize(const void* pointer) const {
    if (pointer == nullptr) {
        return 0;
    }
    const RegionHeader* region = HeaderOf(pointer);
    return region->payloadSize;
}

bool ModuleHeap::Owns(const void* pointer) const {
    if (pointer == nullptr) {
        return false;
    }
    std::lock_guard lock(m_mutex);
    const RegionHeader* target = HeaderOf(pointer);
    auto contains = [target](const RegionHeader* list) {
        for (; list != nullptr; list = list->next) {
            if (list == target) {
                return true;
            }
        }
        return false;
    };
    for (usize i = 0; i < kClassCount; ++i) {
        if (contains(m_partial[i]) || contains(m_full[i])) {
            return true;
        }
    }
    return contains(m_large);
}

void* ModuleHeap::Reallocate(void* pointer, usize size) {
    if (pointer == nullptr) {
        return Allocate(size);
    }
    if (size == 0) {
        Free(pointer);
        return nullptr;
    }
    const usize oldSize = UsableSize(pointer);
    if (size <= oldSize && (oldSize <= kMaxSmallSize || size > kMaxSmallSize)) {
        return pointer;
    }
    void* replacement = Allocate(size);
    if (replacement != nullptr) {
        std::memcpy(replacement, pointer, std::min(oldSize, size));
        Free(pointer);
    }
    return replacement;
}

void ModuleHeap::ReleaseAll() {
    std::lock_guard lock(m_mutex);
    auto releaseList = [this](RegionHeader*& list) {
        while (list != nullptr) {
            RegionHeader* next = list->next;
            ReleaseRegion(list);
            list = next;
        }
    };
    for (usize i = 0; i < kClassCount; ++i) {
        releaseList(m_partial[i]);
        releaseList(m_full[i]);
        if (m_cachedEmpty[i] != nullptr) {
            ReleaseRegion(m_cachedEmpty[i]);
            m_cachedEmpty[i] = nullptr;
        }
    }
    releaseList(m_large);
    const usize peak = m_stats.peakReservedBytes;
    m_stats = ModuleHeapStats{};
    m_stats.peakReservedBytes = peak;
}

ModuleHeapStats ModuleHeap::Stats() const {
    std::lock_guard lock(m_mutex);
    return m_stats;
}

} // namespace vt
