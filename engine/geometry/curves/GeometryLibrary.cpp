#include "geometry/curves/GeometryLibrary.h"

#include "core/Log.h"

namespace vt {
namespace {

void Build(CurveAsset& asset) {
    asset.nurbs = BuildNurbsCurve(asset.data);
    asset.arcLength = ArcLengthTable(asset.nurbs);
}

void Build(SurfaceAsset& asset) {
    asset.nurbs = BuildNurbsSurface(asset.data);
}

template <typename Entry>
u32 Insert(std::vector<std::optional<Entry>>& list, Entry entry) {
    // Ids are not reused until Clear(), so a stale id never names a different asset.
    list.push_back(std::move(entry));
    return static_cast<u32>(list.size());
}

} // namespace

u32 GeometryLibrary::AddCurve(std::string name, CurveData data) {
    std::string error;
    if (!ValidateCurve(data, error)) {
        VT_LOG_ERROR("geometry: {}: {}", name, error);
        return 0;
    }
    CurveAsset asset{std::move(name), std::move(data), {}, {}, m_nextVersion++};
    Build(asset);
    ++m_revision;
    return Insert(m_curves, std::move(asset));
}

bool GeometryLibrary::UpdateCurve(u32 id, CurveData data) {
    CurveAsset* asset = Slot(m_curves, id);
    std::string error;
    if (asset == nullptr || !ValidateCurve(data, error)) {
        if (asset != nullptr) {
            VT_LOG_ERROR("geometry: {}: {}", asset->name, error);
        }
        return false;
    }
    asset->data = std::move(data);
    asset->version = m_nextVersion++;
    Build(*asset);
    ++m_revision;
    return true;
}

void GeometryLibrary::RemoveCurve(u32 id) {
    if (Slot(m_curves, id) != nullptr) {
        m_curves[id - 1].reset();
        ++m_revision;
    }
}

const CurveAsset* GeometryLibrary::Curve(u32 id) const {
    return Slot(m_curves, id);
}

std::optional<u32> GeometryLibrary::FindCurve(std::string_view name) const {
    for (usize i = 0; i < m_curves.size(); ++i) {
        if (m_curves[i] && m_curves[i]->name == name) {
            return static_cast<u32>(i + 1);
        }
    }
    return std::nullopt;
}

u32 GeometryLibrary::AddSurface(std::string name, SurfaceData data) {
    std::string error;
    if (!ValidateSurface(data, error)) {
        VT_LOG_ERROR("geometry: {}: {}", name, error);
        return 0;
    }
    SurfaceAsset asset{std::move(name), std::move(data), {}, m_nextVersion++};
    Build(asset);
    ++m_revision;
    return Insert(m_surfaces, std::move(asset));
}

bool GeometryLibrary::UpdateSurface(u32 id, SurfaceData data) {
    SurfaceAsset* asset = Slot(m_surfaces, id);
    std::string error;
    if (asset == nullptr || !ValidateSurface(data, error)) {
        if (asset != nullptr) {
            VT_LOG_ERROR("geometry: {}: {}", asset->name, error);
        }
        return false;
    }
    asset->data = std::move(data);
    asset->version = m_nextVersion++;
    Build(*asset);
    ++m_revision;
    return true;
}

void GeometryLibrary::RemoveSurface(u32 id) {
    if (Slot(m_surfaces, id) != nullptr) {
        m_surfaces[id - 1].reset();
        ++m_revision;
    }
}

const SurfaceAsset* GeometryLibrary::Surface(u32 id) const {
    return Slot(m_surfaces, id);
}

std::optional<u32> GeometryLibrary::FindSurface(std::string_view name) const {
    for (usize i = 0; i < m_surfaces.size(); ++i) {
        if (m_surfaces[i] && m_surfaces[i]->name == name) {
            return static_cast<u32>(i + 1);
        }
    }
    return std::nullopt;
}

std::vector<u32> GeometryLibrary::CurveIds() const {
    std::vector<u32> ids;
    for (usize i = 0; i < m_curves.size(); ++i) {
        if (m_curves[i]) {
            ids.push_back(static_cast<u32>(i + 1));
        }
    }
    return ids;
}

std::vector<u32> GeometryLibrary::SurfaceIds() const {
    std::vector<u32> ids;
    for (usize i = 0; i < m_surfaces.size(); ++i) {
        if (m_surfaces[i]) {
            ids.push_back(static_cast<u32>(i + 1));
        }
    }
    return ids;
}

void GeometryLibrary::Clear() {
    m_curves.clear();
    m_surfaces.clear();
    ++m_revision;
}

} // namespace vt
