#pragma once

// The game's view from the scene's Camera components (the runtime and the editor's game view).

#include <optional>

#include <glm/glm.hpp>

#include "ecs/World.h"
#include "scene/SceneComponents.h"

namespace vt {

struct CameraView {
    Entity entity;
    glm::mat4 view{1.0f};
    glm::mat4 projection{1.0f};
    glm::vec3 position{0.0f};
    f32 nearPlane = 0.1f;
    f32 farPlane = 500.0f;
};

struct ActiveCamera {
    Entity entity;
    Camera camera;
    glm::mat4 world{1.0f}; // the node's world matrix
};

// The active camera with the lowest entity index (with its world matrix), or nothing.
std::optional<ActiveCamera> FindActiveCameraPose(World& world);

// The active camera with the lowest entity index (a stable choice when a scene has several), or nothing if
// the scene has no active camera with a LocalTransform. `aspect` is width / height of the target.
std::optional<CameraView> FindActiveCamera(World& world, f32 aspect);

// View and projection of `camera` placed at the world matrix `world` (scale and shear are ignored).
CameraView MakeCameraView(const Camera& camera, const glm::mat4& world, f32 aspect);

} // namespace vt
