#pragma once

// View frustum planes extracted from a view-projection matrix (Gribb-Hartmann), for clip depth 0..1.
// Mirrors engine/shaders/scene/frame.wgsl's sphere test so that CPU and GPU culling agree.

#include <array>

#include <glm/glm.hpp>

namespace vt {

struct Frustum {
    // left, right, bottom, top, near, far; xyz = inward normal (normalized), w = distance.
    std::array<glm::vec4, 6> planes;

    static Frustum FromViewProjection(const glm::mat4& viewProjection) {
        const glm::mat4 m = glm::transpose(viewProjection); // rows of the matrix as columns
        Frustum f{};
        f.planes[0] = m[3] + m[0];
        f.planes[1] = m[3] - m[0];
        f.planes[2] = m[3] + m[1];
        f.planes[3] = m[3] - m[1];
        f.planes[4] = m[2]; // depth >= 0
        f.planes[5] = m[3] - m[2];
        for (glm::vec4& p : f.planes) {
            p /= glm::length(glm::vec3(p));
        }
        return f;
    }

    bool IntersectsSphere(const glm::vec3& center, float radius) const {
        for (const glm::vec4& p : planes) {
            if (glm::dot(glm::vec3(p), center) + p.w < -radius) {
                return false;
            }
        }
        return true;
    }
};

} // namespace vt
