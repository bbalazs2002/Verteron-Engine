#include "gpu/UiRenderer.h"

#include <algorithm>
#include <bit>

namespace vt {
namespace {

struct ScreenGpu {
    f32 size[2];
    f32 pad[2];
};

wgpu::Texture MakeAtlas(const wgpu::Device& device, const wgpu::Queue& queue, u32 size, const u8* pixels) {
    wgpu::TextureDescriptor descriptor;
    descriptor.label = "ui font atlas";
    descriptor.size = {size, size, 1};
    descriptor.format = wgpu::TextureFormat::R8Unorm;
    descriptor.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
    wgpu::Texture texture = device.CreateTexture(&descriptor);
    wgpu::TexelCopyTextureInfo destination;
    destination.texture = texture;
    wgpu::TexelCopyBufferLayout layout;
    layout.bytesPerRow = size; // R8: one byte per texel (the queue allows any row pitch)
    layout.rowsPerImage = size;
    queue.WriteTexture(&destination, pixels, static_cast<usize>(size) * size, &layout, &descriptor.size);
    return texture;
}

} // namespace

UiRenderer::UiRenderer(GpuResources& resources, ShaderCompiler& shaders, wgpu::TextureFormat outputFormat,
                       wgpu::TextureFormat depthFormat)
    : m_resources(resources) {
    const wgpu::Device& device = m_resources.Device();
    wgpu::BindGroupLayoutEntry entries[5];
    entries[0].binding = 0;
    entries[0].visibility = wgpu::ShaderStage::Vertex;
    entries[0].buffer.type = wgpu::BufferBindingType::Uniform;
    entries[1].binding = 1;
    entries[1].visibility = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment;
    entries[1].buffer.type = wgpu::BufferBindingType::ReadOnlyStorage;
    entries[2].binding = 2;
    entries[2].visibility = wgpu::ShaderStage::Vertex;
    entries[2].buffer.type = wgpu::BufferBindingType::ReadOnlyStorage;
    entries[3].binding = 3;
    entries[3].visibility = wgpu::ShaderStage::Fragment;
    entries[3].texture.sampleType = wgpu::TextureSampleType::Float;
    entries[4].binding = 4;
    entries[4].visibility = wgpu::ShaderStage::Fragment;
    entries[4].sampler.type = wgpu::SamplerBindingType::Filtering;
    wgpu::BindGroupLayoutDescriptor layout;
    layout.label = "ui";
    layout.entryCount = 5;
    layout.entries = entries;
    m_layout = device.CreateBindGroupLayout(&layout);

    wgpu::SamplerDescriptor sampler;
    sampler.label = "ui font";
    sampler.magFilter = wgpu::FilterMode::Linear;
    sampler.minFilter = wgpu::FilterMode::Linear;
    m_sampler = device.CreateSampler(&sampler);

    wgpu::BufferDescriptor screen;
    screen.label = "ui screen";
    screen.size = sizeof(ScreenGpu);
    screen.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_screen = device.CreateBuffer(&screen);
    EnsureBuffer(m_quads, m_quadCapacity, 1, sizeof(UiQuad), "ui quads");
    EnsureBuffer(m_occluders, m_occluderCapacity, 1, sizeof(glm::vec4), "ui occluders");
    const u8 blank = 0;
    m_atlas = MakeAtlas(device, m_resources.Queue(), 1, &blank);
    m_atlasView = m_atlas.CreateView();

    const wgpu::ShaderModule module = shaders.Compile("engine/ui/ui.wgsl");
    if (!module) {
        return;
    }
    wgpu::PipelineLayoutDescriptor pipelineLayout;
    pipelineLayout.bindGroupLayoutCount = 1;
    pipelineLayout.bindGroupLayouts = &m_layout;
    const wgpu::PipelineLayout sharedLayout = device.CreatePipelineLayout(&pipelineLayout);

    // Quads: premultiplied alpha over the output, no depth.
    wgpu::BlendState blend;
    blend.color = {wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::OneMinusSrcAlpha};
    blend.alpha = {wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::OneMinusSrcAlpha};
    wgpu::ColorTargetState target;
    target.format = outputFormat;
    target.blend = &blend;
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fs_main";
    fragment.targetCount = 1;
    fragment.targets = &target;
    wgpu::RenderPipelineDescriptor quads;
    quads.label = "ui quads";
    quads.layout = sharedLayout;
    quads.vertex.module = module;
    quads.vertex.entryPoint = "vs_main";
    quads.fragment = &fragment;
    quads.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    m_quadPipeline = device.CreateRenderPipeline(&quads);

    // Occluders: depth only, always written at the near plane.
    wgpu::DepthStencilState depth;
    depth.format = depthFormat;
    depth.depthWriteEnabled = wgpu::OptionalBool::True;
    depth.depthCompare = wgpu::CompareFunction::Always;
    wgpu::RenderPipelineDescriptor occluders;
    occluders.label = "ui occluders";
    occluders.layout = sharedLayout;
    occluders.vertex.module = module;
    occluders.vertex.entryPoint = "vs_occluder";
    occluders.depthStencil = &depth;
    occluders.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    m_occluderPipeline = device.CreateRenderPipeline(&occluders);
}

UiRenderer::~UiRenderer() {
    m_group = nullptr;
    m_atlasView = nullptr;
    m_resources.Retire(std::move(m_atlas));
    m_resources.Retire(std::move(m_quads));
    m_resources.Retire(std::move(m_occluders));
    m_resources.Retire(std::move(m_screen));
}

void UiRenderer::EnsureBuffer(wgpu::Buffer& buffer, u32& capacity, u32 count, u32 stride, const char* label) {
    if (buffer && count <= capacity) {
        return;
    }
    capacity = std::max(64u, std::bit_ceil(count));
    m_resources.Retire(std::move(buffer));
    wgpu::BufferDescriptor descriptor;
    descriptor.label = label;
    descriptor.size = u64{capacity} * stride;
    descriptor.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
    buffer = m_resources.Device().CreateBuffer(&descriptor);
    m_groupDirty = true;
}

void UiRenderer::SetFont(const UiFont& font) {
    if (!font.IsLoaded()) {
        return;
    }
    m_atlasView = nullptr;
    m_resources.Retire(std::move(m_atlas));
    m_atlas = MakeAtlas(m_resources.Device(), m_resources.Queue(), font.AtlasSize(), font.Atlas().data());
    m_atlasView = m_atlas.CreateView();
    m_groupDirty = true;
}

void UiRenderer::Prepare(const UiDrawList& draws, u32 width, u32 height, bool occlude) {
    m_quadCount = static_cast<u32>(draws.quads.size());
    m_occluderCount = occlude ? static_cast<u32>(draws.occluders.size()) : 0u;
    if (!IsValid() || (m_quadCount == 0 && m_occluderCount == 0)) {
        m_quadCount = 0;
        m_occluderCount = 0;
        return;
    }
    EnsureBuffer(m_quads, m_quadCapacity, m_quadCount, sizeof(UiQuad), "ui quads");
    EnsureBuffer(m_occluders, m_occluderCapacity, m_occluderCount, sizeof(glm::vec4), "ui occluders");
    const wgpu::Queue& queue = m_resources.Queue();
    const ScreenGpu screen{{static_cast<f32>(width), static_cast<f32>(height)}, {0.0f, 0.0f}};
    queue.WriteBuffer(m_screen, 0, &screen, sizeof(screen));
    if (m_quadCount > 0) {
        queue.WriteBuffer(m_quads, 0, draws.quads.data(), sizeof(UiQuad) * m_quadCount);
    }
    if (m_occluderCount > 0) {
        queue.WriteBuffer(m_occluders, 0, draws.occluders.data(), sizeof(glm::vec4) * m_occluderCount);
    }
    if (m_groupDirty) {
        Rebind();
    }
}

void UiRenderer::Rebind() {
    const wgpu::BindGroupEntry entries[] = {
        {.binding = 0, .buffer = m_screen},
        {.binding = 1, .buffer = m_quads},
        {.binding = 2, .buffer = m_occluders},
        {.binding = 3, .textureView = m_atlasView},
        {.binding = 4, .sampler = m_sampler},
    };
    wgpu::BindGroupDescriptor group;
    group.label = "ui";
    group.layout = m_layout;
    group.entryCount = 5;
    group.entries = entries;
    m_group = m_resources.Device().CreateBindGroup(&group);
    m_groupDirty = false;
}

void UiRenderer::RenderOccluders(const wgpu::RenderPassEncoder& pass) const {
    if (m_occluderCount == 0 || !m_group) {
        return;
    }
    pass.SetPipeline(m_occluderPipeline);
    pass.SetBindGroup(0, m_group);
    pass.Draw(6, m_occluderCount);
}

void UiRenderer::RenderQuads(const wgpu::RenderPassEncoder& pass) const {
    if (m_quadCount == 0 || !m_group) {
        return;
    }
    pass.SetPipeline(m_quadPipeline);
    pass.SetBindGroup(0, m_group);
    pass.Draw(6, m_quadCount);
}

} // namespace vt
