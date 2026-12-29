#pragma once

// All mesh geometry in two shared GPU buffers (vertices, indices), suballocated per mesh, plus a
// primitive table (draw range + bounding sphere per submesh) that culling reads. One vertex/index buffer
// binding serves every draw, which is what GPU-driven indirect drawing needs (Architecture 6.2).

#include <deque>
#include <span>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "geometry/MeshPacking.h"
#include "gpu/GpuResources.h"

namespace vt {

// Matches `struct Primitive` in engine/shaders/scene/scene_types.wgsl (32 bytes).
struct GpuPrimitive {
    u32 firstIndex;
    u32 indexCount;
    i32 baseVertex;
    u32 alive; // 0 for a freed table entry
    f32 boundsCenter[3];
    f32 boundsRadius;
};
static_assert(sizeof(GpuPrimitive) == 32);

struct MeshUploadResult {
    bool ok = false;
    std::string error;
    u32 mesh = 0;                 // id for RemoveMesh
    std::vector<u32> primitives;  // primitive ids (MeshRenderer::mesh), one per submesh
    std::vector<i32> materialIndices; // the submeshes' material indices (-1 = default)
};

// A mesh whose vertices the GPU writes (curve sweeps and surface evaluation, gpu/GpuGeometry.h).
struct ProceduralMesh {
    bool ok = false;
    std::string error;
    u32 mesh = 0;
    u32 primitive = 0;   // the mesh's single primitive (MeshRenderer::mesh)
    u32 firstVertex = 0; // in PackedVertex units: where the GPU writes the vertices
};

class GpuMeshPool {
public:
    explicit GpuMeshPool(GpuResources& resources);
    ~GpuMeshPool();
    VT_NON_MOVABLE(GpuMeshPool);

    MeshUploadResult AddMesh(const MeshData& mesh);
    // Frees the mesh's geometry and primitive ids once the GPU no longer uses them.
    void RemoveMesh(u32 mesh);

    // `vertexCount` uninitialised vertices (written by a compute pass before they are drawn) and the given
    // triangle indices, as one primitive with `bounds`.
    ProceduralMesh AddProceduralMesh(u32 vertexCount, std::span<const u32> indices, const BoundingSphere& bounds);
    // New vertex and index ranges for a procedural mesh, keeping its mesh and primitive ids (scene references
    // stay valid); the old ranges are freed once the GPU is done with them.
    ProceduralMesh ResizeProceduralMesh(u32 mesh, u32 vertexCount, std::span<const u32> indices,
                                        const BoundingSphere& bounds);
    void SetPrimitiveBounds(u32 primitive, const BoundingSphere& bounds);
    // Writes CPU-built vertices of a procedural mesh (curve sweeps) at `firstVertex`.
    void WriteVertices(u32 firstVertex, std::span<const PackedVertex> vertices);

    // Recycles freed meshes the GPU is done with and uploads the primitive table if it changed. Call once
    // per frame before culling/drawing.
    void Flush();

    const wgpu::Buffer& Vertices() const { return m_vertices.Buffer(); }
    const wgpu::Buffer& Indices() const { return m_indices.Buffer(); }
    const wgpu::Buffer& Primitives() const { return m_primitiveBuffer; }
    u32 PrimitiveCount() const { return static_cast<u32>(m_primitives.size()); } // table size incl. free
    const GpuPrimitive& Primitive(u32 id) const { return m_primitives[id]; }
    // Changes whenever a buffer was replaced (bind groups and vertex/index bindings must be refreshed).
    u32 Generation() const { return m_vertices.Generation() + m_indices.Generation() + m_tableGeneration; }

    // Increments on every AddMesh/RemoveMesh (draw ranges of primitive ids may have changed).
    u32 ContentVersion() const { return m_contentVersion; }

    u64 VertexBytes() const { return m_vertices.UsedBytes(); }
    u64 IndexBytes() const { return m_indices.UsedBytes(); }

private:
    struct MeshRecord {
        bool alive = false;
        u64 vertexOffset = 0;
        u64 vertexBytes = 0;
        u64 indexOffset = 0;
        u64 indexBytes = 0;
        std::vector<u32> primitives;
    };

    struct PendingFree {
        u64 serial;
        u32 mesh;
        MeshRecord record;
        bool releaseId = true; // false: only the ranges (ResizeProceduralMesh)
    };

    u32 AcquirePrimitive();

    GpuResources& m_resources;
    GpuBufferArena m_vertices;
    GpuBufferArena m_indices;
    std::vector<GpuPrimitive> m_primitives;
    std::vector<u32> m_freePrimitives;
    std::vector<MeshRecord> m_meshes;
    std::vector<u32> m_freeMeshes;
    std::deque<PendingFree> m_pendingFrees; // freed meshes waiting for the GPU
    wgpu::Buffer m_primitiveBuffer;
    u32 m_primitiveCapacity = 0;
    u32 m_tableGeneration = 0;
    u32 m_contentVersion = 0;
    bool m_tableDirty = true;
};

} // namespace vt
