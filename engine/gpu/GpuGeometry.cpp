#include "gpu/GpuGeometry.h"

#include <algorithm>

#include "core/Log.h"

namespace vt {
namespace {

// Matches `CurveParams` in engine/shaders/geometry/curve_eval.wgsl (32 bytes).
struct CurveParamsGpu {
    u32 degree;
    u32 count;
    u32 samples;
    u32 pad0;
    f32 start;
    f32 end;
    f32 pad1;
    f32 pad2;
};
static_assert(sizeof(CurveParamsGpu) == 32);

// Matches `SurfaceParams` in engine/shaders/geometry/surface_eval.wgsl (48 bytes).
struct SurfaceParamsGpu {
    u32 degree[2];
    u32 count[2];
    u32 resolution[2];
    u32 knotOffsetV;
    u32 firstVertex;
    f32 start[2];
    f32 end[2];
};
static_assert(sizeof(SurfaceParamsGpu) == 48);

std::vector<f32> ToFloats(const std::vector<f64>& values) {
    std::vector<f32> result(values.size());
    std::transform(values.begin(), values.end(), result.begin(), [](f64 v) { return static_cast<f32>(v); });
    return result;
}

std::vector<glm::vec4> ToFloats(const std::vector<glm::dvec4>& values) {
    std::vector<glm::vec4> result(values.size());
    std::transform(values.begin(), values.end(), result.begin(), [](const glm::dvec4& v) { return glm::vec4(v); });
    return result;
}

// Two triangles per grid cell, counter-clockwise seen from the normal side (normal = cross(dv, du)).
std::vector<u32> GridIndices(glm::uvec2 resolution) {
    std::vector<u32> indices;
    indices.reserve(static_cast<usize>(resolution.x - 1) * (resolution.y - 1) * 6);
    for (u32 j = 0; j + 1 < resolution.y; ++j) {
        for (u32 i = 0; i + 1 < resolution.x; ++i) {
            const u32 a = j * resolution.x + i;
            const u32 b = a + 1;
            const u32 c = a + resolution.x;
            const u32 d = c + 1;
            indices.insert(indices.end(), {a, c, b, b, c, d});
        }
    }
    return indices;
}

BoundingSphere SurfaceBounds(const SurfaceData& data) {
    const ControlBounds bounds = ComputeControlBounds(data.points);
    BoundingSphere sphere;
    sphere.center = glm::vec3(bounds.center);
    sphere.radius = static_cast<f32>(bounds.radius) * 1.0001f + 1e-5f; // f32 rounding
    return sphere;
}

} // namespace

struct GpuGeometry::PendingReadback {
    wgpu::Buffer buffer;
    u64 bytes = 0;
    SurfaceReadback done;
};

GpuGeometry::GpuGeometry(GpuResources& resources, ShaderCompiler& shaders, GpuMeshPool& meshes)
    : m_resources(resources), m_meshes(meshes) {
    const wgpu::Device& device = m_resources.Device();
    wgpu::BindGroupLayoutEntry entries[4];
    entries[0].binding = 0;
    entries[0].visibility = wgpu::ShaderStage::Compute;
    entries[0].buffer.type = wgpu::BufferBindingType::Uniform;
    for (u32 i = 1; i <= 2; ++i) {
        entries[i].binding = i;
        entries[i].visibility = wgpu::ShaderStage::Compute;
        entries[i].buffer.type = wgpu::BufferBindingType::ReadOnlyStorage;
    }
    entries[3].binding = 3;
    entries[3].visibility = wgpu::ShaderStage::Compute;
    entries[3].buffer.type = wgpu::BufferBindingType::Storage;
    wgpu::BindGroupLayoutDescriptor layout;
    layout.label = "geometry evaluation";
    layout.entryCount = 4;
    layout.entries = entries;
    m_layout = device.CreateBindGroupLayout(&layout);
    wgpu::PipelineLayoutDescriptor pipelineLayout;
    pipelineLayout.bindGroupLayoutCount = 1;
    pipelineLayout.bindGroupLayouts = &m_layout;
    const wgpu::PipelineLayout sharedLayout = device.CreatePipelineLayout(&pipelineLayout);

    if (const wgpu::ShaderModule module = shaders.Compile("engine/geometry/curve_eval.wgsl")) {
        wgpu::ComputePipelineDescriptor pipeline;
        pipeline.label = "curve sampling";
        pipeline.layout = sharedLayout;
        pipeline.compute.module = module;
        pipeline.compute.entryPoint = "sample_curve";
        m_curvePipeline = device.CreateComputePipeline(&pipeline);
    }
    if (const wgpu::ShaderModule module = shaders.Compile("engine/geometry/surface_eval.wgsl")) {
        wgpu::ComputePipelineDescriptor pipeline;
        pipeline.label = "surface evaluation";
        pipeline.layout = sharedLayout;
        pipeline.compute.module = module;
        pipeline.compute.entryPoint = "evaluate_surface";
        m_surfacePipeline = device.CreateComputePipeline(&pipeline);
    }
}

GpuGeometry::~GpuGeometry() {
    for (auto& [id, entry] : m_curves) {
        ReleaseCurve(entry);
    }
    for (auto& [id, entry] : m_surfaces) {
        ReleaseSurface(entry);
    }
    for (const std::shared_ptr<PendingReadback>& pending : m_readbacks) {
        m_resources.Retire(std::move(pending->buffer));
    }
}

wgpu::Buffer GpuGeometry::CreateBuffer(const char* label, u64 size, wgpu::BufferUsage usage, const void* data) {
    wgpu::BufferDescriptor descriptor;
    descriptor.label = label;
    descriptor.size = (std::max<u64>(size, 16) + 3) & ~u64{3};
    descriptor.usage = usage | wgpu::BufferUsage::CopyDst;
    wgpu::Buffer buffer = m_resources.Device().CreateBuffer(&descriptor);
    if (data != nullptr && size > 0) {
        m_resources.Queue().WriteBuffer(buffer, 0, data, size);
    }
    return buffer;
}

void GpuGeometry::ReleaseCurve(CurveEntry& entry) {
    entry.group = nullptr;
    m_resources.Retire(std::move(entry.params));
    m_resources.Retire(std::move(entry.knots));
    m_resources.Retire(std::move(entry.points));
    m_resources.Retire(std::move(entry.samples));
}

void GpuGeometry::ReleaseSurface(SurfaceEntry& entry) {
    entry.group = nullptr;
    m_resources.Retire(std::move(entry.params));
    m_resources.Retire(std::move(entry.knots));
    m_resources.Retire(std::move(entry.points));
    if (entry.resolution.x != 0) { // the mesh exists
        m_meshes.RemoveMesh(entry.mesh);
        entry.resolution = {0, 0};
    }
}

namespace {

// What the GPU evaluation (shaders/geometry/nurbs.wgsl) can take: degree <= NURBS_MAX_DEGREE (15), more control
// points than the degree, a full knot vector. Anything else would index past the shader's basis arrays.
constexpr u32 kGpuMaxNurbsDegree = 15;
bool GpuEvaluable(u32 degree, usize points, usize knots) {
    return degree <= kGpuMaxNurbsDegree && points > degree && knots == points + degree + 1;
}

} // namespace

void GpuGeometry::UploadCurve(CurveEntry& entry, const CurveAsset& asset) {
    ReleaseCurve(entry);
    const NurbsCurve& nurbs = asset.nurbs;
    if (!GpuEvaluable(nurbs.degree, nurbs.points.size(), nurbs.knots.size())) {
        VT_LOG_ERROR("geometry: {}: degree {} with {} control points and {} knots cannot be evaluated on the GPU "
                     "(degree at most {}, more points than the degree)",
                     asset.name, nurbs.degree, nurbs.points.size(), nurbs.knots.size(), kGpuMaxNurbsDegree);
        return;
    }
    const std::vector<f32> knots = ToFloats(nurbs.knots);
    const std::vector<glm::vec4> points = ToFloats(nurbs.points);
    const CurveParamsGpu params{nurbs.degree, static_cast<u32>(points.size()), asset.data.samples, 0,
                                static_cast<f32>(nurbs.start), static_cast<f32>(nurbs.end), 0.0f, 0.0f};
    entry.params = CreateBuffer("curve params", sizeof(params), wgpu::BufferUsage::Uniform, &params);
    entry.knots = CreateBuffer("curve knots", knots.size() * sizeof(f32), wgpu::BufferUsage::Storage, knots.data());
    entry.points = CreateBuffer("curve points", points.size() * sizeof(glm::vec4), wgpu::BufferUsage::Storage, points.data());
    entry.sampleCount = asset.data.samples;
    entry.samples = CreateBuffer("curve samples", u64{entry.sampleCount} * sizeof(glm::vec4), wgpu::BufferUsage::Storage, nullptr);
    entry.generation = m_nextGeneration++;
    const wgpu::BindGroupEntry groupEntries[] = {{.binding = 0, .buffer = entry.params},
                                                 {.binding = 1, .buffer = entry.knots},
                                                 {.binding = 2, .buffer = entry.points},
                                                 {.binding = 3, .buffer = entry.samples}};
    wgpu::BindGroupDescriptor group;
    group.label = "curve sampling";
    group.layout = m_layout;
    group.entryCount = 4;
    group.entries = groupEntries;
    entry.group = m_resources.Device().CreateBindGroup(&group);
    entry.version = asset.version;
    entry.pending = true;
}

void GpuGeometry::UploadSurface(SurfaceEntry& entry, const SurfaceAsset& asset) {
    const NurbsSurface& nurbs = asset.nurbs;
    const glm::uvec2 counts = nurbs.size;
    if (!GpuEvaluable(nurbs.degree.x, counts.x, nurbs.knotsU.size()) ||
        !GpuEvaluable(nurbs.degree.y, counts.y, nurbs.knotsV.size()) ||
        nurbs.points.size() != usize{counts.x} * counts.y) {
        VT_LOG_ERROR("geometry: {}: degree {}x{} with {}x{} control points cannot be evaluated on the GPU", asset.name,
                     nurbs.degree.x, nurbs.degree.y, counts.x, counts.y);
        return;
    }
    const glm::uvec2 resolution = asset.data.resolution;
    const BoundingSphere bounds = SurfaceBounds(asset.data);
    if (entry.resolution != resolution) {
        const std::vector<u32> indices = GridIndices(resolution);
        const u32 vertexCount = resolution.x * resolution.y;
        const ProceduralMesh mesh = entry.resolution.x == 0
                                        ? m_meshes.AddProceduralMesh(vertexCount, indices, bounds)
                                        : m_meshes.ResizeProceduralMesh(entry.mesh, vertexCount, indices, bounds);
        if (!mesh.ok) {
            VT_LOG_ERROR("geometry: {}: {}", asset.name, mesh.error);
            return;
        }
        entry.mesh = mesh.mesh;
        entry.primitive = mesh.primitive;
        entry.firstVertex = mesh.firstVertex;
        entry.resolution = resolution;
    } else {
        m_meshes.SetPrimitiveBounds(entry.primitive, bounds);
    }
    entry.group = nullptr;
    m_resources.Retire(std::move(entry.params));
    m_resources.Retire(std::move(entry.knots));
    m_resources.Retire(std::move(entry.points));
    std::vector<f32> knots = ToFloats(nurbs.knotsU);
    const std::vector<f32> knotsV = ToFloats(nurbs.knotsV);
    const u32 offsetV = static_cast<u32>(knots.size());
    knots.insert(knots.end(), knotsV.begin(), knotsV.end());
    const std::vector<glm::vec4> points = ToFloats(nurbs.points);
    const SurfaceParamsGpu params{{nurbs.degree.x, nurbs.degree.y},
                                  {nurbs.size.x, nurbs.size.y},
                                  {resolution.x, resolution.y},
                                  offsetV,
                                  entry.firstVertex,
                                  {static_cast<f32>(nurbs.start.x), static_cast<f32>(nurbs.start.y)},
                                  {static_cast<f32>(nurbs.end.x), static_cast<f32>(nurbs.end.y)}};
    entry.params = CreateBuffer("surface params", sizeof(params), wgpu::BufferUsage::Uniform, &params);
    entry.knots = CreateBuffer("surface knots", knots.size() * sizeof(f32), wgpu::BufferUsage::Storage, knots.data());
    entry.points = CreateBuffer("surface points", points.size() * sizeof(glm::vec4), wgpu::BufferUsage::Storage, points.data());
    entry.groupPoolGeneration = ~0u; // bound to the vertex buffer in Evaluate
    entry.version = asset.version;
    entry.pending = true;
}

void GpuGeometry::Sync(const GeometryLibrary& library) {
    if (library.Revision() == m_syncedRevision) {
        return;
    }
    m_syncedRevision = library.Revision();
    const std::vector<u32> curveIds = library.CurveIds();
    for (auto it = m_curves.begin(); it != m_curves.end();) {
        if (!library.Curve(it->first)) {
            ReleaseCurve(it->second);
            it = m_curves.erase(it);
        } else {
            ++it;
        }
    }
    for (const u32 id : curveIds) {
        const CurveAsset& asset = *library.Curve(id);
        CurveEntry& entry = m_curves[id];
        if (entry.version != asset.version) {
            UploadCurve(entry, asset);
        }
    }
    for (auto it = m_surfaces.begin(); it != m_surfaces.end();) {
        if (!library.Surface(it->first)) {
            ReleaseSurface(it->second);
            it = m_surfaces.erase(it);
        } else {
            ++it;
        }
    }
    for (const u32 id : library.SurfaceIds()) {
        const SurfaceAsset& asset = *library.Surface(id);
        SurfaceEntry& entry = m_surfaces[id];
        if (entry.version != asset.version) {
            UploadSurface(entry, asset);
        }
    }
}

bool GpuGeometry::HasPendingWork() const {
    return std::any_of(m_curves.begin(), m_curves.end(), [](const auto& e) { return e.second.pending; }) ||
           std::any_of(m_surfaces.begin(), m_surfaces.end(), [](const auto& e) { return e.second.pending; });
}

void GpuGeometry::Evaluate(const wgpu::ComputePassEncoder& pass) {
    if (!IsValid()) {
        return;
    }
    bool curveSet = false;
    for (auto& [id, entry] : m_curves) {
        if (!entry.pending || !entry.group) {
            continue;
        }
        if (!curveSet) {
            pass.SetPipeline(m_curvePipeline);
            curveSet = true;
        }
        pass.SetBindGroup(0, entry.group);
        pass.DispatchWorkgroups((entry.sampleCount + 63) / 64);
        entry.pending = false;
    }
    bool surfaceSet = false;
    for (auto& [id, entry] : m_surfaces) {
        if (!entry.pending || !entry.params) {
            continue;
        }
        if (!entry.group || entry.groupPoolGeneration != m_meshes.Generation()) {
            const wgpu::BindGroupEntry groupEntries[] = {{.binding = 0, .buffer = entry.params},
                                                         {.binding = 1, .buffer = entry.knots},
                                                         {.binding = 2, .buffer = entry.points},
                                                         {.binding = 3, .buffer = m_meshes.Vertices()}};
            wgpu::BindGroupDescriptor group;
            group.label = "surface evaluation";
            group.layout = m_layout;
            group.entryCount = 4;
            group.entries = groupEntries;
            entry.group = m_resources.Device().CreateBindGroup(&group);
            entry.groupPoolGeneration = m_meshes.Generation();
        }
        if (!surfaceSet) {
            pass.SetPipeline(m_surfacePipeline);
            surfaceSet = true;
        }
        pass.SetBindGroup(0, entry.group);
        pass.DispatchWorkgroups((entry.resolution.x + 7) / 8, (entry.resolution.y + 7) / 8);
        entry.pending = false;
    }
}

std::optional<GpuGeometry::CurveSamples> GpuGeometry::Curve(u32 curve) const {
    const auto it = m_curves.find(curve);
    if (it == m_curves.end() || !it->second.samples) {
        return std::nullopt;
    }
    return CurveSamples{it->second.samples, it->second.sampleCount, it->second.generation};
}

std::optional<u32> GpuGeometry::SurfacePrimitive(u32 surface) const {
    const auto it = m_surfaces.find(surface);
    if (it == m_surfaces.end() || it->second.resolution.x == 0) {
        return std::nullopt;
    }
    return it->second.primitive;
}

void GpuGeometry::ReadbackSurface(const wgpu::CommandEncoder& encoder, u32 surface, SurfaceReadback done) {
    const auto it = m_surfaces.find(surface);
    if (it == m_surfaces.end() || it->second.resolution.x == 0) {
        done({});
        return;
    }
    const SurfaceEntry& entry = it->second;
    auto pending = std::make_shared<PendingReadback>();
    pending->bytes = u64{entry.resolution.x} * entry.resolution.y * sizeof(PackedVertex);
    pending->done = std::move(done);
    wgpu::BufferDescriptor descriptor;
    descriptor.label = "surface readback";
    descriptor.size = pending->bytes;
    descriptor.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
    pending->buffer = m_resources.Device().CreateBuffer(&descriptor);
    encoder.CopyBufferToBuffer(m_meshes.Vertices(), u64{entry.firstVertex} * sizeof(PackedVertex), pending->buffer, 0,
                               pending->bytes);
    m_readbacks.push_back(std::move(pending));
}

void GpuGeometry::BeginReadbacks() {
    for (std::shared_ptr<PendingReadback>& pending : m_readbacks) {
        pending->buffer.MapAsync(
            wgpu::MapMode::Read, 0, pending->bytes, wgpu::CallbackMode::AllowSpontaneous,
            [pending](wgpu::MapAsyncStatus status, wgpu::StringView) {
                if (status != wgpu::MapAsyncStatus::Success) {
                    return;
                }
                const auto* data = static_cast<const PackedVertex*>(pending->buffer.GetConstMappedRange(0, pending->bytes));
                std::vector<PackedVertex> vertices;
                if (data != nullptr) {
                    vertices.assign(data, data + pending->bytes / sizeof(PackedVertex));
                }
                pending->buffer.Unmap();
                pending->buffer.Destroy();
                pending->buffer = nullptr;
                pending->done(std::move(vertices));
            });
    }
    m_readbacks.clear();
}

std::optional<SweepHandle> GpuGeometry::UploadSweep(std::optional<SweepHandle> previous, const SweepMesh& mesh) {
    const u32 vertexCount = static_cast<u32>(mesh.vertices.size());
    const ProceduralMesh slot = previous ? m_meshes.ResizeProceduralMesh(previous->mesh, vertexCount, mesh.indices, mesh.bounds)
                                         : m_meshes.AddProceduralMesh(vertexCount, mesh.indices, mesh.bounds);
    if (!slot.ok) {
        VT_LOG_ERROR("curve sweep: {}", slot.error);
        return std::nullopt;
    }
    m_meshes.WriteVertices(slot.firstVertex, mesh.vertices);
    return SweepHandle{slot.mesh, slot.primitive};
}

void GpuGeometry::ReleaseSweep(SweepHandle handle) {
    m_meshes.RemoveMesh(handle.mesh);
}

} // namespace vt
