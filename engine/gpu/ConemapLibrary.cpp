#include "gpu/ConemapLibrary.h"

#include <algorithm>
#include <cmath>
#include <bit>
#include <cstring>

#include "core/Assert.h"
#include "core/Log.h"

namespace vt {

namespace {
constexpr wgpu::TextureFormat kConemapFormat = wgpu::TextureFormat::RGBA16Float;
constexpr u32 kTexelBytes = 8;
} // namespace

f32 HalfToFloat(u16 half) {
    const u32 sign = static_cast<u32>(half >> 15) << 31;
    const u32 exponent = (half >> 10) & 0x1F;
    u32 mantissa = half & 0x3FF;
    u32 bits = 0;
    if (exponent == 0) {
        if (mantissa == 0) {
            bits = sign;
        } else { // subnormal: normalize
            u32 e = 113;
            while ((mantissa & 0x400) == 0) {
                mantissa <<= 1;
                --e;
            }
            bits = sign | (e << 23) | ((mantissa & 0x3FF) << 13);
        }
    } else if (exponent == 31) {
        bits = sign | 0x7F800000u | (mantissa << 13);
    } else {
        bits = sign | ((exponent + 112) << 23) | (mantissa << 13);
    }
    f32 value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

ConemapLibrary::ConemapLibrary(GpuResources& resources, ShaderCompiler& shaders, u32 layerSize)
    : m_resources(resources), m_layerSize(layerSize) {
    const wgpu::Device& device = m_resources.Device();
    wgpu::BindGroupLayoutEntry entries[3];
    entries[0].binding = 0;
    entries[0].visibility = wgpu::ShaderStage::Compute;
    entries[0].buffer.type = wgpu::BufferBindingType::Uniform;
    entries[1].binding = 1;
    entries[1].visibility = wgpu::ShaderStage::Compute;
    entries[1].texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
    entries[1].texture.viewDimension = wgpu::TextureViewDimension::e2D;
    entries[2].binding = 2;
    entries[2].visibility = wgpu::ShaderStage::Compute;
    entries[2].storageTexture.access = wgpu::StorageTextureAccess::WriteOnly;
    entries[2].storageTexture.format = kConemapFormat;
    entries[2].storageTexture.viewDimension = wgpu::TextureViewDimension::e2D;
    wgpu::BindGroupLayoutDescriptor layout;
    layout.label = "conemap generate";
    layout.entryCount = 3;
    layout.entries = entries;
    m_layout = device.CreateBindGroupLayout(&layout);

    wgpu::CommandEncoder none; // the empty array is created without copies
    EnsureLayers(none, 1);

    const wgpu::ShaderModule module = shaders.Compile("engine/relief/conemap_generate.wgsl");
    if (!module) {
        return;
    }
    wgpu::PipelineLayoutDescriptor pipelineLayout;
    pipelineLayout.bindGroupLayoutCount = 1;
    pipelineLayout.bindGroupLayouts = &m_layout;
    wgpu::ComputePipelineDescriptor pipeline;
    pipeline.label = "conemap generate";
    pipeline.layout = device.CreatePipelineLayout(&pipelineLayout);
    pipeline.compute.module = module;
    pipeline.compute.entryPoint = "main";
    m_pipeline = device.CreateComputePipeline(&pipeline);
}

ConemapLibrary::~ConemapLibrary() {
    m_arrayView = nullptr;
    m_resources.Retire(std::move(m_array));
    for (wgpu::Texture& input : m_inputs) {
        m_resources.Retire(std::move(input));
    }
    for (wgpu::Buffer& params : m_params) {
        m_resources.Retire(std::move(params));
    }
    for (auto& readback : m_readbacks) {
        m_resources.Retire(std::move(readback->buffer));
    }
}

void ConemapLibrary::EnsureLayers(const wgpu::CommandEncoder& encoder, u32 count) {
    if (count <= m_layerCapacity) {
        return;
    }
    const u32 capacity = std::max(4u, std::bit_ceil(count));
    wgpu::TextureDescriptor descriptor;
    descriptor.label = "conemaps";
    descriptor.size = {m_layerSize, m_layerSize, capacity};
    descriptor.format = kConemapFormat;
    descriptor.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::StorageBinding |
                       wgpu::TextureUsage::CopySrc | wgpu::TextureUsage::CopyDst;
    wgpu::Texture array = m_resources.Device().CreateTexture(&descriptor);
    if (m_array && m_layerCount > 0 && encoder) {
        wgpu::TexelCopyTextureInfo source;
        source.texture = m_array;
        wgpu::TexelCopyTextureInfo destination;
        destination.texture = array;
        const wgpu::Extent3D extent{m_layerSize, m_layerSize, m_layerCount};
        encoder.CopyTextureToTexture(&source, &destination, &extent);
    }
    m_resources.Retire(std::move(m_array));
    m_array = std::move(array);
    wgpu::TextureViewDescriptor view;
    view.dimension = wgpu::TextureViewDimension::e2DArray;
    m_arrayView = m_array.CreateView(&view);
    m_layerCapacity = capacity;
    ++m_generation;
}

u32 ConemapLibrary::Add(const wgpu::CommandEncoder& encoder, const std::vector<f32>& rawHeights,
                        const ConemapOptions& options) {
    VT_ASSERT(rawHeights.size() == static_cast<usize>(m_layerSize) * m_layerSize, "height data must match the layer size");
    // The generation shader's early exit needs finite heights in 0..1 and a finite cone limit: a NaN there would
    // make every texel scan the whole map (one long dispatch, a GPU reset). Shaders may assume no NaN, so the
    // values are cleaned here.
    std::vector<f32> heights(rawHeights.size());
    std::transform(rawHeights.begin(), rawHeights.end(), heights.begin(),
                   [](f32 h) { return std::isfinite(h) ? std::clamp(h, 0.0f, 1.0f) : 0.0f; });
    const f32 maxTangent = std::isfinite(options.maxTangent) ? std::clamp(options.maxTangent, 0.0f, 4.0f) : 1.0f;
    u32 layer = 0;
    if (!m_freeLayers.empty()) {
        layer = m_freeLayers.back();
        m_freeLayers.pop_back();
    } else {
        layer = m_layerCount;
        EnsureLayers(encoder, layer + 1);
        ++m_layerCount;
    }
    const wgpu::Device& device = m_resources.Device();

    wgpu::TextureDescriptor inputDescriptor;
    inputDescriptor.label = "conemap heights";
    inputDescriptor.size = {m_layerSize, m_layerSize, 1};
    inputDescriptor.format = wgpu::TextureFormat::R32Float;
    inputDescriptor.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
    wgpu::Texture input = device.CreateTexture(&inputDescriptor);
    wgpu::TexelCopyTextureInfo destination;
    destination.texture = input;
    wgpu::TexelCopyBufferLayout dataLayout;
    dataLayout.bytesPerRow = m_layerSize * 4;
    dataLayout.rowsPerImage = m_layerSize;
    const wgpu::Extent3D extent{m_layerSize, m_layerSize, 1};
    m_resources.Queue().WriteTexture(&destination, heights.data(), heights.size() * sizeof(f32), &dataLayout, &extent);

    struct Params {
        u32 width, height, conservative;
        f32 maxTangent;
        u32 wrap;
        f32 maxHeight;
        u32 pad[2];
    } params{m_layerSize,
             m_layerSize,
             options.conservative ? 1u : 0u,
             maxTangent,
             options.wrap ? 1u : 0u,
             *std::max_element(heights.begin(), heights.end()),
             {0, 0}};
    wgpu::BufferDescriptor paramsDescriptor;
    paramsDescriptor.label = "conemap params";
    paramsDescriptor.size = sizeof(Params);
    paramsDescriptor.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    wgpu::Buffer paramsBuffer = device.CreateBuffer(&paramsDescriptor);
    m_resources.Queue().WriteBuffer(paramsBuffer, 0, &params, sizeof(params));

    wgpu::TextureViewDescriptor layerView;
    layerView.dimension = wgpu::TextureViewDimension::e2D;
    layerView.baseArrayLayer = layer;
    layerView.arrayLayerCount = 1;
    const wgpu::BindGroupEntry entries[] = {{.binding = 0, .buffer = paramsBuffer},
                                            {.binding = 1, .textureView = input.CreateView()},
                                            {.binding = 2, .textureView = m_array.CreateView(&layerView)}};
    wgpu::BindGroupDescriptor group;
    group.layout = m_layout;
    group.entryCount = 3;
    group.entries = entries;
    const wgpu::BindGroup bindGroup = device.CreateBindGroup(&group);

    const wgpu::ComputePassEncoder pass = encoder.BeginComputePass();
    pass.SetPipeline(m_pipeline);
    pass.SetBindGroup(0, bindGroup);
    pass.DispatchWorkgroups((m_layerSize + 7) / 8, (m_layerSize + 7) / 8);
    pass.End();

    // The input and parameters are only needed until the GPU ran the pass.
    m_resources.Retire(std::move(input));
    m_resources.Retire(std::move(paramsBuffer));
    return layer;
}

void ConemapLibrary::Remove(u32 layer) {
    VT_ASSERT(layer < m_layerCount, "unknown conemap layer");
    VT_ASSERT(std::find(m_freeLayers.begin(), m_freeLayers.end(), layer) == m_freeLayers.end(),
              "conemap layer freed twice");
    m_freeLayers.push_back(layer);
}

void ConemapLibrary::Readback(const wgpu::CommandEncoder& encoder, u32 layer, ReadbackCallback done) {
    auto pending = std::make_shared<PendingReadback>();
    pending->size = m_layerSize;
    pending->done = std::move(done);
    const u32 bytesPerRow = m_layerSize * kTexelBytes; // a multiple of 256 for sizes >= 32
    wgpu::BufferDescriptor descriptor;
    descriptor.label = "conemap readback";
    descriptor.size = u64{bytesPerRow} * m_layerSize;
    descriptor.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
    pending->buffer = m_resources.Device().CreateBuffer(&descriptor);
    wgpu::TexelCopyTextureInfo source;
    source.texture = m_array;
    source.origin = {0, 0, layer};
    wgpu::TexelCopyBufferInfo destination;
    destination.buffer = pending->buffer;
    destination.layout.bytesPerRow = bytesPerRow;
    destination.layout.rowsPerImage = m_layerSize;
    const wgpu::Extent3D extent{m_layerSize, m_layerSize, 1};
    encoder.CopyTextureToBuffer(&source, &destination, &extent);
    m_readbacks.push_back(std::move(pending));
}

void ConemapLibrary::BeginReadbacks() {
    for (std::shared_ptr<PendingReadback>& pending : m_readbacks) {
        const u64 bytes = u64{pending->size} * pending->size * kTexelBytes;
        pending->buffer.MapAsync(
            wgpu::MapMode::Read, 0, bytes, wgpu::CallbackMode::AllowSpontaneous,
            [pending, bytes](wgpu::MapAsyncStatus status, wgpu::StringView) {
                if (status != wgpu::MapAsyncStatus::Success) {
                    return;
                }
                const auto* texels = static_cast<const u16*>(pending->buffer.GetConstMappedRange(0, bytes));
                std::vector<f32> values(static_cast<usize>(pending->size) * pending->size * 2);
                for (usize i = 0; texels != nullptr && i < values.size() / 2; ++i) {
                    values[i * 2] = HalfToFloat(texels[i * 4]);
                    values[i * 2 + 1] = HalfToFloat(texels[i * 4 + 1]);
                }
                pending->buffer.Unmap();
                pending->buffer.Destroy();
                pending->buffer = nullptr;
                pending->done(std::move(values));
            });
    }
    m_readbacks.clear();
}

} // namespace vt
