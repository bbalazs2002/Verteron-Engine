#include "gpu/GpuMeshPool.h"

#include <algorithm>
#include <bit>

#include "core/Log.h"

namespace vt {

namespace {
constexpr u64 kInitialVertexBytes = 4ull << 20; // 128k vertices
constexpr u64 kInitialIndexBytes = 4ull << 20;  // 1M indices
} // namespace

GpuMeshPool::GpuMeshPool(GpuResources& resources)
    : m_resources(resources),
      m_vertices(resources, "mesh pool vertices", wgpu::BufferUsage::Vertex | wgpu::BufferUsage::Storage,
                 kInitialVertexBytes),
      m_indices(resources, "mesh pool indices", wgpu::BufferUsage::Index | wgpu::BufferUsage::Storage,
                kInitialIndexBytes) {}

GpuMeshPool::~GpuMeshPool() {
    m_resources.Retire(std::move(m_primitiveBuffer));
}

u32 GpuMeshPool::AcquirePrimitive() {
    if (!m_freePrimitives.empty()) {
        const u32 id = m_freePrimitives.back();
        m_freePrimitives.pop_back();
        return id;
    }
    m_primitives.push_back({});
    return static_cast<u32>(m_primitives.size() - 1);
}

MeshUploadResult GpuMeshPool::AddMesh(const MeshData& mesh) {
    MeshUploadResult result;
    PackedMesh packed;
    if (!PackMesh(mesh, packed, &result.error)) {
        return result;
    }
    if (packed.vertices.empty() || packed.indices.empty()) {
        result.error = mesh.name + ": the mesh is empty";
        return result;
    }
    MeshRecord record;
    record.alive = true;
    record.vertexBytes = packed.vertices.size() * sizeof(PackedVertex);
    record.indexBytes = packed.indices.size() * sizeof(u32);
    // Vertex ranges are aligned to the vertex size so that baseVertex is an integer.
    record.vertexOffset = m_vertices.Allocate(record.vertexBytes, sizeof(PackedVertex));
    record.indexOffset = m_indices.Allocate(record.indexBytes, sizeof(u32));
    m_vertices.Write(record.vertexOffset, packed.vertices.data(), record.vertexBytes);
    m_indices.Write(record.indexOffset, packed.indices.data(), record.indexBytes);

    const i32 baseVertex = static_cast<i32>(record.vertexOffset / sizeof(PackedVertex));
    const u32 firstIndex = static_cast<u32>(record.indexOffset / sizeof(u32));
    for (const PackedPrimitive& primitive : packed.primitives) {
        const u32 id = AcquirePrimitive();
        m_primitives[id] = GpuPrimitive{firstIndex + primitive.firstIndex,
                                        primitive.indexCount,
                                        baseVertex,
                                        1,
                                        {primitive.bounds.center.x, primitive.bounds.center.y, primitive.bounds.center.z},
                                        primitive.bounds.radius};
        record.primitives.push_back(id);
        result.primitives.push_back(id);
        result.materialIndices.push_back(primitive.materialIndex);
    }

    u32 meshId = 0;
    if (!m_freeMeshes.empty()) {
        meshId = m_freeMeshes.back();
        m_freeMeshes.pop_back();
        m_meshes[meshId] = std::move(record);
    } else {
        meshId = static_cast<u32>(m_meshes.size());
        m_meshes.push_back(std::move(record));
    }
    m_tableDirty = true;
    ++m_contentVersion;
    result.ok = true;
    result.mesh = meshId;
    return result;
}

void GpuMeshPool::RemoveMesh(u32 mesh) {
    if (mesh >= m_meshes.size() || !m_meshes[mesh].alive) {
        VT_LOG_WARN("mesh pool: RemoveMesh({}) on an unknown mesh", mesh);
        return;
    }
    MeshRecord record = std::move(m_meshes[mesh]);
    m_meshes[mesh] = MeshRecord{};
    for (const u32 id : record.primitives) {
        m_primitives[id].alive = 0;
        m_primitives[id].indexCount = 0; // a stale reference draws nothing
    }
    m_tableDirty = true;
    ++m_contentVersion;
    // Ranges and ids are reused only after in-flight frames that may still draw them have finished.
    m_pendingFrees.push_back({m_resources.SubmittedSerial(), mesh, std::move(record)});
}

ProceduralMesh GpuMeshPool::AddProceduralMesh(u32 vertexCount, std::span<const u32> indices,
                                              const BoundingSphere& bounds) {
    ProceduralMesh result;
    if (vertexCount == 0 || indices.empty() || indices.size() % 3 != 0) {
        result.error = "a procedural mesh needs vertices and whole triangles";
        return result;
    }
    MeshRecord record;
    record.alive = true;
    const u32 primitive = AcquirePrimitive();
    record.primitives.push_back(primitive);
    u32 meshId = 0;
    if (!m_freeMeshes.empty()) {
        meshId = m_freeMeshes.back();
        m_freeMeshes.pop_back();
        m_meshes[meshId] = std::move(record);
    } else {
        meshId = static_cast<u32>(m_meshes.size());
        m_meshes.push_back(std::move(record));
    }
    return ResizeProceduralMesh(meshId, vertexCount, indices, bounds);
}

ProceduralMesh GpuMeshPool::ResizeProceduralMesh(u32 mesh, u32 vertexCount, std::span<const u32> indices,
                                                 const BoundingSphere& bounds) {
    ProceduralMesh result;
    if (mesh >= m_meshes.size() || !m_meshes[mesh].alive || m_meshes[mesh].primitives.size() != 1) {
        result.error = "not a procedural mesh";
        return result;
    }
    if (vertexCount == 0 || indices.empty() || indices.size() % 3 != 0) {
        result.error = "a procedural mesh needs vertices and whole triangles";
        return result;
    }
    MeshRecord& record = m_meshes[mesh];
    if (record.vertexBytes > 0 || record.indexBytes > 0) {
        MeshRecord old;
        old.vertexOffset = record.vertexOffset;
        old.vertexBytes = record.vertexBytes;
        old.indexOffset = record.indexOffset;
        old.indexBytes = record.indexBytes;
        m_pendingFrees.push_back({m_resources.SubmittedSerial(), mesh, std::move(old), false});
    }
    record.vertexBytes = u64{vertexCount} * sizeof(PackedVertex);
    record.indexBytes = indices.size() * sizeof(u32);
    record.vertexOffset = m_vertices.Allocate(record.vertexBytes, sizeof(PackedVertex));
    record.indexOffset = m_indices.Allocate(record.indexBytes, sizeof(u32));
    m_indices.Write(record.indexOffset, indices.data(), record.indexBytes);
    const u32 primitive = record.primitives.front();
    const u32 firstVertex = static_cast<u32>(record.vertexOffset / sizeof(PackedVertex));
    m_primitives[primitive] = GpuPrimitive{static_cast<u32>(record.indexOffset / sizeof(u32)),
                                           static_cast<u32>(indices.size()),
                                           static_cast<i32>(firstVertex),
                                           1,
                                           {bounds.center.x, bounds.center.y, bounds.center.z},
                                           bounds.radius};
    m_tableDirty = true;
    ++m_contentVersion;
    result.ok = true;
    result.mesh = mesh;
    result.primitive = primitive;
    result.firstVertex = firstVertex;
    return result;
}

void GpuMeshPool::WriteVertices(u32 firstVertex, std::span<const PackedVertex> vertices) {
    if (!vertices.empty()) {
        m_vertices.Write(u64{firstVertex} * sizeof(PackedVertex), vertices.data(), vertices.size_bytes());
        ++m_contentVersion;
    }
}

void GpuMeshPool::SetPrimitiveBounds(u32 primitive, const BoundingSphere& bounds) {
    if (primitive >= m_primitives.size() || m_primitives[primitive].alive == 0) {
        return;
    }
    GpuPrimitive& entry = m_primitives[primitive];
    entry.boundsCenter[0] = bounds.center.x;
    entry.boundsCenter[1] = bounds.center.y;
    entry.boundsCenter[2] = bounds.center.z;
    entry.boundsRadius = bounds.radius;
    m_tableDirty = true;
}

void GpuMeshPool::Flush() {
    const u64 completed = m_resources.CompletedSerial();
    while (!m_pendingFrees.empty() && m_pendingFrees.front().serial <= completed) {
        PendingFree& pending = m_pendingFrees.front();
        m_vertices.Free(pending.record.vertexOffset, pending.record.vertexBytes);
        m_indices.Free(pending.record.indexOffset, pending.record.indexBytes);
        m_freePrimitives.insert(m_freePrimitives.end(), pending.record.primitives.begin(),
                                pending.record.primitives.end());
        if (pending.releaseId) {
            m_freeMeshes.push_back(pending.mesh);
        }
        m_pendingFrees.pop_front();
    }
    if (!m_tableDirty) {
        return;
    }
    const u32 count = std::max<u32>(PrimitiveCount(), 1);
    if (count > m_primitiveCapacity || !m_primitiveBuffer) {
        m_primitiveCapacity = std::max(64u, std::bit_ceil(count));
        m_resources.Retire(std::move(m_primitiveBuffer));
        wgpu::BufferDescriptor descriptor;
        descriptor.label = "mesh pool primitives";
        descriptor.size = u64{m_primitiveCapacity} * sizeof(GpuPrimitive);
        descriptor.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
        m_primitiveBuffer = m_resources.Device().CreateBuffer(&descriptor);
        ++m_tableGeneration;
    }
    if (!m_primitives.empty()) {
        m_resources.Queue().WriteBuffer(m_primitiveBuffer, 0, m_primitives.data(),
                                        m_primitives.size() * sizeof(GpuPrimitive));
    }
    m_tableDirty = false;
}

} // namespace vt
