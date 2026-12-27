#include "gpu/ToneMapper.h"

namespace vt {

ToneMapper::ToneMapper(GpuResources& resources, ShaderCompiler& shaders, wgpu::TextureFormat outputFormat)
    : m_resources(resources) {
    const wgpu::Device& device = m_resources.Device();
    wgpu::BindGroupLayoutEntry entries[2];
    entries[0].binding = 0;
    entries[0].visibility = wgpu::ShaderStage::Fragment;
    entries[0].buffer.type = wgpu::BufferBindingType::Uniform;
    entries[1].binding = 1;
    entries[1].visibility = wgpu::ShaderStage::Fragment;
    entries[1].texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
    wgpu::BindGroupLayoutDescriptor layout;
    layout.label = "tone mapping";
    layout.entryCount = 2;
    layout.entries = entries;
    m_layout = device.CreateBindGroupLayout(&layout);

    wgpu::BufferDescriptor params;
    params.label = "tone params";
    params.size = 16;
    params.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_params = device.CreateBuffer(&params);
    SetExposure(1.0f);

    const wgpu::ShaderModule module = shaders.Compile("engine/post/tonemap.wgsl");
    if (!module) {
        return;
    }
    wgpu::PipelineLayoutDescriptor pipelineLayout;
    pipelineLayout.bindGroupLayoutCount = 1;
    pipelineLayout.bindGroupLayouts = &m_layout;
    wgpu::ColorTargetState target;
    target.format = outputFormat;
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fs_main";
    fragment.targetCount = 1;
    fragment.targets = &target;
    wgpu::RenderPipelineDescriptor pipeline;
    pipeline.label = "tone mapping";
    pipeline.layout = device.CreatePipelineLayout(&pipelineLayout);
    pipeline.vertex.module = module;
    pipeline.vertex.entryPoint = "vs_main";
    pipeline.fragment = &fragment;
    m_pipeline = device.CreateRenderPipeline(&pipeline);
}

ToneMapper::~ToneMapper() {
    m_group = nullptr;
    m_resources.Retire(std::move(m_params));
}

void ToneMapper::SetExposure(f32 exposure, ToneCurve curve) {
    struct {
        f32 exposure;
        u32 curve;
        u32 pad[2];
    } params{exposure, static_cast<u32>(curve), {0, 0}};
    m_resources.Queue().WriteBuffer(m_params, 0, &params, sizeof(params));
}

void ToneMapper::Render(const wgpu::CommandEncoder& encoder, const wgpu::TextureView& hdr,
                        const wgpu::TextureView& target) {
    if (!IsValid()) {
        return;
    }
    if (!m_group || m_groupSource != hdr.Get()) {
        const wgpu::BindGroupEntry entries[] = {{.binding = 0, .buffer = m_params}, {.binding = 1, .textureView = hdr}};
        wgpu::BindGroupDescriptor group;
        group.label = "tone mapping";
        group.layout = m_layout;
        group.entryCount = 2;
        group.entries = entries;
        m_group = m_resources.Device().CreateBindGroup(&group);
        m_groupSource = hdr.Get();
    }
    wgpu::RenderPassColorAttachment color;
    color.view = target;
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    wgpu::RenderPassDescriptor pass;
    pass.label = "tone mapping";
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &color;
    const wgpu::RenderPassEncoder render = encoder.BeginRenderPass(&pass);
    render.SetPipeline(m_pipeline);
    render.SetBindGroup(0, m_group);
    render.Draw(3);
    render.End();
}

} // namespace vt
