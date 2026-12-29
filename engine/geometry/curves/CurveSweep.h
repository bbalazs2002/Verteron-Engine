#pragma once

// A profile swept along a curve (docs/CurvesAndSurfaces.md 4.3, CurveSweep): tubes, rails, roads. The
// profile follows rotation-minimizing frames (Wang, Jüttler, Zheng, Liu: "Computation of rotation
// minimizing frames", ACM TOG 2008, the double reflection method), sampled at equal arc lengths, so it does
// not twist around the curve; on a closed curve the remaining angle at the seam is spread evenly over the
// length, so the tube joins without a step.
//
// The frames are sequential by nature (each one is reflected from the previous one), so the mesh is built
// on the CPU (in double) when the curve or the settings change, then uploaded as a procedural mesh.

#include <vector>

#include "geometry/MeshPacking.h"
#include "geometry/curves/ArcLength.h"

namespace vt {

struct CurveFrame {
    glm::dvec3 position{0.0};
    glm::dvec3 tangent{0.0, 0.0, 1.0};
    glm::dvec3 normal{0.0, 1.0, 0.0};   // the profile's "up"
    glm::dvec3 binormal{1.0, 0.0, 0.0}; // cross(tangent, normal)
    f64 distance = 0.0;                 // arc length from the start
};

// `count` frames at equal arc lengths from the start to the end (open) or around the curve (closed: the
// frame at the end equals the first one and is not repeated). The first normal is the world up projected
// onto the normal plane (the world x axis if the tangent is vertical).
std::vector<CurveFrame> RotationMinimizingFrames(const NurbsCurve& curve, const ArcLengthTable& arcLength, u32 count);

enum class SweepProfile : u32 { Circle = 0, Rectangle = 1 };

struct SweepSettings {
    SweepProfile profile = SweepProfile::Circle;
    f64 width = 0.3;   // profile size along the binormal
    f64 height = 0.3;  // along the normal
    u32 segments = 12; // circle: points around the profile (3..64); the rectangle always has four sides
    u32 rings = 128;   // frames along the curve (2..4096)
    f64 uvScale = 1.0; // texture repeats per unit of length along the curve (v) and around the profile (u)
};

struct SweepMesh {
    std::vector<PackedVertex> vertices;
    std::vector<u32> indices; // triangle list, outward facing (counter-clockwise seen from outside)
    BoundingSphere bounds;
};

// The swept mesh in the curve's local space. Open curves get flat caps at both ends.
SweepMesh BuildSweepMesh(const NurbsCurve& curve, const ArcLengthTable& arcLength, const SweepSettings& settings);

} // namespace vt
