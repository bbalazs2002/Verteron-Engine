#pragma once

// Bump allocator for short-lived data (per frame, per level). Individual frees are not supported:
// the whole arena is reset at once, so it never fragments.

#include <new>
#include <utility>

#include "core/Base.h"
#include "core/memory/Allocator.h"

namespace vt {

class LinearArena {
public:
    struct Marker {
        void* block = nullptr;
        usize used = 0;
    };

    // Blocks are taken from `parent`; `blockSize` is the default size of a block.
    LinearArena(IAllocator& parent, usize blockSize);
    ~LinearArena();
    VT_NON_MOVABLE(LinearArena);

    [[nodiscard]] void* Allocate(usize size, usize alignment = kDefaultAlignment);

    // Constructs a T in the arena. The arena never runs destructors: the owner of a non-trivial
    // object must destroy it before Reset() (see CommandQueue).
    template <typename T, typename... Args>
    T* New(Args&&... args) {
        void* memory = Allocate(sizeof(T), alignof(T));
        return ::new (memory) T(std::forward<Args>(args)...);
    }

    Marker GetMarker() const;
    // Frees everything allocated after the marker was taken.
    void RewindTo(Marker marker);

    // Frees every allocation. If more than one block was needed, they are merged into a single block
    // of the combined size, so the steady state needs one block and no further allocations.
    void Reset();

    // Returns every block to the parent allocator.
    void Release();

    usize UsedBytes() const;
    usize CapacityBytes() const;

private:
    struct Block {
        Block* previous;
        usize capacity; // usable bytes after the header
        usize used;
        u8* Data() { return reinterpret_cast<u8*>(this) + HeaderSize(); }
        static constexpr usize HeaderSize() { return AlignUp(sizeof(Block), kDefaultAlignment); }
    };

    Block* AllocateBlock(usize capacity);
    void FreeBlock(Block* block);

    IAllocator& m_parent;
    usize m_blockSize;
    Block* m_current = nullptr; // newest block; older blocks are linked through `previous`
};

} // namespace vt
