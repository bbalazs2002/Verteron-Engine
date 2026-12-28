#include "ecs/EntitySnapshot.h"

#include <algorithm>
#include <cstring>
#include <unordered_set>

namespace vt {

void EntitySnapshot::Capture(const World& world, Entity entity) {
    VT_VERIFY(world.IsAlive(entity), "capturing a dead entity");
    World& mutableWorld = const_cast<World&>(world); // GetRaw(markChanged = false) does not modify
    const ComponentRegistry& registry = mutableWorld.Registry();
    const ComponentMask& mask = world.ComponentsOf(entity);
    EntityEntry entry{static_cast<u32>(m_components.size()), 0};
    for (u32 id = 0; id < kMaxComponents; ++id) {
        if (!mask.test(id)) {
            continue;
        }
        const ComponentInfo& info = registry.Info(static_cast<ComponentId>(id));
        const usize alignment = std::max<usize>(info.alignment, 1);
        const usize offset = (m_data.size() + alignment - 1) / alignment * alignment;
        m_data.resize(offset + info.size);
        std::memcpy(m_data.data() + offset, mutableWorld.GetRaw(entity, static_cast<ComponentId>(id), false), info.size);
        m_components.push_back({static_cast<ComponentId>(id), static_cast<u32>(offset)});
        ++entry.componentCount;
    }
    m_entities.push_back(entity);
    m_entries.push_back(entry);
}

void EntitySnapshot::CaptureAll(const World& world) {
    std::vector<Entity> entities;
    entities.reserve(world.EntityCount());
    world.ForEachEntity([&](Entity e) { entities.push_back(e); });
    m_entities.reserve(m_entities.size() + entities.size());
    m_entries.reserve(m_entries.size() + entities.size());
    for (const Entity e : entities) {
        Capture(world, e);
    }
}

bool EntitySnapshot::Restore(World& world) const {
    bool ok = true;
    for (usize i = 0; i < m_entities.size(); ++i) {
        const Entity entity = m_entities[i];
        if (!world.IsAlive(entity) && !world.Revive(entity)) {
            ok = false; // the index is used by another generation
            continue;
        }
        const EntityEntry& entry = m_entries[i];
        ComponentMask wanted;
        for (u32 c = 0; c < entry.componentCount; ++c) {
            wanted.set(m_components[entry.firstComponent + c].id);
        }
        // Remove components the entity did not have when captured.
        const ComponentMask extra = world.ComponentsOf(entity) & ~wanted;
        for (u32 id = 0; id < kMaxComponents; ++id) {
            if (extra.test(id)) {
                world.RemoveRaw(entity, static_cast<ComponentId>(id));
            }
        }
        for (u32 c = 0; c < entry.componentCount; ++c) {
            const ComponentEntry& component = m_components[entry.firstComponent + c];
            const ComponentInfo& info = world.Registry().Info(component.id);
            void* slot = world.AddRaw(entity, component.id); // marks the column changed
            std::memcpy(slot, m_data.data() + component.offset, info.size);
        }
    }
    return ok;
}

bool EntitySnapshot::RestoreExact(World& world) const {
    std::unordered_set<Entity> keep(m_entities.begin(), m_entities.end());
    std::vector<Entity> remove;
    world.ForEachEntity([&](Entity e) {
        if (!keep.contains(e)) {
            remove.push_back(e);
        }
    });
    for (const Entity e : remove) {
        world.Destroy(e);
    }
    return Restore(world);
}

usize EntitySnapshot::ByteSize() const {
    return m_entities.capacity() * sizeof(Entity) + m_entries.capacity() * sizeof(EntityEntry) +
           m_components.capacity() * sizeof(ComponentEntry) + m_data.capacity();
}

void EntitySnapshot::Clear() {
    m_entities.clear();
    m_entries.clear();
    m_components.clear();
    m_data.clear();
}

} // namespace vt
