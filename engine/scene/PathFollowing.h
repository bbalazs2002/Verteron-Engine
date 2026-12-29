#pragma once

// The PathFollower system: moves nodes along their curves at constant speed (by arc length) and turns them
// along the curve (scene/SceneComponents.h). Runs in the game (player, editor Play mode) every frame.

#include "core/Base.h"
#include "ecs/World.h"
#include "geometry/curves/GeometryLibrary.h"

namespace vt {

// Advances every PathFollower by `deltaSeconds` and writes its node's LocalTransform position (and
// rotation if `orient`). Followers whose curve does not exist are left alone.
void UpdatePathFollowers(World& world, const GeometryLibrary& library, f32 deltaSeconds);

// The distance after moving `delta` along a curve of `length`: wraps for loops and closed curves, clamps
// otherwise.
f64 AdvanceDistance(f64 distance, f64 delta, f64 length, bool wrap);

} // namespace vt
