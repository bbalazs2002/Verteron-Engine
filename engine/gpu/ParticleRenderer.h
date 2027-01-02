#pragma once

// Simple GPU particles (docs/Architecture.md 6.5; scene/Particles.h): every emitter owns a slice of one particle
// storage pool, placed by render/ParticleSlices (stable slices only for the emitters drawn, best-fit reuse,
// repacking instead of growing, a smaller pool when mostly empty). The renderer makes the pool that plan asks for
// (copying the live slices into it), and releases it after a while without emitters. Emitters that come and go
// (a shot's muzzle flash) therefore create no GPU buffer and leave the others alone; a new slice is cleared by its
// first simulation. Prepare writes the emitters' parameters (one uniform slot each, dynamic offsets). Simulate
// records one compute dispatch per emitter (engine/shaders/particles/simulate.wgsl), at most once per Prepare, so
// a second render of the same frame (the editor's camera preview) draws without advancing. Render draws one
// instanced quad per particle (particles/draw.wgsl) into the HDR target, depth-tested, additive or alpha-blended.

#include <span>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "gpu/GpuResources.h"
#include "gpu/ShaderCompiler.h"
#include "render/ParticleSlices.h"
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
    // Drops every particle (every emitter starts with an empty slice at the next Prepare).
    void Reset();
    bool HasDraws() const { return !m_prepared.empty(); }
    // Share of each emitter's particles drawn (0..1; the GPU load protection lowers it). All are simulated.
    void SetDrawFraction(f32 fraction) { m_drawFraction = fraction; }
    void Simulate(const wgpu::ComputePassEncoder& pass);
    void Render(const wgpu::RenderPassEncoder& pass) const;
    u32 LiveCapacity() const { return m_total; } // particles of the emitters drawn (statistics)
    u32 PoolCapacity() const { return m_slices.Capacity(); } // particles the pool holds

private:
    struct Prepared {
        u32 offset; // dynamic uniform offset
        u32 capacity;
        bool alpha;
    };

    void ApplyRelocation(); // makes the pool the slices ask for
    void ReleasePool();
    void EnsureEmitterBuffer(u32 emitters);
    void EnsureBindGroups();

    GpuResources& m_resources;
    f32 m_drawFraction = 1.0f;
    wgpu::BindGroupLayout m_simulateLayout;
    wgpu::BindGroupLayout m_frameLayout;
    wgpu::BindGroupLayout m_drawLayout;
    wgpu::ComputePipeline m_simulate;
    wgpu::RenderPipeline m_additive;
    wgpu::RenderPipeline m_alpha;
    wgpu::Buffer m_emitterBuffer;
    u32 m_emitterCapacity = 0;
    wgpu::Buffer m_pool; // the particles (32 bytes each); none until the first emitter
    ParticleSlices m_slices;
    std::vector<ParticleSlices::Copy> m_copies;
    u32 m_emptyFrames = 0; // Prepares in a row with no emitter (the pool goes after a while)
    wgpu::BindGroup m_simulateGroup;
    wgpu::BindGroup m_drawGroup;
    WGPUBuffer m_groupEmitters = nullptr; // the buffers the two groups above were made for
    WGPUBuffer m_groupPool = nullptr;
    wgpu::BindGroup m_frameGroup;
    WGPUBuffer m_frameGroupSource = nullptr;
    std::vector<Prepared> m_prepared;
    u32 m_total = 0;
    bool m_simulatePending = false;
    bool m_warnedFull = false;
};

} // namespace vt
