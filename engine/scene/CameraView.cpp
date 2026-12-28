#include "scene/CameraView.h"

#include <algorithm>

#include <glm/gtc/matrix_transform.hpp>

#include "scene/Hierarchy.h"

namespace vt {

CameraView MakeCameraView(const Camera& camera, const glm::mat4& world, f32 aspect) {
    CameraView result;
    result.position = glm::vec3(world[3]);
    // Orthonormal basis from the node's axes: forward is -Z, up is +Y (re-orthogonalized).
    glm::vec3 forward = -glm::vec3(world[2]);
    glm::vec3 up = glm::vec3(world[1]);
    if (glm::length(forward) < 1e-8f) {
        forward = glm::vec3(0, 0, -1);
    }
    forward = glm::normalize(forward);
    if (glm::length(glm::cross(forward, up)) < 1e-6f) {
        up = std::abs(forward.y) < 0.99f ? glm::vec3(0, 1, 0) : glm::vec3(0, 0, 1);
    }
    result.view = glm::lookAt(result.position, result.position + forward, glm::normalize(up));
    result.nearPlane = std::max(camera.nearPlane, 1e-4f);
    result.farPlane = std::max(camera.farPlane, result.nearPlane * 1.001f);
    const f32 fov = glm::radians(std::clamp(camera.fovDegrees, 1.0f, 179.0f));
    result.projection = glm::perspective(fov, aspect > 0.0f ? aspect : 1.0f, result.nearPlane, result.farPlane);
    return result;
}

std::optional<ActiveCamera> FindActiveCameraPose(World& world) {
    std::optional<ActiveCamera> best;
    world.Select<const Camera, const LocalTransform>().EachWithEntity(
        [&](Entity entity, const Camera& camera, const LocalTransform&) {
            if (camera.active && (!best || entity.index < best->entity.index)) {
                best = ActiveCamera{entity, camera, glm::mat4(1.0f)};
            }
        });
    if (best) {
        best->world = WorldMatrix(world, best->entity);
    }
    return best;
}

std::optional<CameraView> FindActiveCamera(World& world, f32 aspect) {
    const std::optional<ActiveCamera> pose = FindActiveCameraPose(world);
    if (!pose) {
        return std::nullopt;
    }
    CameraView view = MakeCameraView(pose->camera, pose->world, aspect);
    view.entity = pose->entity;
    return view;
}

} // namespace vt
