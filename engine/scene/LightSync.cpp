#include "scene/LightSync.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/Log.h"
#include "scene/SceneComponents.h"

namespace vt {

bool LightSync::Sync(const SceneSync& scene) {
    m_scratch.clear();
    m_world.Select<const LocalTransform, const Light>().EachWithEntity(
        [&](Entity entity, const LocalTransform&, const Light& light) {
            const u32 slot = scene.SlotOf(entity);
            if (slot == kNoSlot) {
                return; // created after the scene sync; picked up next frame
            }
            const f32 outer = std::clamp(light.outerConeDegrees, 0.0f, 89.0f);
            const f32 inner = std::clamp(light.innerConeDegrees, 0.0f, outer);
            const f32 degreesToRadians = 3.14159265358979f / 180.0f;
            m_scratch.push_back(GpuLight{{light.color.r * light.intensity, light.color.g * light.intensity,
                                          light.color.b * light.intensity},
                                         std::min(light.type, static_cast<u32>(LightType::Spot)),
                                         slot,
                                         std::max(light.range, 1e-3f),
                                         std::cos(inner * degreesToRadians),
                                         std::cos(outer * degreesToRadians)});
        });
    if (m_scratch.size() > kMaxLights) {
        if (!m_warnedOverflow) {
            m_warnedOverflow = true;
            VT_LOG_WARN("lights: {} lights in the scene, only the first {} are used", m_scratch.size(), kMaxLights);
        }
        m_scratch.resize(kMaxLights);
    }
    const bool changed = m_scratch.size() != m_lights.size() ||
                         std::memcmp(m_scratch.data(), m_lights.data(), m_scratch.size() * sizeof(GpuLight)) != 0;
    if (changed) {
        m_lights.swap(m_scratch);
    }
    return changed;
}

} // namespace vt
