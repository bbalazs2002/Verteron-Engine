#include "geometry/curves/CurveEditing.h"

#include <algorithm>
#include <cmath>
#include <type_traits>

#include "core/Format.h"
#include "geometry/curves/Interpolation.h"
#include "geometry/curves/Nurbs.h"
#include "geometry/curves/ArcLength.h"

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
        // The exact rational quadratic circle of radius 2 as a closed curve: eight points (the square's
        // corners weighted 1/sqrt(2), the points on the circle between them) and double breakpoints, so
        // each quarter is one rational Bezier arc. The curve starts at (r, 0, 0).
        curve.kind = CurveKind::BSpline;
        curve.degree = 2;
        curve.closed = true;
        const f64 w = std::sqrt(0.5);
        const f64 r = 2.0;
        curve.points = {{r, 0, -r, w}, {r, 0, 0, 1},  {r, 0, r, w},   {0, 0, r, 1},
                        {-r, 0, r, w}, {-r, 0, 0, 1}, {-r, 0, -r, w}, {0, 0, -r, 1}};
        curve.knots = {0, 0, 0.25, 0.25, 0.5, 0.5, 0.75, 0.75, 1};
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
            if (std::vector<f64>& intervals = c.interpolated->spacing.intervals; !intervals.empty()) {
                // Manual: the new point splits its segment's interval (at the end of an open curve it
                // continues the last one).
                const usize segment = std::min<usize>(index, intervals.size() - 1);
                const f64 half = index < intervals.size() ? 0.5 * intervals[segment] : intervals[segment];
                if (index < intervals.size()) {
                    intervals[segment] = half;
                }
                intervals.insert(intervals.begin() + static_cast<std::ptrdiff_t>(std::min<usize>(index + 1, intervals.size())), half);
            }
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
            if (std::vector<f64>& intervals = c.interpolated->spacing.intervals; !intervals.empty()) {
                // Manual: the two segments around the point merge (an end point drops its one segment).
                const usize n = intervals.size();
                if (c.closed || (index > 0 && index < n)) {
                    const usize before = (index + n - 1) % n;
                    intervals[before] += intervals[index % n];
                    intervals.erase(intervals.begin() + static_cast<std::ptrdiff_t>(index % n));
                } else {
                    intervals.erase(intervals.begin() + static_cast<std::ptrdiff_t>(index == 0 ? 0 : n - 1));
                }
            }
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
        if (c.interpolated && !c.interpolated->spacing.intervals.empty() && c.closed != closed) {
            // Manual: closing adds the segment back to the first point (the average interval), opening
            // drops it.
            std::vector<f64>& intervals = c.interpolated->spacing.intervals;
            if (closed) {
                f64 total = 0.0;
                for (const f64 i : intervals) {
                    total += i;
                }
                intervals.push_back(total / static_cast<f64>(intervals.size()));
            } else {
                intervals.pop_back();
            }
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

bool MakeInterpolating(CurveData& curve, const ParameterSpacing& spacing, std::string& error) {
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
        result.domain = c.domain;
        if (!InterpolateCurve(points, degree, spacing, c.closed, result, error)) {
            return false;
        }
        c = std::move(result);
        return true;
    });
}

