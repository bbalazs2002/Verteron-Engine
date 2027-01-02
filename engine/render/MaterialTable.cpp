#include "render/MaterialTable.h"

#include <algorithm>
#include <cmath>

#include "core/Assert.h"

namespace vt {

f32 SrgbToLinear(f32 value) {
    return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}

GpuMaterial ToGpuMaterial(const MaterialDesc& desc) {
    return GpuMaterial{{desc.diffuse.r, desc.diffuse.g, desc.diffuse.b, desc.opacity},
                       {desc.specular.r, desc.specular.g, desc.specular.b, std::max(desc.shininess, 1.0f)},
                       {desc.ambient.r, desc.ambient.g, desc.ambient.b, 0.0f},
                       {desc.emission.r, desc.emission.g, desc.emission.b, 0.0f},
                       kNoRelief,
                       desc.reliefScale,
                       desc.uvScale,
                       0,
                       static_cast<u32>(desc.reliefMode),
                       {0, 0, 0}};
}

MaterialTable::MaterialTable() {
    MaterialDesc fallback;
    fallback.name = "Default";
    fallback.diffuse = glm::vec3(0.6f);
    fallback.specular = glm::vec3(0.2f);
    fallback.shininess = 32.0f;
    m_entries.push_back(ToGpuMaterial(fallback));
}

u32 MaterialTable::Add(const MaterialDesc& desc) {
    m_dirty = true;
    if (!m_free.empty()) {
        const u32 id = m_free.back();
        m_free.pop_back();
        m_entries[id] = ToGpuMaterial(desc);
        return id;
    }
    m_entries.push_back(ToGpuMaterial(desc));
    return static_cast<u32>(m_entries.size() - 1);
}

void MaterialTable::Update(u32 id, const MaterialDesc& desc) {
    VT_ASSERT(id < m_entries.size(), "unknown material id");
    const u32 layer = m_entries[id].reliefLayer; // the relief binding is not part of the descriptor
    const u32 steps = m_entries[id].reliefSteps;
    m_entries[id] = ToGpuMaterial(desc);
    m_entries[id].reliefLayer = layer;
    m_entries[id].reliefSteps = steps;
    m_dirty = true;
}

void MaterialTable::SetReliefLayer(u32 id, u32 layer, u32 steps) {
    VT_ASSERT(id < m_entries.size(), "unknown material id");
    m_entries[id].reliefLayer = layer;
    m_entries[id].reliefSteps = std::clamp(steps, 1u, kMaxReliefSteps); // the shader's RELIEF_MAX_STEPS
    m_dirty = true;
}

void MaterialTable::Remove(u32 id) {
    VT_ASSERT(id != kDefault && id < m_entries.size(), "the default material cannot be removed");
    m_entries[id] = m_entries[kDefault];
    m_free.push_back(id);
    m_dirty = true;
}

} // namespace vt
