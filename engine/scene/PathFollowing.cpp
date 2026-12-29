#include "scene/PathFollowing.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/quaternion.hpp>

#include "scene/SceneComponents.h"

namespace vt {

f64 AdvanceDistance(f64 distance, f64 delta, f64 length, bool wrap) {
    if (length <= 0.0) {
        return 0.0;
    }
    const f64 next = distance + delta;
    if (!wrap) {
        return std::clamp(next, 0.0, length);
    }
    const f64 wrapped = std::fmod(next, length);
    return wrapped < 0.0 ? wrapped + length : wrapped;
}

void UpdatePathFollowers(World& world, const GeometryLibrary& library, f32 deltaSeconds) {
    world.Select<PathFollower, LocalTransform>().Each([&](PathFollower& follower, LocalTransform& local) {
        const CurveAsset* curve = library.Curve(follower.curve);
        if (curve == nullptr) {
            return;
        }
        const f64 length = curve->arcLength.Length();
        const bool wrap = follower.loop || curve->nurbs.periodic;
        const f64 distance = AdvanceDistance(static_cast<f64>(follower.distance),
                                             static_cast<f64>(follower.speed) * static_cast<f64>(deltaSeconds), length, wrap);
        follower.distance = static_cast<f32>(distance);
        const CurveSample sample = EvaluateCurve(curve->nurbs, curve->arcLength.ParameterAt(curve->nurbs, distance), 1);
        local.position = glm::vec3(sample.position);
        if (follower.orient && glm::length(sample.d1) > 1e-9) {
            glm::vec3 forward = glm::normalize(glm::vec3(sample.d1));
            if (follower.speed < 0.0f) {
                forward = -forward; // face the way it moves
            }
            const glm::vec3 up = std::abs(forward.y) > 0.999f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
            local.rotation = glm::quatLookAt(forward, up);
        }
    });
}

} // namespace vt
