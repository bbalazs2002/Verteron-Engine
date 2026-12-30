#pragma once

// Keyframe animation clips (docs/Architecture.md 5.8): a clip animates reflected component fields of an
// entity and of its named descendants. Each track holds the keys of one field: times in seconds and 1-4
// floats per key, interpolated by step, linear or smooth (cubic Hermite with Catmull-Rom tangents). Rotation
// tracks (quaternion fields) are blended on the shortest arc and kept normalized. Plain data: the Animator
// system (animation/Animator.h) samples clips and writes the values into the components.

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/Base.h"
#include "core/reflection/Reflection.h"

namespace vt {

enum class KeyInterpolation : u8 { Step, Linear, Smooth };
inline constexpr u32 kKeyInterpolationCount = 3;

inline constexpr u32 kMaxAnimationTracks = 1024;
inline constexpr u32 kMaxTrackKeys = 65536;

struct AnimationTrack {
    std::string target;    // descendant path by Name relative to the animated entity ("Arm/Hand"); empty: itself
    std::string component; // registered component name, e.g. "vt::LocalTransform"
    std::string field;     // reflected field name, e.g. "position"
    KeyInterpolation interpolation = KeyInterpolation::Linear;
    u32 width = 1;            // floats per key (1-4; a quaternion is x, y, z, w)
    std::vector<f32> times;   // strictly increasing, >= 0
    std::vector<f32> values;  // times.size() * width

    usize KeyCount() const { return times.size(); }
    bool operator==(const AnimationTrack&) const = default;
};

struct AnimationClip {
    f32 duration = 1.0f; // seconds, > 0: where looping wraps
    std::vector<AnimationTrack> tracks;

    bool operator==(const AnimationClip&) const = default;
};

// Empty if the clip is valid, otherwise the first problem.
std::string ValidateClip(const AnimationClip& clip);

// The field types a track can animate, with the floats per key (0: not animatable). Bool, I32 and U32
// fields are animated too (always stepped; integers are rounded).
u32 AnimatableWidth(FieldType type);
bool IsRotationField(FieldType type);

// Samples a track at `time` (clamped to the first and last key) into out[0 .. width). `rotation`: the values
// are quaternions (x, y, z, w).
void SampleTrack(const AnimationTrack& track, f32 time, bool rotation, f32 out[4]);

// Reads and writes a field's value as floats (AnimatableWidth(field.type) of them; quaternions as x, y, z, w).
// Write returns false for types that cannot be animated.
bool ReadFieldFloats(const FieldInfo& field, const u8* component, f32 out[4]);
bool WriteFieldFloats(const FieldInfo& field, u8* component, const f32 values[4]);

// ---- Editing helpers (the editor's Animation panel, game tools) ----
// The track for (target, component, field), or null.
AnimationTrack* FindTrack(AnimationClip& clip, std::string_view target, std::string_view component, std::string_view field);
// Sets the key at `time` (replaces a key closer than `tolerance`, else inserts it in order); creates the track if
// needed. `values` holds `width` floats. Returns false if an existing track has a different width.
bool SetKey(AnimationClip& clip, std::string_view target, std::string_view component, std::string_view field, u32 width,
            bool stepped, f32 time, std::span<const f32> values, f32 tolerance = 1e-4f);
// Removes the key of `track` closest to `time` within `tolerance`; drops a track that has no keys left.
bool RemoveKey(AnimationClip& clip, usize track, f32 time, f32 tolerance);

} // namespace vt
