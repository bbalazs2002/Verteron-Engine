#include <gtest/gtest.h>

#include <glm/gtc/quaternion.hpp>

#include "ecs/EntitySnapshot.h"
#include "ecs/World.h"
#include "scene/Animation.h"
#include "scene/Hierarchy.h"
#include "scene/SceneComponents.h"
#include "serialization/FieldSerializer.h"

namespace vt {
namespace {

bool Near(glm::vec3 a, glm::vec3 b, f32 eps = 1e-4f) {
    return glm::length(a - b) < eps;
}

TEST(WorldRevive, RevivesADestroyedEntityWithItsGeneration) {
    ComponentRegistry registry;
    World world(registry);
    const Entity a = world.Create();
    const Entity b = world.Create();
    world.Destroy(a);
    EXPECT_FALSE(world.IsAlive(a));
    EXPECT_TRUE(world.Revive(a));
    EXPECT_TRUE(world.IsAlive(a));
    EXPECT_FALSE(world.Revive(b)); // alive: refused
    // The free list stays consistent: new entities do not collide with the revived one.
    const Entity c = world.Create();
    EXPECT_NE(c.index, a.index);
    EXPECT_NE(c.index, b.index);
}

TEST(WorldRevive, RevivesAnIndexBeyondTheRecords) {
    ComponentRegistry registry;
    World world(registry);
    const Entity far{40, 3};
    EXPECT_TRUE(world.Revive(far));
    EXPECT_TRUE(world.IsAlive(far));
    for (int i = 0; i < 60; ++i) {
        const Entity e = world.Create();
        EXPECT_NE(e.index, far.index);
    }
}

TEST(EntitySnapshot, RestoresExactComponentSets) {
    ComponentRegistry registry;
    World world(registry);
    const Entity e = world.Create();
    world.Add(e, LocalTransform{glm::vec3(1, 2, 3)});
    world.Add(e, Name{"Box"});
    EntitySnapshot snapshot;
    snapshot.Capture(world, e);
    EXPECT_GT(snapshot.ByteSize(), sizeof(LocalTransform));

    world.Get<LocalTransform>(e)->position = glm::vec3(9);
    world.Remove<Name>(e);
    world.Add(e, Spin{});
    ASSERT_TRUE(snapshot.Restore(world));
    EXPECT_TRUE(Near(world.GetConst<LocalTransform>(e)->position, glm::vec3(1, 2, 3)));
    ASSERT_NE(world.GetConst<Name>(e), nullptr);
    EXPECT_EQ(world.GetConst<Name>(e)->value.View(), "Box");
    EXPECT_EQ(world.GetConst<Spin>(e), nullptr);

    world.Destroy(e);
    ASSERT_TRUE(snapshot.Restore(world));
    EXPECT_TRUE(world.IsAlive(e));
}

TEST(EntitySnapshot, RestoreExactRemovesNewEntities) {
    ComponentRegistry registry;
    World world(registry);
    const Entity a = world.Create();
    world.Add(a, LocalTransform{});
    EntitySnapshot snapshot;
    snapshot.CaptureAll(world);
    const Entity extra = world.Create();
    world.Destroy(a);
    ASSERT_TRUE(snapshot.RestoreExact(world));
    EXPECT_TRUE(world.IsAlive(a));
    EXPECT_FALSE(world.IsAlive(extra));
    EXPECT_EQ(world.EntityCount(), 1u);
}

TEST(Hierarchy, WorldMatrixAndLocalForWorldRoundTrip) {
    ComponentRegistry registry;
    World world(registry);
    const Entity parent = world.Create();
    LocalTransform p;
    p.position = glm::vec3(10, 0, 0);
    p.rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0));
    p.scale = glm::vec3(2.0f);
    world.Add(parent, p);
    const Entity child = world.Create();
    world.Add(child, LocalTransform{glm::vec3(1, 0, 0)});
    world.Add(child, Parent{parent});

    // (1,0,0) scaled by 2, rotated 90° about y -> (0,0,-2), then +10 on x.
    EXPECT_TRUE(Near(glm::vec3(WorldMatrix(world, child)[3]), glm::vec3(10, 0, -2)));
    EXPECT_EQ(ParentOf(world, child), parent);
    EXPECT_TRUE(IsSelfOrAncestor(world, parent, child));
    EXPECT_FALSE(IsSelfOrAncestor(world, child, parent));

    const glm::mat4 target = WorldMatrix(world, child);
    const LocalTransform local = LocalForWorld(world, kNullEntity, target);
    EXPECT_TRUE(Near(local.position, glm::vec3(10, 0, -2)));
    EXPECT_TRUE(Near(local.scale, glm::vec3(2.0f)));

    const LocalTransform decomposed = Decompose(LocalMatrix(p));
    EXPECT_TRUE(Near(decomposed.position, p.position));
    EXPECT_TRUE(Near(decomposed.scale, p.scale));
    EXPECT_GT(std::abs(glm::dot(decomposed.rotation, p.rotation)), 0.9999f);
}

TEST(Hierarchy, BuildsSortedChildListsAndSubtrees) {
    ComponentRegistry registry;
    World world(registry);
    const Entity root = world.Create();
    const Entity a = world.Create();
    const Entity b = world.Create();
    const Entity c = world.Create();
    for (const Entity e : {root, a, b, c}) {
        world.Add(e, LocalTransform{}); // the hierarchy follows transform parents (as the GPU scene does)
    }
    world.Add(b, Parent{root});
    world.Add(a, Parent{root});
    world.Add(c, Parent{a});
    world.Add(root, Name{"Root"});
    SceneHierarchy hierarchy;
    hierarchy.Build(world);
    ASSERT_EQ(hierarchy.Roots().size(), 1u);
    EXPECT_EQ(hierarchy.Roots()[0], root);
    ASSERT_EQ(hierarchy.ChildrenOf(root).size(), 2u);
    EXPECT_EQ(hierarchy.ChildrenOf(root)[0], a); // sorted by index
    EXPECT_EQ(hierarchy.Subtree(root).size(), 4u);
    EXPECT_EQ(DisplayName(world, root), "Root");
    EXPECT_EQ(DisplayName(world, c), "Entity " + std::to_string(c.index));
}

TEST(Animation, SpinRotatesAroundItsAxis) {
    ComponentRegistry registry;
    World world(registry);
    const Entity e = world.Create();
    world.Add(e, LocalTransform{});
    world.Add(e, Spin{glm::vec3(0, 1, 0), glm::radians(90.0f)});
    for (int i = 0; i < 10; ++i) {
        UpdateSpin(world, 0.1f);
    }
    const glm::vec3 x = world.GetConst<LocalTransform>(e)->rotation * glm::vec3(1, 0, 0);
    EXPECT_TRUE(Near(x, glm::vec3(0, 0, -1), 1e-3f));
}

TEST(FixedString, AssignKeepsCodePointsAndSerializes) {
    FixedString<8> s;
    s.Assign("abcdefé!"); // 'é' is 2 bytes: "abcdef" + 'é' = 8 bytes > 7 -> cut before 'é'
    EXPECT_EQ(s.View(), "abcdef");
    s.Assign("Kő");
    EXPECT_EQ(s.View(), "Kő");

    ComponentRegistry registry;
    const ComponentId id = registry.Register<Name>();
    Name name{"Planet 3"};
    const JsonValue json = SerializeComponent(registry.Info(id), &name);
    Name read;
    ASSERT_TRUE(DeserializeComponent(registry.Info(id), json, &read));
    EXPECT_EQ(read.value.View(), "Planet 3");
}

} // namespace
} // namespace vt
