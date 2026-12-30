#pragma once

// GPU side of the game UI (docs/Architecture.md 10, engine/shaders/ui/ui.wgsl). The UI layer renders first: the
// SceneRenderer records RenderOccluders into the scene depth before the 3D passes (opaque panels and buttons at
// the near plane, so the depth test and the Hi-Z occlusion culling skip what they hide), and RenderQuads over
// the tone-mapped image at the end of the frame.

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuResources.h"
#include "gpu/ShaderCompiler.h"
#include "ui/UiFont.h"
#include "ui/UiSystem.h"

namespace vt {

class UiRenderer {
public:
    UiRenderer(GpuResources& resources, ShaderCompiler& shaders, wgpu::TextureFormat outputFormat,
               wgpu::TextureFormat depthFormat);
    ~UiRenderer();
    VT_NON_MOVABLE(UiRenderer);

    bool IsValid() const { return m_quadPipeline && m_occluderPipeline; }
    // Uploads the font's atlas (call again after loading another font).
    void SetFont(const UiFont& font);
    // Uploads the frame's draws for a target of `width` x `height`. `occlude`: also write the occluders.
    void Prepare(const UiDrawList& draws, u32 width, u32 height, bool occlude);
    bool HasQuads() const { return m_quadCount > 0; }
    bool HasOccluders() const { return m_occluderCount > 0; }

    // Into a depth-only render pass on the scene depth (cleared to 1 by that pass).
    void RenderOccluders(const wgpu::RenderPassEncoder& pass) const;
    // Into a colour pass on the display-encoded output (load op load).
    void RenderQuads(const wgpu::RenderPassEncoder& pass) const;

private:
    void EnsureBuffer(wgpu::Buffer& buffer, u32& capacity, u32 count, u32 stride, const char* label);
    void Rebind();

    GpuResources& m_resources;
    wgpu::BindGroupLayout m_layout;
    wgpu::RenderPipeline m_quadPipeline;
    wgpu::RenderPipeline m_occluderPipeline;
    wgpu::Buffer m_screen;
    wgpu::Buffer m_quads;
    wgpu::Buffer m_occluders;
    u32 m_quadCapacity = 0;
    u32 m_occluderCapacity = 0;
    u32 m_quadCount = 0;
    u32 m_occluderCount = 0;
    wgpu::Texture m_atlas;
    wgpu::TextureView m_atlasView;
    wgpu::Sampler m_sampler;
    wgpu::BindGroup m_group;
    bool m_groupDirty = true;
};

} // namespace vt
