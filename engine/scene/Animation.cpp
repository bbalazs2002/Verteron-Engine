#include "scene/Animation.h"

#include <glm/gtc/quaternion.hpp>

#include "scene/SceneComponents.h"

namespace vt {

void UpdateSpin(World& world, f32 deltaSeconds) {
    world.Select<LocalTransform, const Spin>().Each([deltaSeconds](LocalTransform& local, const Spin& spin) {
        const f32 length = glm::length(spin.axis);
        if (length < 1e-6f || spin.radiansPerSecond == 0.0f) {
            return;
        }
        const glm::quat step = glm::angleAxis(spin.radiansPerSecond * deltaSeconds, spin.axis / length);
        local.rotation = glm::normalize(local.rotation * step);
    });
}

} // namespace vt
