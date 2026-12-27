#include "geometry/MeshTopology.h"

#include <unordered_map>

namespace vt {

bool IsClosedManifold(std::span<const u32> triangleIndices) {
    if (triangleIndices.empty() || triangleIndices.size() % 3 != 0) {
        return false;
    }
    std::unordered_map<u64, u32> directed;
    directed.reserve(triangleIndices.size());
    const auto key = [](u32 a, u32 b) { return (static_cast<u64>(a) << 32) | b; };
    for (usize t = 0; t < triangleIndices.size(); t += 3) {
        const u32 v[3] = {triangleIndices[t], triangleIndices[t + 1], triangleIndices[t + 2]};
        if (v[0] == v[1] || v[1] == v[2] || v[0] == v[2]) {
            return false; // degenerate triangle
        }
        for (int e = 0; e < 3; ++e) {
            if (++directed[key(v[e], v[(e + 1) % 3])] > 1) {
                return false; // edge used twice in the same direction: non-manifold or flipped
            }
        }
    }
    for (const auto& [edge, count] : directed) {
        const u32 a = static_cast<u32>(edge >> 32);
        const u32 b = static_cast<u32>(edge & 0xFFFFFFFFu);
        if (directed.find(key(b, a)) == directed.end()) {
            return false; // boundary edge
        }
    }
    return true;
}

} // namespace vt
