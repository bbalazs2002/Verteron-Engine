#include "geometry/curves/CurveEditing.h"

#include <algorithm>
#include <cmath>
#include <type_traits>

#include "core/Format.h"
#include "geometry/curves/Interpolation.h"

namespace vt {
namespace {

// Runs `edit` on a copy and commits it only if the result is valid.
template <typename Shape, typename Edit>
bool Transact(Shape& shape, std::string& error, Edit&& edit) {
    Shape copy = shape;
    if (!edit(copy)) {
        return false;
    }
    if constexpr (std::is_same_v<Shape, CurveData>) {
        if (!ValidateCurve(copy, error)) {
            return false;
        }
    } else {
        if (!ValidateSurface(copy, error)) {
            return false;
        }
    }
    shape = std::move(copy);
    return true;
}

bool CheckIndices(std::span<const u32> indices, usize count, std::string& error) {
    for (const u32 index : indices) {
        if (index >= count) {
            error = Format("point {} does not exist", index);
            return false;
        }
    }
    return true;
}

} // namespace

const char* CurvePresetName(CurvePreset preset) {
    switch (preset) {
    case CurvePreset::Bezier: return "Bezier";
    case CurvePreset::BSpline: return "B-spline";
    case CurvePreset::Circle: return "Circle";
    case CurvePreset::Polyline: return "Polyline";
    }
    return "Curve";
}

const char* SurfacePresetName(SurfacePreset preset) {
    switch (preset) {
    case SurfacePreset::BezierPatch: return "Bezier patch";
    case SurfacePreset::BSplinePatch: return "B-spline patch";
    case SurfacePreset::Hill: return "Hill";
    }
    return "Surface";
}

CurveData MakeCurvePreset(CurvePreset preset) {
    CurveData curve;
    switch (preset) {
    case CurvePreset::Bezier:
        curve.kind = CurveKind::Bezier;
        curve.points = {{-2, 0, 0, 1}, {-1, 0, -2, 1}, {1, 0, 2, 1}, {2, 0, 0, 1}};
        break;
    case CurvePreset::BSpline:
        curve.kind = CurveKind::BSpline;
        curve.degree = 3;
        curve.points = {{-3, 0, 0, 1}, {-2, 0, -1.5, 1}, {-0.5, 0, 1.5, 1}, {0.5, 0, -1.5, 1}, {2, 0, 1.5, 1}, {3, 0, 0, 1}};
        break;
    case CurvePreset::Circle: {
        // The exact rational quadratic circle of radius 2: nine points, the corners weighted 1/sqrt(2),
        // double interior knots (an open curve whose ends meet).
        curve.kind = CurveKind::BSpline;
        curve.degree = 2;
        const f64 w = std::sqrt(0.5);
        const f64 r = 2.0;
        curve.points = {{r, 0, 0, 1},   {r, 0, r, w},   {0, 0, r, 1},   {-r, 0, r, w}, {-r, 0, 0, 1},
                        {-r, 0, -r, w}, {0, 0, -r, 1},  {r, 0, -r, w},  {r, 0, 0, 1}};
        curve.knots = {0, 0, 0, 0.25, 0.25, 0.5, 0.5, 0.75, 0.75, 1, 1, 1};
        break;
    }
    case CurvePreset::Polyline:
        curve.kind = CurveKind::Polyline;
        curve.degree = 1;
        curve.points = {{-2, 0, -1, 1}, {-0.7, 0, 1, 1}, {0.7, 0, -1, 1}, {2, 0, 1, 1}};
        break;
    }
    return curve;
}

SurfaceData MakeSurfacePreset(SurfacePreset preset) {
    SurfaceData surface;
    const glm::uvec2 size = preset == SurfacePreset::BezierPatch ? glm::uvec2(4, 4) : glm::uvec2(6, 6);
    surface.kind = preset == SurfacePreset::BezierPatch ? SurfaceKind::Bezier : SurfaceKind::BSpline;
    surface.size = size;
    surface.degree = preset == SurfacePreset::BezierPatch ? glm::uvec2(3, 3) : glm::uvec2(3, 3);
    const f64 extent = 4.0;
    for (u32 j = 0; j < size.y; ++j) {
        for (u32 i = 0; i < size.x; ++i) {
            const f64 fu = static_cast<f64>(i) / (size.x - 1);
            const f64 fv = static_cast<f64>(j) / (size.y - 1);
            const f64 x = (fu - 0.5) * extent;
            const f64 z = (fv - 0.5) * extent;
            f64 y = 0.0;
            if (preset == SurfacePreset::Hill) {
                y = 2.0 * std::exp(-(x * x + z * z) / 1.5);
            } else if (preset == SurfacePreset::BezierPatch) {
                y = 0.6 * std::sin(fu * 3.14159265358979) * std::cos(fv * 3.14159265358979);
            }
            surface.points.emplace_back(x, y, z, 1.0);
        }
    }
    return surface;
}

std::vector<glm::dvec3> EditablePoints(const CurveData& curve) {
    if (curve.interpolated) {
        return curve.interpolated->points;
    }
    std::vector<glm::dvec3> points;
    points.reserve(curve.points.size());
    for (const glm::dvec4& p : curve.points) {
        points.emplace_back(p);
    }
    return points;
}

std::vector<glm::dvec3> EditablePoints(const SurfaceData& surface) {
    if (surface.interpolated) {
        return surface.interpolated->points;
    }
    std::vector<glm::dvec3> points;
    points.reserve(surface.points.size());
    for (const glm::dvec4& p : surface.points) {
        points.emplace_back(p);
    }
    return points;
}

bool MovePoints(CurveData& curve, std::span<const u32> indices, const glm::dvec3& delta, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (!CheckIndices(indices, c.interpolated ? c.interpolated->points.size() : c.points.size(), error)) {
            return false;
        }
        if (c.interpolated) {
            for (const u32 i : indices) {
                c.interpolated->points[i] += delta;
            }
            return Reinterpolate(c, error);
        }
        for (const u32 i : indices) {
            c.points[i] += glm::dvec4(delta, 0.0);
        }
        return true;
    });
}

