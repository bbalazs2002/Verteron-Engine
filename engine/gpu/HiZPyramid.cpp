#include "gpu/HiZPyramid.h"

#include <algorithm>

namespace vt {

HiZPyramid::HiZPyramid(GpuResources& resources, ShaderCompiler& shaders) : m_resources(resources) {
    const wgpu::Device& device = m_resources.Device();
    wgpu::BindGroupLayoutEntry entries[3];
    entries[0].binding = 0;
    entries[0].visibility = wgpu::ShaderStage::Compute;
    entries[0].texture.sampleType = wgpu::TextureSampleType::Depth;
    entries[1].binding = 1;
    entries[1].visibility = wgpu::ShaderStage::Compute;
    entries[1].texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
    entries[2].binding = 2;
    entries[2].visibility = wgpu::ShaderStage::Compute;
    entries[2].storageTexture.access = wgpu::StorageTextureAccess::WriteOnly;
    entries[2].storageTexture.format = wgpu::TextureFormat::R32Float;
    wgpu::BindGroupLayoutDescriptor layout;
    layout.label = "hi-z build";
    layout.entryCount = 3;
    layout.entries = entries;
    m_layout = device.CreateBindGroupLayout(&layout);

    // 1x1 fillers: the copy entry point does not read level_source, downsample does not read depth_source,
    // but a bind group must provide every binding of the shared layout.
    wgpu::TextureDescriptor dummy;
    dummy.label = "hi-z filler";
    dummy.size = {1, 1, 1};
    dummy.format = wgpu::TextureFormat::R32Float;
    dummy.usage = wgpu::TextureUsage::TextureBinding;
    m_dummy = device.CreateTexture(&dummy);

    const wgpu::ShaderModule module = shaders.Compile("engine/scene/hiz_build.wgsl");
    if (!module) {
        return;
    }
    wgpu::PipelineLayoutDescriptor pipelineLayout;
    pipelineLayout.bindGroupLayoutCount = 1;
    pipelineLayout.bindGroupLayouts = &m_layout;
    wgpu::ComputePipelineDescriptor pipeline;
    pipeline.layout = device.CreatePipelineLayout(&pipelineLayout);
    pipeline.compute.module = module;
    pipeline.label = "hi-z copy depth";
    pipeline.compute.entryPoint = "copy_depth";
    m_copyPipeline = device.CreateComputePipeline(&pipeline);
    pipeline.label = "hi-z downsample";
    pipeline.compute.entryPoint = "downsample";
    m_downsamplePipeline = device.CreateComputePipeline(&pipeline);
}

HiZPyramid::~HiZPyramid() {
    m_levels.clear();
    m_view = nullptr;
    m_resources.Retire(std::move(m_texture));
    m_resources.Retire(std::move(m_dummy));
}

void HiZPyramid::Resize(u32 width, u32 height, const wgpu::TextureView& depth) {
    m_levels.clear();
    m_view = nullptr;
    m_resources.Retire(std::move(m_texture));
    width = std::max(width, 1u);
    height = std::max(height, 1u);
    std::vector<std::pair<u32, u32>> sizes{{width, height}};
    while (sizes.back().first > 1 || sizes.back().second > 1) {
        sizes.emplace_back(std::max(sizes.back().first / 2, 1u), std::max(sizes.back().second / 2, 1u));
    }
    const wgpu::Device& device = m_resources.Device();
    wgpu::TextureDescriptor descriptor;
    descriptor.label = "hi-z pyramid";
    descriptor.size = {width, height, 1};
    descriptor.mipLevelCount = static_cast<u32>(sizes.size());
    descriptor.format = wgpu::TextureFormat::R32Float;
    descriptor.usage = wgpu::TextureUsage::StorageBinding | wgpu::TextureUsage::TextureBinding;
    m_texture = device.CreateTexture(&descriptor);
    m_view = m_texture.CreateView();

    // Every level binds the depth buffer as depth_source (only copy_depth reads it) and the 1x1 filler as
    // level_source of level 0 (only downsample reads level_source).
    const wgpu::TextureView filler = m_dummy.CreateView();
    for (u32 level = 0; level < sizes.size(); ++level) {
        wgpu::TextureViewDescriptor single;
        single.baseMipLevel = level;
        single.mipLevelCount = 1;
        const wgpu::TextureView target = m_texture.CreateView(&single);
        wgpu::TextureView source = filler;
        if (level > 0) {
            single.baseMipLevel = level - 1;
            source = m_texture.CreateView(&single);
        }
        const wgpu::BindGroupEntry groupEntries[] = {{.binding = 0, .textureView = depth},
                                                     {.binding = 1, .textureView = source},
                                                     {.binding = 2, .textureView = target}};
        wgpu::BindGroupDescriptor group;
        group.label = "hi-z level";
        group.layout = m_layout;
        group.entryCount = 3;
        group.entries = groupEntries;
        m_levels.push_back({sizes[level].first, sizes[level].second, device.CreateBindGroup(&group)});
    }
    ++m_generation;
}

void HiZPyramid::Build(const wgpu::ComputePassEncoder& pass) const {
    if (!IsValid() || m_levels.empty()) {
        return;
    }
    for (u32 level = 0; level < m_levels.size(); ++level) {
        const Level& l = m_levels[level];
        pass.SetPipeline(level == 0 ? m_copyPipeline : m_downsamplePipeline);
        pass.SetBindGroup(0, l.group);
        pass.DispatchWorkgroups((l.width + 7) / 8, (l.height + 7) / 8);
    }
}

} // namespace vt
