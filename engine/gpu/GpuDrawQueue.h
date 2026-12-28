#pragma once

// GPU-driven drawing of the scene's renderables (Architecture 6.2): draw batches per primitive, a compute
// culling pass that fills the indirect arguments and the visible-instance list, and one
// DrawIndexedIndirect per batch. The CPU work per frame is independent of the number of objects (it
// scales with the number of distinct primitives).
//
// Bind group convention for scene draw pipelines: 0 = frame + scene (DrawLayout()), 1 = pass,
// 2 = material, 3 = draw batch (BatchLayout(), dynamic offset). Pipelines build their layout from these.

#include <algorithm>
#include <memory>
#include <optional>

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuMeshPool.h"
#include "gpu/HiZPyramid.h"
#include "gpu/GpuScene.h"
#include "render/DrawBatches.h"

namespace vt {

class GpuDrawQueue {
public:
    GpuDrawQueue(GpuResources& resources, ShaderCompiler& shaders);
    ~GpuDrawQueue();
    VT_NON_MOVABLE(GpuDrawQueue);

    bool IsValid() const {
        return static_cast<bool>(m_cullPipeline) && static_cast<bool>(m_resetPipeline) &&
               static_cast<bool>(m_latePipeline);
    }

    // Rebuilds batches and bindings as needed. Call after GpuScene::Upload and GpuMeshPool::Flush.
    // Views: 0 = camera, 1..shadowViewCount = shadow views (frusta in `shadowViews`, written on the GPU).
    // With `occlusion` the camera uses two-pass occlusion culling against `hiz` (see culling.wgsl): the
    // early pass (view 0) draws what was visible last frame, the late pass (LateView()) what became visible.
    void Update(const SceneSync& sync, const GpuScene& scene, const GpuMeshPool& meshes,
                const wgpu::Buffer& frameUniforms, const wgpu::Buffer& shadowViews, u32 shadowViewCount,
                const HiZPyramid& hiz, bool occlusion);
    // Records the reset and culling dispatches for every view (after transform propagation and shadow
    // setup in the same pass).
    // `shadowViews` = false culls for the camera only (the shadow views draw nothing this frame).
    void Cull(const wgpu::ComputePassEncoder& pass, bool shadowViews = true) const;
    // Records the late occlusion test (after the Hi-Z pyramid was built from the early pass's depth).
    void CullLate(const wgpu::ComputePassEncoder& pass) const;
    // Issues the batches of `view` (or LateView()). The caller has set the pipeline (built with
    // DrawLayout/BatchLayout) and bind groups 1 and 2.
    void Draw(const wgpu::RenderPassEncoder& pass, const GpuMeshPool& meshes, u32 view = 0) const;
    u32 ViewCount() const { return m_viewCount; }
    u32 LateView() const { return m_viewCount; }
    bool OcclusionEnabled() const { return m_occlusion; }

    // Statistics readback: copies the indirect arguments after culling (call after the late culling pass
    // was recorded, at most one request in flight) and later reports the number of camera-visible instances
    // (early + late pass).
    void RequestVisibleCount(const wgpu::CommandEncoder& encoder);
    // Call after the frame was submitted: starts the asynchronous map of a requested readback.
    void BeginReadback();
    std::optional<u32> LastVisibleCount() const { return m_readback->visible; }
    // True while a requested readback has not been answered yet.
    bool ReadbackPending() const { return m_readback->requested || m_readback->pending; }

    const wgpu::BindGroupLayout& DrawLayout() const { return m_drawLayout; }
    const wgpu::BindGroupLayout& BatchLayout() const { return m_batchLayout; }
    const wgpu::BindGroupLayout& EmptyLayout() const { return m_emptyLayout; }
    // For pipelines that do not use group 1 or 2.
    const wgpu::BindGroup& EmptyGroup() const { return m_emptyGroup; }
    u32 BatchCount() const { return static_cast<u32>(m_batches.Batches().size()); }

private:
    void RebuildBatches(const SceneSync& sync, const GpuMeshPool& meshes);
    // Index (in u32) of the per-renderable visibility inside m_visible.
    u32 VisibilityOffset() const { return std::max(m_batches.InstanceCapacity(), 1u) * (m_viewCount + 1); }
    wgpu::Buffer CreateBuffer(const char* label, u64 size, wgpu::BufferUsage usage) const;

    GpuResources& m_resources;
    wgpu::BindGroupLayout m_cullLayout;
    wgpu::BindGroupLayout m_drawLayout;
    wgpu::BindGroupLayout m_batchLayout;
    wgpu::BindGroupLayout m_emptyLayout;
    wgpu::BindGroup m_emptyGroup;
    wgpu::ComputePipeline m_resetPipeline;
    wgpu::ComputePipeline m_cullPipeline;
    wgpu::ComputePipeline m_latePipeline;

    DrawBatches m_batches;
    u32 m_renderableCount = 0;
    u32 m_viewCount = 1; // camera + shadow views; one more slot (the late pass) follows them
    bool m_occlusion = false;
    u32 m_hizLevels = 0;
    u32 m_hizGeneration = 0xFFFFFFFFu;
    wgpu::TextureView m_hizView;
    wgpu::Buffer m_shadowViews; // not owned
    u32 m_meshContentVersion = 0xFFFFFFFFu;
    u32 m_sceneGeneration = 0xFFFFFFFFu;
    u32 m_meshGeneration = 0xFFFFFFFFu;
    bool m_bindingsDirty = true;

    wgpu::Buffer m_params;        // CullParams
    wgpu::Buffer m_primitiveDraw; // vec2u per primitive
    wgpu::Buffer m_drawArgs;      // 5 x u32 per batch
    wgpu::Buffer m_visible;       // instance lists [slot][capacity], then u32 visibility per renderable
    wgpu::Buffer m_batchUniforms; // DrawBatch per batch at 256-byte stride
    u64 m_primitiveDrawCapacity = 0;
    u64 m_drawArgsCapacity = 0;
    u64 m_visibleCapacity = 0;
    u64 m_batchUniformCapacity = 0;
    wgpu::BindGroup m_cullGroup;
    wgpu::BindGroup m_drawGroup;
    wgpu::BindGroup m_batchGroup;

    // Shared with the map callback, which can outlive this object.
    struct Readback {
        wgpu::Buffer buffer;
        u64 bytes = 0;
        u32 batches = 0;
        u32 lateSlot = 0;
        bool requested = false;
        bool pending = false;
        std::optional<u32> visible;
    };
    std::shared_ptr<Readback> m_readback = std::make_shared<Readback>();
};

} // namespace vt
