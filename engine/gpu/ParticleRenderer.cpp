#include "gpu/ParticleRenderer.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#include "core/Log.h"

namespace vt {
namespace {

constexpr u32 kEmitterStride = 256; // minUniformBufferOffsetAlignment
constexpr u32 kParticleBytes = 32;  // `Particle` in particles/particle_types.wgsl
constexpr u32 kWorkgroup = 64;
constexpr u32 kMinPoolParticles = 4096;   // 128 KiB: the smallest pool
constexpr u32 kReleaseAfterFrames = 600;  // no emitter for ~10 s at 60 fps: the pool is released

// Matches `Emitter` in engine/shaders/particles/particle_types.wgsl (192 bytes).
struct EmitterGpu {
    f32 world[16];
    f32 startColor[4];
    f32 endColor[4];
    f32 acceleration[4]; // xyz, delta
    f32 sizes[4];        // start, end, shape radius, cos(spread)
    f32 ranges[4];       // lifetime min, max, speed min, max
    f32 motion[4];       // drag
    u32 slice[4];        // first particle, capacity, spawn start, spawn count
    u32 ids[4];          // seed, blend, fresh (clear the slice first)
};
static_assert(sizeof(EmitterGpu) == 192 && sizeof(EmitterGpu) <= kEmitterStride);

wgpu::BindGroupLayoutEntry UniformEntry(u32 binding, wgpu::ShaderStage stages, bool dynamic, u64 minSize) {
    wgpu::BindGroupLayoutEntry entry;
    entry.binding = binding;
    entry.visibility = stages;
    entry.buffer.type = wgpu::BufferBindingType::Uniform;
    entry.buffer.hasDynamicOffset = dynamic;
    entry.buffer.minBindingSize = minSize;
    return entry;
}

wgpu::BindGroupLayout MakeLayout(const wgpu::Device& device, const char* label,
                                 std::span<const wgpu::BindGroupLayoutEntry> entries) {
    wgpu::BindGroupLayoutDescriptor descriptor;
    descriptor.label = label;
    descriptor.entryCount = entries.size();
    descriptor.entries = entries.data();
    return device.CreateBindGroupLayout(&descriptor);
}

} // namespace

ParticleRenderer::ParticleRenderer(GpuResources& resources, ShaderCompiler& shaders, wgpu::TextureFormat colorFormat,
                                   wgpu::TextureFormat depthFormat)
    : m_resources(resources), m_slices(kMinPoolParticles, kMaxTotalParticles) {
    const wgpu::Device& device = m_resources.Device();
    {
        wgpu::BindGroupLayoutEntry entries[2] = {
            UniformEntry(0, wgpu::ShaderStage::Compute, true, sizeof(EmitterGpu)), {}};
        entries[1].binding = 1;
        entries[1].visibility = wgpu::ShaderStage::Compute;
        entries[1].buffer.type = wgpu::BufferBindingType::Storage;
        m_simulateLayout = MakeLayout(device, "particle simulate", entries);
    }
    {
        const wgpu::BindGroupLayoutEntry entries[] = {UniformEntry(0, wgpu::ShaderStage::Vertex, false, 0)};
        m_frameLayout = MakeLayout(device, "particle frame", entries);
    }
    {
        wgpu::BindGroupLayoutEntry entries[2] = {
            UniformEntry(0, wgpu::ShaderStage::Vertex, true, sizeof(EmitterGpu)), {}};
        entries[1].binding = 1;
        entries[1].visibility = wgpu::ShaderStage::Vertex;
        entries[1].buffer.type = wgpu::BufferBindingType::ReadOnlyStorage;
        m_drawLayout = MakeLayout(device, "particle draw", entries);
    }

    if (const wgpu::ShaderModule module = shaders.Compile("engine/particles/simulate.wgsl")) {
        wgpu::PipelineLayoutDescriptor layout;
        layout.bindGroupLayoutCount = 1;
        layout.bindGroupLayouts = &m_simulateLayout;
        wgpu::ComputePipelineDescriptor pipeline;
        pipeline.label = "particle simulate";
        pipeline.layout = device.CreatePipelineLayout(&layout);
        pipeline.compute.module = module;
        pipeline.compute.entryPoint = "cs_simulate";
        m_simulate = device.CreateComputePipeline(&pipeline);
    }
    const wgpu::ShaderModule module = shaders.Compile("engine/particles/draw.wgsl");
    if (!module) {
        return;
    }
    const wgpu::BindGroupLayout layouts[] = {m_frameLayout, m_drawLayout};
    wgpu::PipelineLayoutDescriptor pipelineLayout;
    pipelineLayout.bindGroupLayoutCount = 2;
    pipelineLayout.bindGroupLayouts = layouts;
    const wgpu::PipelineLayout layout = device.CreatePipelineLayout(&pipelineLayout);
    // The fragment writes premultiplied colour: additive adds it, alpha blends it over. The HDR alpha is kept.
    wgpu::BlendState blend;
    blend.color = {wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::One};
    blend.alpha = {wgpu::BlendOperation::Add, wgpu::BlendFactor::Zero, wgpu::BlendFactor::One};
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
    pipeline.label = "particles (additive)";
    pipeline.layout = layout;
    pipeline.vertex.module = module;
    pipeline.vertex.entryPoint = "vs_main";
    pipeline.fragment = &fragment;
    pipeline.depthStencil = &depth;
    pipeline.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    m_additive = device.CreateRenderPipeline(&pipeline);
    blend.color = {wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::OneMinusSrcAlpha};
    pipeline.label = "particles (alpha)";
    m_alpha = device.CreateRenderPipeline(&pipeline);
}

ParticleRenderer::~ParticleRenderer() {
    m_simulateGroup = nullptr;
    m_drawGroup = nullptr;
    m_frameGroup = nullptr;
    m_resources.Retire(std::move(m_emitterBuffer));
    m_resources.Retire(std::move(m_pool));
}

void ParticleRenderer::ApplyRelocation() {
    if (!m_slices.TakeRelocation(m_copies)) {
        return;
    }
    wgpu::BufferDescriptor descriptor;
    descriptor.label = "particles";
    descriptor.size = u64{m_slices.Capacity()} * kParticleBytes;
    descriptor.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopySrc | wgpu::BufferUsage::CopyDst;
    wgpu::Buffer pool = m_resources.Device().CreateBuffer(&descriptor);
    if (m_pool && !m_copies.empty()) {
        const wgpu::CommandEncoder encoder = m_resources.Device().CreateCommandEncoder();
        for (const ParticleSlices::Copy& copy : m_copies) {
            encoder.CopyBufferToBuffer(m_pool, u64{copy.from} * kParticleBytes, pool, u64{copy.to} * kParticleBytes,
                                       u64{copy.count} * kParticleBytes);
        }
        const wgpu::CommandBuffer commands = encoder.Finish();
        m_resources.Submit(&commands, 1); // before this frame's commands: the old pool is final by then
    }
    m_resources.Retire(std::move(m_pool));
    m_pool = std::move(pool);
    VT_LOG_DEBUG("particles: pool of {} particles, {} in use", m_slices.Capacity(), m_slices.Used());
}

void ParticleRenderer::ReleasePool() {
    m_slices.Clear();
    std::vector<ParticleSlices::Copy> none;
    m_slices.TakeRelocation(none);
    m_simulateGroup = nullptr;
    m_drawGroup = nullptr;
    m_groupPool = nullptr;
    m_resources.Retire(std::move(m_pool));
}

void ParticleRenderer::Reset() {
    m_prepared.clear();
    m_simulatePending = false;
    m_total = 0;
    ReleasePool(); // made again at the next emitter
}

void ParticleRenderer::EnsureEmitterBuffer(u32 emitters) {
    if (emitters <= m_emitterCapacity && m_emitterBuffer) {
        return;
    }
    m_emitterCapacity = std::max(8u, std::bit_ceil(emitters));
    m_resources.Retire(std::move(m_emitterBuffer));
    wgpu::BufferDescriptor descriptor;
    descriptor.label = "particle emitters";
    descriptor.size = u64{m_emitterCapacity} * kEmitterStride;
    descriptor.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_emitterBuffer = m_resources.Device().CreateBuffer(&descriptor);
}

void ParticleRenderer::EnsureBindGroups() {
    if (m_simulateGroup && m_groupEmitters == m_emitterBuffer.Get() && m_groupPool == m_pool.Get()) {
        return;
    }
    const wgpu::BindGroupEntry entries[] = {{.binding = 0, .buffer = m_emitterBuffer, .size = sizeof(EmitterGpu)},
                                            {.binding = 1, .buffer = m_pool}};
    wgpu::BindGroupDescriptor group;
    group.entryCount = 2;
    group.entries = entries;
    group.label = "particle simulate";
    group.layout = m_simulateLayout;
    m_simulateGroup = m_resources.Device().CreateBindGroup(&group);
    group.label = "particle draw";
    group.layout = m_drawLayout;
    m_drawGroup = m_resources.Device().CreateBindGroup(&group);
    m_groupEmitters = m_emitterBuffer.Get();
    m_groupPool = m_pool.Get();
}

void ParticleRenderer::Prepare(std::span<const ParticleEmitterDraw> draws, const wgpu::Buffer& frameUniforms) {
    m_prepared.clear();
    m_simulatePending = false;
    m_total = 0;
    if (!IsValid()) {
        return;
    }
    m_slices.Begin();
    for (const ParticleEmitterDraw& draw : draws) {
        m_slices.Keep(draw.key, draw.capacity);
    }
    m_slices.DropUnkept(); // first, so that their room is free for the new emitters
    std::vector<std::pair<const ParticleEmitterDraw*, ParticleSlices::Slice*>> kept;
    for (const ParticleEmitterDraw& draw : draws) {
        if (draw.capacity == 0) {
            continue;
        }
        ParticleSlices::Slice* slice = m_slices.Acquire(draw.key, draw.capacity);
        if (slice == nullptr) {
            if (!m_warnedFull) {
                VT_LOG_WARN("particles: more than {} particles in all emitters; the rest are not drawn",
                            kMaxTotalParticles);
                m_warnedFull = true;
            }
            continue;
        }
        kept.emplace_back(&draw, slice);
    }
    if (kept.empty()) {
        // No emitter: the pool goes after a while (not at once: a lone muzzle flash comes back soon).
        if (m_pool && ++m_emptyFrames >= kReleaseAfterFrames) {
            ReleasePool();
        }
        return;
    }
    m_emptyFrames = 0;
    m_slices.Trim();
    ApplyRelocation();
    EnsureEmitterBuffer(static_cast<u32>(kept.size()));
    EnsureBindGroups();
    if (!m_frameGroup || m_frameGroupSource != frameUniforms.Get()) {
        const wgpu::BindGroupEntry entry{.binding = 0, .buffer = frameUniforms};
        wgpu::BindGroupDescriptor group;
        group.label = "particle frame";
        group.layout = m_frameLayout;
        group.entryCount = 1;
        group.entries = &entry;
        m_frameGroup = m_resources.Device().CreateBindGroup(&group);
        m_frameGroupSource = frameUniforms.Get();
    }

    std::vector<u8> staging(kept.size() * kEmitterStride, 0);
    for (usize i = 0; i < kept.size(); ++i) {
        const ParticleEmitterDraw& draw = *kept[i].first;
        const ParticleSlices::Slice& slot = *kept[i].second;
        const ParticleEmitter& p = draw.params;
        EmitterGpu gpu{};
        std::memcpy(gpu.world, &draw.world[0][0], sizeof(gpu.world));
        std::memcpy(gpu.startColor, &p.startColor[0], sizeof(gpu.startColor));
        std::memcpy(gpu.endColor, &p.endColor[0], sizeof(gpu.endColor));
        gpu.acceleration[0] = p.acceleration.x;
        gpu.acceleration[1] = p.acceleration.y;
        gpu.acceleration[2] = p.acceleration.z;
        gpu.acceleration[3] = draw.delta;
        gpu.sizes[0] = p.startSize;
        gpu.sizes[1] = p.endSize;
        gpu.sizes[2] = p.shapeRadius;
        gpu.sizes[3] = std::cos(glm::radians(p.spreadDegrees));
        gpu.ranges[0] = p.lifetimeMin;
        gpu.ranges[1] = p.lifetimeMax;
        gpu.ranges[2] = p.speedMin;
        gpu.ranges[3] = p.speedMax;
        gpu.motion[0] = p.drag;
        gpu.slice[0] = slot.first;
        gpu.slice[1] = draw.capacity;
        gpu.slice[2] = draw.spawnStart % draw.capacity;
        gpu.slice[3] = std::min(draw.spawnCount, draw.capacity);
        gpu.ids[0] = draw.seed;
        gpu.ids[1] = p.blend;
        gpu.ids[2] = slot.fresh ? 1u : 0u;
        std::memcpy(staging.data() + i * kEmitterStride, &gpu, sizeof(gpu));
        m_prepared.push_back({static_cast<u32>(i) * kEmitterStride, draw.capacity,
                              p.blend == static_cast<u32>(ParticleBlend::Alpha)});
        m_total += draw.capacity;
    }
    m_resources.Queue().WriteBuffer(m_emitterBuffer, 0, staging.data(), staging.size());
    m_simulatePending = true;
}

void ParticleRenderer::Simulate(const wgpu::ComputePassEncoder& pass) {
    if (!m_simulatePending || m_prepared.empty()) {
        return;
    }
    m_simulatePending = false;
    pass.SetPipeline(m_simulate);
    for (const Prepared& draw : m_prepared) {
        pass.SetBindGroup(0, m_simulateGroup, 1, &draw.offset);
        pass.DispatchWorkgroups((draw.capacity + kWorkgroup - 1) / kWorkgroup);
    }
    m_slices.MarkSimulated(); // the fresh slices were cleared by these dispatches
}

void ParticleRenderer::Render(const wgpu::RenderPassEncoder& pass) const {
    if (m_prepared.empty() || !(m_drawFraction > 0.0f)) {
        return;
    }
    pass.SetBindGroup(0, m_frameGroup);
    for (const Prepared& draw : m_prepared) {
        const u32 count = m_drawFraction >= 1.0f
                              ? draw.capacity
                              : std::max(1u, static_cast<u32>(static_cast<f32>(draw.capacity) * m_drawFraction));
        pass.SetPipeline(draw.alpha ? m_alpha : m_additive);
        pass.SetBindGroup(1, m_drawGroup, 1, &draw.offset);
        pass.Draw(6, count);
    }
}

} // namespace vt
