#pragma once

// GPU mirror of a GeometryLibrary (docs/CurvesAndSurfaces.md 5): per curve a buffer of evenly spaced samples
// (the line pass and sweeps read it), per surface a procedural mesh in the mesh pool that MeshRenderer draws.
// Sync() compares versions and uploads what changed; the evaluation itself runs in a compute pass
// (Evaluate) only for changed entries, never every frame.

#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "geometry/MeshPacking.h"
#include "geometry/curves/GeometryLibrary.h"
#include "gpu/GpuMeshPool.h"
#include "gpu/GpuResources.h"
#include "gpu/ShaderCompiler.h"
#include "project/ProjectGeometry.h"
#include "scene/SweepSync.h"

namespace vt {

class GpuGeometry final : public ISurfaceMeshes, public ISweepMeshes {
public:
    GpuGeometry(GpuResources& resources, ShaderCompiler& shaders, GpuMeshPool& meshes);
    ~GpuGeometry() override;
    VT_NON_MOVABLE(GpuGeometry);

    bool IsValid() const { return m_curvePipeline && m_surfacePipeline; }

    // Uploads new and changed entries, allocates surface meshes and drops removed ones. Cheap when nothing
    // changed (the library's revision is compared first).
    void Sync(const GeometryLibrary& library);
    // Records the pending evaluations. Call before anything draws the surfaces or curves of this frame.
    void Evaluate(const wgpu::ComputePassEncoder& pass);
    bool HasPendingWork() const;

    struct CurveSamples {
        wgpu::Buffer buffer; // vec4f per sample (xyz, 1)
        u32 count = 0;
        u32 generation = 0;  // changes when the buffer is replaced
    };
    std::optional<CurveSamples> Curve(u32 curve) const;
    // The mesh pool primitive (MeshRenderer::mesh) of a surface.
    std::optional<u32> SurfacePrimitive(u32 surface) const;

    // ISurfaceMeshes (ProjectGeometry).
    void SyncGeometry(const GeometryLibrary& library) override { Sync(library); }
    std::optional<u32> SurfaceMesh(u32 surface) const override { return SurfacePrimitive(surface); }
    // ISweepMeshes (SweepSync): CPU-built sweep meshes in the mesh pool.
    std::optional<SweepHandle> UploadSweep(std::optional<SweepHandle> previous, const SweepMesh& mesh) override;
    void ReleaseSweep(SweepHandle handle) override;

    // Copies a surface's evaluated vertices into a readback buffer (verification against the CPU reference).
    using SurfaceReadback = std::function<void(std::vector<PackedVertex> vertices)>;
    void ReadbackSurface(const wgpu::CommandEncoder& encoder, u32 surface, SurfaceReadback done);
    // Call after submitting the encoder passed to ReadbackSurface.
    void BeginReadbacks();

private:
    struct CurveEntry {
        u32 version = 0;
        wgpu::Buffer params;
        wgpu::Buffer knots;
        wgpu::Buffer points;
        wgpu::Buffer samples;
        u32 sampleCount = 0;
        u32 generation = 0;
        wgpu::BindGroup group;
        bool pending = false;
    };
    struct SurfaceEntry {
        u32 version = 0;
        u32 mesh = 0;
        u32 primitive = 0;
        u32 firstVertex = 0;
        glm::uvec2 resolution{0, 0};
        wgpu::Buffer params;
        wgpu::Buffer knots;
        wgpu::Buffer points;
        wgpu::BindGroup group;
        u32 groupPoolGeneration = ~0u;
        bool pending = false;
    };
    struct PendingReadback;

    void UploadCurve(CurveEntry& entry, const CurveAsset& asset);
    void UploadSurface(SurfaceEntry& entry, const SurfaceAsset& asset);
    void ReleaseCurve(CurveEntry& entry);
    void ReleaseSurface(SurfaceEntry& entry);
    wgpu::Buffer CreateBuffer(const char* label, u64 size, wgpu::BufferUsage usage, const void* data);

    GpuResources& m_resources;
    GpuMeshPool& m_meshes;
    wgpu::BindGroupLayout m_layout;
    wgpu::ComputePipeline m_curvePipeline;
    wgpu::ComputePipeline m_surfacePipeline;
    std::unordered_map<u32, CurveEntry> m_curves;
    std::unordered_map<u32, SurfaceEntry> m_surfaces;
    u64 m_syncedRevision = ~0ull;
    u32 m_nextGeneration = 1;
    std::vector<std::shared_ptr<PendingReadback>> m_readbacks;
};

} // namespace vt
