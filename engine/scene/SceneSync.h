#pragma once

// Keeps a GPU-friendly mirror of the scene nodes (entities with LocalTransform): a dense slot per node,
// per-slot records in the layout of the GPU buffers, the hierarchy flattened into depth levels, and the
// list of slots that changed since the last Sync(). GPU-independent so that it can be unit-tested; the GPU
// side (GpuScene) uploads what Sync() reports.
//
// Change detection uses the ECS column versions at chunk granularity: a chunk whose LocalTransform,
// Parent or MeshRenderer column was written since the previous Sync() is re-read. Sync() advances the
// world version after reading, so writes later in the same frame are seen by the next Sync(). Node creation and
// removal are found by stamping every node per Sync (a pass over entity handles only).

#include <unordered_map>
#include <vector>

#include "core/Base.h"
#include "ecs/World.h"
#include "scene/SceneComponents.h"

namespace vt {

constexpr u32 kNoSlot = 0xFFFFFFFFu;
constexpr u32 kNoMesh = 0xFFFFFFFFu;

// Matches `struct NodeTransform` in engine/shaders/scene/scene_types.wgsl (48 bytes, std430).
struct GpuNodeTransform {
    f32 position[3];
    u32 parent; // slot of the parent, or kNoSlot
    f32 rotation[4]; // quaternion x, y, z, w
    f32 scale[3];
    u32 depth;
};
static_assert(sizeof(GpuNodeTransform) == 48);

constexpr u32 kRenderCastsShadows = 1u << 0;

// Matches `struct NodeRender` (20 bytes).
struct GpuNodeRender {
    u32 mesh; // kNoMesh: transform-only node
    u32 material;
    u32 entityIndex; // for picking
    u32 entityGeneration;
    u32 flags; // kRender* bits
};
static_assert(sizeof(GpuNodeRender) == 20);

struct SceneSyncStats {
    u32 nodes = 0;
    u32 levels = 0;
    u32 changedSlots = 0;
    bool hierarchyChanged = false;
};

class SceneSync {
public:
    explicit SceneSync(World& world);

    // Which Visibility flag hides nodes (they keep their slot, without a mesh). Changing it re-reads every
    // node at the next Sync().
    void SetVisibilityView(VisibilityView view);
    VisibilityView GetVisibilityView() const { return m_view; }

    // Reads the world's changes. Afterwards the accessors describe the new state and ChangedSlots() lists
    // the slots whose records must be uploaded.
    SceneSyncStats Sync();

    u32 SlotCount() const { return static_cast<u32>(m_transforms.size()); } // including free slots
    u32 NodeCount() const { return m_nodeCount; }
    const std::vector<GpuNodeTransform>& Transforms() const { return m_transforms; }
    const std::vector<GpuNodeRender>& Renders() const { return m_renders; }
    const std::vector<u32>& ChangedSlots() const { return m_changed; }
    u32 SlotOf(Entity entity) const;

    // Hierarchy flattened by depth: LevelOrder() lists slots, level L occupies
    // [LevelOffsets()[L], LevelOffsets()[L + 1]). Only rebuilt when HierarchyChanged().
    const std::vector<u32>& LevelOrder() const { return m_levelOrder; }
    const std::vector<u32>& LevelOffsets() const { return m_levelOffsets; }
    bool HierarchyChanged() const { return m_hierarchyChanged; }

    // Slots whose MeshRenderer exists, for drawing. RenderablesChanged() is also set when a renderer's mesh
    // changed (draw batches depend on it).
    const std::vector<u32>& RenderableSlots() const { return m_renderable; }
    bool RenderablesChanged() const { return m_renderablesChanged; }

private:
    struct Node {
        u32 slot;
        u32 stamp;
        Entity parent;
    };

    u32 AcquireSlot();
    void ReleaseSlot(u32 slot);
    void MarkChanged(u32 slot);
    void RebuildHierarchy();

    World& m_world;
    std::unordered_map<Entity, Node> m_nodes;
    std::vector<Entity> m_slotEntity; // null for free slots
    std::vector<GpuNodeTransform> m_transforms;
    std::vector<GpuNodeRender> m_renders;
    std::vector<u32> m_freeSlots;
    std::vector<u32> m_changed;
    std::vector<u8> m_changedFlag;
    std::vector<u32> m_levelOrder;
    std::vector<u32> m_levelOffsets;
    std::vector<u32> m_renderable;
    u32 m_nodeCount = 0;
    u32 m_stamp = 0;
    u32 m_syncedVersion = 0;
    bool m_firstSync = true;
    bool m_readAll = false; // the visibility view changed: re-read every node
    VisibilityView m_view = VisibilityView::Game;
    bool m_hierarchyChanged = false;
    bool m_renderablesChanged = false;
};

} // namespace vt
