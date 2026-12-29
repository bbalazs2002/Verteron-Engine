#pragma once

// Arc length of a curve and the inverse mapping (distance -> parameter), for constant-speed movement
// (PathFollower) and the curve queries of game code; and the closest point of a curve to a point.

#include <vector>

#include "geometry/curves/Nurbs.h"

namespace vt {

class ArcLengthTable {
public:
    ArcLengthTable() = default;
    // Integrates |C'(t)| over every knot span split into `piecesPerSpan` pieces (5-point Gauss-Legendre each).
    explicit ArcLengthTable(const NurbsCurve& curve, u32 piecesPerSpan = 8);

    f64 Length() const { return m_distances.empty() ? 0.0 : m_distances.back(); }
    // The parameter at `distance` along the curve (clamped to [0, Length()]), refined with Newton steps.
    f64 ParameterAt(const NurbsCurve& curve, f64 distance) const;
    // The distance along the curve at parameter t.
    f64 DistanceAt(const NurbsCurve& curve, f64 t) const;

    const std::vector<f64>& Parameters() const { return m_params; }

private:
    std::vector<f64> m_params;    // increasing, from start to end
    std::vector<f64> m_distances; // the distance at each parameter
};

struct ClosestPoint {
    f64 t = 0.0;
    glm::dvec3 position{0.0};
    f64 distance = 0.0;
};

// The point of the curve closest to `point`: the best of dense samples, refined with Newton's method.
ClosestPoint FindClosestPoint(const NurbsCurve& curve, const glm::dvec3& point);

} // namespace vt
