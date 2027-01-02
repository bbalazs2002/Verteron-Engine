#include "core/EditorShell.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <cmath>

#include <imgui_internal.h>
#include <ImGuizmo.h>

#include "panels/CodeEditorPanel.h"
#include "core/EditorTheme.h"
#include "core/IconsVerteron.h"
#include "platform/PlatformServices.h"

namespace vt::editor {

namespace {

constexpr const char* kDockspaceName = "VerteronDockspace";

// Trailing spaces after the title leave room on the tab (or title bar) for the maximize button, between
// the title and the close button. The id after ### keeps the layout independent of the title.
std::string TitlePadding() {
    const f32 space = std::max(ImGui::CalcTextSize(" ").x, 1.0f);
    const int count = static_cast<int>(std::ceil((ImGui::GetFontSize() + 4.0f * EditorTheme::Scale()) / space));
    return std::string(static_cast<usize>(std::clamp(count, 1, 16)), ' ');
}

std::string WindowName(const PanelInfo& info) {
    return std::string(info.title) + TitlePadding() + "###" + std::string(info.id);
}

// Where the maximize button of a window goes: on its dock tab or its title bar, left of the close button.
struct HeaderButton {
    ImRect rect;
    ImDrawList* draw = nullptr;
    ImGuiWindow* owner = nullptr; // the window the tab or title bar belongs to (hover test)
    bool shown = false;           // like the close button: on the selected or the hovered tab
};

std::optional<HeaderButton> HeaderButtonOf(ImGuiWindow* window) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiStyle& style = g.Style;
    const f32 size = g.FontSize;
    const f32 gap = 2.0f * EditorTheme::Scale();
    auto place = [&](const ImRect& header, ImGuiWindow* owner, ImDrawList* draw, bool shown) {
        const f32 closeX = header.Max.x - style.FramePadding.x - size;
        const f32 top = header.Min.y + (header.GetHeight() - size) * 0.5f;
        HeaderButton button;
        button.rect = ImRect(closeX - gap - size, top, closeX - gap, top + size);
        button.owner = owner;
        button.draw = draw;
        button.shown = shown && button.rect.Min.x > header.Min.x + style.FramePadding.x;
        return button;
    };
    if (window->DockIsActive) {
        ImGuiDockNode* node = window->DockNode;
        if (node == nullptr || node->TabBar == nullptr || node->IsHiddenTabBar() || node->HostWindow == nullptr) {
            return std::nullopt;
        }
        ImGuiTabItem* tab = ImGui::TabBarFindTabByID(node->TabBar, window->TabId);
        if (tab == nullptr || tab->LastFrameVisible < g.FrameCount - 1) {
            return std::nullopt;
        }
        const ImVec2 pos = ImGui::TabBarGetTabPos(node->TabBar, tab);
        const ImRect bb(pos, ImVec2(pos.x + tab->Width, node->TabBar->BarRect.Max.y));
        const bool hovered = g.HoveredWindow == node->HostWindow && bb.Contains(g.IO.MousePos);
        return place(bb, node->HostWindow, node->HostWindow->DrawList, hovered || node->TabBar->SelectedTabId == tab->ID);
    }
    if ((window->Flags & ImGuiWindowFlags_NoTitleBar) != 0) {
        return std::nullopt;
    }
    return place(window->TitleBarRect(), window, window->DrawList, true);
}

} // namespace

void EditorShell::DrawHeaderButton(ImGuiWindow* window, std::string_view id, bool maximized) {
    const std::optional<HeaderButton> button = HeaderButtonOf(window);
    if (!button || !button->shown) {
        return;
    }
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const bool hovered = (g.HoveredWindow == button->owner || g.HoveredWindow == window) && button->rect.Contains(g.IO.MousePos) &&
                         !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_headerPress = std::string(id);
    }
    if (m_headerPress == id && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (hovered) {
            m_pendingMaximize = std::string(id);
        }
        m_headerPress.clear();
    }
    ImDrawList* draw = button->draw;
    draw->PushClipRect(button->rect.Min, button->rect.Max, false);
    if (hovered) {
        draw->AddRectFilled(button->rect.Min, button->rect.Max, ImGui::GetColorU32(ImGuiCol_ButtonHovered), 3.0f * EditorTheme::Scale());
    }
    EditorTheme::DrawIcon(draw, button->rect, maximized ? ICON_VT_RESTORE : ICON_VT_MAXIMIZE,
                          hovered ? Palette::BeamHover : ImGui::GetColorU32(ImGuiCol_Text));
    draw->PopClipRect();
    if (hovered) {
        ImGui::SetTooltip(maximized ? "Restore (Shift+Space)" : "Maximize (Shift+Space)");
    }
}

