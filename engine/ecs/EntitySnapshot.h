#pragma once

// Raw copies of entities and their components (components are trivially copyable, so a byte copy is
// exact). Used by editor undo (a deleted subtree comes back with the same ids) and by Play mode (the
// world is captured on Play and restored on Stop). Data is stored in three flat arrays, so a snapshot of
// many entities costs a handful of allocations.

#include <span>
#include <vector>

#include "ecs/World.h"

namespace vt {

class EntitySnapshot {
public:
    // Appends `entity` (must be alive) with all its components.
    void Capture(const World& world, Entity entity);
    // Appends every live entity.
    void CaptureAll(const World& world);

    // Recreates or overwrites the captured entities: dead ones are revived with the same id, live ones get
    // exactly the captured component set (others are removed). Returns false if an id is taken by a
    // different entity (another generation is alive at that index); that entity is left untouched.
    bool Restore(World& world) const;
    // Restore() plus: every live entity that is not in the snapshot is destroyed (Play mode Stop).
    bool RestoreExact(World& world) const;

    std::span<const Entity> Entities() const { return m_entities; }
    bool Empty() const { return m_entities.empty(); }
    usize ByteSize() const;
    void Clear();

private:
    struct EntityEntry {
        u32 firstComponent;
        u32 componentCount;
    };
    struct ComponentEntry {
        ComponentId id;
        u32 offset; // into m_data
    };

    std::vector<Entity> m_entities;
    std::vector<EntityEntry> m_entries;
    std::vector<ComponentEntry> m_components;
    std::vector<u8> m_data;
};

} // namespace vt
