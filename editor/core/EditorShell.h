#pragma once

// The editor frame around the panels (VisualDesign 2): top bar (brand, menus, tools, Play controls), the
// dockspace with the default layout, the status bar, global shortcuts and the per-user layout (saved in
// the platform settings together with the open/closed state of every panel).

#include <functional>
#include <string>
#include <vector>

#include <imgui.h>

#include "core/EditorContext.h"
#include "core/PanelRegistry.h"
#include "core/SampleGame.h"
#include "core/ProjectUi.h"

struct ImGuiWindow;

namespace vt::editor {

struct EditorActions {
    std::function<void()> newScene;
    std::function<void()> loadDemoScene;
    // File > Load demo > Spire or one of its GPU test variants (the sample game, after a confirmation); empty
    // without an open project.
    std::function<void(SpireVariant)> loadSpire;
};

class EditorShell {
public:
    EditorShell(EditorContext& context, PanelRegistry& panels);
    ~EditorShell();
    VT_NON_COPYABLE(EditorShell);

    void SetActions(EditorActions actions) { m_actions = std::move(actions); }
    void SetBrandTexture(ImTextureID texture) { m_brand = texture; }
    // The project UI (saves, local folder), when the editor runs inside a server project.
    void SetProjectUi(ProjectUi* ui) { m_projectUi = ui; }
    void SetDeviceStatus(std::string status, bool ok) {
        m_deviceStatus = std::move(status);
        m_deviceOk = ok;
    }

    // Call once after the ImGui context exists: registers the settings handler and loads the saved layout.
    void LoadLayout();
    // Builds the UI of one frame (between ImGui::NewFrame and ImGui::Render).
    void Draw();
    // Persists the layout when ImGui reports a change.
    void SaveLayoutIfNeeded();
    void ResetLayout() { m_resetLayout = true; }
    // Opens a panel by id (e.g. from a menu) and focuses it.
    void OpenPanel(std::string_view id);
    // Maximize: the panel fills the whole work area (above the other panels) until restored. Empty: none.
    void ToggleMaximized(std::string_view id);
    const std::string& MaximizedPanel() const { return m_maximized; }

    // True if the next frame must be drawn even without input (Play mode, live panels).
    bool WantsContinuousRedraw() const;

    static constexpr const char* kLayoutKey = "verteron.editor.layout";

private:
    void DispatchEvents();
    void DrawMaximized(PanelRegistry::Entry& entry);
    // The maximize / restore button on a panel's tab or title bar, between the title and the close button.
    void DrawHeaderButton(ImGuiWindow* window, std::string_view id, bool maximized);
    void HandleShortcuts();
    void DrawTopBar();
    void DrawMenus();
    // A top-level menu of the bar: its popup uses the regular frame padding, not the bar's.
    bool BeginBarMenu(const char* label);
    void EndBarMenu();
    void DrawStatusBar();
    void DrawPanels();
    void BuildDefaultLayout(ImGuiID dockspace);
    void DrawHelpPopups();

    EditorContext& m_context;
    PanelRegistry& m_panels;
    EditorActions m_actions;
    ProjectUi* m_projectUi = nullptr;
    ImTextureID m_brand{};
    ImVec2 m_normalFramePadding{4.0f, 3.0f};
    std::string m_deviceStatus = "Starting";
    bool m_deviceOk = false;
    bool m_layoutChecked = false;
    bool m_resetLayout = false;
    bool m_openControls = false;
    bool m_openAbout = false;
    bool m_confirmSpire = false;
    SpireVariant m_spireVariant = SpireVariant::Full; // the one the confirmation loads
    // OpenPanel: focus these panels when they are drawn (retried for a few frames each).
    struct FocusRequest {
        std::string_view id;
        int frames = 0;
    };
    std::vector<FocusRequest> m_focusRequests;
    std::string m_maximized;      // id of the maximized panel
    bool m_focusMaximized = false; // give it the focus once, when maximized
    std::string m_headerPress;     // panel whose header button the mouse went down on
    std::string m_pendingMaximize; // toggled after the panels are drawn
    std::string m_focusedPanel;   // id of the panel that had the keyboard focus last frame (Shift+Space)
};

} // namespace vt::editor