namespace {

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
    if (m_context.Mode() == EditorMode::Play || !m_focusRequests.empty() || m_context.Blocked()) {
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
        } else if (const auto* maximize = std::get_if<MaximizePanelEvent>(&event)) {
            ToggleMaximized(maximize->panel);
        }
    }
}

void EditorShell::Draw() {
    // Resets ImGuizmo's per-frame hover state; without it a handle stays "hovered" forever and can never
    // be grabbed.
    ImGuizmo::BeginFrame();
    DispatchEvents();
    m_context.GetSelection().Prune(m_context.GetWorld());
    m_context.DropPlaySelection();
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

void EditorShell::ToggleMaximized(std::string_view id) {
    if (m_maximized == id || id.empty()) {
        m_maximized.clear();
    } else if (PanelRegistry::Entry* entry = m_panels.Find(id)) {
        entry->open = true;
        m_maximized = std::string(id);
        m_focusMaximized = true;
    }
}

void EditorShell::DrawMaximized(PanelRegistry::Entry& entry) {
    // Over the work area (between the top bar and the status bar), above the docked panels.
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    if (m_focusMaximized) {
        ImGui::SetNextWindowFocus();
        m_focusMaximized = false;
    }
    const int flags = entry.panel->WindowFlags() | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse |
                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;
    const bool noPadding = entry.panel->NoPadding();
    if (noPadding) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    }
    bool open = true;
    const std::string name = std::string(entry.info.title) + TitlePadding() + "###maximized_" + std::string(entry.info.id);
    const bool visible = ImGui::Begin(name.c_str(), &open, flags);
    if (noPadding) {
        ImGui::PopStyleVar();
    }
    if (visible) {
        entry.panel->OnGui(m_context);
    }
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
        m_focusedPanel = std::string(entry.info.id);
    }
    DrawHeaderButton(ImGui::GetCurrentWindow(), entry.info.id, true);
    ImGui::End();
    if (!open) {
        m_maximized.clear(); // the close button restores
    }
}

