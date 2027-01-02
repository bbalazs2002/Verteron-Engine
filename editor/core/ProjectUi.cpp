#include "core/ProjectUi.h"

#include <cstdio>

#include <imgui.h>

#include "core/DemoProject.h"
#include "core/EditorTheme.h"

namespace vt::editor {

namespace {

std::string SizeText(u64 bytes) {
    char text[32];
    if (bytes < 1024 * 1024) {
        std::snprintf(text, sizeof(text), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return text;
}

const char* KindText(const std::string& kind) {
    if (kind == "autosave") return "Autosave";
    if (kind == "system") return "System";
    return "Version";
}

// A modal's standard size and position: centred on the main viewport.
void CenterNextModal(f32 width) {
    const f32 s = EditorTheme::Scale();
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width * s, 0.0f), ImGuiCond_Appearing);
}

} // namespace

ProjectUi::ProjectUi(EditorContext& context, ProjectSession& session, ProjectUiActions actions)
    : m_context(context), m_session(session), m_actions(std::move(actions)) {}

void ProjectUi::OpenSaves() {
    m_openSaves = true;
    m_session.RefreshSaves();
}

void ProjectUi::HandleShortcuts() {
    if (m_context.Blocked()) {
        return;
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)) {
        m_actions.save(SaveKind::Manual, {}, {});
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_B, ImGuiInputFlags_RouteGlobal)) {
        m_session.Build(true);
    } else if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_B, ImGuiInputFlags_RouteGlobal)) {
        m_session.Build();
    }
}

void ProjectUi::DrawFileMenuItems() {
    const bool editing = m_context.Mode() == EditorMode::Edit;
    const bool saving = m_session.Saving();
    if (ImGui::MenuItem("Save", "Ctrl+S", false, editing && !saving)) {
        m_actions.save(SaveKind::Manual, {}, {});
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !editing) {
        ImGui::SetTooltip("Stop Play mode to save.");
    }
    if (ImGui::MenuItem("Save version...", nullptr, false, editing && !saving)) {
        m_label[0] = '\0';
        m_openSaveVersion = true;
    }
    if (ImGui::MenuItem("Saves...")) {
        OpenSaves();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Build game code", "Ctrl+B", false, !m_session.Building())) {
        m_session.Build();
    }
    if (ImGui::MenuItem("Force rebuild", "Ctrl+Shift+B", false, !m_session.Building())) {
        m_session.Build(true);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Compile every file of the game code again, without the server's cache of compiled files.");
    }
    if (m_actions.autoBuild && ImGui::MenuItem("Build on save", nullptr, m_actions.autoBuild())) {
        m_actions.setAutoBuild(!m_actions.autoBuild());
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Compile the game code whenever a file under src/ is saved.");
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Upload files...")) {
        m_session.ImportFiles();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Upload files into the project's assets/ folder (or drop them onto the editor).\n"
                          "An exported project (.zip) is opened with Import project.");
    }
    if (ImGui::MenuItem("Import project (.zip)...")) {
        m_openImport = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Replace this project's files with an exported project (a -project.zip).\n"
                          "The current state is saved as a version first (Saves... brings it back).");
    }
    switch (m_session.Workspace()) {
    case WorkspaceState::Connected:
        if (ImGui::MenuItem("Disconnect local folder")) {
            m_session.DisconnectWorkspace();
        }
        break;
    case WorkspaceState::NeedsPermission:
        if (ImGui::MenuItem("Reconnect local folder")) {
            m_session.ReconnectWorkspace();
        }
        break;
    case WorkspaceState::Unsupported:
        ImGui::MenuItem("Open local folder...", nullptr, false, false);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("Needs the File System Access API (Chrome, Edge or another Chromium browser).");
        }
        break;
    default:
        if (ImGui::MenuItem("Open local folder...")) {
            m_openWorkspace = true;
        }
        break;
    }
    if (ImGui::MenuItem("Export project (.zip)")) {
        m_session.ExportZip();
    }
    if (ImGui::MenuItem("Export game (.zip)") && m_actions.exportGame) {
        m_actions.exportGame();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("The playable game for any web server: the player, the scene, the assets and the built "
                          "game code, with HOSTING.md.");
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Back to projects")) {
        if (m_actions.dirty && m_actions.dirty()) {
            m_openLeave = true;
        } else {
            m_session.LeaveToProjects();
        }
    }
}

