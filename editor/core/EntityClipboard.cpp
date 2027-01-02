#include "core/EntityClipboard.h"

#include <algorithm>
#include <cstring>

#include "scene/Hierarchy.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

usize EntityClipboard::Copy(const World& world, const SceneHierarchy& hierarchy, const std::vector<Entity>& roots) {
    Clear();
    // Reading goes through the mutable API (without marking changes), as World's own const accessors do.
    World& source = const_cast<World&>(world);
    const ComponentRegistry& registry = source.Registry();
    const std::optional<ComponentId> parentId = registry.TryIdOf<Parent>();

    std::vector<Entity> kept;
    for (const Entity root : roots) {
        if (!world.IsAlive(root)) {
            continue;
        }
        const bool covered = std::any_of(roots.begin(), roots.end(), [&](Entity other) {
            return other != root && world.IsAlive(other) && IsSelfOrAncestor(world, other, root);
        });
        if (!covered && std::find(kept.begin(), kept.end(), root) == kept.end()) {
            kept.push_back(root);
        }
    }

    const auto store = [&](Entity entity, i64 parent) {
        StoredEntity stored;
        stored.parent = parent;
        const ComponentMask mask = world.ComponentsOf(entity);
        for (u32 id = 0; id < kMaxComponents; ++id) {
            if (!mask.test(id) || (parentId && id == static_cast<u32>(*parentId))) {
                continue; // the parent link is rebuilt at paste
            }
            const auto component = static_cast<ComponentId>(id);
            const ComponentInfo& info = registry.Info(component);
            const auto* bytes = static_cast<const u8*>(source.GetRaw(entity, component, false));
            stored.components.push_back(StoredComponent{info.name, std::vector<u8>(bytes, bytes + info.size)});
        }
        m_entities.push_back(std::move(stored));
        return static_cast<i64>(m_entities.size() - 1);
    };

    // Roots first (RootCount() of the created entities are the roots), then every subtree below its root.
    for (const Entity root : kept) {
        store(root, -1);
        m_entities.back().world = WorldMatrix(world, root);
    }
    m_roots = kept.size();
    for (usize r = 0; r < kept.size(); ++r) {
        std::vector<std::pair<Entity, i64>> stack{{kept[r], static_cast<i64>(r)}};
        while (!stack.empty()) {
            const auto [entity, index] = stack.back();
            stack.pop_back();
            for (const Entity child : hierarchy.ChildrenOf(entity)) {
                if (world.IsAlive(child)) {
                    stack.emplace_back(child, store(child, index));
                }
            }
        }
    }
    return m_roots;
}

std::vector<Entity> EntityClipboard::Paste(World& world, Entity parent) const {
    std::vector<Entity> created;
    if (m_roots == 0) {
        return created;
    }
    if (!parent.IsNull() && !world.IsAlive(parent)) {
        parent = kNullEntity;
    }
    created.reserve(m_entities.size());
    ComponentRegistry& registry = world.Registry();
    for (const StoredEntity& stored : m_entities) {
        const Entity entity = world.Create();
        created.push_back(entity);
        for (const StoredComponent& component : stored.components) {
            const std::optional<ComponentId> id = registry.FindByName(component.type);
            if (!id || registry.Info(*id).size != component.bytes.size()) {
                continue; // the type is gone or changed since the copy (a game code reload)
            }
            void* slot = world.HasRaw(entity, *id) ? world.GetRaw(entity, *id, true) : world.AddRaw(entity, *id);
            std::memcpy(slot, component.bytes.data(), component.bytes.size());
        }
    }
    for (usize i = 0; i < m_entities.size(); ++i) {
        const StoredEntity& stored = m_entities[i];
        const Entity target = stored.parent < 0 ? parent : created[static_cast<usize>(stored.parent)];
        if (!target.IsNull()) {
            world.Add<Parent>(created[i], Parent{target});
        }
        if (stored.parent < 0 && world.Has<LocalTransform>(created[i])) {
            // The root keeps where it was in the world, whichever parent it gets now.
            *world.Get<LocalTransform>(created[i]) = LocalForWorld(world, target, stored.world);
        }
    }
    return created;
}

void EntityClipboard::Clear() {
    m_entities.clear();
    m_roots = 0;
}

} // namespace vt::editor
