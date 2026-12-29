#include "geometry/curves/CurveSweep.h"

#include <algorithm>
#include <cmath>

namespace vt {
namespace {

constexpr f64 kTau = 6.283185307179586;

glm::dvec3 SafeNormalize(const glm::dvec3& v, const glm::dvec3& fallback) {
    const f64 length = glm::length(v);
    return length > 1e-12 ? v / length : fallback;
}

glm::dvec3 Rotate(const glm::dvec3& v, const glm::dvec3& axis, f64 angle) {
    // Rodrigues' formula (axis is unit length).
    return v * std::cos(angle) + glm::cross(axis, v) * std::sin(angle) + axis * glm::dot(axis, v) * (1.0 - std::cos(angle));
}

struct ProfilePoint {
    glm::dvec2 offset; // along (binormal, normal)
    glm::dvec2 normal;
    f64 u;
};

// The profile in its plane, counter-clockwise from the binormal towards the normal. `edges` lists the
// consecutive point pairs that form the side strips (the rectangle's corners are split for hard edges);
// `outline` the corner points of the caps.
struct Profile {
    std::vector<ProfilePoint> points;
    std::vector<u32> edgeStarts; // an edge joins points[i] and points[i + 1]
    std::vector<glm::dvec2> outline;
};

Profile MakeProfile(const SweepSettings& settings) {
    Profile profile;
    const f64 rx = 0.5 * settings.width;
    const f64 ry = 0.5 * settings.height;
    if (settings.profile == SweepProfile::Rectangle) {
        const glm::dvec2 corners[4] = {{rx, -ry}, {rx, ry}, {-rx, ry}, {-rx, -ry}};
        const glm::dvec2 normals[4] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
        const f64 perimeter = 4.0 * (rx + ry);
        f64 u = 0.0;
        for (u32 side = 0; side < 4; ++side) {
            const glm::dvec2 a = corners[side];
            const glm::dvec2 b = corners[(side + 1) % 4];
            profile.edgeStarts.push_back(static_cast<u32>(profile.points.size()));
            profile.points.push_back({a, normals[side], u / std::max(perimeter, 1e-12)});
            u += glm::distance(a, b);
            profile.points.push_back({b, normals[side], u / std::max(perimeter, 1e-12)});
            profile.outline.push_back(a);
        }
        return profile;
    }
    const u32 segments = std::clamp(settings.segments, 3u, 64u);
    for (u32 j = 0; j <= segments; ++j) {
        const f64 angle = kTau * j / segments;
        const glm::dvec2 offset(rx * std::cos(angle), ry * std::sin(angle));
        // The ellipse normal: the gradient of (x/rx)^2 + (y/ry)^2.
        const glm::dvec2 normal = glm::normalize(glm::dvec2(std::cos(angle) / std::max(rx, 1e-12), std::sin(angle) / std::max(ry, 1e-12)));
        profile.points.push_back({offset, normal, static_cast<f64>(j) / segments});
        if (j < segments) {
            profile.edgeStarts.push_back(j);
            profile.outline.push_back(offset);
        }
    }
    return profile;
}

PackedVertex Pack(const glm::dvec3& position, const glm::dvec3& normal, glm::dvec2 uv) {
    PackedVertex v{};
    v.position[0] = static_cast<f32>(position.x);
    v.position[1] = static_cast<f32>(position.y);
    v.position[2] = static_cast<f32>(position.z);
    v.normal[0] = static_cast<f32>(normal.x);
    v.normal[1] = static_cast<f32>(normal.y);
    v.normal[2] = static_cast<f32>(normal.z);
    v.uv[0] = static_cast<f32>(uv.x);
    v.uv[1] = static_cast<f32>(uv.y);
    return v;
}

} // namespace

std::vector<CurveFrame> RotationMinimizingFrames(const NurbsCurve& curve, const ArcLengthTable& arcLength, u32 count) {
    count = std::max(count, 2u);
    const bool closed = curve.periodic;
    const f64 length = arcLength.Length();
    // Closed: one more frame at the end, to measure the angle left at the seam.
    const u32 steps = closed ? count : count - 1;
    std::vector<CurveFrame> frames(steps + 1);
    for (u32 i = 0; i <= steps; ++i) {
        const f64 distance = length * i / steps;
        const CurveSample sample = EvaluateCurve(curve, arcLength.ParameterAt(curve, distance), 1);
        frames[i].position = sample.position;
        frames[i].tangent = SafeNormalize(sample.d1, i > 0 ? frames[i - 1].tangent : glm::dvec3(0, 0, 1));
        frames[i].distance = distance;
    }
    // The first normal: world up in the normal plane (world x for a vertical start).
    const glm::dvec3 t0 = frames[0].tangent;
    glm::dvec3 up = std::abs(t0.y) > 0.999 ? glm::dvec3(1, 0, 0) : glm::dvec3(0, 1, 0);
    frames[0].normal = SafeNormalize(up - t0 * glm::dot(up, t0), glm::dvec3(1, 0, 0));
    // Double reflection: reflect the frame in the bisector plane of the chord, then in the one that maps the
    // reflected tangent onto the next tangent.
    for (u32 i = 0; i < steps; ++i) {
        const glm::dvec3 v1 = frames[i + 1].position - frames[i].position;
        const f64 c1 = glm::dot(v1, v1);
        glm::dvec3 r = frames[i].normal;
        glm::dvec3 t = frames[i].tangent;
        if (c1 > 1e-24) {
            r -= (2.0 / c1) * glm::dot(v1, r) * v1;
            t -= (2.0 / c1) * glm::dot(v1, t) * v1;
        }
        const glm::dvec3 v2 = frames[i + 1].tangent - t;
        const f64 c2 = glm::dot(v2, v2);
        if (c2 > 1e-24) {
            r -= (2.0 / c2) * glm::dot(v2, r) * v2;
        }
        const glm::dvec3 next = frames[i + 1].tangent;
        frames[i + 1].normal = SafeNormalize(r - next * glm::dot(r, next), frames[i].normal);
    }
    if (closed) {
        // The angle from the last normal to the first one around the (shared) tangent, spread over the length.
        const glm::dvec3& last = frames[steps].normal;
        const glm::dvec3& first = frames[0].normal;
        const f64 angle = std::atan2(glm::dot(glm::cross(last, first), frames[steps].tangent), glm::dot(last, first));
        for (u32 i = 1; i <= steps; ++i) {
            const f64 fraction = length > 0.0 ? frames[i].distance / length : 0.0;
            frames[i].normal = Rotate(frames[i].normal, frames[i].tangent, angle * fraction);
        }
        frames.pop_back(); // equals the first frame now
    }
    for (CurveFrame& frame : frames) {
        frame.binormal = glm::cross(frame.tangent, frame.normal);
    }
    return frames;
}

SweepMesh BuildSweepMesh(const NurbsCurve& curve, const ArcLengthTable& arcLength, const SweepSettings& settings) {
    SweepMesh mesh;
    const bool closed = curve.periodic;
    std::vector<CurveFrame> frames = RotationMinimizingFrames(curve, arcLength, std::clamp(settings.rings, 2u, 4096u));
    if (closed) {
        CurveFrame seam = frames.front(); // repeated for the texture seam (v = length there)
        seam.distance = arcLength.Length();
        frames.push_back(seam);
    }
    const Profile profile = MakeProfile(settings);
    const u32 ringSize = static_cast<u32>(profile.points.size());
    const f64 perimeter = settings.profile == SweepProfile::Rectangle ? 2.0 * (settings.width + settings.height)
                                                                     : kTau * 0.5 * (settings.width + settings.height) * 0.5;
    mesh.vertices.reserve(frames.size() * ringSize + (closed ? 0 : 2 * (profile.outline.size() + 1)));
    for (const CurveFrame& frame : frames) {
        for (const ProfilePoint& p : profile.points) {
            const glm::dvec3 position = frame.position + frame.binormal * p.offset.x + frame.normal * p.offset.y;
            const glm::dvec3 normal = glm::normalize(frame.binormal * p.normal.x + frame.normal * p.normal.y);
            mesh.vertices.push_back(Pack(position, normal, {p.u * perimeter * settings.uvScale, frame.distance * settings.uvScale}));
        }
    }
    for (u32 ring = 0; ring + 1 < frames.size(); ++ring) {
        for (const u32 j : profile.edgeStarts) {
            const u32 a = ring * ringSize + j;
            const u32 b = a + 1;
            const u32 c = a + ringSize;
            const u32 d = c + 1;
            mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
        }
    }
    if (!closed) {
        // Flat caps: a fan around the centre; the start faces backwards, the end forwards.
        const f64 rx = std::max(0.5 * settings.width, 1e-12);
        const f64 ry = std::max(0.5 * settings.height, 1e-12);
        for (const bool end : {false, true}) {
            const CurveFrame& frame = end ? frames.back() : frames.front();
            const glm::dvec3 normal = end ? frame.tangent : -frame.tangent;
            const u32 centre = static_cast<u32>(mesh.vertices.size());
            mesh.vertices.push_back(Pack(frame.position, normal, {0.5, 0.5}));
            for (const glm::dvec2& o : profile.outline) {
                mesh.vertices.push_back(Pack(frame.position + frame.binormal * o.x + frame.normal * o.y, normal,
                                             {0.5 + 0.5 * o.x / rx, 0.5 + 0.5 * o.y / ry}));
            }
            const u32 n = static_cast<u32>(profile.outline.size());
            for (u32 j = 0; j < n; ++j) {
                const u32 p = centre + 1 + j;
                const u32 q = centre + 1 + (j + 1) % n;
                if (end) {
                    mesh.indices.insert(mesh.indices.end(), {centre, q, p});
                } else {
                    mesh.indices.insert(mesh.indices.end(), {centre, p, q});
                }
            }
        }
    }
    std::vector<glm::vec3> positions;
    positions.reserve(mesh.vertices.size());
    for (const PackedVertex& v : mesh.vertices) {
        positions.emplace_back(v.position[0], v.position[1], v.position[2]);
    }
    mesh.bounds = ComputeBoundingSphere(positions, mesh.indices, 0, static_cast<u32>(mesh.indices.size()));
    return mesh;
}

} // namespace vt