bool MovePoints(SurfaceData& surface, std::span<const u32> indices, const glm::dvec3& delta, std::string& error) {
    return Transact(surface, error, [&](SurfaceData& s) {
        if (!CheckIndices(indices, s.interpolated ? s.interpolated->points.size() : s.points.size(), error)) {
            return false;
        }
        if (s.interpolated) {
            for (const u32 i : indices) {
                s.interpolated->points[i] += delta;
            }
            return Reinterpolate(s, error);
        }
        for (const u32 i : indices) {
            s.points[i] += glm::dvec4(delta, 0.0);
        }
        return true;
    });
}

bool InsertPoint(CurveData& curve, u32 index, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        std::vector<glm::dvec3> points = EditablePoints(c);
        const u32 n = static_cast<u32>(points.size());
        if (index >= n) {
            error = Format("point {} does not exist", index);
            return false;
        }
        glm::dvec3 inserted;
        if (index + 1 < n) {
            inserted = 0.5 * (points[index] + points[index + 1]);
        } else if (c.closed) {
            inserted = 0.5 * (points[index] + points[0]);
        } else {
            inserted = points[index] + 0.5 * (points[index] - points[index - 1]); // continue the last segment
        }
        points.insert(points.begin() + index + 1, inserted);
        c.knots.clear();
        if (c.interpolated) {
            c.interpolated->points = std::move(points);
            return Reinterpolate(c, error);
        }
        const f64 weight = c.points[index].w;
        c.points.insert(c.points.begin() + index + 1, glm::dvec4(inserted, weight));
        return true;
    });
}

bool DeletePoint(CurveData& curve, u32 index, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        std::vector<glm::dvec3> points = EditablePoints(c);
        if (index >= points.size()) {
            error = Format("point {} does not exist", index);
            return false;
        }
        c.knots.clear();
        if (c.interpolated) {
            points.erase(points.begin() + index);
            c.interpolated->points = std::move(points);
            return Reinterpolate(c, error);
        }
        c.points.erase(c.points.begin() + index);
        return true;
    });
}

