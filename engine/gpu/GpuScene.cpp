#include "gpu/GpuScene.h"

#include <algorithm>
#include <bit>

#include "core/Log.h"

namespace vt {

namespace {

constexpr u32 kWorkgroupSize = 64;
constexpr u32 kLevelStride = 256; // minUniformBufferOffsetAlignment upper bound
constexpr u32 kMinSlots = 64;

u32 GrowCapacity(u32 required, u32 minimum) {
    return std::max(minimum, std::bit_ceil(std::max(required, 1u)));
}

wgpu::BindGroupLayoutEntry StorageEntry(u32 binding, wgpu::BufferBindingType type) {
    wgpu::BindGroupLayoutEntry entry;
    entry.binding = binding;
    entry.visibility = wgpu::ShaderStage::Compute;
    entry.buffer.type = type;
    return entry;
}

} // namespace

GpuScene::GpuScene(GpuResources& resources, ShaderCompiler& shaders) : m_resources(resources) {
    const wgpu::Device& device = m_resources.Device();

    const wgpu::BindGroupLayoutEntry sceneEntries[] = {
        StorageEntry(0, wgpu::BufferBindingType::ReadOnlyStorage),
        StorageEntry(1, wgpu::BufferBindingType::ReadOnlyStorage),
        StorageEntry(2, wgpu::BufferBindingType::Storage),
    };
    wgpu::BindGroupLayoutDescriptor sceneLayout;
    sceneLayout.label = "scene propagation";
    sceneLayout.entryCount = 3;
    sceneLayout.entries = sceneEntries;
    m_sceneLayout = device.CreateBindGroupLayout(&sceneLayout);

    wgpu::BindGroupLayoutEntry levelEntry;
    levelEntry.binding = 0;
    levelEntry.visibility = wgpu::ShaderStage::Compute;
    levelEntry.buffer.type = wgpu::BufferBindingType::Uniform;
    levelEntry.buffer.hasDynamicOffset = true;
    levelEntry.buffer.minBindingSize = 8;
    wgpu::BindGroupLayoutDescriptor levelLayout;
    levelLayout.label = "scene level";
    levelLayout.entryCount = 1;
    levelLayout.entries = &levelEntry;
    m_levelLayout = device.CreateBindGroupLayout(&levelLayout);

    const wgpu::BindGroupLayout layouts[] = {m_sceneLayout, m_levelLayout};
    wgpu::PipelineLayoutDescriptor pipelineLayout;
    pipelineLayout.bindGroupLayoutCount = 2;
    pipelineLayout.bindGroupLayouts = layouts;

    const wgpu::ShaderModule module = shaders.Compile(
        "engine/scene/transform_propagation.wgsl", {{"WORKGROUP_SIZE", std::to_string(kWorkgroupSize)}});
    if (!module) {
        return;
    }
    wgpu::ComputePipelineDescriptor pipeline;
    pipeline.label = "transform propagation";
    pipeline.layout = device.CreatePipelineLayout(&pipelineLayout);
    pipeline.compute.module = module;
    pipeline.compute.entryPoint = "main";
    m_pipeline = device.CreateComputePipeline(&pipeline);
}

GpuScene::~GpuScene() {
    m_sceneGroup = nullptr;
    m_levelGroup = nullptr;
    m_resources.Retire(std::move(m_transforms));
    m_resources.Retire(std::move(m_renders));
    m_resources.Retire(std::move(m_worldMatrices));
    m_resources.Retire(std::move(m_levelOrder));
    m_resources.Retire(std::move(m_levelRanges));
    m_resources.Retire(std::move(m_renderable));
}

wgpu::Buffer GpuScene::CreateBuffer(const char* label, u64 size, wgpu::BufferUsage usage) const {
    wgpu::BufferDescriptor descriptor;
    descriptor.label = label;
    descriptor.size = size;
    descriptor.usage = usage | wgpu::BufferUsage::CopyDst;
    return m_resources.Device().CreateBuffer(&descriptor);
}

void GpuScene::EnsureCapacity(const SceneSync& sync) {
    using U = wgpu::BufferUsage;
    if (sync.SlotCount() > m_slotCapacity || !m_transforms) {
        m_slotCapacity = GrowCapacity(sync.SlotCount(), kMinSlots);
        m_resources.Retire(std::move(m_transforms));
        m_resources.Retire(std::move(m_renders));
        m_resources.Retire(std::move(m_worldMatrices));
        m_transforms = CreateBuffer("scene node transforms", u64{m_slotCapacity} * sizeof(GpuNodeTransform), U::Storage);
        m_renders = CreateBuffer("scene node renders", u64{m_slotCapacity} * sizeof(GpuNodeRender), U::Storage);
        m_worldMatrices = CreateBuffer("scene world matrices", u64{m_slotCapacity} * 64, U::Storage);
        // Everything is re-uploaded from the CPU mirror.
        if (sync.SlotCount() > 0) {
            m_resources.Queue().WriteBuffer(m_transforms, 0, sync.Transforms().data(),
                                            sync.SlotCount() * sizeof(GpuNodeTransform));
            m_resources.Queue().WriteBuffer(m_renders, 0, sync.Renders().data(),
                                            sync.SlotCount() * sizeof(GpuNodeRender));
        }
        m_bindingsDirty = true;
    }
    const u32 nodes = static_cast<u32>(sync.LevelOrder().size());
    if (nodes > m_orderCapacity || !m_levelOrder) {
        m_orderCapacity = GrowCapacity(nodes, kMinSlots);
        m_resources.Retire(std::move(m_levelOrder));
        m_levelOrder = CreateBuffer("scene level order", u64{m_orderCapacity} * 4, U::Storage);
        m_bindingsDirty = true;
    }
    const u32 levels = sync.LevelOffsets().empty() ? 0 : static_cast<u32>(sync.LevelOffsets().size() - 1);
    if (levels > m_levelCapacity || !m_levelRanges) {
        m_levelCapacity = GrowCapacity(levels, 8);
        m_resources.Retire(std::move(m_levelRanges));
        m_levelRanges = CreateBuffer("scene level ranges", u64{m_levelCapacity} * kLevelStride, U::Uniform);
        m_bindingsDirty = true;
    }
    const u32 renderables = static_cast<u32>(sync.RenderableSlots().size());
    if (renderables > m_renderableCapacity || !m_renderable) {
        m_renderableCapacity = GrowCapacity(renderables, kMinSlots);
        m_resources.Retire(std::move(m_renderable));
        m_renderable = CreateBuffer("scene renderable slots", u64{m_renderableCapacity} * 4, U::Storage);
        m_bindingsDirty = true;
    }
}

void GpuScene::Upload(const SceneSync& sync) {
    if (!IsValid()) {
        return;
    }
    const bool hadBuffers = static_cast<bool>(m_transforms);
    const u32 oldSlotCapacity = m_slotCapacity;
    EnsureCapacity(sync);
    const bool fullUpload = !hadBuffers || oldSlotCapacity != m_slotCapacity;
    const wgpu::Queue& queue = m_resources.Queue();

    if (!fullUpload && !sync.ChangedSlots().empty()) {
        // Coalesce changed slots into contiguous ranges: one write per range and buffer.
        std::vector<u32> changed = sync.ChangedSlots();
        std::sort(changed.begin(), changed.end());
        usize begin = 0;
        while (begin < changed.size()) {
            usize end = begin + 1;
            while (end < changed.size() && changed[end] == changed[end - 1] + 1) {
                ++end;
            }
            const u32 first = changed[begin];
            const u32 count = static_cast<u32>(end - begin);
            queue.WriteBuffer(m_transforms, u64{first} * sizeof(GpuNodeTransform), &sync.Transforms()[first],
                              count * sizeof(GpuNodeTransform));
            queue.WriteBuffer(m_renders, u64{first} * sizeof(GpuNodeRender), &sync.Renders()[first],
                              count * sizeof(GpuNodeRender));
            begin = end;
        }
    }
    if (sync.HierarchyChanged() || m_bindingsDirty) {
        UploadLevels(sync);
    }
    if (sync.RenderablesChanged() || m_bindingsDirty) {
        m_renderableCount = static_cast<u32>(sync.RenderableSlots().size());
        if (m_renderableCount > 0) {
            queue.WriteBuffer(m_renderable, 0, sync.RenderableSlots().data(), m_renderableCount * 4u);
        }
    }

    if (m_bindingsDirty) {
        const wgpu::BindGroupEntry sceneEntries[] = {
            {.binding = 0, .buffer = m_transforms},
            {.binding = 1, .buffer = m_levelOrder},
            {.binding = 2, .buffer = m_worldMatrices},
        };
        wgpu::BindGroupDescriptor scene;
        scene.label = "scene propagation";
        scene.layout = m_sceneLayout;
        scene.entryCount = 3;
        scene.entries = sceneEntries;
        m_sceneGroup = m_resources.Device().CreateBindGroup(&scene);

        const wgpu::BindGroupEntry levelEntry{.binding = 0, .buffer = m_levelRanges, .size = 8};
        wgpu::BindGroupDescriptor level;
        level.label = "scene level";
        level.layout = m_levelLayout;
        level.entryCount = 1;
        level.entries = &levelEntry;
        m_levelGroup = m_resources.Device().CreateBindGroup(&level);
        ++m_generation;
        m_bindingsDirty = false;
    }
}

void GpuScene::UploadLevels(const SceneSync& sync) {
    const auto& order = sync.LevelOrder();
    const auto& offsets = sync.LevelOffsets();
    if (!order.empty()) {
        m_resources.Queue().WriteBuffer(m_levelOrder, 0, order.data(), order.size() * 4u);
    }
    m_levelCounts.clear();
    if (offsets.size() < 2) {
        return;
    }
    const usize levels = offsets.size() - 1;
    std::vector<u32> ranges(levels * (kLevelStride / 4), 0);
    for (usize level = 0; level < levels; ++level) {
        ranges[level * (kLevelStride / 4)] = offsets[level];
        ranges[level * (kLevelStride / 4) + 1] = offsets[level + 1] - offsets[level];
        m_levelCounts.push_back(offsets[level + 1] - offsets[level]);
    }
    m_resources.Queue().WriteBuffer(m_levelRanges, 0, ranges.data(), ranges.size() * 4u);
}

void GpuScene::Propagate(const wgpu::ComputePassEncoder& pass) const {
    if (!IsValid() || m_levelCounts.empty()) {
        return;
    }
    pass.SetPipeline(m_pipeline);
    pass.SetBindGroup(0, m_sceneGroup);
    for (u32 level = 0; level < m_levelCounts.size(); ++level) {
        const u32 offset = level * kLevelStride;
        pass.SetBindGroup(1, m_levelGroup, 1, &offset);
        pass.DispatchWorkgroups((m_levelCounts[level] + kWorkgroupSize - 1) / kWorkgroupSize);
    }
}

} // namespace vt
