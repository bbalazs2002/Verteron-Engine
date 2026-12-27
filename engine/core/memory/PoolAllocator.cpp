#include "core/memory/PoolAllocator.h"

#include <algorithm>
#include <new>

#include "core/Assert.h"

namespace vt {

PoolAllocator::PoolAllocator(IAllocator& parent, const Config& config)
    : m_parent(parent), m_pageSize(config.pageSize), m_maxEmptyPages(config.maxEmptyPages) {
    VT_VERIFY(IsPowerOfTwo(config.pageSize), "page size must be a power of two");
    VT_VERIFY(IsPowerOfTwo(config.blockAlignment), "block alignment must be a power of two");
    const usize alignment = std::max(config.blockAlignment, alignof(FreeNode));
    m_blockStride = AlignUp(std::max(config.blockSize, sizeof(FreeNode)), alignment);
    m_firstSlotOffset = AlignUp(sizeof(Page), alignment);
    VT_VERIFY(m_firstSlotOffset + m_blockStride <= m_pageSize, "page is too small for one block");
    m_blocksPerPage = (m_pageSize - m_firstSlotOffset) / m_blockStride;
}

PoolAllocator::~PoolAllocator() {
    VT_ASSERT(m_liveBlocks == 0, "pool destroyed while blocks are still allocated");
    for (Page* list : {m_partial, m_full}) {
        while (list != nullptr) {
            Page* next = list->next;
            m_parent.Deallocate(list, m_pageSize, m_pageSize);
            list = next;
        }
    }
}

PoolAllocator::Page* PoolAllocator::PageOf(void* block) const {
    return reinterpret_cast<Page*>(reinterpret_cast<uintptr_t>(block) & ~(static_cast<uintptr_t>(m_pageSize) - 1));
}

u8* PoolAllocator::SlotAt(Page* page, usize index) const {
    return reinterpret_cast<u8*>(page) + m_firstSlotOffset + index * m_blockStride;
}

void PoolAllocator::LinkFront(Page*& list, Page* page) {
    page->previous = nullptr;
    page->next = list;
    if (list != nullptr) {
        list->previous = page;
    }
    list = page;
}

void PoolAllocator::Unlink(Page*& list, Page* page) {
    if (page->previous != nullptr) {
        page->previous->next = page->next;
    } else {
        list = page->next;
    }
    if (page->next != nullptr) {
        page->next->previous = page->previous;
    }
    page->previous = page->next = nullptr;
}

PoolAllocator::Page* PoolAllocator::NewPage() {
    void* memory = m_parent.Allocate(m_pageSize, m_pageSize);
    auto* page = ::new (memory) Page{nullptr, nullptr, nullptr, 0, 0};
    ++m_pageCount;
    ++m_emptyPages;
    LinkFront(m_partial, page);
    return page;
}

void PoolAllocator::ReleasePage(Page* page) {
    Unlink(m_partial, page);
    m_parent.Deallocate(page, m_pageSize, m_pageSize);
    --m_pageCount;
    --m_emptyPages;
}

void* PoolAllocator::Allocate() {
    Page* page = m_partial != nullptr ? m_partial : NewPage();
    if (page->used == 0) {
        --m_emptyPages;
    }
    void* block;
    if (page->freeList != nullptr) {
        block = page->freeList;
        page->freeList = page->freeList->next;
    } else {
        VT_ASSERT(page->neverUsed < m_blocksPerPage, "partial page has no free slot");
        block = SlotAt(page, page->neverUsed++);
    }
    ++page->used;
    ++m_liveBlocks;
    if (page->used == m_blocksPerPage) {
        Unlink(m_partial, page);
        LinkFront(m_full, page);
    }
    return block;
}

void PoolAllocator::Deallocate(void* block) {
    if (block == nullptr) {
        return;
    }
    Page* page = PageOf(block);
    VT_ASSERT(page->used > 0, "double free or foreign block");
    if (page->used == m_blocksPerPage) {
        Unlink(m_full, page);
        LinkFront(m_partial, page);
    }
    auto* node = static_cast<FreeNode*>(block);
    node->next = page->freeList;
    page->freeList = node;
    --page->used;
    --m_liveBlocks;
    if (page->used == 0) {
        ++m_emptyPages;
        if (m_emptyPages > m_maxEmptyPages) {
            ReleasePage(page);
        }
    }
}

void PoolAllocator::Trim() {
    Page* page = m_partial;
    while (page != nullptr) {
        Page* next = page->next;
        if (page->used == 0) {
            ReleasePage(page);
        }
        page = next;
    }
}

double PoolAllocator::Waste() const {
    const usize slots = m_pageCount * m_blocksPerPage;
    return slots == 0 ? 0.0 : 1.0 - static_cast<double>(m_liveBlocks) / static_cast<double>(slots);
}

} // namespace vt
