#pragma once

// Clustered forward+ light lists (engine/shaders/shading/light_clusters.wgsl): a compute pass assigns the
// scene lights to view-space clusters every frame, so the forward shader only evaluates the lights that
// can reach a fragment. The light buffer itself belongs to the forward renderer.

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuResources.h"
#include "gpu/GpuScene.h"
#include "gpu/ShaderCompiler.h"

namespace vt {

class LightClusters {
public:
    // Must match engine/shaders/shading/clusters.wgsl.
    static constexpr u32 kTilesX = 16;
    static constexpr u32 kTilesY = 9;
    static constexpr u32 kSlices = 24;
    static constexpr u32 kMaxLightsPerCluster = 63;
    static constexpr u32 kStride = 64;
    static constexpr u32 kClusterCount = kTilesX * kTilesY * kSlices;

    LightClusters(GpuResources& resources, ShaderCompiler& shaders);
    ~LightClusters();
    VT_NON_MOVABLE(LightClusters);

    bool IsValid() const { return static_cast<bool>(m_pipeline); }

    void Update(const wgpu::Buffer& lights, u32 lightCount, const GpuScene& scene, const wgpu::Buffer& frameUniforms);
    // Records the assignment (after transform propagation, before the forward pass).
    void Build(const wgpu::ComputePassEncoder& pass) const;

    // Fixed for the lifetime of the object.
    const wgpu::Buffer& Clusters() const { return m_clusters; }

private:
    GpuResources& m_resources;
    wgpu::BindGroupLayout m_layout;
    wgpu::ComputePipeline m_pipeline;
    wgpu::Buffer m_params;
    wgpu::Buffer m_clusters;
    wgpu::BindGroup m_group;
    // Held (not raw handles): a released handle's id can be reused by a new object on the web, so a raw
    // comparison could keep a bind group of a destroyed buffer.
    wgpu::Buffer m_boundLights;
    wgpu::Buffer m_boundFrame;
    u32 m_sceneGeneration = 0xFFFFFFFFu;
    u32 m_lightCount = 0xFFFFFFFFu;
};

} // namespace vt