void ProjectUi::DrawUnavailableFileMenuItems() {
    struct Item {
        const char* label;
        const char* shortcut;
    };
    static constexpr Item kGroups[][5] = {
        {{"Save", "Ctrl+S"}, {"Save version...", nullptr}, {"Saves...", nullptr}, {nullptr, nullptr}, {nullptr, nullptr}},
        {{"Build game code", "Ctrl+B"}, {"Force rebuild", "Ctrl+Shift+B"}, {"Build on save", nullptr}, {nullptr, nullptr}, {nullptr, nullptr}},
        {{"Upload files...", nullptr}, {"Import project (.zip)...", nullptr}, {"Open local folder...", nullptr},
         {"Export project (.zip)", nullptr}, {"Export game (.zip)", nullptr}},
    };
    bool first = true;
    for (const auto& group : kGroups) {
        if (!first) {
            ImGui::Separator();
        }
        first = false;
        for (const Item& item : group) {
            if (item.label == nullptr) {
                break;
            }
            ImGui::MenuItem(item.label, item.shortcut, false, false);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", kProjectOnlyHint);
            }
        }
    }
}

void ProjectUi::DrawPopups() {
    DrawSaveVersionPopup();
    DrawSavesPopup();
    DrawSaveLimitPopup();
    DrawWorkspacePopups();
    DrawConfirmPopups();
}

