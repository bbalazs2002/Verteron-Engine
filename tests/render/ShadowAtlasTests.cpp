#include <gtest/gtest.h>

#include <random>

#include "render/ShadowAtlas.h"
#include "scene/SceneComponents.h"

namespace vt {
namespace {

bool Overlap(const ShadowTile& a, const ShadowTile& b) {
    return a.x < b.x + b.size && b.x < a.x + a.size && a.y < b.y + b.size && b.y < a.y + a.size;
}

TEST(ShadowAtlasAllocator, PacksTilesWithoutOverlapAndMergesOnFree) {
    ShadowAtlasAllocator atlas(4096, 256);
    std::vector<ShadowTile> tiles;
    for (const u32 size : {2048u, 1024u, 1024u, 512u, 300u, 1024u}) {
        const auto tile = atlas.Allocate(size);
        ASSERT_TRUE(tile) << size;
        EXPECT_EQ(tile->x % tile->size, 0u);
        EXPECT_EQ(tile->y % tile->size, 0u);
        EXPECT_LE(tile->x + tile->size, 4096u);
        for (const ShadowTile& other : tiles) {
            EXPECT_FALSE(Overlap(*tile, other));
        }
        tiles.push_back(*tile);
    }
    EXPECT_EQ(tiles[4].size, 512u); // rounded up to a power of two
    EXPECT_FALSE(atlas.Allocate(8192));
    for (const ShadowTile& tile : tiles) {
        atlas.Free(tile);
    }
    EXPECT_EQ(atlas.FreeArea(), 4096u * 4096u);
    EXPECT_TRUE(atlas.Allocate(4096)); // everything merged back
}

TEST(ShadowAtlasAllocator, RandomWorkloadNeverOverlaps) {
    ShadowAtlasAllocator atlas(2048, 128);
    std::mt19937 random(11);
    std::vector<ShadowTile> live;
    for (int i = 0; i < 3000; ++i) {
        if (live.empty() || random() % 2 == 0) {
            const u32 size = 128u << (random() % 4);
            if (const auto tile = atlas.Allocate(size)) {
                for (const ShadowTile& other : live) {
                    ASSERT_FALSE(Overlap(*tile, other));
                }
                live.push_back(*tile);
            }
        } else {
            const usize index = random() % live.size();
            atlas.Free(live[index]);
            live[index] = live.back();
            live.pop_back();
        }
    }
    u32 used = 0;
    for (const ShadowTile& tile : live) {
        used += tile.size * tile.size;
    }
    EXPECT_EQ(atlas.FreeArea(), 2048u * 2048u - used);
}

GpuLight MakeLight(LightType type, bool shadows) {
    GpuLight light{};
    light.type = static_cast<u32>(type);
    light.castsShadows = shadows ? 1u : 0u;
    light.shadowView = kNoShadow;
    return light;
}

TEST(ShadowPlanner, AssignsCascadesAndSpotTiles) {
    ShadowSettings settings;
    settings.atlasSize = 2048;
    settings.cascadeTileSize = 512;
    settings.spotTileSize = 1024;
    settings.cascadeCount = 4;
    ShadowPlanner planner(settings);
    std::vector<GpuLight> lights = {MakeLight(LightType::Spot, true), MakeLight(LightType::Point, true),
                                    MakeLight(LightType::Directional, true), MakeLight(LightType::Spot, false),
                                    MakeLight(LightType::Spot, true), MakeLight(LightType::Spot, true),
                                    MakeLight(LightType::Spot, true)};
    planner.Plan(lights, 0.1f);
    // Directional first (4 x 512 = one 1024 quadrant), then three 1024 spots fit; the fourth does not.
    EXPECT_EQ(lights[2].shadowView, 0u);
    EXPECT_EQ(lights[2].shadowCount, 4u);
    EXPECT_EQ(lights[0].shadowCount, 1u);
    EXPECT_EQ(lights[0].shadowView, 4u);
    EXPECT_EQ(lights[1].shadowView, kNoShadow); // point lights come last and need six tiles: atlas full
    EXPECT_EQ(lights[3].shadowView, kNoShadow); // shadows disabled
    EXPECT_EQ(lights[4].shadowCount, 1u);
    EXPECT_EQ(lights[5].shadowCount, 1u);
    EXPECT_EQ(lights[6].shadowView, kNoShadow); // atlas full
    ASSERT_EQ(planner.Views().size(), 7u);
    EXPECT_EQ(planner.Views()[0].light, 2u);
    EXPECT_FLOAT_EQ(planner.Views()[0].splitNear, 0.1f);
    EXPECT_FLOAT_EQ(planner.Views()[3].splitFar, settings.cascadeDistance);
    for (usize i = 1; i < 4; ++i) {
        EXPECT_FLOAT_EQ(planner.Views()[i].splitNear, planner.Views()[i - 1].splitFar);
    }
}

TEST(ShadowPlanner, PointLightsGetSixCubeFaces) {
    ShadowSettings settings;
    settings.atlasSize = 2048;
    settings.pointTileSize = 512;
    settings.spotTileSize = 1024;
    ShadowPlanner planner(settings);
    std::vector<GpuLight> lights = {MakeLight(LightType::Point, true), MakeLight(LightType::Spot, true),
                                    MakeLight(LightType::Point, true), MakeLight(LightType::Point, true)};
    planner.Plan(lights, 0.1f);
    // Spot first (one 1024 quadrant); the other three quadrants hold 12 faces of 512: two point lights.
    EXPECT_EQ(lights[1].shadowView, 0u);
    EXPECT_EQ(lights[0].shadowView, 1u);
    EXPECT_EQ(lights[0].shadowCount, 6u);
    EXPECT_EQ(lights[2].shadowView, 7u);
    EXPECT_EQ(lights[3].shadowView, kNoShadow);
    ASSERT_EQ(planner.Views().size(), 13u);
    for (u32 face = 0; face < 6; ++face) {
        EXPECT_EQ(planner.Views()[1 + face].light, 0u);
        EXPECT_EQ(planner.Views()[1 + face].cascade, face);
        EXPECT_EQ(planner.Views()[1 + face].tile.size, 512u);
    }
}

TEST(ShadowPlanner, CascadeSplitsBlendUniformAndLogarithmic) {
    const auto uniform = ShadowPlanner::CascadeSplits(4, 1.0f, 81.0f, 0.0f);
    EXPECT_FLOAT_EQ(uniform[1], 21.0f);
    const auto logarithmic = ShadowPlanner::CascadeSplits(4, 1.0f, 81.0f, 1.0f);
    EXPECT_FLOAT_EQ(logarithmic[1], 3.0f);
    EXPECT_FLOAT_EQ(logarithmic[2], 9.0f);
    EXPECT_FLOAT_EQ(logarithmic[4], 81.0f);
}

} // namespace
} // namespace vt
