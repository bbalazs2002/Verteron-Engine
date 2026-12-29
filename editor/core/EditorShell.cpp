#include "core/EditorShell.h"

#include <algorithm>
#include <cstring>

#include <imgui_internal.h>
#include <ImGuizmo.h>

#include "panels/CodeEditorPanel.h"
#include "panels/SettingsPanel.h"
#include "core/EditorTheme.h"
#include "platform/PlatformServices.h"

namespace vt::editor {

namespace {

constexpr const char* kDockspaceName = "VerteronDockspace";

std::string WindowName(const PanelInfo& info) {
    return std::string(info.title) + "###" + std::string(info.id);
}

// ---- Settings handler: open/closed state of the panels, stored with the ImGui layout ----

PanelRegistry* g_settingsPanels = nullptr;

void* PanelsReadOpen(ImGuiContext*, ImGuiSettingsHandler*, const char* name) {
    return std::strcmp(name, "Panels") == 0 ? reinterpret_cast<void*>(1) : nullptr;
}

void PanelsReadLine(ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) {
    if (g_settingsPanels == nullptr) {
        return;
    }
    const char* equals = std::strchr(line, '=');
    if (equals == nullptr) {
        return;
    }
    const std::string_view id(line, static_cast<usize>(equals - line));
    if (PanelRegistry::Entry* entry = g_settingsPanels->Find(id)) {
        entry->open = equals[1] == '1';
    }
}

void PanelsWriteAll(ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* out) {
    if (g_settingsPanels == nullptr) {
        return;
    }
    out->appendf("[%s][Panels]\n", handler->TypeName);
    for (const PanelRegistry::Entry& entry : g_settingsPanels->Entries()) {
        out->appendf("%.*s=%d\n", static_cast<int>(entry.info.id.size()), entry.info.id.data(), entry.open ? 1 : 0);
    }
    out->append("\n");
}

void Gradient(ImDrawList* draw, ImVec2 min, ImVec2 max, bool down) {
    // Beam -> transparent along the bar's edge (VisualDesign 3, top/status bar gradient).
    const ImU32 strong = Palette::Rgb(0xf59e0b, 46);
    const ImU32 clear = Palette::Rgb(0xf59e0b, 0);
    if (down) {
        draw->AddRectFilledMultiColor(min, max, clear, clear, strong, strong);
    } else {
        draw->AddRectFilledMultiColor(min, max, strong, strong, clear, clear);
    }
}

} // namespace

EditorShell::EditorShell(EditorContext& context, PanelRegistry& panels) : m_context(context), m_panels(panels) {}

EditorShell::~EditorShell() {
    if (g_settingsPanels == &m_panels) {
        g_settingsPanels = nullptr;
    }
}

void EditorShell::LoadLayout() {
    g_settingsPanels = &m_panels;
    ImGuiSettingsHandler handler;
    handler.TypeName = "Verteron";
    handler.TypeHash = ImHashStr("Verteron");
    handler.ReadOpenFn = PanelsReadOpen;
    handler.ReadLineFn = PanelsReadLine;
    handler.WriteAllFn = PanelsWriteAll;
    ImGui::AddSettingsHandler(&handler);
    ImGui::GetIO().IniFilename = nullptr; // persisted through the platform settings instead of a file
    if (const std::optional<std::string> saved = platform::LoadSetting(kLayoutKey)) {
        ImGui::LoadIniSettingsFromMemory(saved->c_str(), saved->size());
    }
}

void EditorShell::SaveLayoutIfNeeded() {
    ImGuiIO& io = ImGui::GetIO();
    if (!io.WantSaveIniSettings) {
        return;
    }
    usize size = 0;
    const char* ini = ImGui::SaveIniSettingsToMemory(&size);
    platform::SaveSetting(kLayoutKey, std::string_view(ini, size));
    io.WantSaveIniSettings = false;
}

bool EditorShell::WantsContinuousRedraw() const {
    if (m_context.Mode() == EditorMode::Play || !m_focusRequests.empty()) {
        return true;
    }
    for (const PanelRegistry::Entry& entry : m_panels.Entries()) {
        if (entry.open && entry.panel->Redraw() == RedrawPolicy::Continuous) {
            return true;
        }
    }
    return false;
}

void EditorShell::DispatchEvents() {
    for (const EditorEvent& event : m_context.Events().Take()) {
        for (PanelRegistry::Entry& entry : m_panels.Entries()) {
            entry.panel->OnEvent(m_context, event);
        }
        if (std::holds_alternative<SceneReplacedEvent>(event)) {
            m_context.MarkSceneChanged();
        } else if (std::holds_alternative<PreviewFileEvent>(event)) {
            OpenPanel(CodeEditorPanel::kId);
        } else if (std::holds_alternative<BrowseFolderEvent>(event)) {
            OpenPanel("content");
        }
    }
}

void EditorShell::Draw() {
    // Resets ImGuizmo's per-frame hover state; without it a handle stays "hovered" forever and can never
    // be grabbed.
    ImGuizmo::BeginFrame();
    DispatchEvents();
    m_context.GetSelection().Prune(m_context.GetWorld());
    DrawTopBar();
    DrawStatusBar();

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImGuiID dockspace = ImGui::GetID(kDockspaceName);
    if (!m_layoutChecked || m_resetLayout) {
        ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockspace);
        if (m_resetLayout || node == nullptr || (node->IsLeafNode() && node->Windows.Size == 0)) {
            BuildDefaultLayout(dockspace);
        }
        m_layoutChecked = true;
        m_resetLayout = false;
    }
    ImGui::DockSpaceOverViewport(dockspace, viewport, ImGuiDockNodeFlags_None);
    DrawPanels();
    HandleShortcuts();
    DrawHelpPopups();
    if (m_projectUi != nullptr) {
        m_projectUi->DrawPopups();
        m_projectUi->HandleShortcuts();
    }
    m_context.AgeStatus(ImGui::GetIO().DeltaTime);
}

