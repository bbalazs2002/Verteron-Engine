#include <gtest/gtest.h>

#include "ecs/ComponentRegistry.h"
#include "scene/ModelInstance.h"
#include "scene/SceneSync.h"

namespace vt {
namespace {

TEST(ModelInstance, CreatesOneChildPerPart) {
    ComponentRegistry registry;
    World world(registry);
    GpuModel model;
    model.parts = {{"shaft", 3, 7}, {"cap", 4, 8}};
    ModelInstanceOptions options;
    options.transform.position = {1, 2, 3};
    options.castShadows = false;
    const Entity root = InstantiateModel(world, model, options);
    ASSERT_NE(world.Get<LocalTransform>(root), nullptr);
    EXPECT_EQ(world.Get<LocalTransform>(root)->position, glm::vec3(1, 2, 3));
    EXPECT_EQ(world.Get<MeshRenderer>(root), nullptr);

    // Two instances of the same model share the GPU data: only entities are created.
    InstantiateModel(world, model, {});
    SceneSync sync(world);
    sync.Sync();
    EXPECT_EQ(sync.RenderableSlots().size(), 4u);
    u32 children = 0;
    world.Select<const Parent, const MeshRenderer>().Each([&](const Parent& parent, const MeshRenderer& renderer) {
        if (parent.entity == root) {
            ++children;
            EXPECT_FALSE(renderer.castShadows);
            EXPECT_TRUE((renderer.mesh == 3 && renderer.material == 7) || (renderer.mesh == 4 && renderer.material == 8));
        }
    });
    EXPECT_EQ(children, 2u);
}

} // namespace
} // namespace vt
