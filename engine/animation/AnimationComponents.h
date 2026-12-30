#pragma once

// The Animator component (docs/Architecture.md 5.8): plays an animation clip (AnimationLibrary id) on its
// entity and the entity's named descendants. The Animator system (animation/Animator.h) advances `time` and
// writes the sampled values into the components every frame of the game (Play mode, exported games).
// Game code starts, stops and seeks a clip by setting the fields.

#include "core/reflection/Reflection.h"

namespace vt {

enum class AnimationWrap : u32 { Once = 0, Loop = 1, PingPong = 2 };

struct Animator {
    u32 clip = 0;                                   // AnimationLibrary id, 0 = none
    u32 wrap = static_cast<u32>(AnimationWrap::Loop); // AnimationWrap
    f32 time = 0.0f;  // playback position in seconds (PingPong: 0 .. 2 x duration, the second half plays backwards)
    f32 speed = 1.0f; // playback rate (negative: backwards)
    bool playing = true; // Once stops (clears it) at the end
};
static_assert(sizeof(Animator) == 20 && alignof(Animator) == 4, "game code sees vt::Animator with this layout (sdk.h)");

class ComponentRegistry;
void RegisterAnimationComponents(ComponentRegistry& registry);

} // namespace vt

VT_COMPONENT(vt::Animator, 1, VT_FIELD(clip, vt::AssetRef(vt::AssetKind::Animation)),
             VT_FIELD(wrap, vt::EnumNames("Once\0Loop\0Ping pong\0")), VT_FIELD(time),
             VT_FIELD(speed, vt::Range(-100.0f, 100.0f)), VT_FIELD(playing));
