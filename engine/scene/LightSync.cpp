#include "scene/LightSync.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/Log.h"
#include "scene/SceneComponents.h"

namespace vt {

glm::vec3 SceneAmbient(const World& world) {
    glm::vec3 sum(0.0f);
    bool any = false;
    // A read-only query (const components); World has no const Select.
    const_cast<World&>(world).Select<const Light>().Each([&](const Light& light) {
        if (light.type == static_cast<u32>(LightType::Ambient)) {
            sum += light.color * std::max(light.intensity, 0.0f);
            any = true;
        }
    });
    return any ? sum : glm::vec3(kDefaultAmbient);
}

bool LightSync::Sync(const SceneSync& scene) {
    m_scratch.clear();
    m_world.Select<const LocalTransform, const Light>().EachWithEntity(
        [&](Entity entity, const LocalTransform&, const Light& light) {
            if (light.type > static_cast<u32>(LightType::Spot)) {
                return; // ambient lights: SceneAmbient
            }
            if (m_directionalOnly && light.type != static_cast<u32>(LightType::Directional)) {
                return;
            }
            const u32 slot = scene.SlotOf(entity);
            if (slot == kNoSlot) {
                return; // created after the scene sync; picked up next frame
            }
            const f32 outer = std::clamp(light.outerConeDegrees, 0.0f, 89.0f);
            const f32 inner = std::clamp(light.innerConeDegrees, 0.0f, outer);
            const f32 degreesToRadians = 3.14159265358979f / 180.0f;
            m_scratch.push_back(GpuLight{{light.color.r * light.intensity, light.color.g * light.intensity,
                                          light.color.b * light.intensity},
                                         light.type,
                                         slot,
                                         std::max(light.range, 1e-3f),
                                         std::cos(inner * degreesToRadians),
                                         std::cos(outer * degreesToRadians),
                                         light.castShadows && m_shadows ? 1u : 0u,
                                         kNoShadow,
                                         0,
                                         light.shadowBias});
        });
    if (m_scratch.size() > kMaxLights) {
        if (!m_warnedOverflow) {
            m_warnedOverflow = true;
            VT_LOG_WARN("lights: {} lights in the scene, only the first {} are used", m_scratch.size(), kMaxLights);
        }
        m_scratch.resize(kMaxLights);
    }
    // The shadow fields are owned by the shadow planner: carry them over so they do not count as a change.
    if (m_scratch.size() == m_lights.size()) {
        for (usize i = 0; i < m_scratch.size(); ++i) {
            m_scratch[i].shadowView = m_lights[i].shadowView;
            m_scratch[i].shadowCount = m_lights[i].shadowCount;
        }
    }
    const bool changed = m_scratch.size() != m_lights.size() ||
                         std::memcmp(m_scratch.data(), m_lights.data(), m_scratch.size() * sizeof(GpuLight)) != 0;
    if (changed) {
        m_lights.swap(m_scratch);
    }
    return changed;
}

} // namespace vt
