#pragma once

// Cone maps for cone step mapping (port of the thesis' Comp_Conemap.comp). For every texel the map
// stores the height and the tangent of the widest upward cone (apex at the texel's surface point) that
// contains no part of the heightfield; a ray inside the cone can safely advance to its boundary.
//
// This CPU implementation is the reference for engine/shaders/relief/conemap_generate.wgsl: the same
// algorithm and the same distance convention (uv = texel / (size - 1)), so results can be compared.

#include <vector>

#include "core/Base.h"

namespace vt {

struct ConemapOptions {
    // Subtract half a texel diagonal from every distance so the cone is safe for any point inside the
    // texel, not only its centre (the GPU sampling is nearest or min-of-4, so this matters).
    bool conservative = true;
    f32 maxTangent = 1.0f; // 45 degrees: the widest cone stored
    // Tileable height maps: neighbours wrap around the edges (the map repeats), so cones stay safe where
    // tiles meet.
    bool wrap = false;
};

// `heights` are row-major, 0..1. Returns the cone tangent per texel.
std::vector<f32> GenerateConemap(const std::vector<f32>& heights, u32 width, u32 height,
                                 const ConemapOptions& options = {});

} // namespace vt
