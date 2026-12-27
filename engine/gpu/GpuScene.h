#pragma once

// The scene on the GPU (Architecture 5.3, 6.2): node transforms and render records uploaded as deltas
// from SceneSync, world matrices computed by a compute pass, one dispatch per hierarchy level.
// World matrices never return to the CPU.

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuResources.h"
#include "gpu/ShaderCompiler.h"
#include "scene/SceneSync.h"

namespace vt {

class GpuScene {
public:
    GpuScene(GpuResources& resources, ShaderCompiler& shaders);
    ~GpuScene();
    VT_NON_MOVABLE(GpuScene);

    bool IsValid() const { return static_cast<bool>(m_pipeline); }

    // Uploads what changed according to `sync` (call after sync.Sync()).
    void Upload(const SceneSync& sync);
    // Records the transform propagation dispatches.
    void Propagate(const wgpu::ComputePassEncoder& pass) const;

    // Bindable outputs. Buffers are replaced when they grow: Generation() changes then.
    const wgpu::Buffer& WorldMatrices() const { return m_worldMatrices; }
    const wgpu::Buffer& NodeRenders() const { return m_renders; }
    const wgpu::Buffer& RenderableSlots() const { return m_renderable; }
    u32 RenderableCount() const { return m_renderableCount; }
    u32 Generation() const { return m_generation; }

private:
    void EnsureCapacity(const SceneSync& sync);
    void UploadLevels(const SceneSync& sync);
    wgpu::Buffer CreateBuffer(const char* label, u64 size, wgpu::BufferUsage usage) const;

    GpuResources& m_resources;
    wgpu::ComputePipeline m_pipeline;
    wgpu::BindGroupLayout m_sceneLayout;
    wgpu::BindGroupLayout m_levelLayout;

    u32 m_slotCapacity = 0;
    u32 m_orderCapacity = 0;
    u32 m_levelCapacity = 0;
    u32 m_renderableCapacity = 0;
    wgpu::Buffer m_transforms;    // GpuNodeTransform[slots]
    wgpu::Buffer m_renders;       // GpuNodeRender[slots]
    wgpu::Buffer m_worldMatrices; // mat4x4f[slots]
    wgpu::Buffer m_levelOrder;    // u32[nodes]
    wgpu::Buffer m_levelRanges;   // LevelRange per level at 256-byte stride (dynamic offset)
    wgpu::Buffer m_renderable;    // u32[renderables]
    wgpu::BindGroup m_sceneGroup;
    wgpu::BindGroup m_levelGroup;
    std::vector<u32> m_levelCounts;
    u32 m_renderableCount = 0;
    u32 m_generation = 0;
    bool m_bindingsDirty = true;
};

} // namespace vt
