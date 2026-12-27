#include "gpu/ShadowRenderer.h"

#include <algorithm>
#include <bit>

#include "scene/SceneComponents.h"

namespace vt {

namespace {

constexpr wgpu::TextureFormat kAtlasFormat = wgpu::TextureFormat::Depth32Float;

wgpu::BindGroupLayoutEntry BufferEntry(u32 binding, wgpu::ShaderStage stages, wgpu::BufferBindingType type) {
    wgpu::BindGroupLayoutEntry entry;
    entry.binding = binding;
    entry.visibility = stages;
    entry.buffer.type = type;
    return entry;
}

} // namespace

ShadowRenderer::ShadowRenderer(GpuResources& resources, ShaderCompiler& shaders, const GpuDrawQueue& drawQueue,
                               const ShadowSettings& settings)
    : m_resources(resources), m_settings(settings) {
    const wgpu::Device& device = m_resources.Device();
    using S = wgpu::ShaderStage;
    using B = wgpu::BufferBindingType;

    wgpu::TextureDescriptor atlas;
    atlas.label = "shadow atlas";
    atlas.size = {settings.atlasSize, settings.atlasSize, 1};
    atlas.format = kAtlasFormat;
    atlas.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
    m_atlas = device.CreateTexture(&atlas);
    m_atlasView = m_atlas.CreateView();

    wgpu::SamplerDescriptor sampler;
    sampler.label = "shadow compare";
    sampler.compare = wgpu::CompareFunction::LessEqual;
    sampler.magFilter = wgpu::FilterMode::Linear;
    sampler.minFilter = wgpu::FilterMode::Linear;
    sampler.addressModeU = wgpu::AddressMode::ClampToEdge;
    sampler.addressModeV = wgpu::AddressMode::ClampToEdge;
    m_compareSampler = device.CreateSampler(&sampler);

    const wgpu::BindGroupLayoutEntry setupEntries[] = {BufferEntry(0, S::Compute, B::Uniform),
                                                       BufferEntry(1, S::Compute, B::ReadOnlyStorage),
                                                       BufferEntry(2, S::Compute, B::Storage)};
    wgpu::BindGroupLayoutDescriptor setupLayout;
    setupLayout.label = "shadow setup";
    setupLayout.entryCount = 3;
    setupLayout.entries = setupEntries;
    m_setupLayout = device.CreateBindGroupLayout(&setupLayout);
    const wgpu::BindGroupLayoutEntry passEntry = BufferEntry(0, S::Vertex, B::ReadOnlyStorage);
    wgpu::BindGroupLayoutDescriptor passLayout;
    passLayout.label = "shadow pass";
    passLayout.entryCount = 1;
    passLayout.entries = &passEntry;
    m_passLayout = device.CreateBindGroupLayout(&passLayout);

    // The views buffer always exists (at least one entry) so that dependants can bind it.
    m_viewCapacity = 8;
    wgpu::BufferDescriptor views;
    views.label = "shadow views";
    views.size = u64{m_viewCapacity} * sizeof(GpuShadowView);
    views.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
    m_views = device.CreateBuffer(&views);

    const wgpu::ShaderModule setupModule = shaders.Compile("engine/shading/shadow_setup.wgsl");
    const wgpu::ShaderModule depthModule = shaders.Compile("engine/shading/shadow_depth.wgsl");
    if (!setupModule || !depthModule) {
        return;
    }
    wgpu::PipelineLayoutDescriptor setupPipelineLayout;
    setupPipelineLayout.bindGroupLayoutCount = 1;
    setupPipelineLayout.bindGroupLayouts = &m_setupLayout;
    wgpu::ComputePipelineDescriptor setup;
    setup.label = "shadow setup";
    setup.layout = device.CreatePipelineLayout(&setupPipelineLayout);
    setup.compute.module = setupModule;
    setup.compute.entryPoint = "main";
    m_setupPipeline = device.CreateComputePipeline(&setup);

    const wgpu::BindGroupLayout layouts[] = {drawQueue.DrawLayout(), m_passLayout, drawQueue.EmptyLayout(),
                                             drawQueue.BatchLayout()};
    wgpu::PipelineLayoutDescriptor depthLayout;
    depthLayout.bindGroupLayoutCount = 4;
    depthLayout.bindGroupLayouts = layouts;
    const wgpu::VertexAttribute position{.format = wgpu::VertexFormat::Float32x3, .offset = 0, .shaderLocation = 0};
    wgpu::VertexBufferLayout vertexLayout;
    vertexLayout.arrayStride = sizeof(PackedVertex);
    vertexLayout.attributeCount = 1;
    vertexLayout.attributes = &position;
    wgpu::DepthStencilState depth;
    depth.format = kAtlasFormat;
    depth.depthWriteEnabled = wgpu::OptionalBool::True;
    depth.depthCompare = wgpu::CompareFunction::Less;
    depth.depthBias = 2;
    depth.depthBiasSlopeScale = 1.5f;
    wgpu::RenderPipelineDescriptor pipeline;
    pipeline.label = "shadow depth";
    pipeline.layout = device.CreatePipelineLayout(&depthLayout);
    pipeline.vertex.module = depthModule;
    pipeline.vertex.entryPoint = "vs_main";
    pipeline.vertex.bufferCount = 1;
    pipeline.vertex.buffers = &vertexLayout;
    pipeline.depthStencil = &depth;
    pipeline.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    pipeline.primitive.cullMode = wgpu::CullMode::Back;
    m_depthPipeline = device.CreateRenderPipeline(&pipeline);
}

ShadowRenderer::~ShadowRenderer() {
    m_setupGroup = nullptr;
    m_passGroup = nullptr;
    m_atlasView = nullptr;
    m_resources.Retire(std::move(m_atlas));
    m_resources.Retire(std::move(m_views));
}

void ShadowRenderer::SetPlan(const std::vector<ShadowViewRequest>& requests, const std::vector<GpuLight>& lights) {
    const u32 count = static_cast<u32>(requests.size());
    if (count > m_viewCapacity) {
        m_viewCapacity = std::bit_ceil(count);
        m_resources.Retire(std::move(m_views));
        wgpu::BufferDescriptor views;
        views.label = "shadow views";
        views.size = u64{m_viewCapacity} * sizeof(GpuShadowView);
        views.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
        m_views = m_resources.Device().CreateBuffer(&views);
        ++m_generation;
        m_bindingsDirty = true;
    }
    // Unused entries are zero (tile scale 0 = skipped by the setup shader).
    std::vector<GpuShadowView> views(m_viewCapacity, GpuShadowView{});
    m_tiles.clear();
    const f32 atlasSize = static_cast<f32>(m_settings.atlasSize);
    for (u32 i = 0; i < count; ++i) {
        const ShadowViewRequest& request = requests[i];
        const GpuLight& light = lights[request.light];
        GpuShadowView& view = views[i];
        view.tile[0] = static_cast<f32>(request.tile.x) / atlasSize;
        view.tile[1] = static_cast<f32>(request.tile.y) / atlasSize;
        view.tile[2] = static_cast<f32>(request.tile.size) / atlasSize;
        view.tile[3] = 1.0f / static_cast<f32>(request.tile.size);
        view.lightSlot = light.slot;
        view.kind = light.type == static_cast<u32>(LightType::Directional) ? 1u
                    : light.type == static_cast<u32>(LightType::Point)     ? 2u
                                                                           : 0u;
        view.splitNear = request.splitNear;
        view.splitFar = request.splitFar;
        view.params[0] = light.range;
        view.params[1] = light.cosOuter;
        view.params[3] = static_cast<f32>(request.cascade);
        m_tiles.push_back(request.tile);
    }
    m_resources.Queue().WriteBuffer(m_views, 0, views.data(), views.size() * sizeof(GpuShadowView));
    m_viewCount = count;
}

void ShadowRenderer::Update(const GpuScene& scene, const wgpu::Buffer& frameUniforms) {
    if (scene.Generation() != m_sceneGeneration || frameUniforms.Get() != m_frameUniforms.Get()) {
        m_bindingsDirty = true;
    }
    if (!m_bindingsDirty || !IsValid()) {
        return;
    }
    m_frameUniforms = frameUniforms;
    const wgpu::Device& device = m_resources.Device();
    const wgpu::BindGroupEntry setupEntries[] = {{.binding = 0, .buffer = frameUniforms},
                                                 {.binding = 1, .buffer = scene.WorldMatrices()},
                                                 {.binding = 2, .buffer = m_views}};
    wgpu::BindGroupDescriptor setup;
    setup.label = "shadow setup";
    setup.layout = m_setupLayout;
    setup.entryCount = 3;
    setup.entries = setupEntries;
    m_setupGroup = device.CreateBindGroup(&setup);
    const wgpu::BindGroupEntry passEntry{.binding = 0, .buffer = m_views};
    wgpu::BindGroupDescriptor pass;
    pass.label = "shadow pass";
    pass.layout = m_passLayout;
    pass.entryCount = 1;
    pass.entries = &passEntry;
    m_passGroup = device.CreateBindGroup(&pass);
    m_sceneGeneration = scene.Generation();
    m_bindingsDirty = false;
}

void ShadowRenderer::Setup(const wgpu::ComputePassEncoder& pass) const {
    if (!IsValid() || m_viewCount == 0 || !m_setupGroup) {
        return;
    }
    pass.SetPipeline(m_setupPipeline);
    pass.SetBindGroup(0, m_setupGroup);
    pass.DispatchWorkgroups((m_viewCapacity + 31) / 32);
}

void ShadowRenderer::Render(const wgpu::CommandEncoder& encoder, const GpuDrawQueue& drawQueue,
                            const GpuMeshPool& meshes) const {
    if (!IsValid() || m_viewCount == 0 || !m_passGroup) {
        return;
    }
    wgpu::RenderPassDepthStencilAttachment depth;
    depth.view = m_atlasView;
    depth.depthLoadOp = wgpu::LoadOp::Clear;
    depth.depthStoreOp = wgpu::StoreOp::Store;
    depth.depthClearValue = 1.0f;
    wgpu::RenderPassDescriptor descriptor;
    descriptor.label = "shadow atlas";
    descriptor.depthStencilAttachment = &depth;
    const wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&descriptor);
    pass.SetPipeline(m_depthPipeline);
    pass.SetBindGroup(1, m_passGroup);
    pass.SetBindGroup(2, drawQueue.EmptyGroup());
    for (u32 view = 0; view < m_viewCount; ++view) {
        const ShadowTile& tile = m_tiles[view];
        pass.SetViewport(static_cast<f32>(tile.x), static_cast<f32>(tile.y), static_cast<f32>(tile.size),
                         static_cast<f32>(tile.size), 0.0f, 1.0f);
        pass.SetScissorRect(tile.x, tile.y, tile.size, tile.size);
        drawQueue.Draw(pass, meshes, view + 1);
    }
    pass.End();
}

} // namespace vt
