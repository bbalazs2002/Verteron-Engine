#pragma once

// The .vtanim asset file (docs/Architecture.md 5.8): JSON, read tolerantly like curve files (unknown fields
// are skipped with a warning), validated with ValidateClip.
//
//   {"format": "verteron.animation", "version": 1, "duration": 2,
//    "tracks": [{"target": "", "component": "vt::LocalTransform", "field": "position",
//                "interpolation": "linear", "keys": [[0, x, y, z], [1.5, x, y, z]]}]}
//
// A key is [time, value...]: every key of a track has the same number of values (1-4; a quaternion is
// x, y, z, w). "target" is a descendant path by Name ("Arm/Hand"); missing or "" means the animated entity.
// "interpolation" is "step", "linear" (the default) or "smooth".

#include <string>
#include <string_view>
#include <vector>

#include "animation/AnimationClip.h"

namespace vt {

inline constexpr std::string_view kAnimationFormat = "verteron.animation";
inline constexpr u32 kAnimationFormatVersion = 1;
inline constexpr std::string_view kAnimationExtension = ".vtanim";

struct AnimationFileResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;
    AnimationClip clip;
};

AnimationFileResult ParseAnimationFile(std::string_view text);
std::string WriteAnimationFile(const AnimationClip& clip);

std::string_view KeyInterpolationName(KeyInterpolation interpolation);

} // namespace vt
