#pragma once

// A move-only std::function replacement that stores the callable inline (never allocates).
// Used for jobs and commands on hot paths.

#include <cstring>
#include <new>
#include <type_traits>
#include <utility>

#include "core/Assert.h"
#include "core/Base.h"

namespace vt {

template <typename Signature, usize Capacity = 64>
class InplaceFunction;

template <typename R, typename... Args, usize Capacity>
class InplaceFunction<R(Args...), Capacity> {
public:
    InplaceFunction() = default;

    template <typename F, typename = std::enable_if_t<!std::is_same_v<std::decay_t<F>, InplaceFunction>>>
    InplaceFunction(F&& f) { // NOLINT(google-explicit-constructor): mirrors std::function
        using Fn = std::decay_t<F>;
        static_assert(sizeof(Fn) <= Capacity, "callable is too large for InplaceFunction; raise Capacity");
        static_assert(alignof(Fn) <= alignof(std::max_align_t), "callable is over-aligned");
        ::new (static_cast<void*>(m_storage)) Fn(std::forward<F>(f));
        m_ops = &OpsFor<Fn>;
    }

    InplaceFunction(InplaceFunction&& other) noexcept { MoveFrom(other); }
    InplaceFunction& operator=(InplaceFunction&& other) noexcept {
        if (this != &other) {
            Reset();
            MoveFrom(other);
        }
        return *this;
    }
    InplaceFunction(const InplaceFunction&) = delete;
    InplaceFunction& operator=(const InplaceFunction&) = delete;

    ~InplaceFunction() { Reset(); }

    R operator()(Args... args) {
        VT_ASSERT(m_ops != nullptr, "calling an empty InplaceFunction");
        return m_ops->invoke(m_storage, std::forward<Args>(args)...);
    }

    explicit operator bool() const { return m_ops != nullptr; }

    void Reset() {
        if (m_ops != nullptr) {
            m_ops->destroy(m_storage);
            m_ops = nullptr;
        }
    }

private:
    struct Ops {
        R (*invoke)(void*, Args&&...);
        void (*move)(void* destination, void* source);
        void (*destroy)(void*);
    };

    template <typename Fn>
    static constexpr Ops OpsFor = {
        [](void* storage, Args&&... args) -> R { return (*static_cast<Fn*>(storage))(std::forward<Args>(args)...); },
        [](void* destination, void* source) {
            ::new (destination) Fn(std::move(*static_cast<Fn*>(source)));
            static_cast<Fn*>(source)->~Fn();
        },
        [](void* storage) { static_cast<Fn*>(storage)->~Fn(); },
    };

    void MoveFrom(InplaceFunction& other) {
        if (other.m_ops != nullptr) {
            other.m_ops->move(m_storage, other.m_storage);
            m_ops = other.m_ops;
            other.m_ops = nullptr;
        }
    }

    alignas(std::max_align_t) unsigned char m_storage[Capacity];
    const Ops* m_ops = nullptr;
};

} // namespace vt
