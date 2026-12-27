#pragma once

// Generational handles: a cheap, copyable reference to a pooled object that detects use after free.
// Engine objects are referenced through handles instead of raw or shared pointers, which keeps them
// relocatable (needed for compaction) and avoids atomic reference counting on hot paths.

#include <functional>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

#include "core/Assert.h"
#include "core/Base.h"

namespace vt {

template <typename Tag>
struct Handle {
    u32 index = 0;
    u32 generation = 0; // 0 is never a valid generation, so a default handle is null

    constexpr bool IsNull() const { return generation == 0; }
    constexpr explicit operator bool() const { return !IsNull(); }
    friend constexpr bool operator==(Handle a, Handle b) = default;
};

// Stores T values addressed by Handle<Tag>. Slots live in fixed-size pages that never move, so any
// T is supported and pointers returned by Get() stay valid until the object is destroyed.
// Freed slots are reused (the generation is bumped); Clear() or the destructor releases all pages.
template <typename T, typename Tag = T>
class HandlePool {
public:
    using HandleType = Handle<Tag>;

    HandlePool() = default;
    ~HandlePool() { Clear(); }
    VT_NON_COPYABLE(HandlePool);

    template <typename... Args>
    HandleType Create(Args&&... args) {
        u32 index;
        if (m_freeHead != kNoFree) {
            index = m_freeHead;
            m_freeHead = SlotAt(index).nextFree;
        } else {
            index = m_slotCount++;
            if ((index >> kPageShift) >= m_pages.size()) {
                m_pages.push_back(std::make_unique<Slot[]>(kPageSlots));
            }
        }
        Slot& slot = SlotAt(index);
        ::new (static_cast<void*>(slot.storage)) T(std::forward<Args>(args)...);
        slot.alive = true;
        ++m_liveCount;
        return {index, slot.generation};
    }

    void Destroy(HandleType handle) {
        VT_ASSERT(IsValid(handle), "destroying an invalid handle");
        Slot& slot = SlotAt(handle.index);
        slot.Get()->~T();
        slot.alive = false;
        slot.generation = NextGeneration(slot.generation);
        slot.nextFree = m_freeHead;
        m_freeHead = handle.index;
        --m_liveCount;
    }

    bool IsValid(HandleType handle) const {
        if (handle.IsNull() || handle.index >= m_slotCount) {
            return false;
        }
        const Slot& slot = SlotAt(handle.index);
        return slot.alive && slot.generation == handle.generation;
    }

    T* Get(HandleType handle) { return IsValid(handle) ? SlotAt(handle.index).Get() : nullptr; }
    const T* Get(HandleType handle) const { return IsValid(handle) ? SlotAt(handle.index).Get() : nullptr; }

    template <typename Fn>
    void ForEach(Fn&& fn) {
        for (u32 i = 0; i < m_slotCount; ++i) {
            Slot& slot = SlotAt(i);
            if (slot.alive) {
                fn(HandleType{i, slot.generation}, *slot.Get());
            }
        }
    }

    template <typename Fn>
    void ForEach(Fn&& fn) const {
        for (u32 i = 0; i < m_slotCount; ++i) {
            const Slot& slot = SlotAt(i);
            if (slot.alive) {
                fn(HandleType{i, slot.generation}, *slot.Get());
            }
        }
    }

    usize Size() const { return m_liveCount; }

    // Destroys every live object and releases all pages.
    void Clear() {
        for (u32 i = 0; i < m_slotCount; ++i) {
            Slot& slot = SlotAt(i);
            if (slot.alive) {
                slot.Get()->~T();
            }
        }
        std::vector<std::unique_ptr<Slot[]>>().swap(m_pages);
        m_slotCount = 0;
        m_freeHead = kNoFree;
        m_liveCount = 0;
    }

private:
    static constexpr u32 kNoFree = 0xFFFFFFFFu;
    static constexpr u32 kPageShift = 8;
    static constexpr u32 kPageSlots = 1u << kPageShift;

    static u32 NextGeneration(u32 generation) { return generation == 0xFFFFFFFFu ? 1u : generation + 1u; }

    struct Slot {
        alignas(T) unsigned char storage[sizeof(T)];
        u32 generation = 1;
        u32 nextFree = kNoFree;
        bool alive = false;
        T* Get() { return std::launder(reinterpret_cast<T*>(storage)); }
        const T* Get() const { return std::launder(reinterpret_cast<const T*>(storage)); }
    };

    Slot& SlotAt(u32 index) { return m_pages[index >> kPageShift][index & (kPageSlots - 1)]; }
    const Slot& SlotAt(u32 index) const { return m_pages[index >> kPageShift][index & (kPageSlots - 1)]; }

    std::vector<std::unique_ptr<Slot[]>> m_pages;
    u32 m_slotCount = 0;
    u32 m_freeHead = kNoFree;
    usize m_liveCount = 0;
};

} // namespace vt

template <typename Tag>
struct std::hash<vt::Handle<Tag>> {
    std::size_t operator()(vt::Handle<Tag> h) const noexcept {
        return std::hash<vt::u64>{}((static_cast<vt::u64>(h.generation) << 32) | h.index);
    }
};
