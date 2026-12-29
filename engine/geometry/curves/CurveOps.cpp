#include "geometry/curves/CurveOps.h"

#include <algorithm>
#include <vector>

#include "core/Format.h"
#include "geometry/curves/Nurbs.h"

namespace vt {
namespace {

std::vector<glm::dvec4> ToWeighted(const std::vector<glm::dvec4>& points) {
    std::vector<glm::dvec4> result;
    result.reserve(points.size());
    for (const glm::dvec4& p : points) {
        result.push_back({p.x * p.w, p.y * p.w, p.z * p.w, p.w});
    }
    return result;
}

glm::dvec4 FromWeighted(const glm::dvec4& p) {
    return {p.x / p.w, p.y / p.w, p.z / p.w, p.w};
}

std::vector<glm::dvec4> FromWeighted(const std::vector<glm::dvec4>& points) {
    std::vector<glm::dvec4> result;
    result.reserve(points.size());
    for (const glm::dvec4& p : points) {
        result.push_back(FromWeighted(p));
    }
    return result;
}

// A copy that keeps the curve's settings but not its interpolation data (its control points change).
CurveData Derived(const CurveData& curve) {
    CurveData result = curve;
    result.interpolated.reset();
    return result;
}

bool RequireValid(const CurveData& curve, CurveKind kind, std::string& error) {
    if (!ValidateCurve(curve, error)) {
        return false;
    }
    if (curve.kind != kind) {
        error = kind == CurveKind::Bezier ? "this operation needs a Bezier curve" : "this operation needs a B-spline";
        return false;
    }
    if (kind == CurveKind::BSpline && curve.closed) {
        error = "this operation needs an open B-spline";
        return false;
    }
    return true;
}

} // namespace

bool SplitBezier(const CurveData& curve, f64 t, CurveData& first, CurveData& second, std::string& error) {
    if (!RequireValid(curve, CurveKind::Bezier, error)) {
        return false;
    }
    if (!(t > 0.0 && t < 1.0)) {
        error = "the split parameter must be between 0 and 1";
        return false;
    }
    std::vector<glm::dvec4> column = ToWeighted(curve.points);
    const usize n = column.size() - 1;
    std::vector<glm::dvec4> left(n + 1);
    std::vector<glm::dvec4> right(n + 1);
    for (usize level = 0; level <= n; ++level) {
        left[level] = column[0];
        right[n - level] = column[n - level];
        for (usize j = 0; j < n - level; ++j) {
            column[j] = (1.0 - t) * column[j] + t * column[j + 1];
        }
    }
    first = Derived(curve);
    second = Derived(curve);
    first.points = FromWeighted(left);
    second.points = FromWeighted(right);
    return true;
}

bool ElevateBezier(CurveData& curve, std::string& error) {
    if (!RequireValid(curve, CurveKind::Bezier, error)) {
        return false;
    }
    const usize n = curve.points.size() - 1;
    if (n + 1 > kMaxCurveDegree) {
        error = Format("the degree cannot go above {}", kMaxCurveDegree);
        return false;
    }
    const std::vector<glm::dvec4> p = ToWeighted(curve.points);
    std::vector<glm::dvec4> q(n + 2);
    q[0] = p[0];
    q[n + 1] = p[n];
    for (usize k = 1; k <= n; ++k) {
        const f64 alpha = static_cast<f64>(k) / static_cast<f64>(n + 1);
        q[k] = alpha * p[k - 1] + (1.0 - alpha) * p[k];
    }
    curve.points = FromWeighted(q);
    curve.interpolated.reset();
    return true;
}

bool ReduceBezier(CurveData& curve, f64& deviation, std::string& error) {
    if (!RequireValid(curve, CurveKind::Bezier, error)) {
        return false;
    }
    const usize n = curve.points.size() - 1; // current degree
    if (n < 2) {
        error = "a Bezier curve of degree 1 cannot be reduced";
        return false;
    }
    const std::vector<glm::dvec4> p = ToWeighted(curve.points);
    const usize m = n - 1; // new degree, m + 1 points
    // Elevation: P_k = k/n R_{k-1} + (1 - k/n) R_k. Forward: R_k = (n P_k - k R_{k-1}) / (n - k).
    std::vector<glm::dvec4> forward(m + 1);
    forward[0] = p[0];
    for (usize k = 1; k <= m; ++k) {
        const f64 nk = static_cast<f64>(n);
        const f64 kk = static_cast<f64>(k);
        forward[k] = (nk * p[k] - kk * forward[k - 1]) / (nk - kk);
    }
    // Backward: R_{k-1} = (n P_k - (n - k) R_k) / k.
    std::vector<glm::dvec4> backward(m + 1);
    backward[m] = p[n];
    for (usize k = m; k >= 1; --k) {
        const f64 nk = static_cast<f64>(n);
        const f64 kk = static_cast<f64>(k);
        backward[k - 1] = (nk * p[k] - (nk - kk) * backward[k]) / kk;
    }
    // Join: the forward solution is accurate near the start, the backward one near the end. For an even
    // count the middle point is the average of both.
    std::vector<glm::dvec4> r(m + 1);
    for (usize k = 0; k <= m; ++k) {
        if (2 * k + 1 < m + 1) {
            r[k] = forward[k];
        } else if (2 * k + 1 > m + 1) {
            r[k] = backward[k];
        } else {
            r[k] = 0.5 * (forward[k] + backward[k]);
        }
    }
    // How far the result is from an exact reduction: re-elevate and compare with the input.
    deviation = 0.0;
    for (usize k = 0; k <= n; ++k) {
        const f64 alpha = static_cast<f64>(k) / static_cast<f64>(n);
        const glm::dvec4 elevated = (k > 0 ? alpha * r[k - 1] : glm::dvec4(0.0)) + (k <= m ? (1.0 - alpha) * r[k] : glm::dvec4(0.0));
        deviation = std::max(deviation, glm::distance(glm::dvec3(FromWeighted(elevated)), glm::dvec3(curve.points[k])));
    }
    for (const glm::dvec4& point : r) {
        if (!(point.w > 0.0)) {
            error = "the reduced curve would have a non-positive weight";
            return false;
        }
    }
    curve.points = FromWeighted(r);
    curve.interpolated.reset();
    return true;
}

bool InsertKnot(CurveData& curve, f64 t, std::string& error) {
    if (!RequireValid(curve, CurveKind::BSpline, error)) {
        return false;
    }
    if (curve.points.size() + 1 > kMaxCurvePoints) {
        error = Format("a curve may have at most {} control points", kMaxCurvePoints);
        return false;
    }
    const u32 p = curve.degree;
    std::vector<f64> knots = curve.knots.empty() ? UniformClampedKnots(static_cast<u32>(curve.points.size()), p) : curve.knots;
    const u32 count = static_cast<u32>(curve.points.size());
    if (!(t > knots[p] && t < knots[count])) {
        error = "the knot must be inside the curve's parameter range";
        return false;
    }
    const u32 multiplicity = static_cast<u32>(std::count(knots.begin(), knots.end(), t));
    if (multiplicity >= p) {
        error = Format("the knot {} is already repeated {} times (the degree)", t, multiplicity);
        return false;
    }
    const u32 k = FindKnotSpan(count, p, t, knots);
    const std::vector<glm::dvec4> pw = ToWeighted(curve.points);
    std::vector<glm::dvec4> q(count + 1);
    for (u32 i = 0; i <= k - p; ++i) {
        q[i] = pw[i];
    }
    for (u32 i = k - p + 1; i <= k - multiplicity; ++i) {
        const f64 alpha = (t - knots[i]) / (knots[i + p] - knots[i]);
        q[i] = alpha * pw[i] + (1.0 - alpha) * pw[i - 1];
    }
    for (u32 i = k - multiplicity + 1; i <= count; ++i) {
        q[i] = pw[i - 1];
    }
    knots.insert(knots.begin() + k + 1, t);
    curve.points = FromWeighted(q);
    curve.knots = std::move(knots);
    curve.interpolated.reset();
    return true;
}

bool SplitBSpline(const CurveData& curve, f64 t, CurveData& first, CurveData& second, std::string& error) {
    if (!RequireValid(curve, CurveKind::BSpline, error)) {
        return false;
    }
    const u32 p = curve.degree;
    CurveData work = Derived(curve);
    if (work.knots.empty()) {
        work.knots = UniformClampedKnots(static_cast<u32>(work.points.size()), p);
    }
    const u32 count = static_cast<u32>(work.points.size());
    if (!(t > work.knots[p] && t < work.knots[count])) {
        error = "the split parameter must be inside the curve's parameter range";
        return false;
    }
    while (static_cast<u32>(std::count(work.knots.begin(), work.knots.end(), t)) < p) {
        if (!InsertKnot(work, t, error)) {
            return false;
        }
    }
    // The knots equal to t now occupy [a, a + p); control point a - 1 lies on the curve at t.
    const usize a = static_cast<usize>(std::find(work.knots.begin(), work.knots.end(), t) - work.knots.begin());
    first = Derived(curve);
    second = Derived(curve);
    first.points.assign(work.points.begin(), work.points.begin() + static_cast<std::ptrdiff_t>(a));
    first.knots.assign(work.knots.begin(), work.knots.begin() + static_cast<std::ptrdiff_t>(a + p));
    first.knots.push_back(t);
    second.points.assign(work.points.begin() + static_cast<std::ptrdiff_t>(a - 1), work.points.end());
    second.knots.assign(p + 1, t);
    second.knots.insert(second.knots.end(), work.knots.begin() + static_cast<std::ptrdiff_t>(a + p), work.knots.end());
    if (!ValidateCurve(first, error) || !ValidateCurve(second, error)) {
        error = "the split leaves a piece too short for the degree: " + error;
        return false;
    }
    return true;
}

} // namespace vt
