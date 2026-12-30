#pragma once

// The Animator system (docs/Architecture.md 5.8): advances every playing Animator and writes its clip's
// values into the components of the entity and its named descendants. Runs in the game (Play mode, the
// player) every frame; a stopped Animator still holds its pose (game code can seek it by setting `time`).
// The editor also applies a clip at one time to preview it (ApplyClip).

#include <string_view>

#include "animation/AnimationClip.h"
#include "animation/AnimationComponents.h"
#include "animation/AnimationLibrary.h"
#include "ecs/World.h"

namespace vt {

// Advances every Animator by `deltaSeconds` and applies its clip. Missing clips, targets, components and
// fields are skipped (a clip may outlive the entities it was made for).
void UpdateAnimators(World& world, const AnimationLibrary& library, f32 deltaSeconds);

// The time within the clip that an Animator at `time` shows (wrapped or clamped by `wrap`).
f32 ClipTime(f32 time, f32 duration, AnimationWrap wrap);
// Advances `animator` by `deltaSeconds` over a clip of `duration` (Once clears `playing` at either end).
void AdvanceAnimator(Animator& animator, f32 duration, f32 deltaSeconds);

// Writes the clip's values at clip time `time` into `root` and its named descendants. Returns the number of
// tracks applied.
u32 ApplyClip(World& world, Entity root, const AnimationClip& clip, f32 time);

// The descendant of `root` at a Name path ("Arm/Hand"; "" is `root` itself), or null.
Entity FindDescendant(const World& world, Entity root, std::string_view path);

} // namespace vt
