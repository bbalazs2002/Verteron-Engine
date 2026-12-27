#include "core/memory/Allocator.h"

#include <array>
#include <utility>

#include "core/Assert.h"

namespace vt {

void* HeapAllocator::Allocate(usize size, usize alignment) {
    VT_ASSERT(IsPowerOfTwo(alignment), "alignment must be a power of two");
    if (size == 0) {
        return nullptr;
    }
    void* pointer = ::operator new(size, std::align_val_t(alignment));
    MemoryTracker::OnAllocate(m_tag, size);
    return pointer;
}

void HeapAllocator::Deallocate(void* pointer, usize size, usize alignment) {
    if (pointer == nullptr) {
        return;
    }
    ::operator delete(pointer, std::align_val_t(alignment));
    MemoryTracker::OnFree(m_tag, size);
}

HeapAllocator& HeapFor(MemoryTag tag) {
    static std::array<HeapAllocator, static_cast<usize>(MemoryTag::Count)> heaps = [] {
        return [&]<usize... I>(std::index_sequence<I...>) {
            return std::array<HeapAllocator, sizeof...(I)>{HeapAllocator(static_cast<MemoryTag>(I))...};
        }(std::make_index_sequence<static_cast<usize>(MemoryTag::Count)>{});
    }();
    return heaps[static_cast<usize>(tag)];
}

} // namespace vt
