#include "geometry/curves/ArcLength.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace vt {
namespace {

// 5-point Gauss-Legendre nodes and weights on [-1, 1].
constexpr std::array<f64, 5> kNodes{0.0, -0.5384693101056831, 0.5384693101056831, -0.9061798459386640,
                                    0.9061798459386640};
constexpr std::array<f64, 5> kWeights{0.5688888888888889, 0.4786286704993665, 0.4786286704993665,
                                      0.2369268850561891, 0.2369268850561891};

f64 Speed(const NurbsCurve& curve, f64 t) {
    return glm::length(EvaluateCurve(curve, t, 1).d1);
}

f64 Integrate(const NurbsCurve& curve, f64 a, f64 b) {
    const f64 half = 0.5 * (b - a);
    const f64 mid = 0.5 * (a + b);
    f64 sum = 0.0;
    for (usize i = 0; i < kNodes.size(); ++i) {
        sum += kWeights[i] * Speed(curve, mid + half * kNodes[i]);
    }
    return sum * half;
}

// The distinct knot values inside the curve's domain, start and end included.
std::vector<f64> Breaks(const NurbsCurve& curve) {
    std::vector<f64> breaks;
    for (const f64 knot : curve.knots) {
        if (knot >= curve.start && knot <= curve.end && (breaks.empty() || knot > breaks.back())) {
            breaks.push_back(knot);
        }
    }
    return breaks;
}

} // namespace

ArcLengthTable::ArcLengthTable(const NurbsCurve& curve, u32 piecesPerSpan) {
    piecesPerSpan = std::max(piecesPerSpan, 1u);
    const std::vector<f64> breaks = Breaks(curve);
    m_params.push_back(curve.start);
    m_distances.push_back(0.0);
    for (usize b = 0; b + 1 < breaks.size(); ++b) {
        for (u32 k = 1; k <= piecesPerSpan; ++k) {
            const f64 a = m_params.back();
            const f64 t = breaks[b] + (breaks[b + 1] - breaks[b]) * static_cast<f64>(k) / static_cast<f64>(piecesPerSpan);
            m_distances.push_back(m_distances.back() + Integrate(curve, a, t));
            m_params.push_back(t);
        }
    }
}

f64 ArcLengthTable::ParameterAt(const NurbsCurve& curve, f64 distance) const {
    if (m_params.size() < 2) {
        return curve.start;
    }
    distance = std::clamp(distance, 0.0, Length());
    const usize upper = static_cast<usize>(std::upper_bound(m_distances.begin(), m_distances.end(), distance) - m_distances.begin());
    const usize i = std::min(upper == 0 ? 0 : upper - 1, m_params.size() - 2);
    const f64 t0 = m_params[i];
    const f64 t1 = m_params[i + 1];
    const f64 s0 = m_distances[i];
    const f64 s1 = m_distances[i + 1];
    if (s1 <= s0) {
        return t0;
    }
    f64 t = t0 + (t1 - t0) * (distance - s0) / (s1 - s0);
    for (int iteration = 0; iteration < 4; ++iteration) {
        const f64 speed = Speed(curve, t);
        if (speed < 1e-12) {
            break;
        }
        const f64 error = s0 + Integrate(curve, t0, t) - distance;
        t = std::clamp(t - error / speed, t0, t1);
        if (std::abs(error) < 1e-12 * std::max(1.0, Length())) {
            break;
        }
    }
    return t;
}

f64 ArcLengthTable::DistanceAt(const NurbsCurve& curve, f64 t) const {
    if (m_params.size() < 2) {
        return 0.0;
    }
    t = std::clamp(t, m_params.front(), m_params.back());
    const usize upper = static_cast<usize>(std::upper_bound(m_params.begin(), m_params.end(), t) - m_params.begin());
    const usize i = std::min(upper == 0 ? 0 : upper - 1, m_params.size() - 2);
    return m_distances[i] + Integrate(curve, m_params[i], t);
}

ClosestPoint FindClosestPoint(const NurbsCurve& curve, const glm::dvec3& point) {
    const std::vector<f64> breaks = Breaks(curve);
    constexpr u32 kSamplesPerSpan = 16;
    ClosestPoint best;
    best.distance = HUGE_VAL;
    auto consider = [&](f64 t) {
        const glm::dvec3 p = CurvePoint(curve, t);
        const f64 d = glm::distance(p, point);
        if (d < best.distance) {
            best = {t, p, d};
        }
    };
    for (usize b = 0; b + 1 < breaks.size(); ++b) {
        for (u32 k = 0; k < kSamplesPerSpan; ++k) {
            consider(breaks[b] + (breaks[b + 1] - breaks[b]) * static_cast<f64>(k) / kSamplesPerSpan);
        }
    }
    consider(curve.end);
    // Newton on f(t) = C'(t) . (C(t) - P).
    f64 t = best.t;
    const f64 period = curve.end - curve.start;
    for (int iteration = 0; iteration < 8; ++iteration) {
        const CurveSample s = EvaluateCurve(curve, t, 2);
        const glm::dvec3 diff = s.position - point;
        const f64 f = glm::dot(s.d1, diff);
        const f64 df = glm::dot(s.d2, diff) + glm::dot(s.d1, s.d1);
        if (std::abs(df) < 1e-300) {
            break;
        }
        f64 next = t - f / df;
        if (curve.periodic) {
            next = curve.start + std::fmod(next - curve.start + 2.0 * period, period);
        } else {
            next = std::clamp(next, curve.start, curve.end);
        }
        if (std::abs(next - t) < 1e-14 * std::max(1.0, period)) {
            t = next;
            break;
        }
        t = next;
    }
    consider(t);
    return best;
}

} // namespace vt
