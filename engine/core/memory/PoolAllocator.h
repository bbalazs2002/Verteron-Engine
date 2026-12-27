#pragma once

// Fixed-size block allocator. Blocks live in power-of-two aligned pages; a freed block always goes
// back to its own page, so a page that becomes empty can be returned to the parent allocator.
// This keeps long-running programs free of both leaks and pool hoarding.
// Not thread-safe: use one pool per owner (e.g. per ECS world).

#include "core/Base.h"
#include "core/memory/Allocator.h"

namespace vt {

class PoolAllocator {
public:
    struct Config {
        usize blockSize = 64;
        usize blockAlignment = kDefaultAlignment;
        usize pageSize = 64 * 1024; // power of two; pages are aligned to this value
        usize maxEmptyPages = 1;    // empty pages kept for reuse; the rest are released at once
    };

    PoolAllocator(IAllocator& parent, const Config& config);
    ~PoolAllocator();
    VT_NON_MOVABLE(PoolAllocator);

    [[nodiscard]] void* Allocate();
    void Deallocate(void* block);

    // Releases every empty page (including the ones kept for reuse).
    void Trim();

    usize BlockSize() const { return m_blockStride; }
    usize BlocksPerPage() const { return m_blocksPerPage; }
    usize PageCount() const { return m_pageCount; }
    usize PageSize() const { return m_pageSize; }
    usize LiveBlocks() const { return m_liveBlocks; }

    // Fraction of reserved block slots that are unused (0 = no waste); a fragmentation metric.
    double Waste() const;

private:
    struct FreeNode {
        FreeNode* next;
    };
    struct Page {
        Page* previous;
        Page* next;
        FreeNode* freeList;
        usize used;
        usize neverUsed; // index of the first slot that was never handed out (lazy initialization)
    };

    Page* PageOf(void* block) const;
    u8* SlotAt(Page* page, usize index) const;
    void LinkFront(Page*& list, Page* page);
    void Unlink(Page*& list, Page* page);
    Page* NewPage();
    void ReleasePage(Page* page);

    IAllocator& m_parent;
    usize m_pageSize;
    usize m_blockStride;
    usize m_firstSlotOffset;
    usize m_blocksPerPage;
    usize m_maxEmptyPages;

    Page* m_partial = nullptr; // pages with at least one free slot (including empty ones)
    Page* m_full = nullptr;
    usize m_pageCount = 0;
    usize m_emptyPages = 0;
    usize m_liveBlocks = 0;
};

} // namespace vt
