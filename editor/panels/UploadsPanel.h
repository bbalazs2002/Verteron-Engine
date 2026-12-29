#pragma once

// Uploads into the project: the drop zone, the Import button and this session's uploads with their
// progress. Inside a server project it lists the real uploads; in the demo (no project) it shows sample
// uploads with the controls disabled, so the feature is visible.

#include "core/IEditorPanel.h"

namespace vt::editor {

class UploadsPanel final : public IEditorPanel {
public:
    static constexpr const char* kId = "uploads";
    PanelInfo Info() const override { return {kId, "Uploads", DockSlot::Bottom, false}; }
    void OnGui(EditorContext& context) override;
};

} // namespace vt::editor
