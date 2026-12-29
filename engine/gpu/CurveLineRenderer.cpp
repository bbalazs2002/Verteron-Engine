#include "gpu/CurveLineRenderer.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <vector>

namespace vt {
namespace {

constexpr u32 kDrawStride = 256; // minUniformBufferOffsetAlignment

// Matches `LineDraw` in engine/shaders/geometry/curve_lines.wgsl.
struct LineDrawGpu {
    f32 world[16];
    f32 color[4];
    f32 params[4];
};
static_assert(sizeof(LineDrawGpu) == 96 && sizeof(LineDrawGpu) <= kDrawStride);

} // namespace

CurveLineRenderer::CurveLineRenderer(GpuResources& resources, ShaderCompiler& shaders, wgpu::TextureFormat colorFormat,
                                     wgpu::TextureFormat depthFormat)
    : m_resources(resources) {
    const wgpu::Device& device = m_resources.Device();
    wgpu::BindGroupLayoutEntry frameEntry;
    frameEntry.binding = 0;
    frameEntry.visibility = wgpu::ShaderStage::Vertex;
    frameEntry.buffer.type = wgpu::BufferBindingType::Uniform;
    wgpu::BindGroupLayoutDescriptor frameLayout;
    frameLayout.label = "curve lines frame";
    frameLayout.entryCount = 1;
    frameLayout.entries = &frameEntry;
    m_frameLayout = device.CreateBindGroupLayout(&frameLayout);

    wgpu::BindGroupLayoutEntry drawEntries[2];
    drawEntries[0].binding = 0;
    drawEntries[0].visibility = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment;
    drawEntries[0].buffer.type = wgpu::BufferBindingType::Uniform;
    drawEntries[0].buffer.hasDynamicOffset = true;
    drawEntries[0].buffer.minBindingSize = sizeof(LineDrawGpu);
    drawEntries[1].binding = 1;
    drawEntries[1].visibility = wgpu::ShaderStage::Vertex;
    drawEntries[1].buffer.type = wgpu::BufferBindingType::ReadOnlyStorage;
    wgpu::BindGroupLayoutDescriptor drawLayout;
    drawLayout.label = "curve lines draw";
    drawLayout.entryCount = 2;
    drawLayout.entries = drawEntries;
    m_drawLayout = device.CreateBindGroupLayout(&drawLayout);

    const wgpu::ShaderModule module = shaders.Compile("engine/geometry/curve_lines.wgsl");
    if (!module) {
        return;
    }
    const wgpu::BindGroupLayout layouts[] = {m_frameLayout, m_drawLayout};
    wgpu::PipelineLayoutDescriptor pipelineLayout;
    pipelineLayout.bindGroupLayoutCount = 2;
    pipelineLayout.bindGroupLayouts = layouts;
    wgpu::BlendState blend;
    blend.color = {wgpu::BlendOperation::Add, wgpu::BlendFactor::SrcAlpha, wgpu::BlendFactor::OneMinusSrcAlpha};
    blend.alpha = {wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::OneMinusSrcAlpha};
    wgpu::ColorTargetState target;
    target.format = colorFormat;
    target.blend = &blend;
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fs_main";
    fragment.targetCount = 1;
    fragment.targets = &target;
    wgpu::DepthStencilState depth;
    depth.format = depthFormat;
    depth.depthWriteEnabled = wgpu::OptionalBool::False;
    depth.depthCompare = wgpu::CompareFunction::LessEqual;
    wgpu::RenderPipelineDescriptor pipeline;
    pipeline.label = "curve lines";
    pipeline.layout = device.CreatePipelineLayout(&pipelineLayout);
    pipeline.vertex.module = module;
    pipeline.vertex.entryPoint = "vs_main";
    pipeline.fragment = &fragment;
    pipeline.depthStencil = &depth;
    pipeline.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    m_depthTested = device.CreateRenderPipeline(&pipeline);
    depth.depthCompare = wgpu::CompareFunction::Always;
    pipeline.label = "curve lines (no depth test)";
    m_overlay = device.CreateRenderPipeline(&pipeline);
}

CurveLineRenderer::~CurveLineRenderer() {
    m_prepared.clear();
    m_curveGroups.clear();
    m_frameGroup = nullptr;
    m_resources.Retire(std::move(m_drawBuffer));
}

void CurveLineRenderer::Prepare(std::span<const CurveDraw> draws, const GpuGeometry& geometry,
                                const wgpu::Buffer& frameUniforms) {
    m_prepared.clear();
    if (!IsValid() || draws.empty()) {
        return;
    }
    const wgpu::Device& device = m_resources.Device();
    const u32 count = static_cast<u32>(draws.size());
    if (count > m_drawCapacity || !m_drawBuffer) {
        m_drawCapacity = std::max(16u, std::bit_ceil(count));
        m_resources.Retire(std::move(m_drawBuffer));
        wgpu::BufferDescriptor descriptor;
        descriptor.label = "curve line draws";
        descriptor.size = u64{m_drawCapacity} * kDrawStride;
        descriptor.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
        m_drawBuffer = device.CreateBuffer(&descriptor);
        m_curveGroups.clear(); // they bind the old buffer
    }
    if (!m_frameGroup || m_frameGroupSource != frameUniforms.Get()) {
        const wgpu::BindGroupEntry entry{.binding = 0, .buffer = frameUniforms};
        wgpu::BindGroupDescriptor group;
        group.label = "curve lines frame";
        group.layout = m_frameLayout;
        group.entryCount = 1;
        group.entries = &entry;
        m_frameGroup = device.CreateBindGroup(&group);
        m_frameGroupSource = frameUniforms.Get();
    }
    std::vector<u8> staging(static_cast<usize>(count) * kDrawStride, 0);
    u32 slot = 0;
    for (const CurveDraw& draw : draws) {
        const std::optional<GpuGeometry::CurveSamples> samples = geometry.Curve(draw.curve);
        if (!samples || samples->count < 2) {
            continue;
        }
        CurveGroup& cached = m_curveGroups[draw.curve];
        if (!cached.group || cached.generation != samples->generation) {
            const wgpu::BindGroupEntry entries[] = {{.binding = 0, .buffer = m_drawBuffer, .size = sizeof(LineDrawGpu)},
                                                    {.binding = 1, .buffer = samples->buffer}};
            wgpu::BindGroupDescriptor group;
            group.label = "curve lines draw";
            group.layout = m_drawLayout;
            group.entryCount = 2;
            group.entries = entries;
            cached.group = device.CreateBindGroup(&group);
            cached.generation = samples->generation;
        }
        LineDrawGpu gpu{};
        std::memcpy(gpu.world, &draw.world[0][0], sizeof(gpu.world));
        std::memcpy(gpu.color, &draw.color[0], sizeof(gpu.color));
        gpu.params[0] = std::max(draw.widthPixels, 0.5f);
        std::memcpy(staging.data() + static_cast<usize>(slot) * kDrawStride, &gpu, sizeof(gpu));
        m_prepared.push_back({slot * kDrawStride, samples->count - 1, cached.group, draw.depthTest});
        ++slot;
    }
    if (slot > 0) {
        m_resources.Queue().WriteBuffer(m_drawBuffer, 0, staging.data(), static_cast<usize>(slot) * kDrawStride);
    }
    // Forget the bind groups of curves that are gone (their sample buffers were retired).
    std::erase_if(m_curveGroups, [&](const auto& entry) { return !geometry.Curve(entry.first); });
}

void CurveLineRenderer::Render(const wgpu::RenderPassEncoder& pass) const {
    if (m_prepared.empty()) {
        return;
    }
    pass.SetBindGroup(0, m_frameGroup);
    for (const Prepared& draw : m_prepared) {
        pass.SetPipeline(draw.depthTest ? m_depthTested : m_overlay);
        pass.SetBindGroup(1, draw.group, 1, &draw.offset);
        pass.Draw(6, draw.segments);
    }
}

} // namespace vt
