#include "geometry/curves/CurveTypes.h"

#include <cmath>

#include "core/Format.h"

namespace vt {
namespace {

bool Finite(const glm::dvec4& p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && std::isfinite(p.w);
}

bool Finite(const glm::dvec3& p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

bool CheckPoints(const std::vector<glm::dvec4>& points, std::string& error) {
    for (usize i = 0; i < points.size(); ++i) {
        if (!Finite(points[i])) {
            error = Format("control point {} is not a finite number", i);
            return false;
        }
        if (!(points[i].w > 0.0)) {
            error = Format("control point {} has a weight of {} (weights must be positive)", i, points[i].w);
            return false;
        }
    }
    return true;
}

// The knots of one B-spline direction with `count` control points.
bool CheckKnots(const std::vector<f64>& knots, u32 count, u32 degree, bool closed, std::string_view what,
                std::string& error) {
    if (knots.empty()) {
        return true;
    }
    for (usize i = 0; i < knots.size(); ++i) {
        if (!std::isfinite(knots[i])) {
            error = Format("{}: knot {} is not a finite number", what, i);
            return false;
        }
    }
    if (closed) {
        if (knots.size() != static_cast<usize>(count) + 1) {
            error = Format("{}: a closed B-spline with {} points needs {} breakpoints, not {}", what, count, count + 1,
                           knots.size());
            return false;
        }
        // Non-decreasing over a positive period; a breakpoint may repeat at most `degree` times (the
        // last one is the first of the next period, so the runs at both ends add up).
        if (!(knots.back() > knots.front())) {
            error = Format("{}: the breakpoints of a closed B-spline must span a positive period", what);
            return false;
        }
        const usize n = knots.size() - 1;
        usize firstRun = 0;
        for (usize start = 0; start < n;) {
            usize end = start + 1;
            while (end < n && knots[end] == knots[start]) {
                ++end;
            }
            if (knots[start] < (start > 0 ? knots[start - 1] : knots[start])) {
                error = Format("{}: the breakpoints of a closed B-spline must not decrease (at {})", what, start);
                return false;
            }
            firstRun = start == 0 ? end : firstRun;
            usize run = end - start;
            if (end == n && knots[start] == knots[n]) {
                run += firstRun; // the same knot as the first breakpoint, one period later
            }
            if (run > degree) {
                error = Format("{}: a breakpoint of a closed B-spline repeats more than {} times (at {})", what,
                               degree, start);
                return false;
            }
            start = end;
        }
        return true;
    }
    const usize expected = static_cast<usize>(count) + degree + 1;
    if (knots.size() != expected) {
        error = Format("{}: {} points of degree {} need {} knots, not {}", what, count, degree, expected, knots.size());
        return false;
    }
    u32 multiplicity = 1;
    for (usize i = 1; i < knots.size(); ++i) {
        if (knots[i] < knots[i - 1]) {
            error = Format("{}: the knots must not decrease (at {})", what, i);
            return false;
        }
        multiplicity = knots[i] == knots[i - 1] ? multiplicity + 1 : 1;
        const bool interior = i > degree && i < count;
        if (interior && multiplicity > degree) {
            error = Format("{}: knot {} is repeated more than the degree ({}) times", what, knots[i], degree);
            return false;
        }
    }
    if (!(knots[count] > knots[degree])) {
        error = Format("{}: the knots leave an empty parameter range", what);
        return false;
    }
    return true;
}

} // namespace

u32 CurveDegree(const CurveData& curve) {
    switch (curve.kind) {
    case CurveKind::Bezier:
        return curve.points.empty() ? 0 : static_cast<u32>(curve.points.size()) - 1;
    case CurveKind::Polyline:
        return 1;
    case CurveKind::BSpline:
        break;
    }
    return curve.degree;
}

glm::uvec2 SurfaceDegree(const SurfaceData& surface) {
    if (surface.kind == SurfaceKind::Bezier) {
        return {surface.size.x > 0 ? surface.size.x - 1 : 0, surface.size.y > 0 ? surface.size.y - 1 : 0};
    }
    return surface.degree;
}

namespace {

bool CheckDomain(const glm::dvec2& domain, std::string_view what, std::string& error) {
    if (!std::isfinite(domain.x) || !std::isfinite(domain.y) || !(domain.y > domain.x) ||
        !std::isfinite(domain.y - domain.x)) {
        error = Format("the {} must be a finite range [a, b] with a < b", what);
        return false;
    }
    return true;
}

bool CheckSpacing(const ParameterSpacing& spacing, usize segments, std::string_view what, std::string& error) {
    if (static_cast<u32>(spacing.method) >= kParametrizationCount) {
        error = Format("unknown {} parametrization", what);
        return false;
    }
    if (spacing.method == Parametrization::Centripetal && !(spacing.exponent >= 0.0 && spacing.exponent <= 1.0)) {
        error = Format("the {} centripetal exponent must be between 0 and 1", what);
        return false;
    }
    if (spacing.method == Parametrization::Manual) {
        if (spacing.intervals.size() != segments) {
            error = Format("the {} manual parametrization needs {} intervals (one per segment), not {}", what, segments,
                           spacing.intervals.size());
            return false;
        }
        for (const f64 interval : spacing.intervals) {
            if (!std::isfinite(interval) || !(interval > 0.0)) {
                error = Format("every {} manual interval must be a positive number", what);
                return false;
            }
        }
    }
    return true;
}

} // namespace

bool ValidateCurve(const CurveData& curve, std::string& error) {
    const u32 count = static_cast<u32>(curve.points.size());
    if (curve.points.size() > kMaxCurvePoints) {
        error = Format("a curve may have at most {} control points", kMaxCurvePoints);
        return false;
    }
    if (!CheckPoints(curve.points, error)) {
        return false;
    }
    if (curve.samples < kMinCurveSamples || curve.samples > kMaxCurveSamples) {
        error = Format("samples must be between {} and {}", kMinCurveSamples, kMaxCurveSamples);
        return false;
    }
    const u32 degree = CurveDegree(curve);
    switch (curve.kind) {
    case CurveKind::Bezier:
        if (count < 2 || degree > kMaxCurveDegree) {
            error = Format("a Bezier curve needs 2 to {} control points", kMaxCurveDegree + 1);
            return false;
        }
        if (curve.closed) {
            error = "only B-splines and polylines can be closed";
            return false;
        }
        break;
    case CurveKind::Polyline:
        if (count < (curve.closed ? 3u : 2u)) {
            error = curve.closed ? "a closed polyline needs at least 3 points" : "a polyline needs at least 2 points";
            return false;
        }
        break;
    case CurveKind::BSpline:
        if (degree < 1 || degree > kMaxCurveDegree) {
            error = Format("the degree must be between 1 and {}", kMaxCurveDegree);
            return false;
        }
        if (count < degree + 1) {
            error = Format("a B-spline of degree {} needs at least {} control points", degree, degree + 1);
            return false;
        }
        if (!CheckKnots(curve.knots, count, degree, curve.closed, "knots", error)) {
            return false;
        }
        break;
    default:
        error = "unknown curve kind";
        return false;
    }
    if (curve.kind != CurveKind::BSpline && !curve.knots.empty()) {
        error = "only B-splines have knots";
        return false;
    }
    if (curve.interpolated) {
        if (curve.kind != CurveKind::BSpline) {
            error = "only B-splines can be interpolated";
            return false;
        }
        if (curve.interpolated->points.size() != curve.points.size()) {
            error = "an interpolated curve has as many control points as data points";
            return false;
        }
        for (const glm::dvec3& p : curve.interpolated->points) {
            if (!Finite(p)) {
                error = "an interpolated data point is not a finite number";
                return false;
            }
        }
        const usize n = curve.interpolated->points.size();
        if (!CheckSpacing(curve.interpolated->spacing, curve.closed ? n : n - 1, "curve", error)) {
            return false;
        }
    }
    return !curve.domain || CheckDomain(*curve.domain, "curve's domain", error);
}

bool ValidateSurface(const SurfaceData& surface, std::string& error) {
    const usize count = static_cast<usize>(surface.size.x) * surface.size.y;
    if (count > kMaxSurfacePoints) {
        error = Format("a surface may have at most {} control points", kMaxSurfacePoints);
        return false;
    }
    if (surface.points.size() != count) {
        error = Format("a {}x{} surface needs {} control points, not {}", surface.size.x, surface.size.y, count,
                       surface.points.size());
        return false;
    }
    if (!CheckPoints(surface.points, error)) {
        return false;
    }
    for (int axis = 0; axis < 2; ++axis) {
        if (surface.resolution[axis] < kMinSurfaceResolution || surface.resolution[axis] > kMaxSurfaceResolution) {
            error = Format("the resolution must be between {} and {}", kMinSurfaceResolution, kMaxSurfaceResolution);
            return false;
        }
    }
    const glm::uvec2 degree = SurfaceDegree(surface);
    if (surface.kind == SurfaceKind::Bezier) {
        if (surface.size.x < 2 || surface.size.y < 2 || degree.x > kMaxCurveDegree || degree.y > kMaxCurveDegree) {
            error = Format("a Bezier surface needs 2 to {} control points per direction", kMaxCurveDegree + 1);
            return false;
        }
        if (surface.closed.x || surface.closed.y) {
            error = "only B-spline surfaces can be closed";
            return false;
        }
        if (!surface.knotsU.empty() || !surface.knotsV.empty()) {
            error = "only B-spline surfaces have knots";
            return false;
        }
    } else if (surface.kind == SurfaceKind::BSpline) {
        for (int axis = 0; axis < 2; ++axis) {
            if (degree[axis] < 1 || degree[axis] > kMaxCurveDegree) {
                error = Format("the degree must be between 1 and {}", kMaxCurveDegree);
                return false;
            }
            if (surface.size[axis] < degree[axis] + 1) {
                error = Format("a B-spline surface of degree {} needs at least {} control points per direction",
                               degree[axis], degree[axis] + 1);
                return false;
            }
        }
        if (!CheckKnots(surface.knotsU, surface.size.x, degree.x, surface.closed.x, "knots u", error) ||
            !CheckKnots(surface.knotsV, surface.size.y, degree.y, surface.closed.y, "knots v", error)) {
            return false;
        }
    } else {
        error = "unknown surface kind";
        return false;
    }
    if (surface.interpolated) {
        if (surface.interpolated->points.size() != count) {
            error = "an interpolated surface has as many control points as data points";
            return false;
        }
        for (const glm::dvec3& p : surface.interpolated->points) {
            if (!Finite(p)) {
                error = "an interpolated data point is not a finite number";
                return false;
            }
        }
        const bool bezier = surface.kind == SurfaceKind::Bezier;
        for (int axis = 0; axis < 2; ++axis) {
            const usize along = surface.size[axis];
            const bool closed = !bezier && surface.closed[axis];
            if (!CheckSpacing(surface.interpolated->spacing[static_cast<usize>(axis)], closed ? along : along - 1,
                              axis == 0 ? "u" : "v", error)) {
                return false;
            }
        }
    }
    return (!surface.domainU || CheckDomain(*surface.domainU, "u domain", error)) &&
           (!surface.domainV || CheckDomain(*surface.domainV, "v domain", error));
}

} // namespace vt