bool MakeInterpolating(SurfaceData& surface, const ParameterSpacing& spacing, std::string& error) {
    return Transact(surface, error, [&](SurfaceData& s) {
        if (s.interpolated) {
            error = "the surface is already interpolated";
            return false;
        }
        const std::vector<glm::dvec3> points = EditablePoints(s);
        SurfaceData result;
        result.resolution = s.resolution;
        result.domainU = s.domainU;
        result.domainV = s.domainV;
        if (!InterpolateSurface(points, s.size, s.kind, s.degree, s.closed, spacing, result, error)) {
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

namespace {

// Manual intervals start from the current parameters, so switching to manual keeps the shape.
bool SeedIntervals(ParameterSpacing& spacing, const std::vector<f64>& params) {
    if (spacing.method != Parametrization::Manual || !spacing.intervals.empty()) {
        return true;
    }
    for (usize i = 0; i + 1 < params.size(); ++i) {
        spacing.intervals.push_back(std::max(params[i + 1] - params[i], 1e-9));
    }
    return true;
}

bool CheckDomainRange(const glm::dvec2& domain, std::string& error) {
    if (!std::isfinite(domain.x) || !std::isfinite(domain.y) || !(domain.y > domain.x)) {
        error = "the domain must be a range [a, b] with a < b";
        return false;
    }
    return true;
}

} // namespace

bool SetParametrization(CurveData& curve, const ParameterSpacing& spacing, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (!c.interpolated) {
            error = "the curve is not interpolated";
            return false;
        }
        ParameterSpacing next = spacing;
        std::vector<f64> params;
        if (next.method == Parametrization::Manual && next.intervals.empty() && !InterpolatedParameters(c, params, error)) {
            return false;
        }
        SeedIntervals(next, params);
        if (next.method != Parametrization::Manual) {
            next.intervals.clear();
        }
        c.interpolated->spacing = std::move(next);
        return Reinterpolate(c, error);
    });
}

bool SetParametrization(SurfaceData& surface, int axis, const ParameterSpacing& spacing, std::string& error) {
    return Transact(surface, error, [&](SurfaceData& s) {
        if (!s.interpolated) {
            error = "the surface is not interpolated";
            return false;
        }
        const usize a = axis == 0 ? 0 : 1;
        ParameterSpacing next = spacing;
        if (next.method == Parametrization::Manual && next.intervals.empty()) {
            const bool closed = s.kind == SurfaceKind::BSpline && s.closed[static_cast<int>(a)];
            std::vector<f64> params;
            if (!ComputeGridParameters(s.interpolated->points, s.size, static_cast<int>(a), s.interpolated->spacing[a], closed,
                                       params, error, SurfaceDegree(s)[static_cast<int>(a)])) {
                return false;
            }
            SeedIntervals(next, params);
        }
        if (next.method != Parametrization::Manual) {
            next.intervals.clear();
        }
        s.interpolated->spacing[a] = std::move(next);
        return Reinterpolate(s, error);
    });
}

bool SetDomain(CurveData& curve, const glm::dvec2& domain, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (!CheckDomainRange(domain, error)) {
            return false;
        }
        c.domain = domain;
        return true;
    });
}

bool SetDomain(SurfaceData& surface, int axis, const glm::dvec2& domain, std::string& error) {
    return Transact(surface, error, [&](SurfaceData& s) {
        if (!CheckDomainRange(domain, error)) {
            return false;
        }
        (axis == 0 ? s.domainU : s.domainV) = domain;
        return true;
    });
}

bool KnotsFromControlPolygon(CurveData& curve, const ParameterSpacing& spacing, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (c.kind != CurveKind::BSpline || c.interpolated) {
            error = "only B-splines with free control points get knots from their control polygon";
            return false;
        }
        if (spacing.method == Parametrization::ArcLength || spacing.method == Parametrization::Manual) {
            error = "the control polygon gives no arc length or manual intervals; use the knots themselves";
            return false;
        }
        std::vector<glm::dvec3> points;
        points.reserve(c.points.size());
        for (const glm::dvec4& p : c.points) {
            points.emplace_back(p);
        }
        std::vector<f64> params;
        if (!ComputeParameters(points, spacing, c.closed, params, error)) {
            return false;
        }
        // Open: averaged knots (each knot follows the polygon around it); closed: the parameters of the
        // control points are the breakpoints of one period.
        c.knots = c.closed ? params : AveragedKnots(params, c.degree);
        return true;
    });
}

bool ResampleByArcLength(CurveData& curve, u32 count, std::string& error) {
    return Transact(curve, error, [&](CurveData& c) {
        if (c.kind == CurveKind::Polyline) {
            error = "a polyline is resampled by inserting points";
            return false;
        }
        const u32 degree = c.kind == CurveKind::BSpline ? c.degree : 3;
        count = std::max(count, degree + 1);
        const NurbsCurve nurbs = BuildNurbsCurve(c);
        const ArcLengthTable table(nurbs);
        const f64 length = table.Length();
        if (!(length > 1e-12)) {
            error = "the curve has no length";
            return false;
        }
        // Evenly spaced along the arc; a closed curve does not repeat its start at the end.
        std::vector<glm::dvec3> points(count);
        const f64 steps = static_cast<f64>(c.closed ? count : count - 1);
        for (u32 i = 0; i < count; ++i) {
            points[i] = CurvePoint(nurbs, table.ParameterAt(nurbs, length * static_cast<f64>(i) / steps));
        }
        CurveData result;
        result.samples = c.samples;
        result.domain = c.domain;
        if (!InterpolateCurve(points, std::min(degree, count - 1), Parametrization::ChordLength, c.closed, result, error)) {
            return false;
        }
        c = std::move(result);
        return true;
    });
}

} // namespace vt