void EditorShell::DrawPanels() {
    PanelRegistry::Entry* maximized = nullptr;
    for (PanelRegistry::Entry& entry : m_panels.Entries()) {
        if (!entry.open) {
            continue;
        }
        if (entry.info.id == m_maximized) {
            maximized = &entry; // drawn on top, after the others (its docked tab stays empty meanwhile)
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
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
            m_focusedPanel = std::string(entry.info.id);
        }
        DrawHeaderButton(ImGui::GetCurrentWindow(), entry.info.id, false);
        ImGui::End();
        if (!entry.open) {
            ImGui::MarkIniSettingsDirty();
        }
    }
    if (maximized != nullptr) {
        DrawMaximized(*maximized);
    } else {
        m_maximized.clear(); // closed meanwhile
    }
    if (!m_pendingMaximize.empty()) {
        ToggleMaximized(m_pendingMaximize); // a header button: after the loop, which it would change
        m_pendingMaximize.clear();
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
    if (m_context.Blocked()) {
        return; // a modal task (the project import) runs
    }
    const ImGuiInputFlags global = ImGuiInputFlags_RouteGlobal;
    // Shift+Space: maximize the focused panel or restore (not while typing: it would be a space).
    if (!ImGui::GetIO().WantTextInput && ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_Space, global)) {
        ToggleMaximized(m_maximized.empty() ? std::string_view(m_focusedPanel) : std::string_view(m_maximized));
    }
    // Shift+F11: the page's full screen (F11 alone is the browser's own full screen).
    if (ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_F11, global)) {
        platform::SetFullscreen(!platform::IsFullscreen());
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, global)) {
        m_context.UndoLast();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, global) || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, global)) {
        m_context.RedoLast();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_D, global)) {
        m_context.DuplicateSelection();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_G, global)) {
        m_context.GroupSelection();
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
        // Entities (a focused panel with its own Ctrl+C, such as the Output Log, takes the key first).
        if (m_context.Mode() == EditorMode::Edit) {
            if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C, global)) {
                m_context.CopySelection();
            }
            if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_X, global)) {
                m_context.CutSelection();
            }
            if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_V, global)) {
                m_context.Paste(m_context.PasteParent());
            }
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
            {
                // The wordmark in Verteron Display, caps centred in the bar; it only reserves width.
                const ImVec2 cursor = ImGui::GetCursorScreenPos();
                const ImVec2 size = EditorTheme::DrawWordmark(draw, ImVec2(cursor.x, barMin.y), 11.0f * s, ImGui::GetWindowHeight(),
                                                              Palette::BeamHover);
                ImGui::Dummy(ImVec2(size.x, ImGui::GetTextLineHeight()));
            }
            ImGui::SameLine(0.0f, 16.0f * s);
            DrawMenus();
            ImGui::PopStyleVar(); // regular padding for the buttons

            // Center: Play / Pause / Stop (icons; the tooltips name them).
            const EditorMode mode = m_context.Mode();
            const f32 side = ImGui::GetFrameHeight();
            const f32 total = side * 1.25f + side + ImGui::GetStyle().ItemSpacing.x;
            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), (ImGui::GetWindowWidth() - total) * 0.5f));
            const f32 y = (ImGui::GetWindowHeight() - ImGui::GetFrameHeight()) * 0.5f;
            ImGui::SetCursorPosY(y);
            if (mode == EditorMode::Play) {
                if (EditorTheme::IconButton(ICON_VT_PAUSE "##pause", "Pause", false, true)) {
                    m_context.Pause();
                }
            } else if (EditorTheme::IconButton(ICON_VT_PLAY "##play", mode == EditorMode::Paused ? "Resume (Ctrl+P)" : "Play (Ctrl+P)",
                                               false, true)) {
                m_context.Play();
            }
            ImGui::SameLine();
            ImGui::SetCursorPosY(y);
            ImGui::BeginDisabled(mode == EditorMode::Edit);
            if (EditorTheme::IconButton(ICON_VT_STOP "##stop", "Stop (Ctrl+P)")) {
                m_context.Stop();
            }
            ImGui::EndDisabled();

            // Right: undo / redo, full screen.
            const f32 spacing = ImGui::GetStyle().ItemSpacing.x;
            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - side * 3.0f - spacing * 2.0f - 14.0f * s));
            ImGui::SetCursorPosY(y);
            ImGui::BeginDisabled(!m_context.Undo().CanUndo() || mode != EditorMode::Edit);
            const std::string undoTip = m_context.Undo().CanUndo() ? "Undo " + std::string(m_context.Undo().UndoName()) + " (Ctrl+Z)" : "Undo (Ctrl+Z)";
            if (EditorTheme::IconButton(ICON_VT_UNDO "##undo", undoTip.c_str())) {
                m_context.UndoLast();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetCursorPosY(y);
            ImGui::BeginDisabled(!m_context.Undo().CanRedo() || mode != EditorMode::Edit);
            const std::string redoTip = m_context.Undo().CanRedo() ? "Redo " + std::string(m_context.Undo().RedoName()) + " (Ctrl+Y)" : "Redo (Ctrl+Y)";
            if (EditorTheme::IconButton(ICON_VT_REDO "##redo", redoTip.c_str())) {
                m_context.RedoLast();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetCursorPosY(y);
            const bool fullscreen = platform::IsFullscreen();
            if (EditorTheme::IconButton(fullscreen ? ICON_VT_FULLSCREEN_EXIT "##fullscreen" : ICON_VT_FULLSCREEN "##fullscreen",
                                        fullscreen ? "Leave full screen (F11 / Esc)" : "Full screen (Shift+F11)")) {
                platform::SetFullscreen(!fullscreen);
            }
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
        if (ImGui::BeginMenu("Load demo")) {
            if (ImGui::MenuItem("Demo") && m_actions.loadDemoScene) {
                m_actions.loadDemoScene();
            }
            ImGui::SetItemTooltip("The engine's demo scene (replaces the current scene)");
            if (ImGui::MenuItem("Spire", nullptr, false, static_cast<bool>(m_actions.loadSpire))) {
                m_confirmSpire = true; // replaces project files: asks first (DrawHelpPopups)
                m_spireVariant = SpireVariant::Full;
            }
            ImGui::SetItemTooltip(m_actions.loadSpire ? "The Spire sample game: scene, game code and input map"
                                                      : "Open a project to load the Spire sample game into it");
            // Spire without one feature each: which one a hanging GPU survives without.
            if (ImGui::BeginMenu("Spire GPU tests", static_cast<bool>(m_actions.loadSpire))) {
                for (const SpireVariantInfo& variant : SpireTestVariants()) {
                    if (ImGui::MenuItem(variant.name)) {
                        m_confirmSpire = true;
                        m_spireVariant = variant.variant;
                    }
                    ImGui::SetItemTooltip("%s", variant.tooltip);
                }
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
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
        if (ImGui::MenuItem("Cut", "Ctrl+X", false, editing && any)) {
            c.CutSelection();
        }
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, editing && any)) {
            c.CopySelection();
        }
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, editing && c.CanPaste())) {
            c.Paste(c.PasteParent());
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, any)) {
            c.DuplicateSelection();
        }
        if (ImGui::MenuItem("Group", "Ctrl+G", false, any)) {
            c.GroupSelection();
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
        if (ImGui::BeginMenu("Physics")) {
            for (const PhysicsPreset preset : {PhysicsPreset::Ground, PhysicsPreset::Box, PhysicsPreset::Ball}) {
                if (ImGui::MenuItem(PhysicsPresetName(preset))) {
                    c.CreatePhysicsObject(preset, parent, at);
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("UI")) {
            for (const UiPreset preset : {UiPreset::Panel, UiPreset::Text, UiPreset::Button, UiPreset::Slider}) {
                if (ImGui::MenuItem(UiPresetName(preset))) {
                    c.CreateUiElement(preset, parent);
                }
            }
            ImGui::EndMenu();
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
        if (ImGui::MenuItem("Ambient light")) {
            c.CreateLight(LightType::Ambient, parent, at);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Camera")) {
            c.CreateCamera(parent);
        }
        if (ImGui::MenuItem("Particle emitter")) {
            c.CreateParticleEmitter(parent, at);
        }
        if (ImGui::MenuItem("Group")) {
            c.CreateEmpty("Group", parent, at);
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
        if (ImGui::MenuItem("Game UI", nullptr, c.ShowGameUi())) {
            c.SetShowGameUi(!c.ShowGameUi());
        }
        EndBarMenu();
    }
    if (BeginBarMenu("Window")) {
        // Every editor window opens here (the only place), by title; opening one also brings it to the front.
        std::vector<PanelRegistry::Entry*> entries;
        for (PanelRegistry::Entry& entry : m_panels.Entries()) {
            entries.push_back(&entry);
        }
        std::sort(entries.begin(), entries.end(), [](const PanelRegistry::Entry* a, const PanelRegistry::Entry* b) {
            return a->info.title < b->info.title;
        });
        for (PanelRegistry::Entry* entry : entries) {
            const std::string title(entry->info.title);
            if (ImGui::MenuItem(title.c_str(), nullptr, entry->open)) {
                if (entry->open) {
                    entry->open = false;
                    ImGui::MarkIniSettingsDirty();
                } else {
                    OpenPanel(entry->info.id);
                }
            }
        }
        ImGui::Separator();
        if (!m_maximized.empty()) {
            if (ImGui::MenuItem("Restore panel", "Shift+Space")) {
                ToggleMaximized(m_maximized);
            }
        } else {
            const PanelRegistry::Entry* focused = m_panels.Find(m_focusedPanel);
            const std::string label = focused != nullptr ? "Maximize " + std::string(focused->info.title) : std::string("Maximize panel");
            if (ImGui::MenuItem(label.c_str(), "Shift+Space", false, focused != nullptr)) {
                ToggleMaximized(m_focusedPanel);
            }
        }
        const bool fullscreen = platform::IsFullscreen();
        if (ImGui::MenuItem("Full screen", "Shift+F11", fullscreen)) {
            platform::SetFullscreen(!fullscreen);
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
    if (m_confirmSpire) {
        ImGui::OpenPopup("Load Spire?");
        m_confirmSpire = false;
    }
    const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Load Spire?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Spire, the first-person sample game, replaces this project's scene, input map and");
        ImGui::TextUnformatted("game code (every file under src/), and adds its assets under assets/.");
        ImGui::TextUnformatted("Save a version first (File > Save version) to keep the current state.");
        if (const SpireVariantInfo* variant = FindSpireVariant(m_spireVariant)) {
            ImGui::Spacing();
            ImGui::Text("GPU test variant: %s. %s.", variant->name, variant->tooltip);
        }
        ImGui::Spacing();
        if (EditorTheme::PrimaryButton("Load Spire", ImVec2(140.0f * EditorTheme::Scale(), 0))) {
            if (m_actions.loadSpire) {
                m_actions.loadSpire(m_spireVariant);
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0f * EditorTheme::Scale(), 0))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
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
            {"Ctrl+X / Ctrl+C / Ctrl+V", "Cut / Copy / Paste entities"},
            {"Ctrl+D, Ctrl+G, Del, F2", "Duplicate, Group, Delete, Rename"},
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
