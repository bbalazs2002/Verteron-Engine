#pragma once

// Registry of component types. Components are plain data: trivially copyable, standard layout,
// no virtual functions and no owning pointers (use handles). This keeps chunks memcpy-able, lets the
// GPU scene upload them directly, and guarantees that engine memory never points into a user module.

#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "core/Assert.h"
#include "core/Base.h"
#include "core/reflection/Reflection.h"

namespace vt {

using ComponentId = u16;
constexpr u32 kMaxComponents = 256;

struct ComponentInfo {
    std::string name;
    u32 version = 0;
    u32 size = 0;
    u32 alignment = 0;
    std::vector<FieldInfo> fields;
    void (*construct)(void* destination) = nullptr; // default construction (applies member initializers)
};

template <typename T>
concept ComponentType = std::is_trivially_copyable_v<T> && std::is_standard_layout_v<T> &&
                        !std::is_polymorphic_v<T> && std::is_default_constructible_v<T> && ReflectedComponent<T>;

class ComponentRegistry {
public:
    ComponentRegistry() = default;
    VT_NON_COPYABLE(ComponentRegistry);

    // Registers T (idempotent) and returns its id.
    template <ComponentType T>
    ComponentId Register() {
        static_assert(alignof(T) <= 64, "component alignment above 64 bytes is not supported");
        if (const auto it = m_byTypeKey.find(TypeKey<T>()); it != m_byTypeKey.end()) {
            return it->second;
        }
        ComponentInfo info;
        info.name = std::string(ComponentTraits<T>::Name());
        info.version = ComponentTraits<T>::Version();
        info.size = static_cast<u32>(sizeof(T));
        info.alignment = static_cast<u32>(alignof(T));
        info.fields = ComponentTraits<T>::Fields();
        info.construct = [](void* destination) { ::new (destination) T{}; };
        const ComponentId id = Add(std::move(info));
        m_byTypeKey.emplace(TypeKey<T>(), id);
        return id;
    }

    template <ComponentType T>
    std::optional<ComponentId> TryIdOf() const {
        const auto it = m_byTypeKey.find(TypeKey<T>());
        return it != m_byTypeKey.end() ? std::optional<ComponentId>(it->second) : std::nullopt;
    }

    template <ComponentType T>
    ComponentId IdOf() const {
        const auto id = TryIdOf<T>();
        VT_VERIFY(id.has_value(), "component type is not registered");
        return *id;
    }

    const ComponentInfo& Info(ComponentId id) const;
    bool IsRegistered(ComponentId id) const;
    std::optional<ComponentId> FindByName(std::string_view name) const;

    // Frees the id for reuse. The caller guarantees no world still stores the component
    // (see World::ReleaseEmptyArchetypes); used when a user module is unloaded.
    void Unregister(ComponentId id);

    usize Count() const { return m_count; }

private:
    template <typename T>
    static const void* TypeKey() {
        static constexpr char key = 0;
        return &key;
    }

    ComponentId Add(ComponentInfo&& info);

    std::vector<std::optional<ComponentInfo>> m_infos;
    std::unordered_map<const void*, ComponentId> m_byTypeKey;
    usize m_count = 0;
};

} // namespace vt