void EditorShell::BuildDefaultLayout(ImGuiID dockspace) {
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const f32 s = EditorTheme::Scale();
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);
    const f32 width = std::max(viewport->WorkSize.x, 1.0f);
    const f32 height = std::max(viewport->WorkSize.y, 1.0f);
    // Left column 260 px (Outliner 62 % / Compute Passes 38 %), right column 310 px, bottom dock 220 px.
    ImGuiID center = dockspace;
    ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, std::min(260.0f * s / width, 0.35f), nullptr, &center);
    ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, std::min(310.0f * s / (width - 260.0f * s), 0.4f),
                                                nullptr, &center);
    ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, std::min(220.0f * s / height, 0.4f), nullptr, &center);
    ImGuiID leftBottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.38f, nullptr, &left);
    for (const PanelRegistry::Entry& entry : m_panels.Entries()) {
        ImGuiID target = center;
        switch (entry.info.slot) {
        case DockSlot::Left: target = left; break;
        case DockSlot::LeftBottom: target = leftBottom; break;
        case DockSlot::Center: target = center; break;
        case DockSlot::Bottom: target = bottom; break;
        case DockSlot::Right: target = right; break;
        }
        ImGui::DockBuilderDockWindow(WindowName(entry.info).c_str(), target);
    }
    ImGui::DockBuilderFinish(dockspace);
}

void EditorShell::DrawPanels() {
    for (PanelRegistry::Entry& entry : m_panels.Entries()) {
        if (!entry.open) {
            continue;
        }
        const bool noPadding = entry.panel->NoPadding();
        if (noPadding) {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        }
        // A panel opened from code gets the focus (its tab in front). A window that appears for the first time
        // is docked during Begin and other new windows may take the focus, so this is retried (with redraws,
        // see WantsContinuousRedraw) until its tab shows.
        const auto request = std::find_if(m_focusRequests.begin(), m_focusRequests.end(),
                                          [&](const FocusRequest& r) { return r.id == entry.info.id; });
        const bool focus = request != m_focusRequests.end();
        if (focus) {
            ImGui::SetNextWindowFocus();
        }
        const bool visible = ImGui::Begin(WindowName(entry.info).c_str(), &entry.open, entry.panel->WindowFlags());
        if (focus) {
            // Focus alone selects a dock tab only if the dock node updates after it; ask the tab bar directly.
            ImGuiWindow* window = ImGui::GetCurrentWindow();
            if (window->DockNode != nullptr && window->DockNode->TabBar != nullptr && !window->DockTabIsVisible) {
                window->DockNode->TabBar->NextSelectedTabId = window->TabId;
            }
            // The frame a window appears in does not count: it is docked (and its tab placed) only after that.
            if ((visible && !ImGui::IsWindowAppearing()) || --request->frames == 0) {
                m_focusRequests.erase(request);
            }
        }
        if (noPadding) {
            ImGui::PopStyleVar();
        }
        if (visible) {
            entry.panel->OnGui(m_context);
        }
        ImGui::End();
        if (!entry.open) {
            ImGui::MarkIniSettingsDirty();
        }
    }
}

