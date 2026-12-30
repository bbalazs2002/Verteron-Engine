#include "geometry/curves/Interpolation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "core/Format.h"
#include "geometry/curves/ArcLength.h"
#include "geometry/curves/Nurbs.h"

namespace vt {
namespace {

// The collocation system of one direction: row i holds N_j(at[i]) for the degree + 1 basis functions
// starting at column first[i] (taken modulo count when periodic).
struct Collocation {
    u32 degree = 0;
    u32 count = 0;
    bool periodic = false;
    std::vector<f64> knots;  // the breakpoints when periodic, the full knot vector otherwise
    std::vector<u32> first;
    std::vector<f64> values; // count x (degree + 1)
};

std::vector<f64> AveragedKnotsImpl(std::span<const f64> params, u32 degree) {
    const u32 count = static_cast<u32>(params.size());
    std::vector<f64> knots(count + degree + 1, 0.0);
    for (u32 j = 1; j + degree < count; ++j) {
        f64 sum = 0.0;
        for (u32 i = j; i < j + degree; ++i) {
            sum += params[i];
        }
        knots[j + degree] = sum / static_cast<f64>(degree);
    }
    std::fill(knots.begin() + count, knots.end(), 1.0);
    return knots;
}

// params: open: count values in [0, 1]; periodic: count + 1 breakpoints of the data points.
bool BuildCollocation(std::span<const f64> params, u32 degree, bool periodic, bool bezier, Collocation& out,
                      std::string& error) {
    out.degree = degree;
    out.periodic = periodic;
    out.count = static_cast<u32>(periodic ? params.size() - 1 : params.size());
    const u32 stride = degree + 1;
    out.first.assign(out.count, 0);
    out.values.assign(static_cast<usize>(out.count) * stride, 0.0);
    std::vector<f64> full;
    std::vector<f64> at(params.begin(), params.begin() + out.count);
    if (periodic) {
        // Odd degrees put the knots at the data parameters; even degrees between them, so that every data
        // point sits inside a span (Schoenberg-Whitney for the periodic case).
        std::vector<f64> breakpoints(params.begin(), params.end());
        if (degree % 2 == 0) {
            for (u32 i = 0; i < out.count; ++i) {
                breakpoints[i] = 0.5 * (params[i] + params[i + 1]);
            }
            breakpoints[out.count] = breakpoints[0] + (params[out.count] - params[0]);
        }
        const f64 period = breakpoints[out.count] - breakpoints[0];
        for (f64& t : at) {
            t = breakpoints[0] + std::fmod(t - breakpoints[0] + period, period);
        }
        out.knots = breakpoints;
        full = PeriodicKnots(breakpoints, degree);
    } else {
        full = bezier ? std::vector<f64>() : AveragedKnotsImpl(params, degree);
        if (bezier) {
            full.assign(2 * stride, 0.0);
            std::fill(full.begin() + stride, full.end(), 1.0);
        }
        out.knots = full;
    }
    const u32 controls = out.count + (periodic ? degree : 0);
    for (u32 i = 0; i < out.count; ++i) {
        const u32 span = FindKnotSpan(controls, degree, at[i], full);
        out.first[i] = span - degree;
        BasisFunctions(span, at[i], degree, full, std::span<f64>(out.values).subspan(static_cast<usize>(i) * stride, stride));
    }
    (void)error;
    return true;
}

// Open systems: banded elimination without pivoting (the matrix is totally positive).
bool SolveBanded(const Collocation& c, std::span<const glm::dvec3> rhs, std::vector<glm::dvec3>& out,
                 std::string& error) {
    const u32 n = c.count;
    const u32 p = c.degree;
    const u32 width = 2 * p + 1;
    std::vector<f64> band(static_cast<usize>(n) * width, 0.0); // band[i * width + (j - i + p)]
    auto at = [&](u32 i, u32 j) -> f64& { return band[static_cast<usize>(i) * width + (j + p - i)]; };
    for (u32 i = 0; i < n; ++i) {
        for (u32 k = 0; k <= p; ++k) {
            const u32 j = c.first[i] + k;
            if (j >= n) {
                continue;
            }
            if (j + p < i || j > i + p) {
                error = "the interpolation system is not banded (internal error)";
                return false;
            }
            at(i, j) = c.values[static_cast<usize>(i) * (p + 1) + k];
        }
    }
    out.assign(rhs.begin(), rhs.end());
    for (u32 k = 0; k < n; ++k) {
        const f64 pivot = at(k, k);
        if (std::abs(pivot) < 1e-12) {
            error = "the interpolation system is singular (are data points repeated?)";
            return false;
        }
        for (u32 i = k + 1; i <= std::min(k + p, n - 1); ++i) {
            const f64 factor = at(i, k) / pivot;
            if (factor == 0.0) {
                continue;
            }
            for (u32 j = k; j <= std::min(k + p, n - 1); ++j) {
                at(i, j) -= factor * at(k, j);
            }
            out[i] -= factor * out[k];
        }
    }
    for (u32 k = n; k-- > 0;) {
        glm::dvec3 sum = out[k];
        for (u32 j = k + 1; j <= std::min(k + p, n - 1); ++j) {
            sum -= at(k, j) * out[j];
        }
        out[k] = sum / at(k, k);
    }
    return true;
}

// Periodic systems: dense LU with partial pivoting.
bool SolveDense(const Collocation& c, std::span<const glm::dvec3> rhs, std::vector<glm::dvec3>& out,
                std::string& error) {
    const u32 n = c.count;
    std::vector<f64> a(static_cast<usize>(n) * n, 0.0);
    for (u32 i = 0; i < n; ++i) {
        for (u32 k = 0; k <= c.degree; ++k) {
            a[static_cast<usize>(i) * n + (c.first[i] + k) % n] += c.values[static_cast<usize>(i) * (c.degree + 1) + k];
        }
    }
    out.assign(rhs.begin(), rhs.end());
    for (u32 k = 0; k < n; ++k) {
        u32 best = k;
        for (u32 i = k + 1; i < n; ++i) {
            if (std::abs(a[static_cast<usize>(i) * n + k]) > std::abs(a[static_cast<usize>(best) * n + k])) {
                best = i;
            }
        }
        if (std::abs(a[static_cast<usize>(best) * n + k]) < 1e-12) {
            error = "the interpolation system is singular (are data points repeated?)";
            return false;
        }
        if (best != k) {
            for (u32 j = 0; j < n; ++j) {
                std::swap(a[static_cast<usize>(k) * n + j], a[static_cast<usize>(best) * n + j]);
            }
            std::swap(out[k], out[best]);
        }
        const f64 pivot = a[static_cast<usize>(k) * n + k];
        for (u32 i = k + 1; i < n; ++i) {
            const f64 factor = a[static_cast<usize>(i) * n + k] / pivot;
            if (factor == 0.0) {
                continue;
            }
            for (u32 j = k; j < n; ++j) {
                a[static_cast<usize>(i) * n + j] -= factor * a[static_cast<usize>(k) * n + j];
            }
            out[i] -= factor * out[k];
        }
    }
    for (u32 k = n; k-- > 0;) {
        glm::dvec3 sum = out[k];
        for (u32 j = k + 1; j < n; ++j) {
            sum -= a[static_cast<usize>(k) * n + j] * out[j];
        }
        out[k] = sum / a[static_cast<usize>(k) * n + k];
    }
    return true;
}

bool Solve(const Collocation& c, std::span<const glm::dvec3> rhs, std::vector<glm::dvec3>& out, std::string& error) {
    return c.periodic ? SolveDense(c, rhs, out, error) : SolveBanded(c, rhs, out, error);
}

// The control points of a B-spline of `degree` through `points` at the given parameters (open: one per
// point; closed: points + 1). `out` gets kind, degree, closure, knots and control points.
bool InterpolateAt(std::span<const glm::dvec3> points, std::span<const f64> params, u32 degree, bool closed,
                   CurveData& out, std::string& error) {
    Collocation collocation;
    std::vector<glm::dvec3> controls;
    if (!BuildCollocation(params, degree, closed, false, collocation, error) || !Solve(collocation, points, controls, error)) {
        return false;
    }
    out.kind = CurveKind::BSpline;
    out.degree = degree;
    out.closed = closed;
    out.knots = collocation.knots;
    out.points.clear();
    out.points.reserve(controls.size());
    for (const glm::dvec3& p : controls) {
        out.points.push_back({p, 1.0});
    }
    return true;
}

// The unnormalized interval of every segment.
bool SegmentIntervals(std::span<const glm::dvec3> points, const ParameterSpacing& spacing, bool closed,
                      std::vector<f64>& lengths, std::string& error) {
    const usize n = points.size();
    const usize segments = closed ? n : n - 1;
    lengths.assign(segments, 1.0);
    switch (spacing.method) {
    case Parametrization::Uniform:
        return true;
    case Parametrization::Manual:
        if (spacing.intervals.size() != segments) {
            error = Format("the manual parametrization needs {} intervals (one per segment), not {}", segments,
                           spacing.intervals.size());
            return false;
        }
        for (usize i = 0; i < segments; ++i) {
            if (!std::isfinite(spacing.intervals[i]) || !(spacing.intervals[i] > 0.0)) {
                error = "every manual interval must be a positive number";
                return false;
            }
            lengths[i] = spacing.intervals[i];
        }
        return true;
    default:
        break;
    }
    std::vector<f64> distances(segments);
    for (usize i = 0; i < segments; ++i) {
        distances[i] = glm::distance(points[i], points[(i + 1) % n]);
        if (!(distances[i] > 1e-12)) {
            error = Format("data points {} and {} coincide", i, (i + 1) % n);
            return false;
        }
    }
    switch (spacing.method) {
    case Parametrization::Centripetal:
        for (usize i = 0; i < segments; ++i) {
            lengths[i] = std::pow(distances[i], std::clamp(spacing.exponent, 0.0, 1.0));
        }
        return true;
    case Parametrization::FoleyNielson: {
        // The turning angle at each point: min(pi - interior angle, pi / 2); 0 at the ends of an open curve.
        std::vector<f64> turn(n, 0.0);
        for (usize i = 0; i < n; ++i) {
            if (!closed && (i == 0 || i + 1 == n)) {
                continue;
            }
            const glm::dvec3 a = points[(i + n - 1) % n] - points[i];
            const glm::dvec3 b = points[(i + 1) % n] - points[i];
            const f64 cosine = std::clamp(glm::dot(a, b) / (glm::length(a) * glm::length(b)), -1.0, 1.0);
            turn[i] = std::min(std::numbers::pi - std::acos(cosine), std::numbers::pi / 2.0);
        }
        for (usize i = 0; i < segments; ++i) {
            const usize next = (i + 1) % n;
            f64 factor = 1.0;
            if (closed || i > 0) {
                const f64 before = distances[(i + segments - 1) % segments];
                factor += 1.5 * turn[i] * before / (before + distances[i]);
            }
            if (closed || i + 1 < segments) {
                const f64 after = distances[(i + 1) % segments];
                factor += 1.5 * turn[next] * after / (distances[i] + after);
            }
            lengths[i] = distances[i] * factor;
        }
        return true;
    }
    default: // chord length; also the start of the arc-length iteration
        lengths = distances;
        return true;
    }
}

void Normalize(std::span<const f64> lengths, std::vector<f64>& out) {
    f64 total = 0.0;
    for (const f64 l : lengths) {
        total += l;
    }
    out.assign(lengths.size() + 1, 0.0);
    for (usize i = 0; i < lengths.size(); ++i) {
        out[i + 1] = out[i] + lengths[i] / total;
    }
    out[lengths.size()] = 1.0;
}

bool ParametersImpl(std::span<const glm::dvec3> points, const ParameterSpacing& spacing, bool closed, u32 degree,
                    u32 iterations, std::vector<f64>& out, std::string& error) {
    const usize n = points.size();
    if (n < 2) {
        error = "at least 2 data points are needed";
        return false;
    }
    std::vector<f64> lengths;
    if (!SegmentIntervals(points, spacing, closed, lengths, error)) {
        return false;
    }
    Normalize(lengths, out);
    if (spacing.method != Parametrization::ArcLength) {
        return true;
    }
    // Arc length: interpolate with the current parameters, measure the curve between its data points, use
    // those lengths as the next intervals; stop when the parameters settle. The iteration is a fixed point
    // that need not converge: on zigzag data a longer interval makes its segment bulge, which lengthens
    // it further. So it stops as soon as the change grows, keeping the last parameters before that.
    degree = std::clamp<u32>(degree, 1, static_cast<u32>(n - 1));
    CurveData curve;
    std::vector<f64> next;
    f64 previousChange = HUGE_VAL;
    for (u32 iteration = 0; iteration < iterations; ++iteration) {
        std::string ignored;
        if (!InterpolateAt(points, out, degree, closed, curve, ignored)) {
            return true; // keep the last parameters (chord length at worst)
        }
        const NurbsCurve nurbs = BuildNurbsCurve(curve);
        const ArcLengthTable table(nurbs);
        const f64 scale = nurbs.end - nurbs.start;
        for (usize i = 0; i < lengths.size(); ++i) {
            lengths[i] = table.DistanceAt(nurbs, nurbs.start + out[i + 1] * scale) - table.DistanceAt(nurbs, nurbs.start + out[i] * scale);
            if (!(lengths[i] > 0.0)) {
                return true;
            }
        }
        Normalize(lengths, next);
        f64 change = 0.0;
        for (usize i = 0; i < next.size(); ++i) {
            change = std::max(change, std::abs(next[i] - out[i]));
        }
        if (change > previousChange) {
            break; // diverging
        }
        previousChange = change;
        out.swap(next);
        if (change < kArcLengthTolerance) {
            break;
        }
    }
    return true;
}

} // namespace

std::vector<f64> AveragedKnots(std::span<const f64> params, u32 degree) {
    return AveragedKnotsImpl(params, degree);
}

bool ComputeParameters(std::span<const glm::dvec3> points, const ParameterSpacing& spacing, bool closed,
                       std::vector<f64>& out, std::string& error, u32 degree) {
    return ParametersImpl(points, spacing, closed, degree, kArcLengthIterations, out, error);
}

bool ComputeGridParameters(std::span<const glm::dvec3> points, glm::uvec2 size, int axis, const ParameterSpacing& spacing,
                           bool closed, std::vector<f64>& out, std::string& error, u32 degree) {
    const u32 along = size[axis];
    const u32 lines = size[1 - axis];
    out.assign(along + (closed ? 1 : 0), 0.0);
    // Manual intervals are the same for every line: no averaging needed.
    if (spacing.method == Parametrization::Manual) {
        std::vector<f64> lengths;
        const std::vector<glm::dvec3> placeholder(along);
        if (!SegmentIntervals(placeholder, spacing, closed, lengths, error)) {
            return false;
        }
        Normalize(lengths, out);
        return true;
    }
    const bool arc = spacing.method == Parametrization::ArcLength;
    constexpr u32 kArcLines = 16;
    constexpr u32 kGridArcIterations = 8;
    const u32 step = arc && lines > kArcLines ? (lines + kArcLines - 1) / kArcLines : 1;
    u32 used = 0;
    std::vector<glm::dvec3> line(along);
    std::vector<f64> params;
    for (u32 l = 0; l < lines; l += step) {
        for (u32 i = 0; i < along; ++i) {
            const usize index = axis == 0 ? static_cast<usize>(l) * size.x + i : static_cast<usize>(i) * size.x + l;
            line[i] = points[index];
        }
        std::string lineError;
        if (!ParametersImpl(line, spacing, closed, degree, arc ? kGridArcIterations : 0, params, lineError)) {
            continue; // a degenerate line (a pole, a collapsed edge) does not vote
        }
        for (usize i = 0; i < out.size(); ++i) {
            out[i] += params[i];
        }
        ++used;
    }
    if (used == 0) {
        if (spacing.method == Parametrization::Uniform) {
            error = "the grid is degenerate";
            return false;
        }
        return ComputeGridParameters(points, size, axis, Parametrization::Uniform, closed, out, error, degree);
    }
    for (f64& t : out) {
        t /= static_cast<f64>(used);
    }
    return true;
}

bool InterpolatedParameters(const CurveData& curve, std::vector<f64>& out, std::string& error) {
    if (!curve.interpolated) {
        error = "the curve is not interpolated";
        return false;
    }
    return ComputeParameters(curve.interpolated->points, curve.interpolated->spacing, curve.closed, out, error, curve.degree);
}

bool InterpolateCurve(std::span<const glm::dvec3> points, u32 degree, const ParameterSpacing& spacing, bool closed,
                      CurveData& out, std::string& error) {
    const u32 n = static_cast<u32>(points.size());
    if (degree < 1 || degree > kMaxCurveDegree) {
        error = Format("the degree must be between 1 and {}", kMaxCurveDegree);
        return false;
    }
    if (n < degree + 1) {
        error = Format("a degree {} curve needs at least {} data points", degree, degree + 1);
        return false;
    }
    if (n > (closed ? kMaxClosedInterpolationPoints : kMaxCurvePoints)) {
        error = Format("at most {} data points can be interpolated", closed ? kMaxClosedInterpolationPoints : kMaxCurvePoints);
        return false;
    }
    std::vector<f64> params;
    if (!ComputeParameters(points, spacing, closed, params, error, degree)) {
        return false;
    }
    CurveData result;
    if (!InterpolateAt(points, params, degree, closed, result, error)) {
        return false;
    }
    result.samples = out.samples;
    result.domain = out.domain;
    result.interpolated = CurveInterpolation{std::vector<glm::dvec3>(points.begin(), points.end()), spacing};
    if (!ValidateCurve(result, error)) {
        return false;
    }
    out = std::move(result);
    return true;
}

bool InterpolateSurface(std::span<const glm::dvec3> points, glm::uvec2 size, SurfaceKind kind, glm::uvec2 degree,
                        glm::bvec2 closed, const ParameterSpacing& spacing, SurfaceData& out, std::string& error) {
    return InterpolateSurface(points, size, kind, degree, closed, std::array<ParameterSpacing, 2>{spacing, spacing}, out, error);
}

bool InterpolateSurface(std::span<const glm::dvec3> points, glm::uvec2 size, SurfaceKind kind, glm::uvec2 degree,
                        glm::bvec2 closed, const std::array<ParameterSpacing, 2>& spacing, SurfaceData& out,
                        std::string& error) {
    if (points.size() != static_cast<usize>(size.x) * size.y || size.x < 2 || size.y < 2) {
        error = "the data grid needs at least 2x2 points and exactly size.x * size.y of them";
        return false;
    }
    if (points.size() > kMaxSurfacePoints) {
        error = Format("a surface may have at most {} control points", kMaxSurfacePoints);
        return false;
    }
    const bool bezier = kind == SurfaceKind::Bezier;
    if (bezier) {
        if (size.x > kMaxBezierInterpolationPoints || size.y > kMaxBezierInterpolationPoints) {
            error = Format("a Bezier surface can interpolate at most {}x{} points (higher degrees overshoot); use a "
                           "B-spline surface", kMaxBezierInterpolationPoints, kMaxBezierInterpolationPoints);
            return false;
        }
        degree = size - 1u;
        closed = {false, false};
    } else {
        for (int axis = 0; axis < 2; ++axis) {
            if (degree[axis] < 1 || degree[axis] > kMaxCurveDegree) {
                error = Format("the degree must be between 1 and {}", kMaxCurveDegree);
                return false;
            }
            degree[axis] = std::min(degree[axis], size[axis] - 1);
            if (closed[axis] && size[axis] > kMaxClosedInterpolationPoints) {
                error = Format("a closed direction can interpolate at most {} points", kMaxClosedInterpolationPoints);
                return false;
            }
        }
    }
    std::array<Collocation, 2> collocations;
    for (int axis = 0; axis < 2; ++axis) {
        std::vector<f64> params;
        if (!ComputeGridParameters(points, size, axis, spacing[static_cast<usize>(axis)], closed[axis], params, error,
                                   degree[axis]) ||
            !BuildCollocation(params, degree[axis], closed[axis], bezier, collocations[axis], error)) {
            return false;
        }
    }
    // Tensor product: solve every row along u, then every column of the result along v.
    std::vector<glm::dvec3> temp(points.size());
    std::vector<glm::dvec3> line;
    std::vector<glm::dvec3> solved;
    line.resize(size.x);
    for (u32 v = 0; v < size.y; ++v) {
        std::copy_n(points.begin() + static_cast<std::ptrdiff_t>(v) * size.x, size.x, line.begin());
        if (!Solve(collocations[0], line, solved, error)) {
            return false;
        }
        std::copy(solved.begin(), solved.end(), temp.begin() + static_cast<std::ptrdiff_t>(v) * size.x);
    }
    line.resize(size.y);
    std::vector<glm::dvec3> controls(points.size());
    for (u32 u = 0; u < size.x; ++u) {
        for (u32 v = 0; v < size.y; ++v) {
            line[v] = temp[static_cast<usize>(v) * size.x + u];
        }
        if (!Solve(collocations[1], line, solved, error)) {
            return false;
        }
        for (u32 v = 0; v < size.y; ++v) {
            controls[static_cast<usize>(v) * size.x + u] = solved[v];
        }
    }
    SurfaceData result;
    result.kind = kind;
    result.degree = bezier ? out.degree : degree;
    result.closed = closed;
    result.size = size;
    result.resolution = out.resolution;
    result.domainU = out.domainU;
    result.domainV = out.domainV;
    if (!bezier) {
        result.knotsU = collocations[0].knots;
        result.knotsV = collocations[1].knots;
    }
    result.points.reserve(controls.size());
    for (const glm::dvec3& p : controls) {
        result.points.push_back({p, 1.0});
    }
    result.interpolated = SurfaceInterpolation{std::vector<glm::dvec3>(points.begin(), points.end()), spacing};
    if (!ValidateSurface(result, error)) {
        return false;
    }
    out = std::move(result);
    return true;
}

bool Reinterpolate(CurveData& curve, std::string& error) {
    if (!curve.interpolated) {
        error = "the curve is not interpolated";
        return false;
    }
    const CurveInterpolation data = *curve.interpolated;
    return InterpolateCurve(data.points, curve.degree, data.spacing, curve.closed, curve, error);
}

bool Reinterpolate(SurfaceData& surface, std::string& error) {
    if (!surface.interpolated) {
        error = "the surface is not interpolated";
        return false;
    }
    const SurfaceInterpolation data = *surface.interpolated;
    return InterpolateSurface(data.points, surface.size, surface.kind, surface.degree, surface.closed,
                              data.spacing, surface, error);
}

} // namespace vt
