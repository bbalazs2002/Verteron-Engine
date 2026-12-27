#pragma once

// Shadow maps in one depth atlas (Architecture: spot light = one 2D tile, directional = cascades).
// The CPU plans tiles (ShadowPlanner) and writes view requests; a compute pass derives the light matrices
// from GPU world matrices; the draw queue culls every shadow view along with the camera; this class then
// renders the casters depth-only into their tiles.

#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuDrawQueue.h"
#include "render/ShadowAtlas.h"

namespace vt {

// Matches `struct ShadowView` in engine/shaders/shading/shadows.wgsl (208 bytes).
struct GpuShadowView {
    f32 viewProjection[16]; // written by the GPU
    f32 frustum[24];        // written by the GPU
    f32 tile[4];            // uv offset xy, uv scale, 1 / tile texels
    u32 lightSlot;
    u32 kind; // 0 = spot, 1 = cascade, 2 = point (cube face)
    f32 splitNear;
    f32 splitFar;
    f32 params[4]; // range, cos_outer, texel world size (GPU), cube face (point)
};
static_assert(sizeof(GpuShadowView) == 208);

class ShadowRenderer {
public:
    ShadowRenderer(GpuResources& resources, ShaderCompiler& shaders, const GpuDrawQueue& drawQueue,
                   const ShadowSettings& settings);
    ~ShadowRenderer();
    VT_NON_MOVABLE(ShadowRenderer);

    bool IsValid() const { return static_cast<bool>(m_setupPipeline) && static_cast<bool>(m_depthPipeline); }

    // Writes the view requests of a new plan (call when the lights changed).
    void SetPlan(const std::vector<ShadowViewRequest>& views, const std::vector<GpuLight>& lights);
    // Rebuilds bind groups when inputs were replaced.
    void Update(const GpuScene& scene, const wgpu::Buffer& frameUniforms);
    // Records the matrix setup (after transform propagation, before culling).
    void Setup(const wgpu::ComputePassEncoder& pass) const;
    // Renders every shadow view into its tile (after culling).
    void Render(const wgpu::CommandEncoder& encoder, const GpuDrawQueue& drawQueue, const GpuMeshPool& meshes) const;

    u32 ViewCount() const { return m_viewCount; }
    const wgpu::Buffer& Views() const { return m_views; }
    const wgpu::TextureView& AtlasView() const { return m_atlasView; }
    const wgpu::Sampler& CompareSampler() const { return m_compareSampler; }
    // Changes when Views() is replaced.
    u32 Generation() const { return m_generation; }

private:
    GpuResources& m_resources;
    ShadowSettings m_settings;
    wgpu::BindGroupLayout m_setupLayout;
    wgpu::BindGroupLayout m_passLayout;
    wgpu::ComputePipeline m_setupPipeline;
    wgpu::RenderPipeline m_depthPipeline;
    wgpu::Texture m_atlas;
    wgpu::TextureView m_atlasView;
    wgpu::Sampler m_compareSampler;
    wgpu::Buffer m_views;
    u32 m_viewCapacity = 0;
    u32 m_viewCount = 0;
    std::vector<ShadowTile> m_tiles;
    wgpu::BindGroup m_setupGroup;
    wgpu::BindGroup m_passGroup;
    u32 m_sceneGeneration = 0xFFFFFFFFu;
    u32 m_generation = 0;
    bool m_bindingsDirty = true;
    wgpu::Buffer m_frameUniforms; // not owned
};

} // namespace vt
