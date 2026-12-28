#include "gpu/GpuDrawQueue.h"

#include <algorithm>
#include <bit>

#include "core/Log.h"

namespace vt {

namespace {

constexpr u32 kBatchStride = 256;
constexpr u32 kWorkgroupSize = 64;

wgpu::BindGroupLayoutEntry BufferEntry(u32 binding, wgpu::ShaderStage stages, wgpu::BufferBindingType type,
                                       bool dynamicOffset = false) {
    wgpu::BindGroupLayoutEntry entry;
    entry.binding = binding;
    entry.visibility = stages;
    entry.buffer.type = type;
    entry.buffer.hasDynamicOffset = dynamicOffset;
    return entry;
}

wgpu::BindGroupLayout CreateLayout(const wgpu::Device& device, const char* label,
                                   std::initializer_list<wgpu::BindGroupLayoutEntry> entries) {
    wgpu::BindGroupLayoutDescriptor descriptor;
    descriptor.label = label;
    descriptor.entryCount = entries.size();
    descriptor.entries = entries.begin();
    return device.CreateBindGroupLayout(&descriptor);
}

wgpu::BindGroupLayoutEntry HiZEntry(u32 binding) {
    wgpu::BindGroupLayoutEntry entry;
    entry.binding = binding;
    entry.visibility = wgpu::ShaderStage::Compute;
    entry.texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
    entry.texture.viewDimension = wgpu::TextureViewDimension::e2D;
    return entry;
}

u64 Grow(u64 required, u64 minimum) {
    return std::max(minimum, std::bit_ceil(std::max<u64>(required, 1)));
}

} // namespace

GpuDrawQueue::GpuDrawQueue(GpuResources& resources, ShaderCompiler& shaders) : m_resources(resources) {
    const wgpu::Device& device = m_resources.Device();
    using S = wgpu::ShaderStage;
    using B = wgpu::BufferBindingType;
    m_cullLayout = CreateLayout(device, "culling",
                                {BufferEntry(0, S::Compute, B::Uniform), BufferEntry(1, S::Compute, B::Uniform),
                                 BufferEntry(2, S::Compute, B::ReadOnlyStorage),
                                 BufferEntry(3, S::Compute, B::ReadOnlyStorage),
                                 BufferEntry(4, S::Compute, B::ReadOnlyStorage),
                                 BufferEntry(5, S::Compute, B::ReadOnlyStorage),
                                 BufferEntry(6, S::Compute, B::ReadOnlyStorage), BufferEntry(7, S::Compute, B::Storage),
                                 BufferEntry(8, S::Compute, B::Storage),
                                 BufferEntry(9, S::Compute, B::ReadOnlyStorage), HiZEntry(10),
                                 BufferEntry(11, S::Compute, B::Storage)});
    m_drawLayout = CreateLayout(device, "scene draw",
                                {BufferEntry(0, S::Vertex | S::Fragment, B::Uniform),
                                 BufferEntry(1, S::Vertex | S::Fragment, B::ReadOnlyStorage),
                                 BufferEntry(2, S::Vertex | S::Fragment, B::ReadOnlyStorage),
                                 BufferEntry(3, S::Vertex, B::ReadOnlyStorage)});
    m_batchLayout = CreateLayout(device, "draw batch", {BufferEntry(0, S::Vertex | S::Fragment, B::Uniform, true)});
    m_emptyLayout = CreateLayout(device, "empty", {});
    wgpu::BindGroupDescriptor empty;
    empty.layout = m_emptyLayout;
    m_emptyGroup = device.CreateBindGroup(&empty);

    m_params = CreateBuffer("cull params", 32, wgpu::BufferUsage::Uniform);

    const wgpu::ShaderModule module = shaders.Compile("engine/scene/culling.wgsl");
    if (!module) {
        return;
    }
    wgpu::PipelineLayoutDescriptor layout;
    layout.bindGroupLayoutCount = 1;
    layout.bindGroupLayouts = &m_cullLayout;
    const wgpu::PipelineLayout pipelineLayout = device.CreatePipelineLayout(&layout);
    wgpu::ComputePipelineDescriptor pipeline;
    pipeline.layout = pipelineLayout;
    pipeline.compute.module = module;
    pipeline.label = "culling reset";
    pipeline.compute.entryPoint = "reset";
    m_resetPipeline = device.CreateComputePipeline(&pipeline);
    pipeline.label = "culling";
    pipeline.compute.entryPoint = "cull";
    m_cullPipeline = device.CreateComputePipeline(&pipeline);
    pipeline.label = "culling late";
    pipeline.compute.entryPoint = "cull_late";
    m_latePipeline = device.CreateComputePipeline(&pipeline);
}

GpuDrawQueue::~GpuDrawQueue() {
    m_cullGroup = nullptr;
    m_drawGroup = nullptr;
    m_batchGroup = nullptr;
    m_resources.Retire(std::move(m_params));
    m_resources.Retire(std::move(m_visibility));
    m_resources.Retire(std::move(m_primitiveDraw));
    m_resources.Retire(std::move(m_drawArgs));
    m_resources.Retire(std::move(m_visible));
    m_resources.Retire(std::move(m_batchUniforms));
    if (!m_readback->pending) {
        m_resources.Retire(std::move(m_readback->buffer));
    } // else: the map callback still owns it; it is released with the shared state
}

void GpuDrawQueue::RequestVisibleCount(const wgpu::CommandEncoder& encoder) {
    Readback& readback = *m_readback;
    if (readback.pending || readback.requested || !m_drawArgs || m_batches.Batches().empty()) {
        return;
    }
    const u64 bytes = u64{BatchCount()} * (m_viewCount + 1) * 20; // every slot up to the late pass
    if (!readback.buffer || readback.buffer.GetSize() < bytes) {
        m_resources.Retire(std::move(readback.buffer));
        readback.buffer = CreateBuffer("draw args readback", Grow(bytes, 256), wgpu::BufferUsage::MapRead);
    }
    encoder.CopyBufferToBuffer(m_drawArgs, 0, readback.buffer, 0, bytes);
    readback.bytes = bytes;
    readback.batches = BatchCount();
    readback.lateSlot = m_viewCount;
    readback.requested = true;
}

void GpuDrawQueue::BeginReadback() {
    std::shared_ptr<Readback> readback = m_readback;
    if (!readback->requested) {
        return;
    }
    readback->requested = false;
    readback->pending = true;
    readback->buffer.MapAsync(wgpu::MapMode::Read, 0, readback->bytes, wgpu::CallbackMode::AllowSpontaneous,
                              [readback](wgpu::MapAsyncStatus status, wgpu::StringView) {
                                  readback->pending = false;
                                  if (status != wgpu::MapAsyncStatus::Success) {
                                      return;
                                  }
                                  const auto* args = static_cast<const u32*>(
                                      readback->buffer.GetConstMappedRange(0, readback->bytes));
                                  u32 visible = 0;
                                  for (u32 b = 0; args != nullptr && b < readback->batches; ++b) {
                                      visible += args[b * 5 + 1]; // early camera pass
                                      visible += args[(readback->lateSlot * readback->batches + b) * 5 + 1];
                                  }
                                  readback->visible = visible;
                                  readback->buffer.Unmap();
                              });
}

wgpu::Buffer GpuDrawQueue::CreateBuffer(const char* label, u64 size, wgpu::BufferUsage usage) const {
    wgpu::BufferDescriptor descriptor;
    descriptor.label = label;
    descriptor.size = size;
    descriptor.usage = usage | wgpu::BufferUsage::CopyDst;
    return m_resources.Device().CreateBuffer(&descriptor);
}

void GpuDrawQueue::RebuildBatches(const SceneSync& sync, const GpuMeshPool& meshes) {
    m_batches.Build(sync.RenderableSlots(), sync.Renders(), meshes.PrimitiveCount());
    if (m_batches.SkippedRenderables() > 0) {
        VT_LOG_WARN("draw queue: {} renderables reference an unknown mesh primitive", m_batches.SkippedRenderables());
    }
    const auto& batches = m_batches.Batches();
    const wgpu::Queue& queue = m_resources.Queue();
    using U = wgpu::BufferUsage;

    const u64 primitiveDrawBytes = std::max<u64>(meshes.PrimitiveCount(), 1) * 8;
    if (primitiveDrawBytes > m_primitiveDrawCapacity) {
        m_primitiveDrawCapacity = Grow(primitiveDrawBytes, 512);
        m_resources.Retire(std::move(m_primitiveDraw));
        m_primitiveDraw = CreateBuffer("primitive draw table", m_primitiveDrawCapacity, U::Storage);
        m_bindingsDirty = true;
    }
    const u64 views = m_viewCount + 1; // slots: views, then the late camera pass
    const u64 argsBytes = std::max<u64>(batches.size(), 1) * views * 20;
    if (argsBytes > m_drawArgsCapacity) {
        m_drawArgsCapacity = Grow(argsBytes, 1280);
        m_resources.Retire(std::move(m_drawArgs));
        m_drawArgs = CreateBuffer("indirect draw args", m_drawArgsCapacity, U::Storage | U::Indirect | U::CopySrc);
        m_bindingsDirty = true;
    }
    const u64 visibleBytes = std::max<u64>(m_batches.InstanceCapacity(), 1) * views * 4;
    if (visibleBytes > m_visibleCapacity) {
        m_visibleCapacity = Grow(visibleBytes, 1024);
        m_resources.Retire(std::move(m_visible));
        m_visible = CreateBuffer("visible instances", m_visibleCapacity, U::Storage);
        m_bindingsDirty = true;
    }
    const u64 batchBytes = std::max<u64>(batches.size(), 1) * views * kBatchStride;
    if (batchBytes > m_batchUniformCapacity) {
        m_batchUniformCapacity = Grow(batchBytes, 16 * kBatchStride);
        m_resources.Retire(std::move(m_batchUniforms));
        m_batchUniforms = CreateBuffer("draw batch uniforms", m_batchUniformCapacity, U::Uniform);
        m_bindingsDirty = true;
    }

    std::vector<u32> primitiveDraw(static_cast<usize>(meshes.PrimitiveCount()) * 2, 0);
    std::vector<u32> args(batches.size() * views * 5, 0);
    std::vector<u32> batchUniforms(batches.size() * views * (kBatchStride / 4), 0);
    const u32 capacity = m_batches.InstanceCapacity();
    for (u32 b = 0; b < batches.size(); ++b) {
        const DrawBatch& batch = batches[b];
        const GpuPrimitive& primitive = meshes.Primitive(batch.primitive);
        primitiveDraw[batch.primitive * 2] = b;
        primitiveDraw[batch.primitive * 2 + 1] = batch.instanceBase;
        for (u32 view = 0; view < views; ++view) {
            const usize entry = static_cast<usize>(view) * batches.size() + b;
            args[entry * 5 + 0] = primitive.indexCount;
            args[entry * 5 + 1] = 0; // instanceCount: written by the culling pass
            args[entry * 5 + 2] = primitive.firstIndex;
            args[entry * 5 + 3] = static_cast<u32>(primitive.baseVertex);
            args[entry * 5 + 4] = 0; // firstInstance must be 0 without the indirect-first-instance feature
            batchUniforms[entry * (kBatchStride / 4)] = view * capacity + batch.instanceBase;
            batchUniforms[entry * (kBatchStride / 4) + 1] = view == m_viewCount ? 0u : view; // late = camera
        }
    }
    if (!primitiveDraw.empty()) {
        queue.WriteBuffer(m_primitiveDraw, 0, primitiveDraw.data(), primitiveDraw.size() * 4);
    }
    if (!args.empty()) {
        queue.WriteBuffer(m_drawArgs, 0, args.data(), args.size() * 4);
        queue.WriteBuffer(m_batchUniforms, 0, batchUniforms.data(), batchUniforms.size() * 4);
    }
    m_renderableCount = static_cast<u32>(sync.RenderableSlots().size());
    // Renderable indices changed: forget last frame's visibility (everything is tested in the late pass).
    const u64 visibilityBytes = std::max<u64>(m_renderableCount, 1) * 4;
    if (visibilityBytes > m_visibilityCapacity) {
        m_visibilityCapacity = Grow(visibilityBytes, 256);
        m_resources.Retire(std::move(m_visibility));
        m_visibility = CreateBuffer("renderable visibility", m_visibilityCapacity, U::Storage);
        m_bindingsDirty = true;
    }
    const std::vector<u32> zeros(m_visibilityCapacity / 4, 0);
    queue.WriteBuffer(m_visibility, 0, zeros.data(), m_visibilityCapacity);
}

void GpuDrawQueue::Update(const SceneSync& sync, const GpuScene& scene, const GpuMeshPool& meshes,
                          const wgpu::Buffer& frameUniforms, const wgpu::Buffer& shadowViews, u32 shadowViewCount,
                          const HiZPyramid& hiz, bool occlusion) {
    if (!IsValid()) {
        return;
    }
    m_occlusion = occlusion && hiz.LevelCount() > 0;
    m_hizLevels = hiz.LevelCount();
    if (hiz.Generation() != m_hizGeneration) {
        m_hizGeneration = hiz.Generation();
        m_hizView = hiz.View();
        m_bindingsDirty = true;
    }
    const u32 viewCount = 1 + shadowViewCount;
    const bool viewsChanged = viewCount != m_viewCount;
    m_viewCount = viewCount;
    if (shadowViews.Get() != m_shadowViews.Get()) {
        m_shadowViews = shadowViews;
        m_bindingsDirty = true;
    }
    // Draw ranges are baked into the indirect arguments, so any mesh add/remove rebuilds the batches.
    if (sync.RenderablesChanged() || meshes.ContentVersion() != m_meshContentVersion || !m_drawArgs ||
        viewsChanged) {
        RebuildBatches(sync, meshes);
        m_meshContentVersion = meshes.ContentVersion();
    }
    const u32 params[8] = {m_renderableCount, BatchCount(),      m_viewCount, m_batches.InstanceCapacity(),
                           m_viewCount,       m_occlusion ? 1u : 0u, m_hizLevels, 0};
    m_resources.Queue().WriteBuffer(m_params, 0, params, sizeof(params));
    if (scene.Generation() != m_sceneGeneration || meshes.Generation() != m_meshGeneration) {
        m_bindingsDirty = true;
    }
    if (!m_bindingsDirty) {
        return;
    }
    const wgpu::Device& device = m_resources.Device();
    const wgpu::BindGroupEntry cullEntries[] = {
        {.binding = 0, .buffer = frameUniforms},
        {.binding = 1, .buffer = m_params},
        {.binding = 2, .buffer = scene.WorldMatrices()},
        {.binding = 3, .buffer = scene.NodeRenders()},
        {.binding = 4, .buffer = scene.RenderableSlots()},
        {.binding = 5, .buffer = meshes.Primitives()},
        {.binding = 6, .buffer = m_primitiveDraw},
        {.binding = 7, .buffer = m_drawArgs},
        {.binding = 8, .buffer = m_visible},
        {.binding = 9, .buffer = m_shadowViews},
        {.binding = 10, .textureView = m_hizView},
        {.binding = 11, .buffer = m_visibility},
    };
    wgpu::BindGroupDescriptor cull;
    cull.label = "culling";
    cull.layout = m_cullLayout;
    cull.entryCount = std::size(cullEntries);
    cull.entries = cullEntries;
    m_cullGroup = device.CreateBindGroup(&cull);

    const wgpu::BindGroupEntry drawEntries[] = {
        {.binding = 0, .buffer = frameUniforms},
        {.binding = 1, .buffer = scene.WorldMatrices()},
        {.binding = 2, .buffer = scene.NodeRenders()},
        {.binding = 3, .buffer = m_visible},
    };
    wgpu::BindGroupDescriptor draw;
    draw.label = "scene draw";
    draw.layout = m_drawLayout;
    draw.entryCount = std::size(drawEntries);
    draw.entries = drawEntries;
    m_drawGroup = device.CreateBindGroup(&draw);

    const wgpu::BindGroupEntry batchEntry{.binding = 0, .buffer = m_batchUniforms, .size = 16};
    wgpu::BindGroupDescriptor batch;
    batch.label = "draw batch";
    batch.layout = m_batchLayout;
    batch.entryCount = 1;
    batch.entries = &batchEntry;
    m_batchGroup = device.CreateBindGroup(&batch);

    m_sceneGeneration = scene.Generation();
    m_meshGeneration = meshes.Generation();
    m_bindingsDirty = false;
}

void GpuDrawQueue::Cull(const wgpu::ComputePassEncoder& pass) const {
    if (!IsValid() || !m_cullGroup || m_batches.Batches().empty()) {
        return;
    }
    pass.SetBindGroup(0, m_cullGroup);
    pass.SetPipeline(m_resetPipeline);
    pass.DispatchWorkgroups((BatchCount() + kWorkgroupSize - 1) / kWorkgroupSize, m_viewCount + 1);
    pass.SetPipeline(m_cullPipeline);
    pass.DispatchWorkgroups((m_renderableCount + kWorkgroupSize - 1) / kWorkgroupSize, m_viewCount);
}

void GpuDrawQueue::CullLate(const wgpu::ComputePassEncoder& pass) const {
    if (!IsValid() || !m_cullGroup || m_batches.Batches().empty() || !m_occlusion) {
        return;
    }
    pass.SetBindGroup(0, m_cullGroup);
    pass.SetPipeline(m_latePipeline);
    pass.DispatchWorkgroups((m_renderableCount + kWorkgroupSize - 1) / kWorkgroupSize);
}

void GpuDrawQueue::Draw(const wgpu::RenderPassEncoder& pass, const GpuMeshPool& meshes, u32 view) const {
    if (!IsValid() || !m_drawGroup || m_batches.Batches().empty() || view > m_viewCount) {
        return;
    }
    pass.SetBindGroup(0, m_drawGroup); // groups 1 (pass) and 2 (material) are set by the caller
    pass.SetVertexBuffer(0, meshes.Vertices());
    pass.SetIndexBuffer(meshes.Indices(), wgpu::IndexFormat::Uint32);
    for (u32 b = 0; b < BatchCount(); ++b) {
        const u32 entry = view * BatchCount() + b;
        const u32 offset = entry * kBatchStride;
        pass.SetBindGroup(3, m_batchGroup, 1, &offset);
        pass.DrawIndexedIndirect(m_drawArgs, u64{entry} * 20);
    }
}

} // namespace vt
