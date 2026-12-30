#pragma once

// Input actions and bindings (Window > Input, docs/Architecture.md 11.6): the actions the game code declares and
// the ones defined here ("+ Add action": name, button or axis, description; the game code finds them with
// registry.Action(name)), each with its keys, mouse buttons and mouse axes. No binding is required. "+ Key" waits
// for the next key press, "+ Mouse" offers the mouse inputs; an axis action's bindings have a scale (D = +1,
// A = -1; a mouse axis' sensitivity). Everything is saved in the project (settings/input.vtinput, exported with the
// game); Reset returns a game code action to its defaults. Edits are undoable and apply at once, also while playing.

#include <string>
#include <vector>

#include "core/IEditorPanel.h"

namespace vt::editor {

class InputPanel final : public IEditorPanel {
public:
    static constexpr const char* kId = "input";
    PanelInfo Info() const override { return {kId, "Input", DockSlot::Right, false}; }
    void OnGui(EditorContext& context) override;
    RedrawPolicy Redraw() const override { return RedrawPolicy::OnInput; }

    // One row of the panel: an action of the game code, of the project, or both.
    struct Row {
        InputAction action;       // kind and description as they apply
        bool declaredInCode = false;
        bool definedInProject = false;
    };
    static std::vector<Row> Rows(const EditorContext& context);

private:
    void DrawAction(EditorContext& context, const Row& row, usize index);
    void DrawProjectFields(EditorContext& context, const Row& row);
    void DrawUndeclared(EditorContext& context);
    static void AddProjectAction(EditorContext& context);
    static void RenameProjectAction(EditorContext& context, const std::string& from, const std::string& to);
    // Replaces one action's bindings in the project (an undo step named `name`).
    static void SetBindings(EditorContext& context, const std::string& action, std::vector<InputBinding> list,
                            bool continuous, std::string name);

    std::string m_captureAction; // the action "+ Key" waits for (empty: none)
    std::string m_renaming;      // the project action whose name field is being typed in
    char m_renameBuffer[64] = {};
};

} // namespace vt::editor
