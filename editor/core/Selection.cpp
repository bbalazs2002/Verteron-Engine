#include "core/Selection.h"

#include <algorithm>

namespace vt::editor {

void Selection::Set(Entity entity) {
    m_entities.clear();
    if (!entity.IsNull()) {
        m_entities.push_back(entity);
    }
    ++m_revision;
}

void Selection::Set(std::span<const Entity> entities) {
    m_entities.clear();
    for (const Entity e : entities) {
        if (!e.IsNull() && !Contains(e)) {
            m_entities.push_back(e);
        }
    }
    ++m_revision;
}

void Selection::Add(Entity entity) {
    if (entity.IsNull()) {
        return;
    }
    std::erase(m_entities, entity);
    m_entities.push_back(entity);
    ++m_revision;
}

void Selection::Remove(Entity entity) {
    if (std::erase(m_entities, entity) > 0) {
        ++m_revision;
    }
}

void Selection::Toggle(Entity entity) {
    if (Contains(entity)) {
        Remove(entity);
    } else {
        Add(entity);
    }
}

void Selection::Clear() {
    if (!m_entities.empty()) {
        m_entities.clear();
        ++m_revision;
    }
}

bool Selection::Contains(Entity entity) const {
    return std::find(m_entities.begin(), m_entities.end(), entity) != m_entities.end();
}

bool Selection::Prune(const World& world) {
    const usize removed = std::erase_if(m_entities, [&](Entity e) { return !world.IsAlive(e); });
    if (removed > 0) {
        ++m_revision;
    }
    return removed > 0;
}

} // namespace vt::editor
