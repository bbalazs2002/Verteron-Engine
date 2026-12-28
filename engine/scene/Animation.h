#pragma once

// Built-in gameplay systems that need no user code (until user modules arrive in M5).

#include "ecs/World.h"

namespace vt {

// Advances every Spin by `deltaSeconds` (rotation about the local axis, applied before the current
// rotation, so the node turns in place).
void UpdateSpin(World& world, f32 deltaSeconds);

} // namespace vt