void EditorShell::OpenPanel(std::string_view id) {
    if (PanelRegistry::Entry* entry = m_panels.Find(id)) {
        entry->open = true;
        std::erase_if(m_focusRequests, [&](const FocusRequest& r) { return r.id == entry->info.id; });
        m_focusRequests.push_back({entry->info.id, 10});
        ImGui::MarkIniSettingsDirty();
    }
}

void EditorShell::HandleShortcuts() {
    const ImGuiInputFlags global = ImGuiInputFlags_RouteGlobal;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, global)) {
        m_context.UndoLast();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, global) || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, global)) {
        m_context.RedoLast();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_D, global)) {
        m_context.DuplicateSelection();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_P, global)) {
        if (m_context.Mode() == EditorMode::Edit) {
            m_context.Play();
        } else {
            m_context.Stop();
        }
    }
    // Interface size (the browser's own zoom keys are captured by the page).
    InterfaceScale& scale = m_context.UiScale();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Equal, global) || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_KeypadAdd, global)) {
        scale.StepBy(InterfaceScale::kStep);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Minus, global) || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_KeypadSubtract, global)) {
        scale.StepBy(-InterfaceScale::kStep);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_0, global)) {
        scale.SetAutomatic();
    }
    if (!ImGui::GetIO().WantTextInput) {
        if (ImGui::Shortcut(ImGuiKey_Delete, global)) {
            m_context.DeleteSelection();
        }
        if (ImGui::Shortcut(ImGuiKey_Escape, global)) {
            m_context.GetSelection().Clear();
        }
    }
}

void EditorShell::DrawTopBar() {
    const f32 s = EditorTheme::Scale();
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    m_normalFramePadding = ImGui::GetStyle().FramePadding;
    // The bar's frame padding sets its height and the text line of the brand and the menu titles (the
    // menu bar aligns text to the frame padding at BeginMenuBar), which puts them in the vertical middle.
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f * s, 9.0f * s));
    ImGui::PushStyleColor(ImGuiCol_MenuBarBg, Palette::Surface);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
    const f32 height = ImGui::GetFrameHeight();
    if (ImGui::BeginViewportSideBar("##topbar", viewport, ImGuiDir_Up, height, flags)) {
        if (ImGui::BeginMenuBar()) {
            const ImVec2 barMin = ImGui::GetWindowPos();
            const ImVec2 barMax(barMin.x + ImGui::GetWindowWidth(), barMin.y + ImGui::GetWindowHeight());
            ImDrawList* draw = ImGui::GetWindowDrawList();
            Gradient(draw, ImVec2(barMin.x, barMax.y - 6.0f * s), barMax, true);
            draw->AddLine(ImVec2(barMin.x, barMax.y - 1.0f), ImVec2(barMax.x, barMax.y - 1.0f), Palette::BorderBeam);

            // Brand: the mark is drawn centred in the bar and only reserves width, so the layout line stays
            // the bar's text line, which the wordmark and the menu titles share (vertically centred by the
            // bar's frame padding). An Image item would make the following items follow its line instead.
            const f32 mark = 20.0f * s;
            if (m_brand != ImTextureID{}) {
                const ImVec2 cursor = ImGui::GetCursorScreenPos();
                const f32 top = barMin.y + (ImGui::GetWindowHeight() - mark) * 0.5f;
                draw->AddImage(ImTextureRef(m_brand), ImVec2(cursor.x, top), ImVec2(cursor.x + mark, top + mark));
                ImGui::Dummy(ImVec2(mark, ImGui::GetTextLineHeight()));
                ImGui::SameLine();
            }
            ImGui::PushFont(EditorTheme::Fonts().uiBold, FontSize::Ui);
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::BeamHover);
            ImGui::TextUnformatted("VERTERON");
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::SameLine(0.0f, 16.0f * s);
            DrawMenus();
            ImGui::PopStyleVar(); // regular padding for the buttons

            // Center: Play / Pause / Stop.
            const EditorMode mode = m_context.Mode();
            const f32 buttonWidth = 64.0f * s;
            const f32 total = buttonWidth * 3.0f + ImGui::GetStyle().ItemSpacing.x * 2.0f;
            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), (ImGui::GetWindowWidth() - total) * 0.5f));
            const f32 y = (ImGui::GetWindowHeight() - ImGui::GetFrameHeight()) * 0.5f;
            ImGui::SetCursorPosY(y);
            if (mode == EditorMode::Play) {
                if (EditorTheme::ToolButton("Pause", false, ImVec2(buttonWidth, 0))) {
                    m_context.Pause();
                }
            } else if (EditorTheme::PrimaryButton(mode == EditorMode::Paused ? "Resume" : "Play", ImVec2(buttonWidth, 0))) {
                m_context.Play();
            }
            ImGui::SameLine();
            ImGui::SetCursorPosY(y);
            ImGui::BeginDisabled(mode == EditorMode::Edit);
            if (EditorTheme::ToolButton("Stop", false, ImVec2(buttonWidth, 0))) {
                m_context.Stop();
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("Play / Stop: Ctrl+P");
            }

            // Right: undo/redo.
            const f32 undoWidth = 54.0f * s;
            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - undoWidth * 2.0f - 20.0f * s));
            ImGui::SetCursorPosY(y);
            ImGui::BeginDisabled(!m_context.Undo().CanUndo() || mode != EditorMode::Edit);
            if (EditorTheme::ToolButton("Undo", false, ImVec2(undoWidth, 0))) {
                m_context.UndoLast();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetCursorPosY(y);
            ImGui::BeginDisabled(!m_context.Undo().CanRedo() || mode != EditorMode::Edit);
            if (EditorTheme::ToolButton("Redo", false, ImVec2(undoWidth, 0))) {
                m_context.RedoLast();
            }
            ImGui::EndDisabled();
            ImGui::EndMenuBar();
        } else {
            ImGui::PopStyleVar();
        }
        ImGui::End();
    } else {
        ImGui::PopStyleVar();
    }
    ImGui::PopStyleColor();
}

