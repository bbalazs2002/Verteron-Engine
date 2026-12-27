#pragma once

// Forward scene pass: draws the draw queue's batches with the selected shading model, the scene lights
// and the material table. Owns the pass (group 1) and material (group 2) resources.

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuDrawQueue.h"
#include "render/MaterialTable.h"
#include "render/ShadingModel.h"
#include "scene/LightSync.h"

namespace vt {

class ForwardRenderer {
public:
    ForwardRenderer(GpuResources& resources, ShaderCompiler& shaders, const GpuDrawQueue& drawQueue,
                    const IShadingModel& shadingModel, wgpu::TextureFormat colorFormat,
                    wgpu::TextureFormat depthFormat);
    ~ForwardRenderer();
    VT_NON_MOVABLE(ForwardRenderer);

    bool IsValid() const { return static_cast<bool>(m_pipeline); }
    const IShadingModel& ShadingModel() const { return m_shadingModel; }

    // Uploads changed lights and materials.
    void Update(const std::vector<GpuLight>& lights, bool lightsChanged, MaterialTable& materials);
    void Render(const wgpu::RenderPassEncoder& pass, const GpuDrawQueue& drawQueue, const GpuMeshPool& meshes) const;

private:
    void EnsureBuffer(wgpu::Buffer& buffer, u64& capacity, u64 required, const char* label);

    GpuResources& m_resources;
    const IShadingModel& m_shadingModel;
    wgpu::BindGroupLayout m_passLayout;
    wgpu::BindGroupLayout m_materialLayout;
    wgpu::RenderPipeline m_pipeline;
    wgpu::Buffer m_passUniforms;
    wgpu::Buffer m_lights;
    wgpu::Buffer m_materials;
    u64 m_lightCapacity = 0;
    u64 m_materialCapacity = 0;
    wgpu::BindGroup m_passGroup;
    wgpu::BindGroup m_materialGroup;
    bool m_passGroupDirty = true;
    bool m_materialGroupDirty = true;
};

} // namespace vt
