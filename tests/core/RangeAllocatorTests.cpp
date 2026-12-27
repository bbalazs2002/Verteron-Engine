#include <gtest/gtest.h>

#include <random>
#include <vector>

#include "core/memory/DeferredReleaseQueue.h"
#include "core/memory/RangeAllocator.h"

namespace vt {
namespace {

TEST(RangeAllocator, AllocatesAlignedRangesAndCoalesces) {
    RangeAllocator ranges(1024);
    const auto a = ranges.Allocate(100);
    const auto b = ranges.Allocate(100, 256);
    const auto c = ranges.Allocate(50);
    ASSERT_TRUE(a && b && c);
    EXPECT_EQ(*a, 0u);
    EXPECT_EQ(*b, 256u);
    EXPECT_EQ(*c, 100u); // best fit: the alignment gap before b
    EXPECT_EQ(ranges.UsedBytes(), 250u);
    ranges.Free(*b, 100);
    ranges.Free(*a, 100);
    ranges.Free(*c, 50);
    EXPECT_EQ(ranges.FreeRangeCount(), 1u);
    EXPECT_EQ(ranges.LargestFreeRange(), 1024u);
    EXPECT_EQ(ranges.Fragmentation(), 0.0);
}

TEST(RangeAllocator, FailsWhenFullAndGrows) {
    RangeAllocator ranges(256);
    ASSERT_TRUE(ranges.Allocate(200));
    EXPECT_FALSE(ranges.Allocate(100));
    ranges.Grow(256);
    const auto offset = ranges.Allocate(100);
    ASSERT_TRUE(offset);
    EXPECT_EQ(*offset, 200u); // the old tail and the new space were merged
    EXPECT_EQ(ranges.Capacity(), 512u);
}

TEST(RangeAllocator, RandomWorkloadKeepsInvariants) {
    RangeAllocator ranges(1 << 20);
    std::mt19937 random(7);
    std::vector<std::pair<u64, u64>> live;
    for (int i = 0; i < 20000; ++i) {
        if (live.empty() || random() % 3 != 0) {
            const u64 size = 1 + random() % 4096;
            const u64 alignment = u64{1} << (random() % 9);
            if (const auto offset = ranges.Allocate(size, alignment)) {
                EXPECT_EQ(*offset % alignment, 0u);
                live.emplace_back(*offset, size);
            }
        } else {
            const usize index = random() % live.size();
            ranges.Free(live[index].first, live[index].second);
            live[index] = live.back();
            live.pop_back();
        }
    }
    u64 used = 0;
    for (const auto& [offset, size] : live) {
        used += size;
    }
    EXPECT_EQ(ranges.UsedBytes(), used);
    for (const auto& [offset, size] : live) {
        ranges.Free(offset, size);
    }
    EXPECT_EQ(ranges.FreeRangeCount(), 1u);
    EXPECT_EQ(ranges.UsedBytes(), 0u);
}

TEST(DeferredReleaseQueue, ReleasesOnlyCompletedSubmissions) {
    std::vector<int> released;
    {
        DeferredReleaseQueue queue;
        queue.Enqueue(1, [&] { released.push_back(1); });
        queue.Enqueue(2, [&] { released.push_back(2); });
        queue.Enqueue(2, [&] { released.push_back(3); });
        queue.Enqueue(5, [&] { released.push_back(4); });
        EXPECT_EQ(queue.Collect(0), 0u);
        EXPECT_EQ(queue.Collect(2), 3u);
        EXPECT_EQ(released, (std::vector<int>{1, 2, 3}));
        EXPECT_EQ(queue.PendingCount(), 1u);
    }
    EXPECT_EQ(released.size(), 4u); // the destructor released the rest
}

} // namespace
} // namespace vt
