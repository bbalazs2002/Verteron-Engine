#pragma once

// Editor preferences of this user (Window > Settings): today the interface size. Not part of the default
// layout; it opens docked next to Details.

#include "core/IEditorPanel.h"

namespace vt::editor {

class SettingsPanel final : public IEditorPanel {
public:
    static constexpr const char* kId = "settings";
    PanelInfo Info() const override { return {kId, "Settings", DockSlot::Right, false}; }
    void OnGui(EditorContext& context) override;

private:
    int m_dragPercent = 0; // the slider's value while it is dragged (applied on release)
};

} // namespace vt::editor
