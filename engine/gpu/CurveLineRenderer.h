#pragma once

// Draws curves as lines of constant pixel width (engine/shaders/geometry/curve_lines.wgsl) into the HDR
// target, after the forward pass: one instanced draw per CurveDraw, reading the curve's samples from
// GpuGeometry. Depth-tested draws are hidden behind scene geometry; depth is never written.

#include <span>
#include <unordered_map>

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuGeometry.h"
#include "gpu/GpuResources.h"
#include "gpu/ShaderCompiler.h"
#include "scene/CurveDraws.h"

namespace vt {

class CurveLineRenderer {
public:
    CurveLineRenderer(GpuResources& resources, ShaderCompiler& shaders, wgpu::TextureFormat colorFormat,
                      wgpu::TextureFormat depthFormat);
    ~CurveLineRenderer();
    VT_NON_MOVABLE(CurveLineRenderer);

    bool IsValid() const { return m_depthTested && m_overlay; }

    // Writes the draw parameters (call before the render pass; at most one Prepare per frame).
    void Prepare(std::span<const CurveDraw> draws, const GpuGeometry& geometry, const wgpu::Buffer& frameUniforms);
    // True if the prepared draws need a pass.
    bool HasDraws() const { return !m_prepared.empty(); }
    void Render(const wgpu::RenderPassEncoder& pass) const;

private:
    struct Prepared {
        u32 offset;      // dynamic uniform offset
        u32 segments;
        wgpu::BindGroup group;
        bool depthTest;
    };
    struct CurveGroup {
        u32 generation = 0;
        wgpu::BindGroup group;
    };

    GpuResources& m_resources;
    wgpu::BindGroupLayout m_frameLayout;
    wgpu::BindGroupLayout m_drawLayout;
    wgpu::RenderPipeline m_depthTested;
    wgpu::RenderPipeline m_overlay;
    wgpu::Buffer m_drawBuffer;
    u32 m_drawCapacity = 0;
    wgpu::BindGroup m_frameGroup;
    WGPUBuffer m_frameGroupSource = nullptr;
    std::unordered_map<u32, CurveGroup> m_curveGroups;
    std::vector<Prepared> m_prepared;
};

} // namespace vt
