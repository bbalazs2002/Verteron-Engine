#include <gtest/gtest.h>

#include "render/ParticleSlices.h"

namespace vt {
namespace {

// One frame of the renderer: the emitters drawn (key, capacity); returns whether the pool was remade.
bool Frame(ParticleSlices& slices, std::initializer_list<std::pair<u64, u32>> drawn,
           std::vector<ParticleSlices::Copy>* copies = nullptr) {
    slices.Begin();
    for (const auto& [key, capacity] : drawn) {
        slices.Keep(key, capacity);
    }
    slices.DropUnkept();
    for (const auto& [key, capacity] : drawn) {
        EXPECT_NE(slices.Acquire(key, capacity), nullptr);
    }
    slices.Trim();
    std::vector<ParticleSlices::Copy> local;
    const bool remade = slices.TakeRelocation(copies != nullptr ? *copies : local);
    slices.MarkSimulated();
    return remade;
}

TEST(ParticleSlices, NoPoolUntilAnEmitterIsDrawn) {
    ParticleSlices slices(1024, 1u << 20);
    EXPECT_FALSE(Frame(slices, {}));
    EXPECT_EQ(slices.Capacity(), 0u); // a template that is never drawn takes no room
    EXPECT_TRUE(Frame(slices, {{1, 600}}));
    EXPECT_EQ(slices.Capacity(), 1024u);
    EXPECT_EQ(slices.Used(), 600u);
}

TEST(ParticleSlices, EmittersThatComeAndGoReuseTheRoomWithoutANewPool) {
    ParticleSlices slices(4096, 1u << 20);
    EXPECT_TRUE(Frame(slices, {{1, 600}}));
    const u32 beacon = slices.Find(1)->first;
    for (u64 shot = 100; shot < 160; ++shot) { // a muzzle flash per shot, an explosion now and then
        EXPECT_FALSE(Frame(slices, {{1, 600}, {shot, 64}}));
        EXPECT_FALSE(Frame(slices, {{1, 600}, {shot, 64}, {shot + 1000, 400}}));
        EXPECT_FALSE(Frame(slices, {{1, 600}}));
        EXPECT_EQ(slices.Find(1)->first, beacon); // the long-lived emitter never moves
        EXPECT_EQ(slices.Used(), 600u);           // freed ranges come back
    }
    EXPECT_EQ(slices.Capacity(), 4096u);
}

TEST(ParticleSlices, ANewSliceIsFreshUntilSimulated) {
    ParticleSlices slices(1024, 1u << 20);
    slices.Begin();
    ParticleSlices::Slice* slice = slices.Acquire(7, 100);
    ASSERT_NE(slice, nullptr);
    EXPECT_TRUE(slice->fresh);
    slices.MarkSimulated();
    EXPECT_FALSE(slices.Find(7)->fresh);
    slices.Begin();
    slices.Keep(7, 200); // resized: a new, fresh slice
    slices.DropUnkept();
    EXPECT_TRUE(slices.Acquire(7, 200)->fresh);
}

TEST(ParticleSlices, GapsAreClosedBeforeThePoolGrows) {
    ParticleSlices slices(1024, 1u << 20);
    Frame(slices, {{1, 256}, {2, 256}, {3, 256}, {4, 256}});
    ASSERT_EQ(slices.Capacity(), 1024u);
    // 1 and 3 go: 512 free, but in two gaps of 256. A 512 emitter fits after repacking, in the same size.
    Frame(slices, {{2, 256}, {4, 256}});
    std::vector<ParticleSlices::Copy> copies;
    EXPECT_TRUE(Frame(slices, {{2, 256}, {4, 256}, {5, 512}}, &copies));
    EXPECT_EQ(slices.Capacity(), 1024u);
    EXPECT_EQ(copies.size(), 2u); // the two live slices move; the new one is fresh (cleared, not copied)
    const ParticleSlices::Slice* a = slices.Find(2);
    const ParticleSlices::Slice* b = slices.Find(4);
    const ParticleSlices::Slice* c = slices.Find(5);
    EXPECT_NE(a->first, b->first);
    EXPECT_LE(std::max({a->first + 256, b->first + 256, c->first + 512}), 1024u);
    // More than fits: the pool grows.
    EXPECT_TRUE(Frame(slices, {{2, 256}, {4, 256}, {5, 512}, {6, 300}}));
    EXPECT_EQ(slices.Capacity(), 2048u);
}

TEST(ParticleSlices, AMostlyEmptyPoolShrinks) {
    ParticleSlices slices(1024, 1u << 20);
    Frame(slices, {{1, 8000}, {2, 100}});
    EXPECT_EQ(slices.Capacity(), 8192u);
    std::vector<ParticleSlices::Copy> copies;
    EXPECT_TRUE(Frame(slices, {{2, 100}}, &copies)); // 100 of 8192: repacked into the smallest pool
    EXPECT_EQ(slices.Capacity(), 1024u);
    ASSERT_EQ(copies.size(), 1u);
    EXPECT_EQ(copies[0].count, 100u);
    EXPECT_EQ(copies[0].to, 0u);
    EXPECT_FALSE(Frame(slices, {{2, 100}})); // stable afterwards
}

TEST(ParticleSlices, TheTotalLimitHolds) {
    ParticleSlices slices(1024, 4096);
    slices.Begin();
    EXPECT_NE(slices.Acquire(1, 4000), nullptr);
    EXPECT_EQ(slices.Acquire(2, 200), nullptr); // would pass 4096
    EXPECT_NE(slices.Acquire(3, 96), nullptr);
    slices.Clear();
    EXPECT_EQ(slices.Capacity(), 0u);
    EXPECT_EQ(slices.Count(), 0u);
}

} // namespace
} // namespace vt
