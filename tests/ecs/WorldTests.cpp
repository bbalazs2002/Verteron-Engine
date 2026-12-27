#include <gtest/gtest.h>

#include <atomic>
#include <set>
#include <vector>

#include "ecs/World.h"

struct Position {
    glm::vec3 value{0.0f};
};
VT_COMPONENT(Position, 1, VT_FIELD(value));

struct Velocity {
    glm::vec3 value{0.0f};
};
VT_COMPONENT(Velocity, 1, VT_FIELD(value));

struct Health {
    float value = 100.0f;
};
VT_COMPONENT(Health, 1, VT_FIELD(value));

struct LargeComponent {
    float data[1024]; // 4 KB: forces several chunks quickly
};
VT_COMPONENT(LargeComponent, 1);

namespace vt {
namespace {

class WorldTest : public ::testing::Test {
protected:
    ComponentRegistry registry;
    World world{registry};
};

TEST_F(WorldTest, CreateAddGetRemove) {
    const Entity e = world.Create();
    EXPECT_TRUE(world.IsAlive(e));
    world.Add(e, Position{{1, 2, 3}});
    ASSERT_TRUE(world.Has<Position>(e));
    EXPECT_EQ(world.Get<Position>(e)->value, glm::vec3(1, 2, 3));
    EXPECT_FALSE(world.Has<Velocity>(e));

    world.Add<Health>(e); // default member initializers apply
    EXPECT_FLOAT_EQ(world.Get<Health>(e)->value, 100.0f);
    EXPECT_EQ(world.Get<Position>(e)->value, glm::vec3(1, 2, 3)); // survives the archetype move

    world.Remove<Position>(e);
    EXPECT_FALSE(world.Has<Position>(e));
    EXPECT_TRUE(world.Has<Health>(e));
}

TEST_F(WorldTest, DestroyedEntitiesAreDetected) {
    const Entity e = world.Create();
    world.Destroy(e);
    EXPECT_FALSE(world.IsAlive(e));
    const Entity reused = world.Create();
    EXPECT_EQ(reused.index, e.index);
    EXPECT_NE(reused.generation, e.generation);
    EXPECT_FALSE(world.IsAlive(e));
}

TEST_F(WorldTest, QueryVisitsMatchingEntitiesOnly) {
    for (int i = 0; i < 10; ++i) {
        const Entity e = world.Create();
        world.Add(e, Position{{static_cast<float>(i), 0, 0}});
        if (i % 2 == 0) {
            world.Add(e, Velocity{{1, 0, 0}});
        }
    }
    world.Select<Position, const Velocity>().Each([](Position& p, const Velocity& v) { p.value += v.value; });

    float sum = 0;
    world.Select<const Position>().Each([&](const Position& p) { sum += p.value.x; });
    EXPECT_FLOAT_EQ(sum, 45.0f + 5.0f);
    EXPECT_EQ(world.Select<const Velocity>().Count(), 5u);
}

TEST_F(WorldTest, RowsStayDenseAndChunksAreReleased) {
    std::vector<Entity> entities;
    for (int i = 0; i < 100; ++i) {
        const Entity e = world.Create();
        world.Add<LargeComponent>(e);
        world.Add(e, Health{static_cast<float>(i)});
        entities.push_back(e);
    }
    const usize chunksFull = world.ChunkCount();
    EXPECT_GT(chunksFull, 10u);

    // Destroy every other entity: survivors must keep their data, and chunks shrink accordingly.
    for (usize i = 0; i < entities.size(); i += 2) {
        world.Destroy(entities[i]);
    }
    for (usize i = 1; i < entities.size(); i += 2) {
        ASSERT_TRUE(world.IsAlive(entities[i]));
        EXPECT_FLOAT_EQ(world.Get<Health>(entities[i])->value, static_cast<float>(i));
    }
    EXPECT_LT(world.ChunkCount(), chunksFull);

    for (usize i = 1; i < entities.size(); i += 2) {
        world.Destroy(entities[i]);
    }
    EXPECT_EQ(world.EntityCount(), 0u);
    EXPECT_EQ(world.ChunkCount(), 0u);
    EXPECT_EQ(world.ChunkPool().LiveBlocks(), 0u);
}

TEST_F(WorldTest, ParallelEachUpdatesEveryEntity) {
    JobSystem jobs(3);
    for (int i = 0; i < 5000; ++i) {
        world.Add(world.Create(), Position{});
    }
    world.Select<Position>().ParallelEach(jobs, [](Position& p) { p.value.y += 1.0f; });
    usize updated = 0;
    world.Select<const Position>().Each([&](const Position& p) { updated += p.value.y == 1.0f ? 1 : 0; });
    EXPECT_EQ(updated, 5000u);
}

TEST_F(WorldTest, ChangeVersionIsBumpedByMutableAccess) {
    const Entity e = world.Create();
    world.Add<Position>(e);
    world.AdvanceVersion();
    const u32 version = world.Version();
    world.Select<const Position>().Each([](const Position&) {});
    const Chunk& chunk = world.Archetypes().back()->Chunks().front();
    EXPECT_LT(chunk.columnVersions[0], version);
    world.Select<Position>().Each([](Position&) {});
    EXPECT_EQ(chunk.columnVersions[0], version);
}

TEST_F(WorldTest, ReleaseEmptyArchetypesAllowsUnregistering) {
    const Entity e = world.Create();
    world.Add<Health>(e);
    world.Destroy(e);
    const ComponentId health = registry.IdOf<Health>();
    EXPECT_TRUE(world.UsesComponent(health));
    world.ReleaseEmptyArchetypes();
    EXPECT_FALSE(world.UsesComponent(health));
    registry.Unregister(health);
    EXPECT_FALSE(registry.TryIdOf<Health>().has_value());
}

TEST(WorldMemory, NoLeakAfterManyCycles) {
    const u64 before = MemoryTracker::Stats(MemoryTag::Ecs).liveAllocations;
    {
        ComponentRegistry registry;
        World world(registry);
        std::vector<Entity> entities;
        for (int cycle = 0; cycle < 20; ++cycle) {
            for (int i = 0; i < 500; ++i) {
                const Entity e = world.Create();
                world.Add<Position>(e);
                if (i % 3 == 0) {
                    world.Add<Velocity>(e);
                }
                entities.push_back(e);
            }
            for (const Entity e : entities) {
                world.Destroy(e);
            }
            entities.clear();
        }
        EXPECT_EQ(world.ChunkPool().LiveBlocks(), 0u);
    }
    EXPECT_EQ(MemoryTracker::Stats(MemoryTag::Ecs).liveAllocations, before);
}

} // namespace
} // namespace vt
