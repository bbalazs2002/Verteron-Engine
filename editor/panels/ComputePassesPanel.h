#pragma once

// The GPU passes of the frame in recording order (compute dispatches are tagged COMPUTE in the particle
// colour, render passes RENDER), with their workgroup sizes and targets.

#include "core/IEditorPanel.h"

namespace vt::editor {

class ComputePassesPanel final : public IEditorPanel {
public:
    PanelInfo Info() const override { return {"passes", "Compute Passes", DockSlot::LeftBottom, true}; }
    void OnGui(EditorContext& context) override;
};

} // namespace vt::editor
