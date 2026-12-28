#include "gpu/LightClusters.h"

namespace vt {

namespace {
wgpu::BindGroupLayoutEntry ComputeEntry(u32 binding, wgpu::BufferBindingType type) {
    wgpu::BindGroupLayoutEntry entry;
    entry.binding = binding;
    entry.visibility = wgpu::ShaderStage::Compute;
    entry.buffer.type = type;
    return entry;
}
} // namespace

LightClusters::LightClusters(GpuResources& resources, ShaderCompiler& shaders) : m_resources(resources) {
    const wgpu::Device& device = m_resources.Device();
    using B = wgpu::BufferBindingType;
    const wgpu::BindGroupLayoutEntry entries[] = {ComputeEntry(0, B::Uniform), ComputeEntry(1, B::Uniform),
                                                  ComputeEntry(2, B::ReadOnlyStorage),
                                                  ComputeEntry(3, B::ReadOnlyStorage), ComputeEntry(4, B::Storage)};
    wgpu::BindGroupLayoutDescriptor layout;
    layout.label = "light clusters";
    layout.entryCount = std::size(entries);
    layout.entries = entries;
    m_layout = device.CreateBindGroupLayout(&layout);

    wgpu::BufferDescriptor params;
    params.label = "cluster params";
    params.size = 16;
    params.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_params = device.CreateBuffer(&params);
    wgpu::BufferDescriptor clusters;
    clusters.label = "light clusters";
    clusters.size = u64{kClusterCount} * kStride * 4;
    clusters.usage = wgpu::BufferUsage::Storage;
    m_clusters = device.CreateBuffer(&clusters);

    const wgpu::ShaderModule module = shaders.Compile("engine/shading/light_clusters.wgsl");
    if (!module) {
        return;
    }
    wgpu::PipelineLayoutDescriptor pipelineLayout;
    pipelineLayout.bindGroupLayoutCount = 1;
    pipelineLayout.bindGroupLayouts = &m_layout;
    wgpu::ComputePipelineDescriptor pipeline;
    pipeline.label = "light clusters";
    pipeline.layout = device.CreatePipelineLayout(&pipelineLayout);
    pipeline.compute.module = module;
    pipeline.compute.entryPoint = "main";
    m_pipeline = device.CreateComputePipeline(&pipeline);
}

LightClusters::~LightClusters() {
    m_group = nullptr;
    m_resources.Retire(std::move(m_params));
    m_resources.Retire(std::move(m_clusters));
}

void LightClusters::Update(const wgpu::Buffer& lights, u32 lightCount, const GpuScene& scene,
                           const wgpu::Buffer& frameUniforms) {
    if (lightCount != m_lightCount) {
        const u32 params[4] = {lightCount, 0, 0, 0};
        m_resources.Queue().WriteBuffer(m_params, 0, params, sizeof(params));
        m_lightCount = lightCount;
    }
    if (m_group && lights.Get() == m_boundLights.Get() && frameUniforms.Get() == m_boundFrame.Get() &&
        scene.Generation() == m_sceneGeneration) {
        return;
    }
    const wgpu::BindGroupEntry entries[] = {{.binding = 0, .buffer = frameUniforms},
                                            {.binding = 1, .buffer = m_params},
                                            {.binding = 2, .buffer = lights},
                                            {.binding = 3, .buffer = scene.WorldMatrices()},
                                            {.binding = 4, .buffer = m_clusters}};
    wgpu::BindGroupDescriptor group;
    group.label = "light clusters";
    group.layout = m_layout;
    group.entryCount = std::size(entries);
    group.entries = entries;
    m_group = m_resources.Device().CreateBindGroup(&group);
    m_boundLights = lights;
    m_boundFrame = frameUniforms;
    m_sceneGeneration = scene.Generation();
}

void LightClusters::Build(const wgpu::ComputePassEncoder& pass) const {
    if (!IsValid() || !m_group) {
        return;
    }
    pass.SetPipeline(m_pipeline);
    pass.SetBindGroup(0, m_group);
    pass.DispatchWorkgroups((kClusterCount + 63) / 64);
}

} // namespace vt
