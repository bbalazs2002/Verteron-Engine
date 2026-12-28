#pragma once

// Final pass of the scene renderer: maps the HDR scene color (rgba16float) to the output format with an
// exposure and a filmic tone curve (engine/shaders/post/tonemap.wgsl).

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuResources.h"
#include "gpu/ShaderCompiler.h"

namespace vt {

enum class ToneCurve : u32 { AcesFit = 0, Clamp = 1 };

class ToneMapper {
public:
    ToneMapper(GpuResources& resources, ShaderCompiler& shaders, wgpu::TextureFormat outputFormat);
    ~ToneMapper();
    VT_NON_MOVABLE(ToneMapper);

    bool IsValid() const { return static_cast<bool>(m_pipeline); }
    void SetExposure(f32 exposure, ToneCurve curve = ToneCurve::AcesFit);
    // Draws into `target` (load op clear, full viewport). `hdr` must have the size of `target`.
    void Render(const wgpu::CommandEncoder& encoder, const wgpu::TextureView& hdr, const wgpu::TextureView& target);

private:
    GpuResources& m_resources;
    wgpu::BindGroupLayout m_layout;
    wgpu::RenderPipeline m_pipeline;
    wgpu::Buffer m_params;
    wgpu::BindGroup m_group;
    // The HDR view m_group was built for. Held, not a raw handle: on the web a released handle's id is
    // reused by the next object, and a raw comparison kept a bind group of a destroyed texture.
    wgpu::TextureView m_groupSource;
};

} // namespace vt
