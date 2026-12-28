#include "gpu/ForwardRenderer.h"

#include <algorithm>
#include <bit>
#include <string>

namespace vt {

namespace {

wgpu::BindGroupLayoutEntry Entry(u32 binding, wgpu::BufferBindingType type) {
    wgpu::BindGroupLayoutEntry entry;
    entry.binding = binding;
    entry.visibility = wgpu::ShaderStage::Fragment;
    entry.buffer.type = type;
    return entry;
}

} // namespace

ForwardRenderer::ForwardRenderer(GpuResources& resources, ShaderCompiler& shaders, const GpuDrawQueue& drawQueue,
                                 const ShadowRenderer& shadows, const ConemapLibrary& conemaps,
                                 const LightClusters& clusters, const IShadingModel& shadingModel,
                                 wgpu::TextureFormat colorFormat, wgpu::TextureFormat depthFormat)
    : m_resources(resources), m_shadows(shadows), m_conemaps(conemaps), m_clusters(clusters),
      m_shadingModel(shadingModel) {
    const wgpu::Device& device = m_resources.Device();
    wgpu::SamplerDescriptor relief;
    relief.label = "relief";
    relief.addressModeU = wgpu::AddressMode::Repeat;
    relief.addressModeV = wgpu::AddressMode::Repeat;
    relief.magFilter = wgpu::FilterMode::Linear;
    relief.minFilter = wgpu::FilterMode::Linear;
    m_reliefSampler = device.CreateSampler(&relief);
    wgpu::BindGroupLayoutEntry atlasEntry;
    atlasEntry.binding = 3;
    atlasEntry.visibility = wgpu::ShaderStage::Fragment;
    atlasEntry.texture.sampleType = wgpu::TextureSampleType::Depth;
    atlasEntry.texture.viewDimension = wgpu::TextureViewDimension::e2D;
    wgpu::BindGroupLayoutEntry samplerEntry;
    samplerEntry.binding = 4;
    samplerEntry.visibility = wgpu::ShaderStage::Fragment;
    samplerEntry.sampler.type = wgpu::SamplerBindingType::Comparison;
    const wgpu::BindGroupLayoutEntry passEntries[] = {Entry(0, wgpu::BufferBindingType::Uniform),
                                                      Entry(1, wgpu::BufferBindingType::ReadOnlyStorage),
                                                      Entry(2, wgpu::BufferBindingType::ReadOnlyStorage), atlasEntry,
                                                      samplerEntry, Entry(5, wgpu::BufferBindingType::ReadOnlyStorage)};
    wgpu::BindGroupLayoutDescriptor passLayout;
    passLayout.label = "forward pass";
    passLayout.entryCount = std::size(passEntries);
    passLayout.entries = passEntries;
    m_passLayout = device.CreateBindGroupLayout(&passLayout);
    wgpu::BindGroupLayoutEntry conemapEntry;
    conemapEntry.binding = 1;
    conemapEntry.visibility = wgpu::ShaderStage::Fragment;
    conemapEntry.texture.sampleType = wgpu::TextureSampleType::Float;
    conemapEntry.texture.viewDimension = wgpu::TextureViewDimension::e2DArray;
    wgpu::BindGroupLayoutEntry reliefSamplerEntry;
    reliefSamplerEntry.binding = 2;
    reliefSamplerEntry.visibility = wgpu::ShaderStage::Fragment;
    reliefSamplerEntry.sampler.type = wgpu::SamplerBindingType::Filtering;
    const wgpu::BindGroupLayoutEntry materialEntries[] = {Entry(0, wgpu::BufferBindingType::ReadOnlyStorage),
                                                          conemapEntry, reliefSamplerEntry};
    wgpu::BindGroupLayoutDescriptor materialLayout;
    materialLayout.label = "materials";
    materialLayout.entryCount = std::size(materialEntries);
    materialLayout.entries = materialEntries;
    m_materialLayout = device.CreateBindGroupLayout(&materialLayout);

    wgpu::BufferDescriptor uniforms;
    uniforms.label = "forward pass uniforms";
    uniforms.size = 16;
    uniforms.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_passUniforms = device.CreateBuffer(&uniforms);
    EnsureBuffer(m_lights, m_lightCapacity, sizeof(GpuLight), "lights");
    EnsureBuffer(m_materials, m_materialCapacity, sizeof(GpuMaterial), "materials");

    const wgpu::ShaderModule module = shaders.Compile(
        "engine/shading/forward.wgsl", {{"SHADING_MODEL", std::string(shadingModel.PermutationValue())}});
    if (!module) {
        return;
    }
    const wgpu::BindGroupLayout layouts[] = {drawQueue.DrawLayout(), m_passLayout, m_materialLayout,
                                             drawQueue.BatchLayout()};
    wgpu::PipelineLayoutDescriptor layoutDescriptor;
    layoutDescriptor.bindGroupLayoutCount = 4;
    layoutDescriptor.bindGroupLayouts = layouts;
    const wgpu::PipelineLayout pipelineLayout = device.CreatePipelineLayout(&layoutDescriptor);

    const wgpu::VertexAttribute attributes[] = {
        {.format = wgpu::VertexFormat::Float32x3, .offset = 0, .shaderLocation = 0},
        {.format = wgpu::VertexFormat::Float32x3, .offset = 12, .shaderLocation = 1},
        {.format = wgpu::VertexFormat::Float32x2, .offset = 24, .shaderLocation = 2},
    };
    wgpu::VertexBufferLayout vertexLayout;
    vertexLayout.arrayStride = sizeof(PackedVertex);
    vertexLayout.attributeCount = 3;
    vertexLayout.attributes = attributes;

    wgpu::ColorTargetState colorTarget;
    colorTarget.format = colorFormat;
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fs_main";
    fragment.targetCount = 1;
    fragment.targets = &colorTarget;
    wgpu::DepthStencilState depth;
    depth.format = depthFormat;
    depth.depthWriteEnabled = wgpu::OptionalBool::True;
    depth.depthCompare = wgpu::CompareFunction::Less;

    const std::string label = "forward " + std::string(shadingModel.Name());
    wgpu::RenderPipelineDescriptor pipeline;
    pipeline.label = label.c_str();
    pipeline.layout = pipelineLayout;
    pipeline.vertex.module = module;
    pipeline.vertex.entryPoint = "vs_main";
    pipeline.vertex.bufferCount = 1;
    pipeline.vertex.buffers = &vertexLayout;
    pipeline.fragment = &fragment;
    pipeline.depthStencil = &depth;
    pipeline.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    pipeline.primitive.cullMode = wgpu::CullMode::Back;
    m_pipeline = device.CreateRenderPipeline(&pipeline);
}

ForwardRenderer::~ForwardRenderer() {
    m_passGroup = nullptr;
    m_materialGroup = nullptr;
    m_resources.Retire(std::move(m_passUniforms));
    m_resources.Retire(std::move(m_lights));
    m_resources.Retire(std::move(m_materials));
}

void ForwardRenderer::EnsureBuffer(wgpu::Buffer& buffer, u64& capacity, u64 required, const char* label) {
    required = std::max<u64>(required, 64);
    if (buffer && required <= capacity) {
        return;
    }
    capacity = std::bit_ceil(required);
    m_resources.Retire(std::move(buffer));
    wgpu::BufferDescriptor descriptor;
    descriptor.label = label;
    descriptor.size = capacity;
    descriptor.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
    buffer = m_resources.Device().CreateBuffer(&descriptor);
    if (&buffer == &m_lights) {
        m_passGroupDirty = true;
    } else {
        m_materialGroupDirty = true;
    }
}

void ForwardRenderer::Update(const std::vector<GpuLight>& lights, bool lightsChanged, MaterialTable& materials) {
    const wgpu::Queue& queue = m_resources.Queue();
    if (lightsChanged || m_passGroupDirty) {
        EnsureBuffer(m_lights, m_lightCapacity, lights.size() * sizeof(GpuLight), "lights");
        if (!lights.empty()) {
            queue.WriteBuffer(m_lights, 0, lights.data(), lights.size() * sizeof(GpuLight));
        }
        const u32 uniforms[4] = {static_cast<u32>(lights.size()), 0, 0, 0};
        queue.WriteBuffer(m_passUniforms, 0, uniforms, sizeof(uniforms));
    }
    if (materials.Dirty() || m_materialGroupDirty) {
        EnsureBuffer(m_materials, m_materialCapacity, materials.Count() * sizeof(GpuMaterial), "materials");
        queue.WriteBuffer(m_materials, 0, materials.Entries().data(), materials.Count() * sizeof(GpuMaterial));
        materials.ClearDirty();
    }
    const wgpu::Device& device = m_resources.Device();
    if (m_shadows.Generation() != m_shadowGeneration) {
        m_passGroupDirty = true;
    }
    if (m_passGroupDirty) {
        const wgpu::BindGroupEntry entries[] = {{.binding = 0, .buffer = m_passUniforms},
                                                {.binding = 1, .buffer = m_lights},
                                                {.binding = 2, .buffer = m_shadows.Views()},
                                                {.binding = 3, .textureView = m_shadows.AtlasView()},
                                                {.binding = 4, .sampler = m_shadows.CompareSampler()},
                                                {.binding = 5, .buffer = m_clusters.Clusters()}};
        m_shadowGeneration = m_shadows.Generation();
        wgpu::BindGroupDescriptor group;
        group.label = "forward pass";
        group.layout = m_passLayout;
        group.entryCount = std::size(entries);
        group.entries = entries;
        m_passGroup = device.CreateBindGroup(&group);
        m_passGroupDirty = false;
    }
    if (m_conemaps.Generation() != m_conemapGeneration) {
        m_materialGroupDirty = true;
    }
    if (m_materialGroupDirty) {
        const wgpu::BindGroupEntry entries[] = {{.binding = 0, .buffer = m_materials},
                                                {.binding = 1, .textureView = m_conemaps.ArrayView()},
                                                {.binding = 2, .sampler = m_reliefSampler}};
        m_conemapGeneration = m_conemaps.Generation();
        wgpu::BindGroupDescriptor group;
        group.label = "materials";
        group.layout = m_materialLayout;
        group.entryCount = std::size(entries);
        group.entries = entries;
        m_materialGroup = device.CreateBindGroup(&group);
        m_materialGroupDirty = false;
    }
}

void ForwardRenderer::Render(const wgpu::RenderPassEncoder& pass, const GpuDrawQueue& drawQueue,
                             const GpuMeshPool& meshes, u32 view) const {
    if (!IsValid() || !m_passGroup || !m_materialGroup) {
        return;
    }
    pass.SetPipeline(m_pipeline);
    pass.SetBindGroup(1, m_passGroup);
    pass.SetBindGroup(2, m_materialGroup);
    drawQueue.Draw(pass, meshes, view);
}

} // namespace vt