bool SetWeight(CurveData& curve, u32 index, f64 weight, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (c.interpolated) {
            error = "an interpolated curve has no editable weights (bake it first)";
            return false;
        }
        if (index >= c.points.size()) {
            error = Format("point {} does not exist", index);
            return false;
        }
        c.points[index].w = weight;
        return true;
    });
}

bool SetWeight(SurfaceData& surface, u32 index, f64 weight, std::string& error) {
    return Transact(surface, error, [&](SurfaceData& s) {
        if (s.interpolated) {
            error = "an interpolated surface has no editable weights (bake it first)";
            return false;
        }
        if (index >= s.points.size()) {
            error = Format("point {} does not exist", index);
            return false;
        }
        s.points[index].w = weight;
        return true;
    });
}

bool SetDegree(CurveData& curve, u32 degree, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (c.kind != CurveKind::BSpline) {
            error = "only a B-spline has a free degree";
            return false;
        }
        c.degree = degree;
        c.knots.clear();
        return !c.interpolated || Reinterpolate(c, error);
    });
}

bool SetDegree(SurfaceData& surface, glm::uvec2 degree, std::string& error) {
    return Transact(surface, error, [&](SurfaceData& s) {
        if (s.kind != SurfaceKind::BSpline) {
            error = "only a B-spline surface has a free degree";
            return false;
        }
        s.degree = degree;
        s.knotsU.clear();
        s.knotsV.clear();
        return !s.interpolated || Reinterpolate(s, error);
    });
}

bool SetClosed(CurveData& curve, bool closed, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (c.kind == CurveKind::Bezier) {
            error = "a Bezier curve cannot be closed";
            return false;
        }
        c.closed = closed;
        c.knots.clear();
        return !c.interpolated || Reinterpolate(c, error);
    });
}

bool MakeUniformKnots(CurveData& curve, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (c.interpolated) {
            error = "an interpolated curve computes its own knots";
            return false;
        }
        c.knots.clear();
        return true;
    });
}

bool MakeInterpolating(CurveData& curve, Parametrization method, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (c.interpolated) {
            error = "the curve is already interpolated";
            return false;
        }
        const std::vector<glm::dvec3> points = EditablePoints(c);
        const u32 degree = c.kind == CurveKind::BSpline
                               ? std::min<u32>(c.degree, static_cast<u32>(points.size()) - 1)
                               : std::min<u32>(3, static_cast<u32>(points.size()) - 1);
        CurveData result;
        result.samples = c.samples;
        if (!InterpolateCurve(points, degree, method, c.closed, result, error)) {
            return false;
        }
        c = std::move(result);
        return true;
    });
}

bool MakeInterpolating(SurfaceData& surface, Parametrization method, std::string& error) {
    return Transact(surface, error, [&](SurfaceData& s) {
        if (s.interpolated) {
            error = "the surface is already interpolated";
            return false;
        }
        const std::vector<glm::dvec3> points = EditablePoints(s);
        SurfaceData result;
        result.resolution = s.resolution;
        if (!InterpolateSurface(points, s.size, s.kind, s.degree, s.closed, method, result, error)) {
            return false;
        }
        s = std::move(result);
        return true;
    });
}

bool BakeControlPoints(CurveData& curve, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (!c.interpolated) {
            error = "the curve is not interpolated";
            return false;
        }
        c.interpolated.reset();
        return true;
    });
}

bool BakeControlPoints(SurfaceData& surface, std::string& error) {
    return Transact(surface, error, [&](SurfaceData& s) {
        if (!s.interpolated) {
            error = "the surface is not interpolated";
            return false;
        }
        s.interpolated.reset();
        return true;
    });
}

bool SetParametrization(CurveData& curve, Parametrization method, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (!c.interpolated) {
            error = "the curve is not interpolated";
            return false;
        }
        c.interpolated->parametrization = method;
        return Reinterpolate(c, error);
    });
}

} // namespace vt
