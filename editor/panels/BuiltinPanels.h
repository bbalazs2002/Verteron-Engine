#pragma once

#include <memory>

#include "core/LogCapture.h"
#include "core/PanelRegistry.h"

namespace vt::editor {

// Registers the M3 panels (Outliner, Compute Passes, Viewport, Content Browser, Output Log, Details).
// The order is the Window menu's order.
void RegisterBuiltinPanels(PanelRegistry& registry, std::shared_ptr<LogBuffer> log);

} // namespace vt::editor
