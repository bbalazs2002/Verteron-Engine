#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

#include "core/memory/LinearArena.h"
#include "core/memory/MemoryStats.h"
#include "core/memory/PoolAllocator.h"
#include "ecs/World.h"

namespace memory_stats_test {
struct Position {
    float x = 0, y = 0, z = 0;
};
} // namespace memory_stats_test
VT_COMPONENT(memory_stats_test::Position, 1, VT_FIELD(x), VT_FIELD(y), VT_FIELD(z));

namespace vt {
namespace {

TEST(MemoryStats, PoolAndArenaReportOccupancy) {
    PoolAllocator pool(HeapFor(MemoryTag::Tests), {.blockSize = 64, .pageSize = 4096});
    void* a = pool.Allocate();
    AllocatorStats stats = StatsOf(pool, "pool", MemoryTag::Tests);
    EXPECT_EQ(stats.reservedBytes, 4096u);
    EXPECT_EQ(stats.usedBytes, 64u);
    EXPECT_NEAR(stats.Waste(), 1.0 - 64.0 / 4096.0, 1e-9);
    pool.Deallocate(a);

    LinearArena arena(HeapFor(MemoryTag::Tests), 1024);
    (void)arena.Allocate(100, 16);
    stats = StatsOf(arena, "arena", MemoryTag::Tests);
    EXPECT_GE(stats.reservedBytes, 1024u);
    EXPECT_GE(stats.usedBytes, 100u);
}

TEST(MemoryStats, WorldReportsChunkOccupancyAndRegistryCollects) {
    ComponentRegistry registry;
    registry.Register<memory_stats_test::Position>();
    World world(registry);
    MemoryStatsRegistration registration(&world);
    for (int i = 0; i < 10; ++i) {
        const Entity e = world.Create();
        world.Add(e, memory_stats_test::Position{});
    }
    const std::vector<AllocatorStats> all = MemoryStatsRegistry::CollectAll();
    const auto rows = std::find_if(all.begin(), all.end(), [](const auto& s) { return s.name == "ECS chunk rows"; });
    ASSERT_NE(rows, all.end());
    EXPECT_EQ(rows->reservedBytes, 16u * 1024u);
    EXPECT_EQ(rows->usedBytes, 10u * (sizeof(Entity) + sizeof(memory_stats_test::Position)));
    EXPECT_GT(rows->Waste(), 0.9);
}

TEST(MemoryStats, RegistrationIsScoped) {
    const usize before = MemoryStatsRegistry::SourceCount();
    {
        ComponentRegistry registry;
        World world(registry);
        MemoryStatsRegistration registration(&world);
        EXPECT_EQ(MemoryStatsRegistry::SourceCount(), before + 1);
    }
    EXPECT_EQ(MemoryStatsRegistry::SourceCount(), before);
}

TEST(MemoryStats, ProcessHeapIsQueryable) {
    const ProcessHeapStats stats = QueryProcessHeap();
    EXPECT_GE(stats.heapReservedBytes, stats.heapFreeBytes);
    EXPECT_GE(stats.Fragmentation(), 0.0);
    EXPECT_LE(stats.Fragmentation(), 1.0);
#if VT_PLATFORM_WEB
    EXPECT_GT(stats.linearMemoryBytes, 0u);
    EXPECT_GT(stats.heapUsedBytes, 0u);
#endif
}

} // namespace
} // namespace vt
