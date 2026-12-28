#pragma once

// The editor selection: an ordered set of entities; the last selected one is the primary (gizmo, Details).

#include <span>
#include <vector>

#include "ecs/World.h"

namespace vt::editor {

class Selection {
public:
    void Set(Entity entity);           // replaces the selection (null clears it)
    void Set(std::span<const Entity> entities);
    void Add(Entity entity);           // appends (or moves to the end: becomes primary)
    void Remove(Entity entity);
    void Toggle(Entity entity);
    void Clear();

    bool Contains(Entity entity) const;
    bool Empty() const { return m_entities.empty(); }
    usize Count() const { return m_entities.size(); }
    Entity Primary() const { return m_entities.empty() ? kNullEntity : m_entities.back(); }
    std::span<const Entity> Entities() const { return m_entities; }

    // Drops entities that are no longer alive. Returns true if anything was removed.
    bool Prune(const World& world);
    // Incremented on every change (panels and the viewport outline compare it).
    u64 Revision() const { return m_revision; }

private:
    std::vector<Entity> m_entities;
    u64 m_revision = 0;
};

} // namespace vt::editor