void ProjectUi::DrawSaveVersionPopup() {
    if (m_openSaveVersion) {
        ImGui::OpenPopup("Save version");
        m_openSaveVersion = false;
    }
    CenterNextModal(420.0f);
    if (ImGui::BeginPopupModal("Save version", nullptr, ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("A version is a named snapshot of the whole project. %u of %u versions are used.",
                           m_session.ManualCount(), m_session.ManualLimit());
        ImGui::Spacing();
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1.0f);
        const bool enter = ImGui::InputTextWithHint("##label", "Name (optional), e.g. Before lighting pass", m_label,
                                                    sizeof(m_label), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        if (EditorTheme::PrimaryButton("Save") || enter) {
            m_actions.save(SaveKind::Manual, m_label, {});
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void ProjectUi::DrawSavesPopup() {
    if (m_openSaves) {
        ImGui::OpenPopup("Saves");
        m_openSaves = false;
    }
    CenterNextModal(620.0f);
    bool open = true;
    if (ImGui::BeginPopupModal("Saves", &open)) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextMuted);
        ImGui::TextWrapped("The autosave slot is overwritten every few minutes; versions are kept until you delete "
                           "them (%u of %u used). Restoring replaces the editor's project with the save.",
                           m_session.ManualCount(), m_session.ManualLimit());
        ImGui::PopStyleColor();
        ImGui::Spacing();
        if (!m_session.SavesLoaded()) {
            ImGui::TextUnformatted("Loading...");
        } else if (m_session.Saves().empty()) {
            ImGui::TextUnformatted("No saves yet.");
        } else if (ImGui::BeginTable("saves", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("Name");
            ImGui::TableSetupColumn("Saved", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableHeadersRow();
            for (const SaveEntry& save : m_session.Saves()) {
                ImGui::PushID(save.id.c_str());
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushStyleColor(ImGuiCol_Text, save.kind == "manual" ? Palette::BeamHover : Palette::TextMuted);
                ImGui::TextUnformatted(KindText(save.kind));
                ImGui::PopStyleColor();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(save.label.empty() ? "-" : save.label.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(save.createdText.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(SizeText(save.sizeBytes).c_str());
                ImGui::TableNextColumn();
                if (ImGui::SmallButton("Restore")) {
                    if (m_actions.dirty && m_actions.dirty()) {
                        m_restoreId = save.id;
                        m_openRestore = true;
                    } else {
                        m_session.Restore(save.id);
                    }
                    ImGui::CloseCurrentPopup();
                }
                if (save.kind == "manual") {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Delete")) {
                        m_session.DeleteSave(save.id);
                    }
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
        if (ImGui::Button("Close")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void ProjectUi::DrawSaveLimitPopup() {
    if (m_session.SaveLimitHit()) {
        ImGui::OpenPopup("Version limit reached");
        m_session.ClearSaveLimitHit();
    }
    CenterNextModal(460.0f);
    if (ImGui::BeginPopupModal("Version limit reached", nullptr, ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("The project already has %u versions. Overwrite the oldest one, choose one to delete, or "
                           "export the project as a .zip first.", m_session.ManualLimit());
        ImGui::Spacing();
        const SaveEntry* oldest = m_session.OldestManual();
        ImGui::BeginDisabled(oldest == nullptr);
        if (EditorTheme::PrimaryButton("Overwrite oldest") && oldest != nullptr) {
            m_actions.save(SaveKind::Manual, m_session.PendingLabel(), oldest->id);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Choose one to delete")) {
            ImGui::CloseCurrentPopup();
            OpenSaves();
        }
        ImGui::SameLine();
        if (ImGui::Button("Export project")) {
            m_session.ExportZip();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (!m_session.SavesLoaded() && ImGui::IsPopupOpen("Version limit reached")) {
        m_session.RefreshSaves(); // the oldest version is needed for "Overwrite oldest"
    }
}

void ProjectUi::DrawWorkspacePopups() {
    if (m_openWorkspace) {
        ImGui::OpenPopup("Open local folder");
        m_openWorkspace = false;
    }
    CenterNextModal(500.0f);
    if (ImGui::BeginPopupModal("Open local folder", nullptr, ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("Mirror this project to a folder on your computer and edit its files (code, shaders, "
                           "assets) in your own IDE. Changes in the folder show up in the editor, and the editor "
                           "writes its changes back.");
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextMuted);
        ImGui::TextWrapped("The browser asks which folder to share and whether the editor may change it. Pick an "
                           "empty folder or one that holds this project. Hidden files and folders (.git) are ignored.");
        ImGui::PopStyleColor();
        ImGui::Spacing();
        if (EditorTheme::PrimaryButton("Choose folder")) {
            m_session.OpenWorkspace(); // the click's user activation lets the page open the folder picker
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (m_session.Workspace() == WorkspaceState::Conflict && !ImGui::IsPopupOpen("Folder differs from the project")) {
        ImGui::OpenPopup("Folder differs from the project");
    }
    CenterNextModal(520.0f);
    if (ImGui::BeginPopupModal("Folder differs from the project", nullptr, ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("These files differ between the folder '%s' and the project. Which version should both "
                           "sides keep? Files that exist on one side only are copied to the other either way.",
                           m_session.WorkspaceName().c_str());
        ImGui::Spacing();
        ImGui::BeginChild("conflicts", ImVec2(0, 160.0f * EditorTheme::Scale()), ImGuiChildFlags_Borders);
        ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Small);
        for (const std::string& file : m_session.WorkspaceConflicts()) {
            ImGui::TextUnformatted(file.c_str());
        }
        ImGui::PopFont();
        ImGui::EndChild();
        ImGui::Spacing();
        if (EditorTheme::PrimaryButton("Use the folder's files")) {
            m_session.ResolveWorkspace(true);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Use the project's files")) {
            m_session.ResolveWorkspace(false);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            m_session.DisconnectWorkspace();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void ProjectUi::DrawConfirmPopups() {
    if (m_openRestore) {
        ImGui::OpenPopup("Discard changes?##restore");
        m_openRestore = false;
    }
    CenterNextModal(420.0f);
    if (ImGui::BeginPopupModal("Discard changes?##restore", nullptr, ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("The project has unsaved changes. Restoring the save discards them.");
        ImGui::Spacing();
        if (EditorTheme::PrimaryButton("Restore")) {
            m_session.Restore(m_restoreId);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (m_openImport) {
        ImGui::OpenPopup("Import project##replace");
        m_openImport = false;
    }
    CenterNextModal(460.0f);
    if (ImGui::BeginPopupModal("Import project##replace", nullptr, ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("Replace this project with an exported project (.zip)?");
        ImGui::Spacing();
        ImGui::TextWrapped("Every file of the project (scenes, assets, game code, settings) is replaced by the zip's. "
                           "The current state is saved first as the version \"Before import\"; File > Saves... "
                           "brings it back.");
        ImGui::Spacing();
        const bool busy = m_session.Saving();
        ImGui::BeginDisabled(busy);
        if (EditorTheme::PrimaryButton("Save and choose the zip...")) {
            // The save is queued before the import: the bridge waits for it and stops if it failed. No save
            // started (Play mode, the scene could not be written): no import either, the status says why.
            m_actions.save(SaveKind::Manual, "Before import", {});
            if (m_session.Saving()) {
                m_session.ImportProject();
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        if (busy && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("A save is running; try again in a moment.");
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    // While an import runs a window says so and blocks the rest of the editor (no close button: it closes itself
    // when the bridge reports the end, success or failure).
    m_context.SetBlocked(m_session.Importing());
    if (m_session.Importing() && !ImGui::IsPopupOpen("Importing project##busy")) {
        ImGui::OpenPopup("Importing project##busy");
    }
    CenterNextModal(420.0f);
    if (ImGui::BeginPopupModal("Importing project##busy", nullptr,
                               ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextWrapped("Importing the project. The editor is blocked until it is done.");
        ImGui::Spacing();
        ImGui::ProgressBar(-1.0f * static_cast<f32>(ImGui::GetTime()), ImVec2(-1.0f, 0.0f), "");
        if (!m_session.ImportText().empty()) {
            ImGui::TextDisabled("%s", m_session.ImportText().c_str());
        }
        if (!m_session.Importing()) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (m_openLeave) {
        ImGui::OpenPopup("Unsaved changes##leave");
        m_openLeave = false;
    }
    CenterNextModal(420.0f);
    if (ImGui::BeginPopupModal("Unsaved changes##leave", nullptr, ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("Save the project before leaving the editor?");
        ImGui::Spacing();
        if (EditorTheme::PrimaryButton("Save and leave")) {
            m_actions.save(SaveKind::Autosave, {}, {});
            m_session.LeaveToProjects(); // the page waits for the running save before it navigates
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Leave without saving")) {
            m_session.SetDirty(false);
            m_session.LeaveToProjects();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void ProjectUi::DrawBuildStatus() {
    const f32 s = EditorTheme::Scale();
    const BuildState state = m_session.BuildStatus();
    const std::string gameCode = m_actions.gameCodeStatus ? m_actions.gameCodeStatus() : std::string();
    if (state == BuildState::Idle && gameCode.empty()) {
        return;
    }
    ImGui::SameLine(0.0f, 18.0f * s);
    switch (state) {
    case BuildState::Queued:
    case BuildState::Running:
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::BeamHover);
        ImGui::TextUnformatted(state == BuildState::Queued ? "Build queued..." : "Building...");
        ImGui::PopStyleColor();
        return;
    case BuildState::Failed:
    case BuildState::Unavailable: {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Err);
        usize errors = 0;
        for (const BuildDiagnostic& d : m_session.BuildDiagnostics()) {
            errors += d.severity == "error" ? 1 : 0;
        }
        if (state == BuildState::Unavailable) {
            ImGui::TextUnformatted("Build unavailable");
        } else if (errors > 0) {
            ImGui::Text("Build failed: %zu error%s", errors, errors == 1 ? "" : "s");
        } else {
            ImGui::TextUnformatted("Build failed");
        }
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s\n(details in the Output Log)", m_session.BuildMessage().c_str());
        }
        return;
    }
    default:
        break;
    }
    if (!gameCode.empty()) {
        const bool stopped = gameCode.find("stopped") != std::string::npos || gameCode.find("not loaded") != std::string::npos;
        ImGui::PushStyleColor(ImGuiCol_Text, stopped ? Palette::Err : Palette::Ok);
        ImGui::TextUnformatted(stopped ? "Game code stopped" : "Game code ready");
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", gameCode.c_str());
        }
    }
}

void ProjectUi::DrawStatus() {
    const f32 s = EditorTheme::Scale();
    ImGui::SameLine(0.0f, 18.0f * s);
    if (m_session.Saving()) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::BeamHover);
        ImGui::TextUnformatted(m_session.SavingKind() == SaveKind::Manual ? "Saving..." : "Autosaving...");
        ImGui::PopStyleColor();
    } else if (!m_session.LastError().empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Err);
        ImGui::TextUnformatted("Save failed");
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", m_session.LastError().c_str());
        }
    } else if (m_actions.dirty && m_actions.dirty()) {
        ImGui::TextUnformatted("Unsaved changes");
    } else if (!m_session.LastSavedAt().empty()) {
        ImGui::Text("Saved %s", m_session.LastSavedAt().c_str());
    }
    for (const UploadEntry& upload : m_session.Uploads()) {
        if (upload.state != UploadEntry::State::Running) {
            continue;
        }
        ImGui::SameLine(0.0f, 18.0f * s);
        const int percent = upload.total > 0 ? static_cast<int>(upload.loaded * 100 / upload.total) : 0;
        ImGui::Text("Uploading %s %d%%", upload.name.c_str(), percent);
        break; // one at a time in the bar
    }
    DrawBuildStatus();
    if (m_session.Workspace() == WorkspaceState::Connected) {
        ImGui::SameLine(0.0f, 18.0f * s);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::AccentSky);
        ImGui::Text("Folder: %s", m_session.WorkspaceName().c_str());
        ImGui::PopStyleColor();
    } else if (m_session.Workspace() == WorkspaceState::NeedsPermission) {
        ImGui::SameLine(0.0f, 18.0f * s);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Warn);
        ImGui::Text("Folder '%s' disconnected (File > Reconnect)", m_session.WorkspaceName().c_str());
        ImGui::PopStyleColor();
    }
}

} // namespace vt::editor
