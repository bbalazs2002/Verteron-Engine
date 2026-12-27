#pragma once

#include <span>

#include "core/Base.h"

namespace vt {

// True if the triangle list (indices into a shared position array) describes a closed, consistently
// oriented 2-manifold: every directed edge occurs exactly once and its reverse occurs exactly once.
bool IsClosedManifold(std::span<const u32> triangleIndices);

} // namespace vt
