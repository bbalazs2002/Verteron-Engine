#pragma once

#include "core/Base.h"

namespace vt {

// One pass of the recorded frame, for tools (the editor's Compute Passes panel).
struct RenderPassInfo {
    const char* name;
    bool compute;       // compute dispatch (GPU-side work) or render pass
    const char* detail; // workgroup size, targets
    bool active;        // recorded in the current configuration
};

} // namespace vt
