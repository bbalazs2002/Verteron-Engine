#pragma once

// Simple GPU particles (docs/Architecture.md 6.5; scene/Particles.h): every emitter owns a slice of one particle
// storage buffer. Prepare writes the emitters' parameters (one uniform slot each, dynamic offsets) and lays out
// the slices; a new layout (emitters added, removed or resized) starts from an empty buffer. Simulate records one
// compute dispatch per emitter (engine/shaders/particles/simulate.wgsl), at most once per Prepare, so a second
// render of the same frame (the editor's camera preview) draws without advancing. Render draws one instanced
// quad per particle (particles/draw.wgsl) into the HDR target, depth-tested, additive or alpha-blended.

#include <span>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuResources.h"
#include "gpu/ShaderCompiler.h"
#include "scene/Particles.h"

namespace vt {

class ParticleRenderer {
public:
    // All emitters together keep at most this many particles; emitters past it are skipped (logged once).
    static constexpr u32 kMaxTotalParticles = 1u << 20;

    ParticleRenderer(GpuResources& resources, ShaderCompiler& shaders, wgpu::TextureFormat colorFormat,
                     wgpu::TextureFormat depthFormat);
    ~ParticleRenderer();
    VT_NON_MOVABLE(ParticleRenderer);

    bool IsValid() const { return m_simulate && m_additive && m_alpha; }

    void Prepare(std::span<const ParticleEmitterDraw> draws, const wgpu::Buffer& frameUniforms);
    // Drops every particle (the next Prepare starts from an empty buffer).
    void Reset() { m_layout.clear(); }
    bool HasDraws() const { return !m_prepared.empty(); }
    void Simulate(const wgpu::ComputePassEncoder& pass);
    void Render(const wgpu::RenderPassEncoder& pass) const;
    u32 LiveCapacity() const { return m_total; } // particles laid out (statistics)

private:
    struct Slice {
        u64 key;
        u32 capacity;
        bool operator==(const Slice&) const = default;
    };
    struct Prepared {
        u32 offset; // dynamic uniform offset
        u32 capacity;
        bool alpha;
    };

    void EnsureBuffers(u32 emitters, u32 particles);

    GpuResources& m_resources;
    wgpu::BindGroupLayout m_simulateLayout;
    wgpu::BindGroupLayout m_frameLayout;
    wgpu::BindGroupLayout m_drawLayout;
    wgpu::ComputePipeline m_simulate;
    wgpu::RenderPipeline m_additive;
    wgpu::RenderPipeline m_alpha;
    wgpu::Buffer m_emitterBuffer;
    u32 m_emitterCapacity = 0;
    wgpu::Buffer m_particleBuffer;
    u32 m_particleCapacity = 0;
    wgpu::BindGroup m_simulateGroup;
    wgpu::BindGroup m_drawGroup;
    wgpu::BindGroup m_frameGroup;
    WGPUBuffer m_frameGroupSource = nullptr;
    std::vector<Slice> m_layout;
    std::vector<Prepared> m_prepared;
    u32 m_total = 0;
    bool m_simulatePending = false;
    bool m_warnedFull = false;
};

} // namespace vt
