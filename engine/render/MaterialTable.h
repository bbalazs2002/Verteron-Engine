#pragma once

// Material parameters for the shading models, in one table that every draw indexes by
// MeshRenderer::material (GPU storage buffer, bind group 2). Colors are linear.

#include <vector>

#include "asset/MaterialDesc.h"
#include "core/Base.h"

namespace vt {

constexpr u32 kNoRelief = 0xFFFFFFFFu;

// Matches `struct Material` in engine/shaders/shading/lighting.wgsl (96 bytes).
struct GpuMaterial {
    f32 diffuse[4];  // rgb, opacity
    f32 specular[4]; // rgb, shininess (Blinn-Phong exponent)
    f32 ambient[4];  // rgb, unused
    f32 emission[4]; // rgb, unused
    u32 reliefLayer; // conemap array layer, kNoRelief = flat
    f32 reliefScale; // relief depth in uv units
    f32 uvScale;
    u32 reliefSteps; // cone steps (ConeStep) or linear steps (LinearSearch) per pixel
    u32 reliefMode;  // ReliefMode
    u32 reserved[3];
};
static_assert(sizeof(GpuMaterial) == 96);

GpuMaterial ToGpuMaterial(const MaterialDesc& desc);

// sRGB-encoded color component (0..1) to linear.
f32 SrgbToLinear(f32 value);

class MaterialTable {
public:
    MaterialTable(); // entry 0 is the default material (light grey, slightly glossy)

    u32 Add(const MaterialDesc& desc);
    void Update(u32 id, const MaterialDesc& desc);
    // Attaches a cone map layer (ConemapLibrary) to the material; kNoRelief detaches it.
    // `steps` is clamped to 1..kMaxReliefSteps (shaders/relief RELIEF_MAX_STEPS).
    static constexpr u32 kMaxReliefSteps = 256;
    void SetReliefLayer(u32 id, u32 layer, u32 steps = 24);
    // The id is reused by a later Add; draws that still reference it show the new material.
    void Remove(u32 id);

    const std::vector<GpuMaterial>& Entries() const { return m_entries; }
    u32 Count() const { return static_cast<u32>(m_entries.size()); }
    // Set by every change; the renderer uploads and clears it.
    bool Dirty() const { return m_dirty; }
    void ClearDirty() { m_dirty = false; }

    static constexpr u32 kDefault = 0;

private:
    std::vector<GpuMaterial> m_entries;
    std::vector<u32> m_free;
    bool m_dirty = true;
};

} // namespace vt
