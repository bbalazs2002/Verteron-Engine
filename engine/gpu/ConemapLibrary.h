#pragma once

// Cone maps of every relief material in one texture array (one layer each), so that GPU-driven draws can
// select the map per instance through the material table. Layers are generated on the GPU from height
// data (engine/shaders/relief/conemap_generate.wgsl).

#include <functional>
#include <memory>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuResources.h"
#include "gpu/ShaderCompiler.h"
#include "render/Conemap.h"

namespace vt {

class ConemapLibrary {
public:
    // Every layer is `layerSize` x `layerSize` texels (power of two recommended).
    ConemapLibrary(GpuResources& resources, ShaderCompiler& shaders, u32 layerSize = 256);
    ~ConemapLibrary();
    VT_NON_MOVABLE(ConemapLibrary);

    bool IsValid() const { return static_cast<bool>(m_pipeline); }

    // Generates a layer from row-major heights (0..1) of size LayerSize()^2; returns the layer index.
    // Records into `encoder` (submit it before the layer is sampled).
    // Freed layers are reused.
    u32 Add(const wgpu::CommandEncoder& encoder, const std::vector<f32>& heights, const ConemapOptions& options = {});
    // Frees a layer for reuse (materials must no longer reference it; a later Add overwrites it on the GPU
    // timeline, after every earlier submission that sampled it).
    void Remove(u32 layer);

    // Reads a layer back (after the encoder that generated it was submitted). `done` receives
    // (height, tangent) pairs, row-major; it runs later from a WebGPU callback.
    using ReadbackCallback = std::function<void(std::vector<f32> heightsAndTangents)>;
    void Readback(const wgpu::CommandEncoder& encoder, u32 layer, ReadbackCallback done);
    // Call after submitting the encoder passed to Readback.
    void BeginReadbacks();

    u32 LayerSize() const { return m_layerSize; }
    u32 LayerCount() const { return m_layerCount; } // high-water mark, including freed layers
    u32 LiveLayerCount() const { return m_layerCount - static_cast<u32>(m_freeLayers.size()); }
    const wgpu::TextureView& ArrayView() const { return m_arrayView; }
    // Changes when ArrayView() is replaced (the array grew).
    u32 Generation() const { return m_generation; }

private:
    void EnsureLayers(const wgpu::CommandEncoder& encoder, u32 count);

    GpuResources& m_resources;
    u32 m_layerSize;
    wgpu::ComputePipeline m_pipeline;
    wgpu::BindGroupLayout m_layout;
    wgpu::Texture m_array;
    wgpu::TextureView m_arrayView;
    u32 m_layerCapacity = 0;
    u32 m_layerCount = 0;
    u32 m_generation = 0;
    std::vector<u32> m_freeLayers;
    std::vector<wgpu::Texture> m_inputs; // height inputs, retired once generated
    std::vector<wgpu::Buffer> m_params;

    struct PendingReadback {
        wgpu::Buffer buffer;
        ReadbackCallback done;
        u32 size;
    };
    std::vector<std::shared_ptr<PendingReadback>> m_readbacks; // recorded, not yet mapping
};

// IEEE half to float (for reading back rgba16float data).
f32 HalfToFloat(u16 half);

} // namespace vt
