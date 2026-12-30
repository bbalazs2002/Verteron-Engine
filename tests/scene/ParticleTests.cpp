// The CPU side of the GPU particles (scene/Particles.h): spawn counts, bursts, the ring cursor, filters.
#include <gtest/gtest.h>

#include "ecs/ComponentRegistry.h"
#include "ecs/World.h"
#include "scene/Particles.h"
#include "scene/SceneComponents.h"

namespace vt {
namespace {

struct ParticleFixture : ::testing::Test {
    ParticleFixture() { RegisterSceneComponents(registry); }
    Entity Emitter(ParticleEmitter emitter, glm::vec3 position = glm::vec3(0.0f)) {
        const Entity e = world.Create();
        world.Add(e, LocalTransform{position, glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
        world.Add(e, emitter);
        return e;
    }
    ComponentRegistry registry;
    World world{registry};
    ParticleSync sync;
    std::vector<ParticleEmitterDraw> draws;
};

TEST_F(ParticleFixture, RateCarriesFractionsAndTheRingWraps) {
    ParticleEmitter emitter;
    emitter.rate = 10.0f;
    emitter.maxParticles = 8;
    const Entity e = Emitter(emitter, {1.0f, 2.0f, 3.0f});
    sync.Update(world, 0.25f, VisibilityView::Game, true, draws); // 2.5 particles: 2 now
    ASSERT_EQ(draws.size(), 1u);
    EXPECT_EQ(draws[0].spawnCount, 2u);
    EXPECT_EQ(draws[0].spawnStart, 0u);
    EXPECT_EQ(draws[0].capacity, 8u);
    EXPECT_EQ(draws[0].key, (u64{e.generation} << 32) | e.index);
    EXPECT_EQ(glm::vec3(draws[0].world[3]), glm::vec3(1.0f, 2.0f, 3.0f));
    sync.Update(world, 0.25f, VisibilityView::Game, true, draws); // 0.5 carried + 2.5 = 3
    EXPECT_EQ(draws[0].spawnCount, 3u);
    EXPECT_EQ(draws[0].spawnStart, 2u);
    sync.Update(world, 0.5f, VisibilityView::Game, true, draws); // 5: from slot 5, wrapping past 8
    EXPECT_EQ(draws[0].spawnCount, 5u);
    EXPECT_EQ(draws[0].spawnStart, 5u);
    sync.Update(world, 0.0f, VisibilityView::Game, true, draws); // paused: nothing
    EXPECT_EQ(draws[0].spawnCount, 0u);
    EXPECT_EQ(draws[0].spawnStart, 2u);
    sync.Update(world, 10.0f, VisibilityView::Game, true, draws); // never more than the capacity
    EXPECT_EQ(draws[0].spawnCount, 8u);
}

TEST_F(ParticleFixture, BurstsAreConsumedOnlyWhenAskedAndStoppedEmittersSpawnNothing) {
    ParticleEmitter emitter;
    emitter.emitting = false;
    emitter.burst = 40;
    emitter.maxParticles = 100;
    const Entity e = Emitter(emitter);
    sync.Update(world, 0.1f, VisibilityView::Game, false, draws); // the editor's preview keeps the burst
    EXPECT_EQ(draws[0].spawnCount, 0u);
    EXPECT_EQ(world.Get<ParticleEmitter>(e)->burst, 40u);
    sync.Update(world, 0.1f, VisibilityView::Game, true, draws);
    EXPECT_EQ(draws[0].spawnCount, 40u);
    EXPECT_EQ(world.Get<ParticleEmitter>(e)->burst, 0u); // consumed
    sync.Update(world, 0.1f, VisibilityView::Game, true, draws);
    EXPECT_EQ(draws[0].spawnCount, 0u);
}

TEST_F(ParticleFixture, ResizingRestartsTheSliceAndBadValuesAreSanitized) {
    ParticleEmitter emitter;
    emitter.rate = 100.0f;
    emitter.maxParticles = 0; // clamped to 1
    emitter.lifetimeMin = 3.0f;
    emitter.lifetimeMax = 1.0f; // below the minimum
    emitter.spreadDegrees = 400.0f;
    emitter.blend = 7;
    const Entity e = Emitter(emitter);
    sync.Update(world, 0.1f, VisibilityView::Game, true, draws);
    EXPECT_EQ(draws[0].capacity, 1u);
    EXPECT_EQ(draws[0].spawnCount, 1u);
    EXPECT_FLOAT_EQ(draws[0].params.lifetimeMax, 3.0f);
    EXPECT_FLOAT_EQ(draws[0].params.spreadDegrees, 180.0f);
    EXPECT_EQ(draws[0].params.blend, static_cast<u32>(ParticleBlend::Additive));
    world.Get<ParticleEmitter>(e)->maxParticles = 1000;
    sync.Update(world, 0.1f, VisibilityView::Game, true, draws);
    EXPECT_EQ(draws[0].capacity, 1000u);
    EXPECT_EQ(draws[0].spawnStart, 0u); // a new slice
    EXPECT_EQ(draws[0].spawnCount, 10u);
}

TEST_F(ParticleFixture, HiddenAndFilteredEmittersAreSkipped) {
    const Entity a = Emitter(ParticleEmitter{});
    const Entity b = Emitter(ParticleEmitter{});
    world.Add(b, Visibility{false, true}); // hidden in the game
    sync.Update(world, 0.1f, VisibilityView::Game, true, draws);
    ASSERT_EQ(draws.size(), 1u);
    sync.Update(world, 0.1f, VisibilityView::Editor, true, draws);
    EXPECT_EQ(draws.size(), 2u);
    sync.Update(world, 0.1f, VisibilityView::Editor, true, [&](Entity e) { return e == a; }, draws);
    ASSERT_EQ(draws.size(), 1u);
    EXPECT_EQ(draws[0].key, (u64{a.generation} << 32) | a.index);
}

} // namespace
} // namespace vt
