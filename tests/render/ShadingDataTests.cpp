#include <gtest/gtest.h>

#include "ecs/ComponentRegistry.h"
#include "render/MaterialTable.h"
#include "scene/LightSync.h"
#include "scene/SceneComponents.h"

namespace vt {
namespace {

TEST(MaterialTable, AddsUpdatesAndReusesIds) {
    MaterialTable table;
    EXPECT_EQ(table.Count(), 1u); // default material
    MaterialDesc red;
    red.diffuse = {1, 0, 0};
    red.opacity = 0.5f;
    red.shininess = 0.0f; // clamped to a valid exponent
    const u32 a = table.Add(red);
    const u32 b = table.Add(MaterialDesc{});
    EXPECT_EQ(a, 1u);
    EXPECT_EQ(table.Entries()[a].diffuse[0], 1.0f);
    EXPECT_EQ(table.Entries()[a].diffuse[3], 0.5f);
    EXPECT_EQ(table.Entries()[a].specular[3], 1.0f);
    table.ClearDirty();
    table.Remove(a);
    EXPECT_TRUE(table.Dirty());
    EXPECT_EQ(table.Add(MaterialDesc{}), a);
    EXPECT_EQ(table.Count(), 3u);
    (void)b;
    EXPECT_NEAR(SrgbToLinear(0.5f), 0.214f, 1e-3f);
    EXPECT_EQ(SrgbToLinear(0.0f), 0.0f);
    EXPECT_NEAR(SrgbToLinear(1.0f), 1.0f, 1e-6f);
}

TEST(LightSync, CollectsLightsAndDetectsChanges) {
    ComponentRegistry registry;
    World world(registry);
    SceneSync scene(world);
    LightSync lights(world);

    const Entity lamp = world.Create();
    world.Add(lamp, LocalTransform{});
    world.Add(lamp, Light{static_cast<u32>(LightType::Spot), {1, 0.5f, 0}, 2.0f, 8.0f, 50.0f, 40.0f});
    const Entity noTransform = world.Create();
    world.Add(noTransform, Light{});
    scene.Sync();
    EXPECT_TRUE(lights.Sync(scene));
    ASSERT_EQ(lights.Lights().size(), 1u);
    const GpuLight& light = lights.Lights()[0];
    EXPECT_EQ(light.slot, scene.SlotOf(lamp));
    EXPECT_EQ(light.color[1], 1.0f); // 0.5 * intensity 2
    EXPECT_EQ(light.type, static_cast<u32>(LightType::Spot));
    EXPECT_NEAR(light.cosOuter, std::cos(40.0f * 3.14159265f / 180.0f), 1e-6f);
    EXPECT_EQ(light.cosInner, light.cosOuter); // inner clamped to outer

    scene.Sync();
    EXPECT_FALSE(lights.Sync(scene)); // nothing changed
    world.Get<LocalTransform>(lamp)->position.x = 3.0f;
    scene.Sync();
    EXPECT_FALSE(lights.Sync(scene)); // moving a light changes no light record
    world.Get<Light>(lamp)->intensity = 1.0f;
    scene.Sync();
    EXPECT_TRUE(lights.Sync(scene));
    world.Destroy(lamp);
    scene.Sync();
    EXPECT_TRUE(lights.Sync(scene));
    EXPECT_TRUE(lights.Lights().empty());
}

} // namespace
} // namespace vt
