#include "geometry/curves/Nurbs.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "core/Assert.h"

namespace vt {
namespace {

constexpr u32 kMaxOrder = 2;
constexpr usize kBasisSize = kMaxCurveDegree + 1;

glm::dvec4 Weighted(const glm::dvec4& p) {
    return {p.x * p.w, p.y * p.w, p.z * p.w, p.w};
}

// The knot vector of one direction and whether the points of that direction wrap around.
std::vector<f64> ExpandKnots(bool bezier, bool closed, u32 count, u32 degree, const std::vector<f64>& given) {
    if (bezier) {
        std::vector<f64> knots(2 * (degree + 1), 0.0);
        std::fill(knots.begin() + degree + 1, knots.end(), 1.0);
        return knots;
    }
    if (closed) {
        return PeriodicKnots(given.empty() ? UniformBreakpoints(count) : given, degree);
    }
    return given.empty() ? UniformClampedKnots(count, degree) : given;
}

} // namespace

std::vector<f64> UniformClampedKnots(u32 controlCount, u32 degree) {
    VT_ASSERT(controlCount >= degree + 1, "too few control points for the degree");
    std::vector<f64> knots(controlCount + degree + 1, 0.0);
    const u32 spans = controlCount - degree;
    for (u32 i = 1; i < spans; ++i) {
        knots[degree + i] = static_cast<f64>(i) / static_cast<f64>(spans);
    }
    std::fill(knots.begin() + controlCount, knots.end(), 1.0);
    return knots;
}

std::vector<f64> UniformBreakpoints(u32 controlCount) {
    std::vector<f64> breakpoints(controlCount + 1);
    for (u32 i = 0; i <= controlCount; ++i) {
        breakpoints[i] = static_cast<f64>(i) / static_cast<f64>(controlCount);
    }
    return breakpoints;
}

std::vector<f64> PeriodicKnots(std::span<const f64> breakpoints, u32 degree) {
    VT_ASSERT(breakpoints.size() >= 2, "a period needs two breakpoints");
    const usize n = breakpoints.size() - 1;
    const f64 period = breakpoints[n] - breakpoints[0];
    std::vector<f64> knots(n + 2 * degree + 1);
    for (usize i = 0; i <= n; ++i) {
        knots[degree + i] = breakpoints[i];
    }
    // One wrap is enough: validation requires n >= degree + 1.
    VT_ASSERT(n > degree, "a closed B-spline needs more points than its degree");
    for (u32 k = 1; k <= degree; ++k) {
        knots[degree - k] = breakpoints[n - k] - period;
        knots[degree + n + k] = breakpoints[k] + period;
    }
    return knots;
}

u32 FindKnotSpan(u32 controlCount, u32 degree, f64 t, std::span<const f64> knots) {
    const u32 last = controlCount - 1;
    if (t >= knots[last + 1]) {
        return last;
    }
    if (t <= knots[degree]) {
        // Skip zero-length spans at the start (repeated knots).
        u32 span = degree;
        while (span < last && knots[span + 1] <= t) {
            ++span;
        }
        return span;
    }
    u32 low = degree;
    u32 high = last + 1;
    u32 mid = (low + high) / 2;
    while (t < knots[mid] || t >= knots[mid + 1]) {
        if (t < knots[mid]) {
            high = mid;
        } else {
            low = mid;
        }
        mid = (low + high) / 2;
    }
    return mid;
}

void BasisFunctions(u32 span, f64 t, u32 degree, std::span<const f64> knots, std::span<f64> out) {
    std::array<f64, kBasisSize> left{};
    std::array<f64, kBasisSize> right{};
    out[0] = 1.0;
    for (u32 j = 1; j <= degree; ++j) {
        left[j] = t - knots[span + 1 - j];
        right[j] = knots[span + j] - t;
        f64 saved = 0.0;
        for (u32 r = 0; r < j; ++r) {
            const f64 denominator = right[r + 1] + left[j - r];
            const f64 temp = denominator != 0.0 ? out[r] / denominator : 0.0;
            out[r] = saved + right[r + 1] * temp;
            saved = left[j - r] * temp;
        }
        out[j] = saved;
    }
}

void BasisFunctionDerivatives(u32 span, f64 t, u32 degree, u32 order, std::span<const f64> knots,
                              std::span<f64> out) {
    VT_ASSERT(order <= kMaxOrder && degree <= kMaxCurveDegree, "derivative order or degree too high");
    const u32 p = degree;
    std::array<std::array<f64, kBasisSize>, kBasisSize> ndu{};
    std::array<f64, kBasisSize> left{};
    std::array<f64, kBasisSize> right{};
    ndu[0][0] = 1.0;
    for (u32 j = 1; j <= p; ++j) {
        left[j] = t - knots[span + 1 - j];
        right[j] = knots[span + j] - t;
        f64 saved = 0.0;
        for (u32 r = 0; r < j; ++r) {
            ndu[j][r] = right[r + 1] + left[j - r]; // lower triangle: knot differences
            const f64 temp = ndu[j][r] != 0.0 ? ndu[r][j - 1] / ndu[j][r] : 0.0;
            ndu[r][j] = saved + right[r + 1] * temp;
            saved = left[j - r] * temp;
        }
        ndu[j][j] = saved;
    }
    const u32 stride = p + 1;
    std::fill(out.begin(), out.begin() + (order + 1) * stride, 0.0);
    for (u32 j = 0; j <= p; ++j) {
        out[j] = ndu[j][p];
    }
    std::array<std::array<f64, kBasisSize>, 2> a{};
    for (u32 r = 0; r <= p; ++r) {
        u32 s1 = 0;
        u32 s2 = 1;
        a[0][0] = 1.0;
        for (u32 k = 1; k <= order; ++k) {
            f64 d = 0.0;
            const i32 rk = static_cast<i32>(r) - static_cast<i32>(k);
            const i32 pk = static_cast<i32>(p) - static_cast<i32>(k);
            if (r >= k) {
                const f64 denominator = ndu[pk + 1][rk];
                a[s2][0] = denominator != 0.0 ? a[s1][0] / denominator : 0.0;
                d = a[s2][0] * ndu[rk][pk];
            }
            const i32 j1 = rk >= -1 ? 1 : -rk;
            const i32 j2 = (static_cast<i32>(r) - 1 <= pk) ? static_cast<i32>(k) - 1 : static_cast<i32>(p) - static_cast<i32>(r);
            for (i32 j = j1; j <= j2; ++j) {
                const f64 denominator = ndu[pk + 1][rk + j];
                a[s2][j] = denominator != 0.0 ? (a[s1][j] - a[s1][j - 1]) / denominator : 0.0;
                d += a[s2][j] * ndu[rk + j][pk];
            }
            if (static_cast<i32>(r) <= pk) {
                const f64 denominator = ndu[pk + 1][r];
                a[s2][k] = denominator != 0.0 ? -a[s1][k - 1] / denominator : 0.0;
                d += a[s2][k] * ndu[r][pk];
            }
            out[k * stride + r] = d;
            std::swap(s1, s2);
        }
    }
    f64 factor = static_cast<f64>(p);
    for (u32 k = 1; k <= order; ++k) {
        for (u32 j = 0; j <= p; ++j) {
            out[k * stride + j] *= factor;
        }
        factor *= static_cast<f64>(p) - static_cast<f64>(k);
    }
}

namespace {

// Maps the knots affinely so that [knots[first], knots[last]] becomes `domain` (the shape is unchanged).
void MapToDomain(std::vector<f64>& knots, f64 from, f64 to, const std::optional<glm::dvec2>& domain) {
    if (!domain || (from == domain->x && to == domain->y)) {
        return;
    }
    const f64 scale = (domain->y - domain->x) / (to - from);
    for (f64& k : knots) {
        k = domain->x + (k - from) * scale;
    }
}

} // namespace

NurbsCurve BuildNurbsCurve(const CurveData& curve) {
    NurbsCurve result;
    result.degree = CurveDegree(curve);
    const bool bezier = curve.kind == CurveKind::Bezier;
    const bool closed = !bezier && curve.closed;
    const u32 count = static_cast<u32>(curve.points.size());
    const std::vector<f64> noKnots;
    result.knots = ExpandKnots(bezier, closed, count, result.degree,
                               curve.kind == CurveKind::BSpline ? curve.knots : noKnots);
    result.points.reserve(count + (closed ? result.degree : 0));
    for (const glm::dvec4& p : curve.points) {
        result.points.push_back(Weighted(p));
    }
    if (closed) {
        for (u32 i = 0; i < result.degree; ++i) {
            result.points.push_back(result.points[i % count]);
        }
    }
    result.periodic = closed;
    MapToDomain(result.knots, result.knots[result.degree], result.knots[result.points.size()], curve.domain);
    result.start = result.knots[result.degree];
    result.end = result.knots[result.points.size()];
    return result;
}

NurbsSurface BuildNurbsSurface(const SurfaceData& surface) {
    NurbsSurface result;
    result.degree = SurfaceDegree(surface);
    const bool bezier = surface.kind == SurfaceKind::Bezier;
    const glm::bvec2 closed{!bezier && surface.closed.x, !bezier && surface.closed.y};
    result.knotsU = ExpandKnots(bezier, closed.x, surface.size.x, result.degree.x, surface.knotsU);
    result.knotsV = ExpandKnots(bezier, closed.y, surface.size.y, result.degree.y, surface.knotsV);
    result.size = {surface.size.x + (closed.x ? result.degree.x : 0), surface.size.y + (closed.y ? result.degree.y : 0)};
    result.points.resize(static_cast<usize>(result.size.x) * result.size.y);
    for (u32 v = 0; v < result.size.y; ++v) {
        for (u32 u = 0; u < result.size.x; ++u) {
            const u32 su = u % surface.size.x;
            const u32 sv = v % surface.size.y;
            result.points[static_cast<usize>(v) * result.size.x + u] =
                Weighted(surface.points[static_cast<usize>(sv) * surface.size.x + su]);
        }
    }
    result.periodic = closed;
    MapToDomain(result.knotsU, result.knotsU[result.degree.x], result.knotsU[result.size.x], surface.domainU);
    MapToDomain(result.knotsV, result.knotsV[result.degree.y], result.knotsV[result.size.y], surface.domainV);
    result.start = {result.knotsU[result.degree.x], result.knotsV[result.degree.y]};
    result.end = {result.knotsU[result.size.x], result.knotsV[result.size.y]};
    return result;
}

CurveSample EvaluateCurve(const NurbsCurve& curve, f64 t, u32 order) {
    order = std::min(order, kMaxOrder);
    t = std::clamp(t, curve.start, curve.end);
    const u32 p = curve.degree;
    const u32 count = static_cast<u32>(curve.points.size());
    const u32 span = FindKnotSpan(count, p, t, curve.knots);
    std::array<f64, (kMaxOrder + 1) * kBasisSize> ders{};
    BasisFunctionDerivatives(span, t, p, order, curve.knots, ders);
    // Homogeneous derivatives A^(k) (xyz) and w^(k).
    std::array<glm::dvec4, kMaxOrder + 1> h{};
    for (u32 k = 0; k <= order; ++k) {
        for (u32 j = 0; j <= p; ++j) {
            h[k] += ders[k * (p + 1) + j] * curve.points[span - p + j];
        }
    }
    // Rational derivatives (The NURBS Book A4.2).
    CurveSample sample;
    const f64 w = h[0].w;
    sample.position = glm::dvec3(h[0]) / w;
    if (order >= 1) {
        sample.d1 = (glm::dvec3(h[1]) - h[1].w * sample.position) / w;
    }
    if (order >= 2) {
        sample.d2 = (glm::dvec3(h[2]) - 2.0 * h[1].w * sample.d1 - h[2].w * sample.position) / w;
    }
    return sample;
}

glm::dvec3 CurvePoint(const NurbsCurve& curve, f64 t) {
    return EvaluateCurve(curve, t, 0).position;
}

namespace {

// Position and first partial derivatives at (u, v), without the normal.
SurfaceSample EvaluateSurfaceDerivatives(const NurbsSurface& s, f64 u, f64 v) {
    const u32 pu = s.degree.x;
    const u32 pv = s.degree.y;
    const u32 spanU = FindKnotSpan(s.size.x, pu, u, s.knotsU);
    const u32 spanV = FindKnotSpan(s.size.y, pv, v, s.knotsV);
    std::array<f64, 2 * kBasisSize> nu{};
    std::array<f64, 2 * kBasisSize> nv{};
    BasisFunctionDerivatives(spanU, u, pu, 1, s.knotsU, nu);
    BasisFunctionDerivatives(spanV, v, pv, 1, s.knotsV, nv);
    glm::dvec4 a{0.0};
    glm::dvec4 au{0.0};
    glm::dvec4 av{0.0};
    for (u32 l = 0; l <= pv; ++l) {
        glm::dvec4 row{0.0};
        glm::dvec4 rowU{0.0};
        const usize base = static_cast<usize>(spanV - pv + l) * s.size.x + (spanU - pu);
        for (u32 k = 0; k <= pu; ++k) {
            row += nu[k] * s.points[base + k];
            rowU += nu[(pu + 1) + k] * s.points[base + k];
        }
        a += nv[l] * row;
        au += nv[l] * rowU;
        av += nv[(pv + 1) + l] * row;
    }
    SurfaceSample sample;
    sample.position = glm::dvec3(a) / a.w;
    sample.du = (glm::dvec3(au) - au.w * sample.position) / a.w;
    sample.dv = (glm::dvec3(av) - av.w * sample.position) / a.w;
    return sample;
}

} // namespace

SurfaceSample EvaluateSurface(const NurbsSurface& surface, f64 u, f64 v) {
    u = std::clamp(u, surface.start.x, surface.end.x);
    v = std::clamp(v, surface.start.y, surface.end.y);
    SurfaceSample sample = EvaluateSurfaceDerivatives(surface, u, v);
    const glm::dvec3 n = glm::cross(sample.dv, sample.du);
    const f64 scale = glm::length(sample.du) * glm::length(sample.dv);
    if (glm::length(n) > 1e-9 * std::max(scale, 1e-300) && glm::length(n) > 1e-300) {
        sample.normal = glm::normalize(n);
        return sample;
    }
    // Degenerate (a collapsed edge or a pole): use the normal slightly inside the domain.
    const glm::dvec2 extent = surface.end - surface.start;
    const glm::dvec2 centre = surface.start + 0.5 * extent;
    for (const f64 step : {1e-4, 1e-3, 1e-2}) {
        const f64 iu = u + (centre.x - u) * step * 2.0;
        const f64 iv = v + (centre.y - v) * step * 2.0;
        const SurfaceSample inner = EvaluateSurfaceDerivatives(surface, iu, iv);
        const glm::dvec3 innerNormal = glm::cross(inner.dv, inner.du);
        if (glm::length(innerNormal) > 1e-300) {
            sample.normal = glm::normalize(innerNormal);
            return sample;
        }
    }
    sample.normal = {0.0, 1.0, 0.0};
    return sample;
}

ControlBounds ComputeControlBounds(std::span<const glm::dvec4> points) {
    ControlBounds bounds;
    if (points.empty()) {
        return bounds;
    }
    // Ritter: start from the two points farthest apart (approximately), then grow to contain every point.
    auto xyz = [&](usize i) { return glm::dvec3(points[i]); };
    usize a = 0;
    usize b = 0;
    for (usize i = 1; i < points.size(); ++i) {
        if (glm::distance(xyz(i), xyz(0)) > glm::distance(xyz(a), xyz(0))) {
            a = i;
        }
    }
    for (usize i = 0; i < points.size(); ++i) {
        if (glm::distance(xyz(i), xyz(a)) > glm::distance(xyz(b), xyz(a))) {
            b = i;
        }
    }
    bounds.center = 0.5 * (xyz(a) + xyz(b));
    bounds.radius = 0.5 * glm::distance(xyz(a), xyz(b));
    for (usize i = 0; i < points.size(); ++i) {
        const f64 d = glm::distance(xyz(i), bounds.center);
        if (d > bounds.radius) {
            const f64 grown = 0.5 * (bounds.radius + d);
            bounds.center += (grown - bounds.radius) / d * (xyz(i) - bounds.center);
            bounds.radius = grown;
        }
    }
    bounds.radius *= 1.0 + 1e-9; // rounding
    return bounds;
}

} // namespace vt
