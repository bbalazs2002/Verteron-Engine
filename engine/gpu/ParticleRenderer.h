#pragma once

// Simple GPU particles (docs/Architecture.md 6.5; scene/Particles.h): every emitter owns a slice of one particle
// storage pool. The pool and the slices are stable: an emitter keeps its slice while it is drawn, a new emitter
// (or a new size) gets a free range that the simulation clears in its first dispatch, and the pool only grows
// (copying its particles), so emitters that come and go (a shot's muzzle flash) create no GPU buffer and leave
// the other emitters' particles alone. Prepare writes the emitters' parameters (one uniform slot each, dynamic
// offsets). Simulate records one compute dispatch per emitter (engine/shaders/particles/simulate.wgsl), at most
// once per Prepare, so a second render of the same frame (the editor's camera preview) draws without advancing.
// Render draws one instanced quad per particle (particles/draw.wgsl) into the HDR target, depth-tested, additive
// or alpha-blended.

#include <memory>
#include <span>
#include <unordered_map>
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
    // Drops every particle (every emitter starts with an empty slice at the next Prepare).
    void Reset();
    bool HasDraws() const { return !m_prepared.empty(); }
    void Simulate(const wgpu::ComputePassEncoder& pass);
    void Render(const wgpu::RenderPassEncoder& pass) const;
    u32 LiveCapacity() const { return m_total; } // particles of the emitters drawn (statistics)

private:
    struct Slot {
        u32 first = 0;    // particle index in the pool
        u32 capacity = 0;
        u64 frame = 0;    // the last Prepare that drew it
        bool fresh = true; // not simulated yet: the simulation clears it (the range may hold old particles)
    };
    struct Prepared {
        u32 offset; // dynamic uniform offset
        u32 capacity;
        bool alpha;
    };

    void FreeSlot(const Slot& slot);
    void EnsureEmitterBuffer(u32 emitters);
    void EnsureBindGroups();

    GpuResources& m_resources;
    wgpu::BindGroupLayout m_simulateLayout;
    wgpu::BindGroupLayout m_frameLayout;
    wgpu::BindGroupLayout m_drawLayout;
    wgpu::ComputePipeline m_simulate;
    wgpu::RenderPipeline m_additive;
    wgpu::RenderPipeline m_alpha;
    wgpu::Buffer m_emitterBuffer;
    u32 m_emitterCapacity = 0;
    std::unique_ptr<GpuBufferArena> m_pool; // the particles (32 bytes each)
    wgpu::BindGroup m_simulateGroup;
    wgpu::BindGroup m_drawGroup;
    WGPUBuffer m_groupEmitters = nullptr; // the buffers the two groups above were made for
    WGPUBuffer m_groupPool = nullptr;
    wgpu::BindGroup m_frameGroup;
    WGPUBuffer m_frameGroupSource = nullptr;
    std::unordered_map<u64, Slot> m_slots; // by emitter key
    u32 m_allocated = 0;                   // particles in all slots
    u64 m_frame = 0;
    std::vector<Slot*> m_preparedSlots;    // the slots of m_prepared (fresh until simulated)
    std::vector<Prepared> m_prepared;
    u32 m_total = 0;
    bool m_simulatePending = false;
    bool m_warnedFull = false;
};

} // namespace vt
