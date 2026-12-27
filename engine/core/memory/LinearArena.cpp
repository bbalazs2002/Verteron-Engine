#include "core/memory/LinearArena.h"

#include <algorithm>

#include "core/Assert.h"

namespace vt {

LinearArena::LinearArena(IAllocator& parent, usize blockSize) : m_parent(parent), m_blockSize(blockSize) {
    VT_ASSERT(blockSize > 0, "block size must be positive");
}

LinearArena::~LinearArena() {
    Release();
}

LinearArena::Block* LinearArena::AllocateBlock(usize capacity) {
    void* memory = m_parent.Allocate(Block::HeaderSize() + capacity, kDefaultAlignment);
    auto* block = ::new (memory) Block{m_current, capacity, 0};
    return block;
}

void LinearArena::FreeBlock(Block* block) {
    m_parent.Deallocate(block, Block::HeaderSize() + block->capacity, kDefaultAlignment);
}

void* LinearArena::Allocate(usize size, usize alignment) {
    VT_ASSERT(IsPowerOfTwo(alignment), "alignment must be a power of two");
    // Offsets are aligned on the absolute address: block data is only kDefaultAlignment-aligned.
    const auto alignedOffset = [alignment](Block* block) {
        const auto base = reinterpret_cast<uintptr_t>(block->Data());
        return static_cast<usize>(AlignUp(base + block->used, alignment) - base);
    };
    if (m_current != nullptr) {
        const usize offset = alignedOffset(m_current);
        if (offset + size <= m_current->capacity) {
            m_current->used = offset + size;
            return m_current->Data() + offset;
        }
    }
    m_current = AllocateBlock(std::max(m_blockSize, size + alignment));
    const usize offset = alignedOffset(m_current);
    m_current->used = offset + size;
    return m_current->Data() + offset;
}

LinearArena::Marker LinearArena::GetMarker() const {
    return {m_current, m_current != nullptr ? m_current->used : 0};
}

void LinearArena::RewindTo(Marker marker) {
    while (m_current != nullptr && m_current != marker.block) {
        Block* previous = m_current->previous;
        FreeBlock(m_current);
        m_current = previous;
    }
    if (m_current != nullptr) {
        VT_ASSERT(marker.used <= m_current->used, "marker is newer than the arena state");
        m_current->used = marker.used;
    }
}

void LinearArena::Reset() {
    if (m_current == nullptr) {
        return;
    }
    if (m_current->previous == nullptr) {
        m_current->used = 0;
        return;
    }
    usize total = 0;
    for (Block* b = m_current; b != nullptr; b = b->previous) {
        total += b->capacity;
    }
    Release();
    m_current = AllocateBlock(total);
}

void LinearArena::Release() {
    while (m_current != nullptr) {
        Block* previous = m_current->previous;
        FreeBlock(m_current);
        m_current = previous;
    }
}

usize LinearArena::UsedBytes() const {
    usize used = 0;
    for (const Block* b = m_current; b != nullptr; b = b->previous) {
        used += b->used;
    }
    return used;
}

usize LinearArena::CapacityBytes() const {
    usize capacity = 0;
    for (const Block* b = m_current; b != nullptr; b = b->previous) {
        capacity += b->capacity;
    }
    return capacity;
}

} // namespace vt
