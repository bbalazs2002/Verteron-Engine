#include "render/Conemap.h"

#include <algorithm>
#include <cmath>

namespace vt {

std::vector<f32> GenerateConemap(const std::vector<f32>& heights, u32 width, u32 height,
                                 const ConemapOptions& options) {
    std::vector<f32> tangents(static_cast<usize>(width) * height, options.maxTangent);
    if (width < 2 || height < 2) {
        return tangents;
    }
    const f32 scaleX = 1.0f / static_cast<f32>(width - 1);
    const f32 scaleY = 1.0f / static_cast<f32>(height - 1);
    const f32 halfDiagonal = options.conservative
                                 ? std::sqrt(2.0f) / (2.0f * static_cast<f32>(std::max(width - 1, height - 1)))
                                 : 0.0f;
    const i32 w = static_cast<i32>(width);
    const i32 h = static_cast<i32>(height);
    for (i32 y = 0; y < h; ++y) {
        for (i32 x = 0; x < w; ++x) {
            const f32 fx = heights[static_cast<usize>(y) * width + static_cast<usize>(x)];
            f32 minTan = options.maxTangent;
            auto consider = [&](i32 nx, i32 ny) {
                if (nx < 0 || nx >= w || ny < 0 || ny >= h) {
                    return false;
                }
                const f32 fy = heights[static_cast<usize>(ny) * width + static_cast<usize>(nx)];
                if (fy > fx) {
                    const f32 dx = static_cast<f32>(nx - x) * scaleX;
                    const f32 dy = static_cast<f32>(ny - y) * scaleY;
                    const f32 distance = std::max(0.0f, std::sqrt(dx * dx + dy * dy) - halfDiagonal);
                    minTan = std::min(minTan, distance / (fy - fx));
                }
                return true;
            };
            // Square rings of growing radius; stop once no taller texel could narrow the cone further.
            for (i32 r = 1; r < std::max(w, h); ++r) {
                const f32 ringDistance = std::max(0.0f, static_cast<f32>(r) * std::min(scaleX, scaleY) - halfDiagonal);
                if (fx >= 1.0f || ringDistance / (1.0f - fx) > minTan) {
                    break;
                }
                bool any = false;
                for (i32 j = -r; j <= r; ++j) {
                    any = consider(x - r, y + j) || any;
                    any = consider(x + r, y + j) || any;
                    if (j != -r && j != r) {
                        any = consider(x + j, y - r) || any;
                        any = consider(x + j, y + r) || any;
                    }
                }
                if (!any) {
                    break; // the ring is entirely outside the map
                }
            }
            tangents[static_cast<usize>(y) * width + static_cast<usize>(x)] = minTan;
        }
    }
    return tangents;
}

} // namespace vt
