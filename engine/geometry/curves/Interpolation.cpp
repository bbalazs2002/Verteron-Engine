#include "geometry/curves/Interpolation.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "core/Format.h"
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

std::vector<f64> AveragedKnots(std::span<const f64> params, u32 degree) {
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
        full = bezier ? std::vector<f64>() : AveragedKnots(params, degree);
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

} // namespace

bool ComputeGridParameters(std::span<const glm::dvec3> points, glm::uvec2 size, int axis, Parametrization method,
                    bool closed, std::vector<f64>& out, std::string& error) {
    const u32 along = size[axis];
    const u32 lines = size[1 - axis];
    out.assign(along + (closed ? 1 : 0), 0.0);
    u32 used = 0;
    std::vector<glm::dvec3> line(along);
    std::vector<f64> params;
    for (u32 l = 0; l < lines; ++l) {
        for (u32 i = 0; i < along; ++i) {
            const usize index = axis == 0 ? static_cast<usize>(l) * size.x + i : static_cast<usize>(i) * size.x + l;
            line[i] = points[index];
        }
        std::string lineError;
        if (!ComputeParameters(line, method, closed, params, lineError)) {
            continue; // a degenerate line (a pole, a collapsed edge) does not vote
        }
        for (usize i = 0; i < out.size(); ++i) {
            out[i] += params[i];
        }
        ++used;
    }
    if (used == 0) {
        if (method == Parametrization::Uniform) {
            error = "the grid is degenerate";
            return false;
        }
        return ComputeGridParameters(points, size, axis, Parametrization::Uniform, closed, out, error);
    }
    for (f64& t : out) {
        t /= static_cast<f64>(used);
    }
    return true;
}

bool ComputeParameters(std::span<const glm::dvec3> points, Parametrization method, bool closed,
                       std::vector<f64>& out, std::string& error) {
    const usize n = points.size();
    if (n < 2) {
        error = "at least 2 data points are needed";
        return false;
    }
    const usize segments = closed ? n : n - 1;
    std::vector<f64> lengths(segments, 1.0);
    if (method != Parametrization::Uniform) {
        for (usize i = 0; i < segments; ++i) {
            const f64 d = glm::distance(points[i], points[(i + 1) % n]);
            lengths[i] = method == Parametrization::Centripetal ? std::sqrt(d) : d;
            if (!(lengths[i] > 1e-12)) {
                error = Format("data points {} and {} coincide", i, (i + 1) % n);
                return false;
            }
        }
    }
    f64 total = 0.0;
    for (const f64 l : lengths) {
        total += l;
    }
    out.assign(segments + 1, 0.0);
    for (usize i = 0; i < segments; ++i) {
        out[i + 1] = out[i] + lengths[i] / total;
    }
    out[segments] = 1.0;
    return true;
}

bool InterpolateCurve(std::span<const glm::dvec3> points, u32 degree, Parametrization method, bool closed,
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
    if (!ComputeParameters(points, method, closed, params, error)) {
        return false;
    }
    Collocation collocation;
    std::vector<glm::dvec3> controls;
    if (!BuildCollocation(params, degree, closed, false, collocation, error) || !Solve(collocation, points, controls, error)) {
        return false;
    }
    CurveData result;
    result.kind = CurveKind::BSpline;
    result.degree = degree;
    result.closed = closed;
    result.samples = out.samples;
    result.knots = collocation.knots;
    result.points.reserve(n);
    for (const glm::dvec3& p : controls) {
        result.points.push_back({p, 1.0});
    }
    result.interpolated = CurveInterpolation{std::vector<glm::dvec3>(points.begin(), points.end()), method};
    if (!ValidateCurve(result, error)) {
        return false;
    }
    out = std::move(result);
    return true;
}

bool InterpolateSurface(std::span<const glm::dvec3> points, glm::uvec2 size, SurfaceKind kind, glm::uvec2 degree,
                        glm::bvec2 closed, Parametrization method, SurfaceData& out, std::string& error) {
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
        if (!ComputeGridParameters(points, size, axis, method, closed[axis], params, error) ||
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
    if (!bezier) {
        result.knotsU = collocations[0].knots;
        result.knotsV = collocations[1].knots;
    }
    result.points.reserve(controls.size());
    for (const glm::dvec3& p : controls) {
        result.points.push_back({p, 1.0});
    }
    result.interpolated = SurfaceInterpolation{std::vector<glm::dvec3>(points.begin(), points.end()), method};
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
    return InterpolateCurve(data.points, curve.degree, data.parametrization, curve.closed, curve, error);
}

bool Reinterpolate(SurfaceData& surface, std::string& error) {
    if (!surface.interpolated) {
        error = "the surface is not interpolated";
        return false;
    }
    const SurfaceInterpolation data = *surface.interpolated;
    return InterpolateSurface(data.points, surface.size, surface.kind, surface.degree, surface.closed,
                              data.parametrization, surface, error);
}

} // namespace vt
