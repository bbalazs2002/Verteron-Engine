#include <gtest/gtest.h>

#include <vector>

#include "core/memory/Allocator.h"
#include "core/memory/LinearArena.h"
#include "core/memory/PoolAllocator.h"

namespace vt {
namespace {

TEST(HeapAllocator, TracksAllocationsPerTag) {
    HeapAllocator heap(MemoryTag::Tests);
    const MemoryTagStats before = MemoryTracker::Stats(MemoryTag::Tests);
    void* p = heap.Allocate(128, 64);
    ASSERT_NE(p, nullptr);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(p) % 64, 0u);
    const MemoryTagStats during = MemoryTracker::Stats(MemoryTag::Tests);
    EXPECT_EQ(during.currentBytes, before.currentBytes + 128);
    EXPECT_EQ(during.liveAllocations, before.liveAllocations + 1);
    heap.Deallocate(p, 128, 64);
    const MemoryTagStats after = MemoryTracker::Stats(MemoryTag::Tests);
    EXPECT_EQ(after.currentBytes, before.currentBytes);
    EXPECT_EQ(after.liveAllocations, before.liveAllocations);
}

TEST(LinearArena, AlignsAndResets) {
    LinearArena arena(HeapFor(MemoryTag::Tests), 256);
    void* a = arena.Allocate(3, 1);
    void* b = arena.Allocate(8, 32);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(b) % 32, 0u);
    EXPECT_NE(a, b);
    arena.Reset();
    EXPECT_EQ(arena.UsedBytes(), 0u);
}

TEST(LinearArena, MergesBlocksOnResetAndReleasesEverything) {
    const u64 baseline = MemoryTracker::Stats(MemoryTag::Tests).liveAllocations;
    {
        LinearArena arena(HeapFor(MemoryTag::Tests), 128);
        for (int i = 0; i < 20; ++i) {
            (void)arena.Allocate(100, 8);
        }
        EXPECT_GT(MemoryTracker::Stats(MemoryTag::Tests).liveAllocations, baseline + 1);
        arena.Reset();
        // Steady state: exactly one block large enough for the previous frame.
        EXPECT_EQ(MemoryTracker::Stats(MemoryTag::Tests).liveAllocations, baseline + 1);
        const usize capacity = arena.CapacityBytes();
        for (int i = 0; i < 20; ++i) {
            (void)arena.Allocate(100, 8);
        }
        EXPECT_EQ(arena.CapacityBytes(), capacity);
    }
    EXPECT_EQ(MemoryTracker::Stats(MemoryTag::Tests).liveAllocations, baseline);
}

TEST(LinearArena, RewindToMarker) {
    LinearArena arena(HeapFor(MemoryTag::Tests), 64);
    (void)arena.Allocate(16, 8);
    const LinearArena::Marker marker = arena.GetMarker();
    (void)arena.Allocate(200, 8); // forces a new block
    arena.RewindTo(marker);
    EXPECT_EQ(arena.UsedBytes(), 16u);
}

TEST(PoolAllocator, ReusesBlocksAndReleasesEmptyPages) {
    PoolAllocator::Config config;
    config.blockSize = 100;
    config.blockAlignment = 16;
    config.pageSize = 4096;
    config.maxEmptyPages = 0;
    PoolAllocator pool(HeapFor(MemoryTag::Tests), config);

    std::vector<void*> blocks;
    for (usize i = 0; i < pool.BlocksPerPage() * 3; ++i) {
        void* block = pool.Allocate();
        EXPECT_EQ(reinterpret_cast<uintptr_t>(block) % 16, 0u);
        blocks.push_back(block);
    }
    EXPECT_EQ(pool.PageCount(), 3u);
    EXPECT_DOUBLE_EQ(pool.Waste(), 0.0);

    for (void* block : blocks) {
        pool.Deallocate(block);
    }
    EXPECT_EQ(pool.LiveBlocks(), 0u);
    EXPECT_EQ(pool.PageCount(), 0u); // no hoarding with maxEmptyPages = 0
}

TEST(PoolAllocator, KeepsConfiguredEmptyPagesUntilTrim) {
    PoolAllocator::Config config;
    config.blockSize = 256;
    config.pageSize = 4096;
    config.maxEmptyPages = 1;
    PoolAllocator pool(HeapFor(MemoryTag::Tests), config);
    void* block = pool.Allocate();
    pool.Deallocate(block);
    EXPECT_EQ(pool.PageCount(), 1u);
    pool.Trim();
    EXPECT_EQ(pool.PageCount(), 0u);
}

} // namespace
} // namespace vt