bool EditorShell::BeginBarMenu(const char* label) {
    if (!ImGui::BeginMenu(label)) {
        return false;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, m_normalFramePadding);
    return true;
}

void EditorShell::EndBarMenu() {
    ImGui::PopStyleVar();
    ImGui::EndMenu();
}

void EditorShell::DrawMenus() {
    EditorContext& c = m_context;
    if (BeginBarMenu("File")) {
        if (ImGui::MenuItem("New scene") && m_actions.newScene) {
            m_actions.newScene();
        }
        if (ImGui::MenuItem("Load demo scene") && m_actions.loadDemoScene) {
            m_actions.loadDemoScene();
        }
        ImGui::Separator();
        if (m_projectUi != nullptr) {
            m_projectUi->DrawFileMenuItems();
        } else {
            ProjectUi::DrawUnavailableFileMenuItems();
        }
        EndBarMenu();
    }
    if (BeginBarMenu("Edit")) {
        const bool editing = c.Mode() == EditorMode::Edit;
        const std::string undo = c.Undo().CanUndo() ? "Undo " + std::string(c.Undo().UndoName()) : "Undo";
        const std::string redo = c.Undo().CanRedo() ? "Redo " + std::string(c.Undo().RedoName()) : "Redo";
        if (ImGui::MenuItem(undo.c_str(), "Ctrl+Z", false, editing && c.Undo().CanUndo())) {
            c.UndoLast();
        }
        if (ImGui::MenuItem(redo.c_str(), "Ctrl+Y", false, editing && c.Undo().CanRedo())) {
            c.RedoLast();
        }
        ImGui::Separator();
        const bool any = !c.GetSelection().Empty();
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, any)) {
            c.DuplicateSelection();
        }
        if (ImGui::MenuItem("Delete", "Del", false, any)) {
            c.DeleteSelection();
        }
        if (ImGui::MenuItem("Rename", "F2", false, any)) {
            c.Events().Post(RenameEntityEvent{c.GetSelection().Primary()});
        }
        if (ImGui::MenuItem("Focus", "F", false, any)) {
            c.FocusSelection();
        }
        if (ImGui::MenuItem("Select none", "Esc", false, any)) {
            c.GetSelection().Clear();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Settings...")) {
            OpenPanel(SettingsPanel::kId);
        }
        EndBarMenu();
    }
    if (BeginBarMenu("Create")) {
        const Entity primary = c.GetSelection().Primary();
        const Entity parent = c.GetWorld().IsAlive(primary) ? ParentOf(c.GetWorld(), primary) : kNullEntity;
        const glm::vec3 at = parent.IsNull() ? c.Camera().Pivot() : glm::vec3(0.0f);
        if (ImGui::MenuItem("Empty")) {
            c.CreateEmpty("Empty", parent, at);
        }
        for (const AssetCatalog::Prototype& prototype : c.Catalog().Prototypes()) {
            if (ImGui::MenuItem(prototype.name.c_str())) {
                c.CreateFromPrototype(prototype, parent, at);
            }
        }
        if (!c.Catalog().Models().empty() && ImGui::BeginMenu("Model")) {
            for (const AssetCatalog::Model& model : c.Catalog().Models()) {
                if (ImGui::MenuItem(model.name.c_str())) {
                    c.InstantiateModel(model, parent, at);
                }
            }
            ImGui::EndMenu();
        }
        if (c.Geometry() != nullptr) {
            if (ImGui::BeginMenu("Curve")) {
                for (const CurvePreset preset : {CurvePreset::Bezier, CurvePreset::BSpline, CurvePreset::Circle,
                                                 CurvePreset::Polyline}) {
                    if (ImGui::MenuItem(CurvePresetName(preset))) {
                        c.CreateCurve(preset, parent, at);
                    }
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Surface")) {
                for (const SurfacePreset preset :
                     {SurfacePreset::BezierPatch, SurfacePreset::BSplinePatch, SurfacePreset::Hill}) {
                    if (ImGui::MenuItem(SurfacePresetName(preset))) {
                        c.CreateSurface(preset, parent, at);
                    }
                }
                ImGui::EndMenu();
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Point light")) {
            c.CreateLight(LightType::Point, parent, at);
        }
        if (ImGui::MenuItem("Spot light")) {
            c.CreateLight(LightType::Spot, parent, at);
        }
        if (ImGui::MenuItem("Directional light")) {
            c.CreateLight(LightType::Directional, parent, at);
        }
        EndBarMenu();
    }
    if (BeginBarMenu("View")) {
        for (const ViewModeEntry& entry : ViewModes()) {
            if (entry.group) {
                ImGui::Separator();
            }
            if (ImGui::MenuItem(entry.label, nullptr, c.DebugMode() == entry.mode)) {
                c.SetDebugMode(entry.mode);
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Grid", nullptr, c.ShowGrid())) {
            c.SetShowGrid(!c.ShowGrid());
        }
        if (ImGui::MenuItem("Icons", nullptr, c.ShowLightIcons())) {
            c.SetShowLightIcons(!c.ShowLightIcons());
        }
        EndBarMenu();
    }
    if (BeginBarMenu("Window")) {
        for (PanelRegistry::Entry& entry : m_panels.Entries()) {
            const std::string title(entry.info.title);
            if (ImGui::MenuItem(title.c_str(), nullptr, entry.open)) {
                entry.open = !entry.open;
                ImGui::MarkIniSettingsDirty();
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Reset layout")) {
            for (PanelRegistry::Entry& entry : m_panels.Entries()) {
                entry.open = entry.info.openByDefault;
            }
            ResetLayout();
        }
        EndBarMenu();
    }
    if (BeginBarMenu("Help")) {
        if (ImGui::MenuItem("Controls")) {
            m_openControls = true;
        }
        if (ImGui::MenuItem("About Verteron")) {
            m_openAbout = true;
        }
        EndBarMenu();
    }
}

void EditorShell::DrawStatusBar() {
    const f32 s = EditorTheme::Scale();
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f * s, 5.0f * s));
    ImGui::PushStyleColor(ImGuiCol_MenuBarBg, Palette::Surface);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
    ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Micro);
    const f32 height = ImGui::GetFrameHeight();
    if (ImGui::BeginViewportSideBar("##statusbar", viewport, ImGuiDir_Down, height, flags)) {
        if (ImGui::BeginMenuBar()) {
            const ImVec2 barMin = ImGui::GetWindowPos();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            Gradient(draw, barMin, ImVec2(barMin.x + ImGui::GetWindowWidth(), barMin.y + 4.0f * s), false);
            draw->AddLine(barMin, ImVec2(barMin.x + ImGui::GetWindowWidth(), barMin.y), Palette::BorderBeam);
            // Device state dot.
            const ImVec2 cursor = ImGui::GetCursorScreenPos();
            const f32 dotY = barMin.y + ImGui::GetWindowHeight() * 0.5f;
            draw->AddCircleFilled(ImVec2(cursor.x + 4.0f * s, dotY), 3.5f * s, m_deviceOk ? Palette::Ok : Palette::Warn);
            ImGui::SetCursorScreenPos(ImVec2(cursor.x + 12.0f * s, cursor.y));
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextMuted);
            ImGui::TextUnformatted(m_deviceStatus.c_str());
            ImGui::SameLine(0.0f, 18.0f * s);
            const Selection& selection = m_context.GetSelection();
            if (selection.Empty()) {
                ImGui::TextUnformatted("No selection");
            } else {
                const std::string name = DisplayName(m_context.GetWorld(), selection.Primary());
                ImGui::Text("%zu selected · %s", selection.Count(), name.c_str());
            }
            ImGui::SameLine(0.0f, 18.0f * s);
            ImGui::Text("%zu entities", m_context.GetWorld().EntityCount());
            if (m_projectUi != nullptr) {
                m_projectUi->DrawStatus();
            }
            const EditorMode mode = m_context.Mode();
            if (mode != EditorMode::Edit) {
                ImGui::SameLine(0.0f, 18.0f * s);
                ImGui::PushStyleColor(ImGuiCol_Text, Palette::Beam);
                ImGui::TextUnformatted(mode == EditorMode::Play ? "PLAYING" : "PAUSED");
                ImGui::PopStyleColor();
            }
            if (!m_context.Status().empty()) {
                ImGui::SameLine(0.0f, 18.0f * s);
                ImGui::PushStyleColor(ImGuiCol_Text, Palette::Text);
                ImGui::TextUnformatted(m_context.Status().c_str());
                ImGui::PopStyleColor();
            }
            ImGui::PopStyleColor();
            ImGui::EndMenuBar();
        }
        ImGui::End();
    }
    ImGui::PopFont();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void EditorShell::DrawHelpPopups() {
    if (m_openControls) {
        ImGui::OpenPopup("Controls");
        m_openControls = false;
    }
    if (m_openAbout) {
        ImGui::OpenPopup("About Verteron");
        m_openAbout = false;
    }
    const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Controls", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        static const char* const kRows[][2] = {
            {"W A S D / Q E", "Move (World: along the ground, Local: camera axes)"},
            {"Shift + wheel", "Movement speed"},
            {"Right mouse", "Look around"},
            {"Middle or Shift + right mouse", "Pan"},
            {"Alt + left mouse", "Orbit around the pivot"},
            {"Wheel", "Dolly"},
            {"Left click", "Select (Ctrl: toggle, Shift: add)"},
            {"1 / 2 / 3 / 4", "Select / Move / Rotate / Scale tool"},
            {"Ctrl while dragging", "Snap"},
            {"F", "Focus the selection"},
            {"Ctrl+Z / Ctrl+Y", "Undo / Redo"},
            {"Ctrl+D, Del, F2", "Duplicate, Delete, Rename"},
            {"Ctrl+P", "Play / Stop"},
            {"Ctrl+= / Ctrl+- / Ctrl+0", "Interface size: larger / smaller / automatic"},
        };
        if (ImGui::BeginTable("controls", 2, ImGuiTableFlags_RowBg)) {
            for (const auto& row : kRows) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Mono);
                ImGui::TextUnformatted(row[0]);
                ImGui::PopFont();
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(row[1]);
            }
            ImGui::EndTable();
        }
        if (EditorTheme::PrimaryButton("Close", ImVec2(120.0f * EditorTheme::Scale(), 0))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("About Verteron", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (m_brand != ImTextureID{}) {
            ImGui::Image(ImTextureRef(m_brand), ImVec2(48.0f * EditorTheme::Scale(), 48.0f * EditorTheme::Scale()));
            ImGui::SameLine();
        }
        ImGui::BeginGroup();
        ImGui::PushFont(EditorTheme::Fonts().uiBold, 16.0f);
        ImGui::TextUnformatted("Verteron Engine");
        ImGui::PopFont();
        ImGui::TextDisabled("Web-based 2D/3D game engine and editor");
        ImGui::TextDisabled("C++20 · WebAssembly · WebGPU · MIT license");
        ImGui::EndGroup();
        if (EditorTheme::PrimaryButton("Close", ImVec2(120.0f * EditorTheme::Scale(), 0))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

} // namespace vt::editor
