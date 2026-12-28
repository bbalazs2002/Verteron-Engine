#include <gtest/gtest.h>

#include <cmath>
#include <random>

#include "render/Conemap.h"

namespace vt {
namespace {

std::vector<f32> RandomHeights(u32 width, u32 height, u32 seed) {
    std::mt19937 random(seed);
    std::uniform_real_distribution<f32> value(0.0f, 1.0f);
    std::vector<f32> heights(static_cast<usize>(width) * height);
    for (f32& h : heights) {
        h = value(random);
    }
    return heights;
}

// Safety: no texel lies strictly inside any texel's cone (checked against every other texel).
void ExpectSafe(const std::vector<f32>& heights, const std::vector<f32>& tangents, u32 width, u32 height) {
    const f32 sx = 1.0f / static_cast<f32>(width - 1);
    const f32 sy = 1.0f / static_cast<f32>(height - 1);
    for (u32 a = 0; a < heights.size(); ++a) {
        const f32 ax = static_cast<f32>(a % width) * sx;
        const f32 ay = static_cast<f32>(a / width) * sy;
        for (u32 b = 0; b < heights.size(); ++b) {
            const f32 rise = heights[b] - heights[a];
            if (rise <= 0.0f) {
                continue;
            }
            const f32 bx = static_cast<f32>(b % width) * sx;
            const f32 by = static_cast<f32>(b / width) * sy;
            const f32 distance = std::hypot(bx - ax, by - ay);
            ASSERT_GE(distance / rise + 1e-6f, tangents[a]) << "texel " << a << " vs " << b;
        }
    }
}

TEST(Conemap, ConesNeverContainTallerTexels) {
    for (const u32 seed : {1u, 2u, 3u}) {
        const auto heights = RandomHeights(24, 17, seed);
        ExpectSafe(heights, GenerateConemap(heights, 24, 17, {.conservative = false}), 24, 17);
        ExpectSafe(heights, GenerateConemap(heights, 24, 17, {.conservative = true}), 24, 17);
    }
}

TEST(Conemap, MatchesBruteForceWithoutEarlyOut) {
    const u32 w = 20;
    const u32 h = 20;
    const auto heights = RandomHeights(w, h, 9);
    const auto tangents = GenerateConemap(heights, w, h, {.conservative = false});
    for (u32 a = 0; a < heights.size(); ++a) {
        f32 expected = 1.0f;
        for (u32 b = 0; b < heights.size(); ++b) {
            const f32 rise = heights[b] - heights[a];
            if (rise > 0.0f) {
                const f32 dx = (static_cast<f32>(b % w) - static_cast<f32>(a % w)) / static_cast<f32>(w - 1);
                const f32 dy = (static_cast<f32>(b / w) - static_cast<f32>(a / w)) / static_cast<f32>(h - 1);
                expected = std::min(expected, std::hypot(dx, dy) / rise);
            }
        }
        ASSERT_NEAR(tangents[a], expected, 1e-6f) << a;
    }
}

TEST(Conemap, WrapMatchesNearestPeriodicImage) {
    const u32 w = 16;
    const u32 h = 12;
    const auto heights = RandomHeights(w, h, 5);
    const auto tangents = GenerateConemap(heights, w, h, {.conservative = false, .wrap = true});
    for (i32 ay = 0; ay < static_cast<i32>(h); ++ay) {
        for (i32 ax = 0; ax < static_cast<i32>(w); ++ax) {
            const f32 fa = heights[static_cast<usize>(ay) * w + static_cast<usize>(ax)];
            f32 expected = 1.0f;
            for (i32 oy = -static_cast<i32>(h) + 1; oy < static_cast<i32>(h); ++oy) {
                for (i32 ox = -static_cast<i32>(w) + 1; ox < static_cast<i32>(w); ++ox) {
                    const i32 bx = ((ax + ox) % static_cast<i32>(w) + static_cast<i32>(w)) % static_cast<i32>(w);
                    const i32 by = ((ay + oy) % static_cast<i32>(h) + static_cast<i32>(h)) % static_cast<i32>(h);
                    const f32 rise = heights[static_cast<usize>(by) * w + static_cast<usize>(bx)] - fa;
                    if (rise > 0.0f) {
                        const f32 dx = static_cast<f32>(ox) / static_cast<f32>(w - 1);
                        const f32 dy = static_cast<f32>(oy) / static_cast<f32>(h - 1);
                        expected = std::min(expected, std::hypot(dx, dy) / rise);
                    }
                }
            }
            ASSERT_NEAR(tangents[static_cast<usize>(ay) * w + static_cast<usize>(ax)], expected, 1e-6f)
                << ax << "," << ay;
        }
    }
    // Wrapping only ever adds constraints: every cone is at most as wide as without it.
    const auto clamped = GenerateConemap(heights, w, h, {.conservative = false, .wrap = false});
    for (usize i = 0; i < tangents.size(); ++i) {
        EXPECT_LE(tangents[i], clamped[i]);
    }
}

TEST(Conemap, SimpleShapes) {
    // Flat: widest cones everywhere. Single spike: the spike keeps the widest cone, its neighbours narrow.
    std::vector<f32> flat(25, 0.3f);
    for (const f32 t : GenerateConemap(flat, 5, 5)) {
        EXPECT_EQ(t, 1.0f);
    }
    std::vector<f32> spike(25, 0.0f);
    spike[12] = 1.0f;
    const auto tangents = GenerateConemap(spike, 5, 5, {.conservative = false});
    EXPECT_EQ(tangents[12], 1.0f);
    EXPECT_NEAR(tangents[11], 0.25f, 1e-6f);                   // one texel = 1/4 uv
    EXPECT_NEAR(tangents[0], std::hypot(0.5f, 0.5f), 1e-6f); // corner, two texels diagonally
}

} // namespace
} // namespace vt
