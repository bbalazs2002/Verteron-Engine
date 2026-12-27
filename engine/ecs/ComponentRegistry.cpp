#include "ecs/ComponentRegistry.h"

#include <iterator>

namespace vt {

ComponentId ComponentRegistry::Add(ComponentInfo&& info) {
    VT_VERIFY(!FindByName(info.name).has_value(), "a component with this name is already registered");
    for (usize i = 0; i < m_infos.size(); ++i) {
        if (!m_infos[i].has_value()) {
            m_infos[i] = std::move(info);
            ++m_count;
            return static_cast<ComponentId>(i);
        }
    }
    VT_VERIFY(m_infos.size() < kMaxComponents, "too many component types");
    m_infos.emplace_back(std::move(info));
    ++m_count;
    return static_cast<ComponentId>(m_infos.size() - 1);
}

const ComponentInfo& ComponentRegistry::Info(ComponentId id) const {
    VT_ASSERT(IsRegistered(id), "unknown component id");
    return *m_infos[id];
}

bool ComponentRegistry::IsRegistered(ComponentId id) const {
    return id < m_infos.size() && m_infos[id].has_value();
}

std::optional<ComponentId> ComponentRegistry::FindByName(std::string_view name) const {
    for (usize i = 0; i < m_infos.size(); ++i) {
        if (m_infos[i].has_value() && m_infos[i]->name == name) {
            return static_cast<ComponentId>(i);
        }
    }
    return std::nullopt;
}

void ComponentRegistry::Unregister(ComponentId id) {
    VT_VERIFY(IsRegistered(id), "unregistering an unknown component");
    for (auto it = m_byTypeKey.begin(); it != m_byTypeKey.end();) {
        it = it->second == id ? m_byTypeKey.erase(it) : std::next(it);
    }
    m_infos[id].reset();
    --m_count;
}

} // namespace vt
