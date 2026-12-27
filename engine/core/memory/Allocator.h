#pragma once

// Allocator interface and the general-purpose tracked heap allocator.

#include <new>

#include "core/Base.h"
#include "core/memory/MemoryTracker.h"

namespace vt {

constexpr usize kDefaultAlignment = alignof(std::max_align_t);

constexpr bool IsPowerOfTwo(usize value) {
    return value != 0 && (value & (value - 1)) == 0;
}

constexpr usize AlignUp(usize value, usize alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

// Every allocator frees exactly what it allocated; the caller passes back the same size and alignment.
class IAllocator {
public:
    virtual ~IAllocator() = default;
    [[nodiscard]] virtual void* Allocate(usize size, usize alignment = kDefaultAlignment) = 0;
    virtual void Deallocate(void* pointer, usize size, usize alignment = kDefaultAlignment) = 0;
};

// Thread-safe heap allocator that reports every allocation to the MemoryTracker under its tag.
class HeapAllocator final : public IAllocator {
public:
    explicit HeapAllocator(MemoryTag tag) : m_tag(tag) {}

    [[nodiscard]] void* Allocate(usize size, usize alignment = kDefaultAlignment) override;
    void Deallocate(void* pointer, usize size, usize alignment = kDefaultAlignment) override;

    MemoryTag Tag() const { return m_tag; }

private:
    MemoryTag m_tag;
};

// Process-wide heap allocators, one per tag.
HeapAllocator& HeapFor(MemoryTag tag);

} // namespace vt
