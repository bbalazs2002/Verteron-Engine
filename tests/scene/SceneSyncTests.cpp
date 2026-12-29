#include <gtest/gtest.h>

#include <algorithm>

#include "ecs/ComponentRegistry.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSync.h"

namespace vt {
namespace {

class SceneSyncTest : public ::testing::Test {
protected:
    ComponentRegistry registry;
    World world{registry};
    SceneSync sync{world};

    Entity Node(glm::vec3 position, Entity parent = kNullEntity, bool renderable = false) {
        const Entity e = world.Create();
        world.Add(e, LocalTransform{position, glm::quat(1, 0, 0, 0), glm::vec3(1)});
        if (!parent.IsNull()) {
            world.Add(e, Parent{parent});
        }
        if (renderable) {
            world.Add(e, MeshRenderer{3, 4});
        }
        return e;
    }
    // Simulates the end of a frame.
    void NextFrame() { world.AdvanceVersion(); }
    bool Changed(Entity e) const {
        const auto& changed = sync.ChangedSlots();
        return std::find(changed.begin(), changed.end(), sync.SlotOf(e)) != changed.end();
    }
};

TEST_F(SceneSyncTest, FlattensHierarchyIntoLevels) {
    const Entity root = Node({1, 0, 0});
    const Entity child = Node({0, 2, 0}, root, true);
    const Entity grandchild = Node({0, 0, 3}, child, true);
    const Entity otherRoot = Node({5, 0, 0});
    const SceneSyncStats stats = sync.Sync();
    EXPECT_EQ(stats.nodes, 4u);
    EXPECT_EQ(stats.levels, 3u);
    EXPECT_TRUE(stats.hierarchyChanged);
    EXPECT_EQ(sync.ChangedSlots().size(), 4u);
    EXPECT_EQ(sync.LevelOffsets(), (std::vector<u32>{0, 2, 3, 4}));
    const auto& order = sync.LevelOrder();
    EXPECT_EQ(order[2], sync.SlotOf(child));
    EXPECT_EQ(order[3], sync.SlotOf(grandchild));

    const GpuNodeTransform& t = sync.Transforms()[sync.SlotOf(grandchild)];
    EXPECT_EQ(t.parent, sync.SlotOf(child));
    EXPECT_EQ(t.depth, 2u);
    EXPECT_EQ(t.position[2], 3.0f);
    EXPECT_EQ(sync.Transforms()[sync.SlotOf(otherRoot)].parent, kNoSlot);
    EXPECT_EQ(sync.RenderableSlots().size(), 2u);
    EXPECT_EQ(sync.Renders()[sync.SlotOf(child)].mesh, 3u);
    EXPECT_EQ(sync.Renders()[sync.SlotOf(root)].mesh, kNoMesh);
}

TEST_F(SceneSyncTest, UploadsOnlyChangedChunks) {
    const Entity a = Node({0, 0, 0});
    Node({1, 0, 0}, a, true);
    sync.Sync();
    NextFrame();
    SceneSyncStats stats = sync.Sync();
    EXPECT_EQ(stats.changedSlots, 0u);
    EXPECT_FALSE(stats.hierarchyChanged);
    EXPECT_FALSE(sync.RenderablesChanged());

    NextFrame();
    world.Get<LocalTransform>(a)->position.x = 7.0f;
    stats = sync.Sync();
    EXPECT_TRUE(Changed(a));
    EXPECT_FALSE(stats.hierarchyChanged);
    EXPECT_EQ(sync.Transforms()[sync.SlotOf(a)].position[0], 7.0f);

    // Read-only access does not trigger an upload.
    NextFrame();
    (void)world.GetConst<LocalTransform>(a);
    world.Select<const LocalTransform>().Each([](const LocalTransform&) {});
    EXPECT_EQ(sync.Sync().changedSlots, 0u);
}

TEST_F(SceneSyncTest, ReparentingAndRemovalUpdateHierarchy) {
    const Entity a = Node({0, 0, 0});
    const Entity b = Node({0, 0, 0});
    const Entity c = Node({0, 0, 0}, a, true);
    sync.Sync();
    NextFrame();

    world.Get<Parent>(c)->entity = b; // in-place edit, no archetype change
    SceneSyncStats stats = sync.Sync();
    EXPECT_TRUE(stats.hierarchyChanged);
    EXPECT_EQ(sync.Transforms()[sync.SlotOf(c)].parent, sync.SlotOf(b));
    NextFrame();

    world.Remove<Parent>(c); // archetype move
    stats = sync.Sync();
    EXPECT_TRUE(stats.hierarchyChanged);
    EXPECT_EQ(sync.Transforms()[sync.SlotOf(c)].parent, kNoSlot);
    EXPECT_EQ(sync.LevelOffsets().size(), 2u);
    NextFrame();

    world.Add(c, Parent{b});
    sync.Sync();
    NextFrame();
    const u32 bSlot = sync.SlotOf(b);
    world.Destroy(b); // child becomes a root, b's slot is cleared and reused later
    stats = sync.Sync();
    EXPECT_EQ(stats.nodes, 2u);
    EXPECT_EQ(sync.SlotOf(b), kNoSlot);
    EXPECT_EQ(sync.Transforms()[sync.SlotOf(c)].parent, kNoSlot);
    EXPECT_EQ(sync.Renders()[bSlot].mesh, kNoMesh);
    NextFrame();

    world.Remove<MeshRenderer>(c);
    sync.Sync();
    EXPECT_TRUE(sync.RenderablesChanged());
    EXPECT_TRUE(sync.RenderableSlots().empty());
    NextFrame();

    const Entity d = Node({0, 0, 0});
    sync.Sync();
    EXPECT_EQ(sync.SlotOf(d), bSlot);
    EXPECT_EQ(sync.SlotCount(), 3u);
}

TEST_F(SceneSyncTest, BreaksParentCycles) {
    const Entity a = Node({0, 0, 0});
    const Entity b = Node({0, 0, 0}, a);
    world.Add(a, Parent{b});
    const Entity c = Node({0, 0, 0}, b);
    const SceneSyncStats stats = sync.Sync();
    EXPECT_EQ(stats.nodes, 3u);
    u32 roots = 0;
    for (const Entity e : {a, b, c}) {
        roots += sync.Transforms()[sync.SlotOf(e)].parent == kNoSlot ? 1u : 0u;
    }
    EXPECT_EQ(roots, 1u);
    EXPECT_EQ(sync.Transforms()[sync.SlotOf(c)].depth, sync.Transforms()[sync.SlotOf(b)].depth + 1);
}

TEST_F(SceneSyncTest, HiddenNodesDrawNothingInTheirView) {
    const Entity a = Node({0, 0, 0}, kNullEntity, true);
    const Entity b = Node({1, 0, 0}, kNullEntity, true);
    world.Add(a, Visibility{true, false}); // hidden in the editor only
    sync.SetVisibilityView(VisibilityView::Editor);
    sync.Sync();
    EXPECT_EQ(sync.Renders()[sync.SlotOf(a)].mesh, kNoMesh);
    EXPECT_EQ(sync.Renders()[sync.SlotOf(b)].mesh, 3u);

    // Play: the game view shows it again.
    NextFrame();
    sync.SetVisibilityView(VisibilityView::Game);
    sync.Sync();
    EXPECT_EQ(sync.Renders()[sync.SlotOf(a)].mesh, 3u);

    // Hidden in the game, changed in place.
    NextFrame();
    world.Get<Visibility>(a)->hiddenInGame = true;
    sync.Sync();
    EXPECT_EQ(sync.Renders()[sync.SlotOf(a)].mesh, kNoMesh);

    // Removing the component shows it.
    NextFrame();
    world.Remove<Visibility>(a);
    sync.Sync();
    EXPECT_EQ(sync.Renders()[sync.SlotOf(a)].mesh, 3u);
    EXPECT_EQ(sync.Renders()[sync.SlotOf(b)].mesh, 3u);
}

TEST_F(SceneSyncTest, ManyNodesStayConsistent) {
    std::vector<Entity> nodes;
    for (int i = 0; i < 3000; ++i) {
        const Entity parent = i == 0 ? kNullEntity : nodes[static_cast<usize>(i - 1) / 4];
        nodes.push_back(Node({static_cast<f32>(i), 0, 0}, parent, i % 2 == 0));
    }
    SceneSyncStats stats = sync.Sync();
    EXPECT_EQ(stats.nodes, 3000u);
    // Every parent appears in an earlier level than its child.
    std::vector<u32> levelOf(sync.SlotCount());
    for (u32 level = 0; level + 1 < sync.LevelOffsets().size(); ++level) {
        for (u32 i = sync.LevelOffsets()[level]; i < sync.LevelOffsets()[level + 1]; ++i) {
            levelOf[sync.LevelOrder()[i]] = level;
        }
    }
    for (u32 slot = 0; slot < sync.SlotCount(); ++slot) {
        const u32 parent = sync.Transforms()[slot].parent;
        if (parent != kNoSlot) {
            EXPECT_EQ(levelOf[parent] + 1, levelOf[slot]);
        }
    }
    for (int i = 2999; i >= 1000; --i) {
        world.Destroy(nodes[static_cast<usize>(i)]);
    }
    NextFrame();
    stats = sync.Sync();
    EXPECT_EQ(stats.nodes, 1000u);
    EXPECT_EQ(sync.RenderableSlots().size(), 500u);
}

} // namespace
} // namespace vt
