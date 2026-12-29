#include "scene/SceneSync.h"

#include <algorithm>

#include "core/Log.h"
#include "scene/SceneComponents.h"

namespace vt {

SceneSync::SceneSync(World& world) : m_world(world) {}

u32 SceneSync::SlotOf(Entity entity) const {
    const auto it = m_nodes.find(entity);
    return it == m_nodes.end() ? kNoSlot : it->second.slot;
}

u32 SceneSync::AcquireSlot() {
    if (!m_freeSlots.empty()) {
        const u32 slot = m_freeSlots.back();
        m_freeSlots.pop_back();
        return slot;
    }
    const u32 slot = static_cast<u32>(m_transforms.size());
    m_transforms.push_back({});
    m_renders.push_back({});
    m_slotEntity.push_back(kNullEntity);
    m_changedFlag.push_back(0);
    return slot;
}

void SceneSync::SetVisibilityView(VisibilityView view) {
    if (view != m_view) {
        m_view = view;
        m_readAll = true;
    }
}

void SceneSync::ReleaseSlot(u32 slot) {
    m_slotEntity[slot] = kNullEntity;
    // A free slot is uploaded as a transform-only root so that stale data never draws.
    m_transforms[slot] = GpuNodeTransform{{0, 0, 0}, kNoSlot, {0, 0, 0, 1}, {0, 0, 0}, 0};
    m_renders[slot] = GpuNodeRender{kNoMesh, 0, 0, 0, 0};
    m_freeSlots.push_back(slot);
    MarkChanged(slot);
}

void SceneSync::MarkChanged(u32 slot) {
    if (m_changedFlag[slot] == 0) {
        m_changedFlag[slot] = 1;
        m_changed.push_back(slot);
    }
}

SceneSyncStats SceneSync::Sync() {
    for (const u32 slot : m_changed) {
        m_changedFlag[slot] = 0;
    }
    m_changed.clear();
    ++m_stamp;
    bool hierarchyDirty = m_firstSync;
    bool renderDirty = m_firstSync;
    const u32 since = m_syncedVersion;
    const bool all = m_firstSync || m_readAll;
    m_readAll = false;

    // Reads one node completely (transform, parent, renderer).
    auto readNode = [&](Entity entity, Node& node, const LocalTransform& local) {
        GpuNodeTransform& t = m_transforms[node.slot];
        t.position[0] = local.position.x;
        t.position[1] = local.position.y;
        t.position[2] = local.position.z;
        t.rotation[0] = local.rotation.x;
        t.rotation[1] = local.rotation.y;
        t.rotation[2] = local.rotation.z;
        t.rotation[3] = local.rotation.w;
        t.scale[0] = local.scale.x;
        t.scale[1] = local.scale.y;
        t.scale[2] = local.scale.z;
        const Parent* parent = m_world.GetConst<Parent>(entity);
        const Entity parentEntity = parent != nullptr ? parent->entity : kNullEntity;
        if (parentEntity != node.parent) {
            node.parent = parentEntity;
            hierarchyDirty = true;
        }
        GpuNodeRender& r = m_renders[node.slot];
        const MeshRenderer* renderer = m_world.GetConst<MeshRenderer>(entity);
        if (IsHidden(m_world.GetConst<Visibility>(entity), m_view)) {
            renderer = nullptr; // hidden: a transform-only node
        }
        const u32 mesh = renderer != nullptr ? renderer->mesh : kNoMesh;
        if (mesh != r.mesh) { // presence or primitive changed: draw batches must be rebuilt
            renderDirty = true;
        }
        const u32 flags = renderer != nullptr && renderer->castShadows ? kRenderCastsShadows : 0u;
        r = GpuNodeRender{mesh, renderer != nullptr ? renderer->material : 0, entity.index, entity.generation, flags};
        MarkChanged(node.slot);
    };

    m_world.Select<const LocalTransform>().EachChunk(
        [&](const Entity* entities, u32 count, const std::array<u32, 1>& versions, const LocalTransform* locals) {
            const bool chunkChanged = all || versions[0] > since;
            for (u32 row = 0; row < count; ++row) {
                const Entity entity = entities[row];
                auto [it, inserted] = m_nodes.try_emplace(entity, Node{kNoSlot, 0, kNullEntity});
                Node& node = it->second;
                node.stamp = m_stamp;
                if (inserted) {
                    node.slot = AcquireSlot();
                    m_slotEntity[node.slot] = entity;
                    m_renders[node.slot].mesh = kNoMesh;
                    ++m_nodeCount;
                    hierarchyDirty = true;
                }
                if (inserted || chunkChanged) {
                    readNode(entity, node, locals[row]);
                }
            }
        });

    // Parent or renderer edited in place (no LocalTransform write, no archetype move).
    if (!all) {
        m_world.Select<const LocalTransform, const Parent>().EachChunk(
            [&](const Entity* entities, u32 count, const std::array<u32, 2>& versions, const LocalTransform* locals,
                const Parent*) {
                if (versions[1] > since && versions[0] <= since) {
                    for (u32 row = 0; row < count; ++row) {
                        readNode(entities[row], m_nodes.at(entities[row]), locals[row]);
                    }
                }
            });
        m_world.Select<const LocalTransform, const MeshRenderer>().EachChunk(
            [&](const Entity* entities, u32 count, const std::array<u32, 2>& versions, const LocalTransform* locals,
                const MeshRenderer*) {
                if (versions[1] > since && versions[0] <= since) {
                    for (u32 row = 0; row < count; ++row) {
                        readNode(entities[row], m_nodes.at(entities[row]), locals[row]);
                    }
                }
            });
        m_world.Select<const LocalTransform, const Visibility>().EachChunk(
            [&](const Entity* entities, u32 count, const std::array<u32, 2>& versions, const LocalTransform* locals,
                const Visibility*) {
                if (versions[1] > since && versions[0] <= since) {
                    for (u32 row = 0; row < count; ++row) {
                        readNode(entities[row], m_nodes.at(entities[row]), locals[row]);
                    }
                }
            });
    }

    // Nodes that disappeared (entity destroyed or LocalTransform removed).
    for (auto it = m_nodes.begin(); it != m_nodes.end();) {
        if (it->second.stamp != m_stamp) {
            if (m_renders[it->second.slot].mesh != kNoMesh) {
                renderDirty = true;
            }
            ReleaseSlot(it->second.slot);
            --m_nodeCount;
            hierarchyDirty = true;
            it = m_nodes.erase(it);
        } else {
            ++it;
        }
    }

    m_hierarchyChanged = hierarchyDirty;
    if (hierarchyDirty) {
        RebuildHierarchy();
    }
    m_renderablesChanged = renderDirty;
    if (renderDirty) {
        m_renderable.clear();
        for (u32 slot = 0; slot < m_renders.size(); ++slot) {
            if (!m_slotEntity[slot].IsNull() && m_renders[slot].mesh != kNoMesh) {
                m_renderable.push_back(slot);
            }
        }
    }

    // Writes made after this point (later in the same frame) must count as newer than this read.
    m_syncedVersion = m_world.Version();
    m_world.AdvanceVersion();
    m_firstSync = false;
    return SceneSyncStats{m_nodeCount, static_cast<u32>(m_levelOffsets.empty() ? 0 : m_levelOffsets.size() - 1),
                          static_cast<u32>(m_changed.size()), hierarchyDirty};
}

void SceneSync::RebuildHierarchy() {
    const u32 slots = SlotCount();
    constexpr u32 kUnknown = 0xFFFFFFFFu;
    constexpr u32 kVisiting = 0xFFFFFFFEu;
    std::vector<u32> parentSlot(slots, kNoSlot);
    std::vector<u32> depth(slots, kUnknown);
    for (const auto& [entity, node] : m_nodes) {
        parentSlot[node.slot] = node.parent.IsNull() ? kNoSlot : SlotOf(node.parent);
    }

    std::vector<u32> path;
    u32 maxDepth = 0;
    for (u32 start = 0; start < slots; ++start) {
        if (m_slotEntity[start].IsNull() || depth[start] != kUnknown) {
            continue;
        }
        // Walk up to a root or a node of known depth, then assign depths on the way back down.
        u32 slot = kNoSlot;
        while (true) {
            path.clear();
            slot = start;
            while (slot != kNoSlot && depth[slot] == kUnknown) {
                depth[slot] = kVisiting;
                path.push_back(slot);
                slot = parentSlot[slot];
            }
            if (slot == kNoSlot || depth[slot] != kVisiting) {
                break;
            }
            // Parent cycle through `slot`: make it a root and walk again.
            const Entity entity = m_slotEntity[slot];
            VT_LOG_WARN("scene: parent cycle through entity {}:{}; it is treated as a root", entity.index,
                        entity.generation);
            parentSlot[slot] = kNoSlot;
            for (const u32 visited : path) {
                depth[visited] = kUnknown;
            }
        }
        u32 next = slot == kNoSlot ? 0 : depth[slot] + 1;
        for (auto it = path.rbegin(); it != path.rend(); ++it, ++next) {
            depth[*it] = next;
            maxDepth = std::max(maxDepth, next);
        }
    }

    m_levelOffsets.assign(maxDepth + 2, 0);
    for (u32 slot = 0; slot < slots; ++slot) {
        if (!m_slotEntity[slot].IsNull()) {
            ++m_levelOffsets[depth[slot] + 1];
        }
    }
    for (u32 level = 1; level < m_levelOffsets.size(); ++level) {
        m_levelOffsets[level] += m_levelOffsets[level - 1];
    }
    m_levelOrder.assign(m_nodeCount, 0);
    std::vector<u32> cursor(m_levelOffsets.begin(), m_levelOffsets.end() - 1);
    for (u32 slot = 0; slot < slots; ++slot) {
        if (m_slotEntity[slot].IsNull()) {
            continue;
        }
        m_levelOrder[cursor[depth[slot]]++] = slot;
        GpuNodeTransform& t = m_transforms[slot];
        if (t.parent != parentSlot[slot] || t.depth != depth[slot]) {
            t.parent = parentSlot[slot];
            t.depth = depth[slot];
            MarkChanged(slot);
        }
    }
    if (m_nodeCount == 0) {
        m_levelOffsets.clear();
    }
}

} // namespace vt
