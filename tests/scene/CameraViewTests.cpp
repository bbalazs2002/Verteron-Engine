#include <gtest/gtest.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "ecs/World.h"
#include "scene/CameraView.h"
#include "scene/SceneComponents.h"

namespace vt {
namespace {

glm::vec3 ToView(const CameraView& camera, glm::vec3 point) {
    return glm::vec3(camera.view * glm::vec4(point, 1.0f));
}

TEST(CameraView, NoActiveCameraMeansNoView) {
    ComponentRegistry registry;
    RegisterSceneComponents(registry);
    World world(registry);
    EXPECT_FALSE(FindActiveCamera(world, 1.0f).has_value());
    const Entity e = world.Create();
    world.Add(e, LocalTransform{});
    world.Add(e, Camera{60.0f, 0.1f, 100.0f, false}); // inactive
    EXPECT_FALSE(FindActiveCamera(world, 1.0f).has_value());
}

TEST(CameraView, LooksAlongMinusZOfItsWorldTransform) {
    ComponentRegistry registry;
    RegisterSceneComponents(registry);
    World world(registry);
    // Parent moved up by 10 and scaled (scale must not affect the view); the camera turned 90 degrees
    // left (looking along -X).
    const Entity parent = world.Create();
    world.Add(parent, LocalTransform{glm::vec3(0, 10, 0), glm::quat(1, 0, 0, 0), glm::vec3(3.0f)});
    const Entity camera = world.Create();
    world.Add(camera, LocalTransform{glm::vec3(1, 0, 0), glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0)),
                                     glm::vec3(1.0f)});
    world.Add(camera, Parent{parent});
    world.Add(camera, Camera{});
    const std::optional<CameraView> view = FindActiveCamera(world, 2.0f);
    ASSERT_TRUE(view.has_value());
    EXPECT_EQ(view->entity, camera);
    EXPECT_NEAR(glm::length(view->position - glm::vec3(3, 10, 0)), 0.0f, 1e-4f);
    // A point 5 units along world -X from the camera is straight ahead (view space -Z).
    const glm::vec3 ahead = ToView(*view, view->position + glm::vec3(-5, 0, 0));
    EXPECT_NEAR(ahead.x, 0.0f, 1e-4f);
    EXPECT_NEAR(ahead.y, 0.0f, 1e-4f);
    EXPECT_NEAR(ahead.z, -5.0f, 1e-4f);
    // Up stays up.
    EXPECT_NEAR(ToView(*view, view->position + glm::vec3(0, 1, 0)).y, 1.0f, 1e-4f);
}

TEST(CameraView, PicksTheActiveCameraWithTheLowestIndex) {
    ComponentRegistry registry;
    RegisterSceneComponents(registry);
    World world(registry);
    const Entity first = world.Create();
    world.Add(first, LocalTransform{});
    world.Add(first, Camera{60.0f, 0.1f, 100.0f, false});
    const Entity second = world.Create();
    world.Add(second, LocalTransform{});
    world.Add(second, Name{"second"}); // another archetype, visited in a different order
    world.Add(second, Camera{});
    const Entity third = world.Create();
    world.Add(third, LocalTransform{});
    world.Add(third, Camera{});
    EXPECT_EQ(FindActiveCamera(world, 1.0f)->entity, second);
}

TEST(CameraView, ProjectionUsesTheCameraSettings) {
    Camera camera{90.0f, 0.5f, 50.0f, true};
    const CameraView view = MakeCameraView(camera, glm::mat4(1.0f), 1.0f);
    const glm::mat4 expected = glm::perspective(glm::radians(90.0f), 1.0f, 0.5f, 50.0f);
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            EXPECT_NEAR(view.projection[c][r], expected[c][r], 1e-5f);
        }
    }
    // Degenerate settings stay usable.
    const CameraView bad = MakeCameraView(Camera{0.0f, 0.0f, 0.0f, true}, glm::mat4(0.0f), 0.0f);
    EXPECT_GT(bad.farPlane, bad.nearPlane);
    EXPECT_FALSE(std::isnan(bad.view[0][0]));
}

} // namespace
} // namespace vt
