#pragma once

// The scene's physics settings (Window > Physics, docs/Architecture.md 6.4): the gravity (direction and strength)
// and the global forces that push every dynamic body (+ Add global force: wind, a current, ...). Saved with the
// scene; edits are undoable and, in Play mode, apply to the running game until Stop. Further scene-wide physics
// settings get their section here.

#include "core/IEditorPanel.h"

namespace vt::editor {

class PhysicsPanel final : public IEditorPanel {
public:
    static constexpr const char* kId = "physics";
    PanelInfo Info() const override { return {kId, "Physics", DockSlot::Right, false}; }
    void OnGui(EditorContext& context) override;
};

} // namespace vt::editor
