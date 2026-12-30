#pragma once

// Input bindings (Edit > Input..., docs/Architecture.md 11.6): the input actions the game code declares, each with
// its keys, mouse buttons and mouse axes. "+ Key" waits for the next key press, "+ Mouse" offers the mouse inputs;
// an axis action's bindings have a scale (D = +1, A = -1; a mouse axis' sensitivity). Changed actions are saved in
// the project (settings/input.vtinput, exported with the game); Reset returns to the game code's defaults. Edits
// are undoable and apply at once, also while playing.

#include <string>

#include "core/IEditorPanel.h"

namespace vt::editor {

class InputPanel final : public IEditorPanel {
public:
    static constexpr const char* kId = "input";
    PanelInfo Info() const override { return {kId, "Input", DockSlot::Right, false}; }
    void OnGui(EditorContext& context) override;
    RedrawPolicy Redraw() const override { return RedrawPolicy::OnInput; }

private:
    void DrawAction(EditorContext& context, const InputAction& action);
    void DrawUndeclared(EditorContext& context);
    // Replaces one action's bindings in the project (an undo step named `name`).
    static void SetBindings(EditorContext& context, const std::string& action, std::vector<InputBinding> list,
                            bool continuous, std::string name);

    std::string m_captureAction; // the action "+ Key" waits for (empty: none)
};

} // namespace vt::editor
