#pragma once

// The curves and surfaces of a scene (docs/CurvesAndSurfaces.md 4.2), CPU side: authored data plus the
// evaluation forms game logic needs (NURBS, arc length table). Ids start at 1 (0 means "no curve" in a
// component) and stay valid until the entry is removed (ids are not reused until Clear()). Every change
// bumps the entry's version, which the GPU mirror (GpuGeometry) compares to know what to upload and
// evaluate again.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "geometry/curves/ArcLength.h"
#include "geometry/curves/CurveTypes.h"
#include "geometry/curves/Nurbs.h"

namespace vt {

struct CurveAsset {
    std::string name;
    CurveData data;
    NurbsCurve nurbs;
    ArcLengthTable arcLength;
    u32 version = 0;
};

struct SurfaceAsset {
    std::string name;
    SurfaceData data;
    NurbsSurface nurbs;
    u32 version = 0;
};

class GeometryLibrary {
public:
    // The data must be valid (ValidateCurve / ValidateSurface); invalid data is refused (returns 0 / false).
    u32 AddCurve(std::string name, CurveData data);
    bool UpdateCurve(u32 id, CurveData data);
    void RemoveCurve(u32 id);
    const CurveAsset* Curve(u32 id) const;
    std::optional<u32> FindCurve(std::string_view name) const;

    u32 AddSurface(std::string name, SurfaceData data);
    bool UpdateSurface(u32 id, SurfaceData data);
    void RemoveSurface(u32 id);
    const SurfaceAsset* Surface(u32 id) const;
    std::optional<u32> FindSurface(std::string_view name) const;

    // Ids of the live entries, in increasing order.
    std::vector<u32> CurveIds() const;
    std::vector<u32> SurfaceIds() const;

    // Changes on every add, update and remove.
    u64 Revision() const { return m_revision; }
    void Clear();

private:
    template <typename Entry>
    static Entry* Slot(std::vector<std::optional<Entry>>& list, u32 id) {
        return id >= 1 && id <= list.size() && list[id - 1] ? &*list[id - 1] : nullptr;
    }
    template <typename Entry>
    static const Entry* Slot(const std::vector<std::optional<Entry>>& list, u32 id) {
        return id >= 1 && id <= list.size() && list[id - 1] ? &*list[id - 1] : nullptr;
    }

    std::vector<std::optional<CurveAsset>> m_curves;     // id - 1
    std::vector<std::optional<SurfaceAsset>> m_surfaces; // id - 1
    u32 m_nextVersion = 1;
    u64 m_revision = 0;
};

} // namespace vt
