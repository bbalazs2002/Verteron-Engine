#pragma once

// The project part of the editor UI: File menu items (save, versions, import, local folder, export), the
// dialogs around them and the save state in the status bar. Shown only when the editor runs inside a
// server project (a ProjectSession exists).

#include <functional>
#include <string>

#include "core/EditorContext.h"
#include "core/ProjectSession.h"

namespace vt::editor {

struct ProjectUiActions {
    // Writes the scene into the working copy, then asks the session to save.
    std::function<void(SaveKind kind, std::string label, std::string replaceId)> save;
    // True if the scene or the working copy has changes since the last save.
    std::function<bool()> dirty;
    // Game code: automatic build on source changes (get / set) and the loaded module's state text.
    std::function<bool()> autoBuild;
    std::function<void(bool)> setAutoBuild;
    std::function<std::string()> gameCodeStatus;
    // Writes the scene into the working copy, then asks the session to export the game (player + package).
    std::function<void()> exportGame;
};

class ProjectUi {
public:
    ProjectUi(EditorContext& context, ProjectSession& session, ProjectUiActions actions);
    VT_NON_COPYABLE(ProjectUi);

    void DrawFileMenuItems();
    // The same items, disabled with an explanation, for the demo (no project).
    static void DrawUnavailableFileMenuItems();
    void DrawPopups();
    void DrawStatus();
    void DrawBuildStatus();
    void HandleShortcuts();

    // Opens the "Saves" dialog (also used by tests and the save-limit dialog).
    void OpenSaves();

private:
    void DrawSaveVersionPopup();
    void DrawSavesPopup();
    void DrawSaveLimitPopup();
    void DrawWorkspacePopups();
    void DrawConfirmPopups();

    EditorContext& m_context;
    ProjectSession& m_session;
    ProjectUiActions m_actions;
    bool m_openSaveVersion = false;
    bool m_openSaves = false;
    bool m_openWorkspace = false;
    bool m_openLeave = false;
    bool m_openImport = false;
    std::string m_restoreId;    // waiting for the "discard changes?" answer
    bool m_openRestore = false;
    char m_label[128] = {};
};

} // namespace vt::editor
