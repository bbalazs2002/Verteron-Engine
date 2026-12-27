#pragma once

// M0 smoke test: clears the canvas and draws a rotating triangle every frame.

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuContext.h"
#include "platform/Application.h"

namespace vt {

class TriangleApp final : public IApplication {
public:
    bool Init(u32 width, u32 height) override;
    bool Frame(const FrameInfo& frame) override;
    void OnEvent(const Event& event) override;
    void Shutdown() override;

private:
    bool CreatePipeline();

    GpuContext m_gpu;
    wgpu::RenderPipeline m_pipeline;
    wgpu::Buffer m_uniforms;
    wgpu::BindGroup m_bindGroup;
    bool m_failureReported = false;
};

} // namespace vt
