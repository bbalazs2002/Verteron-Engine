#pragma once

// Hierarchical depth pyramid (engine/shaders/scene/hiz_build.wgsl) built from the camera depth buffer
// after the early forward pass; the late culling pass tests bounding spheres against it (two-pass
// occlusion culling, Architecture 6.2).

#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuResources.h"
#include "gpu/ShaderCompiler.h"

namespace vt {

class HiZPyramid {
public:
    HiZPyramid(GpuResources& resources, ShaderCompiler& shaders);
    ~HiZPyramid();
    VT_NON_MOVABLE(HiZPyramid);

    bool IsValid() const { return static_cast<bool>(m_copyPipeline) && static_cast<bool>(m_downsamplePipeline); }

    // (Re)creates the pyramid for a depth buffer of `width` x `height`; `depth` is that buffer's view.
    void Resize(u32 width, u32 height, const wgpu::TextureView& depth);
    // Records the build (one dispatch per level) after the depth buffer was written.
    void Build(const wgpu::ComputePassEncoder& pass) const;

    // All levels, r32float (unfilterable); changes with Generation().
    const wgpu::TextureView& View() const { return m_view; }
    u32 Generation() const { return m_generation; }
    u32 LevelCount() const { return static_cast<u32>(m_levels.size()); }

private:
    struct Level {
        u32 width;
        u32 height;
        wgpu::BindGroup group;
    };

    GpuResources& m_resources;
    wgpu::BindGroupLayout m_layout;
    wgpu::ComputePipeline m_copyPipeline;
    wgpu::ComputePipeline m_downsamplePipeline;
    wgpu::Texture m_texture;
    wgpu::TextureView m_view;
    wgpu::Texture m_dummy; // binding filler for the unused inputs of each entry point
    std::vector<Level> m_levels;
    u32 m_generation = 0;
};

} // namespace vt
