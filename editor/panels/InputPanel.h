#pragma once

// Input actions (Window > Input, docs/Architecture.md 11.6): the project's input map (settings/input.vtinput), every
// action alike: name, kind (button or axis), description and bindings (keys, mouse buttons, mouse axes; none
// required). "+ Key" waits for the next key press, "+ Mouse" offers the mouse inputs; an axis action's bindings have
// a scale (D = +1, A = -1; a mouse axis' sensitivity). Each action shows how many places of the game code's sources
// use its name; removing a used action asks first. Names the code asks for (registry.Action("...")) that the map
// lacks are listed with a Define button. Edits are undoable and apply at once, also while playing.

#include <string>

#include "core/IEditorPanel.h"

namespace vt::editor {

class InputPanel final : public IEditorPanel {
public:
    static constexpr const char* kId = "input";
    PanelInfo Info() const override { return {kId, "Input", DockSlot::Right, false}; }
    void OnGui(EditorContext& context) override;
    RedrawPolicy Redraw() const override { return RedrawPolicy::OnInput; }

    // Map edits (undo steps), also used by tests.
    static std::string AddAction(EditorContext& context, std::string name = {}); // returns the new name
    static bool RenameAction(EditorContext& context, const std::string& from, const std::string& to);
    static void RemoveAction(EditorContext& context, const std::string& name);

private:
    void DrawAction(EditorContext& context, const std::string& name, const InputAction& action);
    void DrawRemoveConfirmation(EditorContext& context);
    void DrawUndefined(EditorContext& context);
    void ApplyCapturedKey(EditorContext& context);

    std::string m_captureAction; // the action "+ Key" waits for (empty: none)
    std::string m_renaming;      // the action whose name field is being typed in
    char m_renameBuffer[64] = {};
    std::string m_confirmRemove; // the used action whose removal waits for confirmation
};

} // namespace vt::editor
