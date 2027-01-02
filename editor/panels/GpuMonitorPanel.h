#pragma once

// GPU Monitor (diagnostics): how long the GPU takes for the editor's submissions, the GPU load protection's
// level (render/GpuLoadGovernor.h) and the adaptive particle budget, which can be switched on here.

#include "core/IEditorPanel.h"

namespace vt::editor {

class GpuMonitorPanel final : public IEditorPanel {
public:
    PanelInfo Info() const override { return {"gpumonitor", "GPU Monitor", DockSlot::LeftBottom, false}; }
    void OnGui(EditorContext& context) override;
};

} // namespace vt::editor
