#include "TriangleApp.h"

#include <type_traits>
#include <variant>

#include "core/Log.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace vt {

namespace {

constexpr const char* kShader = R"(
struct Frame {
    time : f32,
    aspect : f32,
};
@group(0) @binding(0) var<uniform> frame : Frame;

struct VertexOut {
    @builtin(position) position : vec4f,
    @location(0) color : vec3f,
};

@vertex
fn vs_main(@builtin(vertex_index) index : u32) -> VertexOut {
    var corners = array<vec2f, 3>(vec2f(0.0, 0.6), vec2f(-0.52, -0.3), vec2f(0.52, -0.3));
    var colors = array<vec3f, 3>(vec3f(1.0, 0.35, 0.2), vec3f(0.2, 0.8, 0.4), vec3f(0.25, 0.45, 1.0));
    let c = cos(frame.time);
    let s = sin(frame.time);
    let p = corners[index];
    var out : VertexOut;
    out.position = vec4f((c * p.x - s * p.y) / frame.aspect, s * p.x + c * p.y, 0.0, 1.0);
    out.color = colors[index];
    return out;
}

@fragment
fn fs_main(input : VertexOut) -> @location(0) vec4f {
    return vec4f(input.color, 1.0);
}
)";

struct FrameUniforms {
    f32 time;
    f32 aspect;
    f32 padding[2];
};

#if VT_PLATFORM_WEB
// Shows a message in the page (the HTML shell provides window.verteronShowError).
EM_JS(void, vt_show_page_error, (const char* message), {
    if (window.verteronShowError) {
        window.verteronShowError(UTF8ToString(message));
    }
});
void ShowPageError(const std::string& message) {
    vt_show_page_error(message.c_str());
}
#else
void ShowPageError(const std::string&) {}
#endif

} // namespace

bool TriangleApp::Init(u32 width, u32 height) {
    m_gpu.Initialize("#canvas", width, height);
    return m_gpu.State() != GpuState::Failed;
}

bool TriangleApp::CreatePipeline() {
    const wgpu::Device& device = m_gpu.Device();

    wgpu::ShaderSourceWGSL source;
    source.code = kShader;
    wgpu::ShaderModuleDescriptor moduleDescriptor;
    moduleDescriptor.nextInChain = &source;
    moduleDescriptor.label = "triangle";
    const wgpu::ShaderModule module = device.CreateShaderModule(&moduleDescriptor);

    wgpu::BufferDescriptor bufferDescriptor;
    bufferDescriptor.label = "frame uniforms";
    bufferDescriptor.size = sizeof(FrameUniforms);
    bufferDescriptor.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_uniforms = device.CreateBuffer(&bufferDescriptor);

    wgpu::ColorTargetState colorTarget;
    colorTarget.format = m_gpu.SurfaceFormat();
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fs_main";
    fragment.targetCount = 1;
    fragment.targets = &colorTarget;

    wgpu::RenderPipelineDescriptor pipelineDescriptor;
    pipelineDescriptor.label = "triangle";
    pipelineDescriptor.vertex.module = module;
    pipelineDescriptor.vertex.entryPoint = "vs_main";
    pipelineDescriptor.fragment = &fragment;
    pipelineDescriptor.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    m_pipeline = device.CreateRenderPipeline(&pipelineDescriptor);

    wgpu::BindGroupEntry entry;
    entry.binding = 0;
    entry.buffer = m_uniforms;
    entry.size = sizeof(FrameUniforms);
    wgpu::BindGroupDescriptor bindGroupDescriptor;
    bindGroupDescriptor.layout = m_pipeline.GetBindGroupLayout(0);
    bindGroupDescriptor.entryCount = 1;
    bindGroupDescriptor.entries = &entry;
    m_bindGroup = device.CreateBindGroup(&bindGroupDescriptor);
    return static_cast<bool>(m_pipeline);
}

bool TriangleApp::Frame(const FrameInfo& frame) {
    switch (m_gpu.State()) {
    case GpuState::Ready:
        break;
    case GpuState::Failed:
    case GpuState::Lost:
        if (!m_failureReported) {
            m_failureReported = true;
            ShowPageError(m_gpu.State() == GpuState::Lost ? "The GPU device was lost." : m_gpu.FailureReason());
        }
        return true; // keep the page alive so the message stays visible
    default:
        return true; // still initializing
    }
    if (!m_pipeline && !CreatePipeline()) {
        return false;
    }

    const wgpu::Texture target = m_gpu.AcquireSurfaceTexture();
    if (!target) {
        return true;
    }

    const FrameUniforms uniforms{static_cast<f32>(frame.timeSeconds),
                                 static_cast<f32>(m_gpu.Width()) / static_cast<f32>(m_gpu.Height()),
                                 {0.0f, 0.0f}};
    m_gpu.Queue().WriteBuffer(m_uniforms, 0, &uniforms, sizeof(uniforms));

    wgpu::RenderPassColorAttachment color;
    color.view = target.CreateView();
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = {0.05, 0.05, 0.07, 1.0};
    wgpu::RenderPassDescriptor pass;
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &color;

    const wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    const wgpu::RenderPassEncoder renderPass = encoder.BeginRenderPass(&pass);
    renderPass.SetPipeline(m_pipeline);
    renderPass.SetBindGroup(0, m_bindGroup);
    renderPass.Draw(3);
    renderPass.End();
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_gpu.Queue().Submit(1, &commands);
    m_gpu.Present();
    return true;
}

void TriangleApp::OnEvent(const Event& event) {
    std::visit(
        [this](const auto& e) {
            if constexpr (std::is_same_v<std::decay_t<decltype(e)>, ResizeEvent>) {
                m_gpu.Resize(e.width, e.height);
            }
        },
        event);
}

void TriangleApp::Shutdown() {
    m_bindGroup = nullptr;
    if (m_uniforms) {
        m_uniforms.Destroy();
    }
    m_uniforms = nullptr;
    m_pipeline = nullptr;
    m_gpu.Shutdown();
}

} // namespace vt
