#include "panels/OutlinerPanel.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cstring>

#include <imgui.h>

#include "core/EditorTheme.h"
#include "core/IconsVerteron.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

namespace {
constexpr const char* kDragType = "VT_ENTITY";

std::string Lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

const char* TagOf(const World& world, Entity e, bool& gpu) {
    gpu = false;
    if (world.Has<Light>(e)) {
        return "LIGHT";
    }
    if (world.Has<MeshRenderer>(e)) {
        gpu = true;
        return "MESH";
    }
    if (world.Has<Spin>(e)) {
        return "SPIN";
    }
    return nullptr;
}
} // namespace

void OutlinerPanel::OnEvent(EditorContext& context, const EditorEvent& event) {
    if (const auto* rename = std::get_if<RenameEntityEvent>(&event)) {
        BeginRename(context, rename->entity);
    } else if (std::holds_alternative<SceneReplacedEvent>(event)) {
        m_renaming = kNullEntity;
    }
}

void OutlinerPanel::BeginRename(EditorContext& context, Entity entity) {
    if (!context.GetWorld().IsAlive(entity)) {
        return;
    }
    m_renaming = entity;
    const std::string name = DisplayName(context.GetWorld(), entity);
    std::snprintf(m_renameBuffer, sizeof(m_renameBuffer), "%s", name.c_str());
    m_focusRename = true;
    m_scrollTo = entity;
}

bool OutlinerPanel::MatchesFilter(EditorContext& context, Entity entity) const {
    if (Lower(DisplayName(context.GetWorld(), entity)).find(Lower(m_filter)) != std::string::npos) {
        return true;
    }
    for (const Entity child : context.Hierarchy().ChildrenOf(entity)) {
        if (MatchesFilter(context, child)) {
            return true;
        }
    }
    return false;
}

void OutlinerPanel::OnGui(EditorContext& context) {
    World& world = context.GetWorld();
    // Search box.
    char filter[64];
    std::snprintf(filter, sizeof(filter), "%s", m_filter.c_str());
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputTextWithHint("##filter", "Search", filter, sizeof(filter))) {
        m_filter = filter;
    }
    const bool filtering = !m_filter.empty();

    ImGui::BeginChild("tree", ImVec2(0, 0), ImGuiChildFlags_None);
    const SceneHierarchy& hierarchy = context.Hierarchy();
    // Copy: drawing may execute commands that rebuild the hierarchy.
    const std::vector<Entity> roots = hierarchy.Roots();
    for (const Entity root : roots) {
        if (world.IsAlive(root) && (!filtering || MatchesFilter(context, root))) {
            DrawNode(context, root, filtering);
        }
    }

    // Empty area: drop to make a root, click to clear the selection, context menu to create.
    const ImVec2 rest = ImGui::GetContentRegionAvail();
    ImGui::InvisibleButton("##empty", ImVec2(std::max(rest.x, 1.0f), std::max(rest.y, 40.0f)));
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        context.GetSelection().Clear();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kDragType)) {
            Entity dragged;
            std::memcpy(&dragged, payload->Data, sizeof(Entity));
            context.MoveInto(dragged, kNullEntity);
        }
        ImGui::EndDragDropTarget();
    }
    context.AcceptAssetDrop(kNullEntity, glm::vec3(0.0f));
    if (ImGui::BeginPopupContextItem("##empty_menu", ImGuiPopupFlags_MouseButtonRight)) {
        DrawContextMenu(context, kNullEntity);
        ImGui::EndPopup();
    }
    ImGui::EndChild();

    // Keyboard shortcuts while the Outliner is focused.
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_F2) && !context.GetSelection().Empty()) {
            BeginRename(context, context.GetSelection().Primary());
        }
    }
}

void OutlinerPanel::DrawEye(EditorContext& context, Entity entity, bool hidden, f32 rowTop, f32 size) {
    // At the row's right edge: open eye (dim) or closed eye (beam). Hides in the editor only, with the
    // children; the game still shows it (Details > Hidden in game hides it there).
    ImGui::SameLine();
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const f32 right = cursor.x + ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorScreenPos(ImVec2(right - size, rowTop));
    ImGui::PushStyleColor(ImGuiCol_Button, Palette::Rgb(0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Palette::Elevated);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, Palette::Elevated);
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::Rgb(0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, hidden ? Palette::Beam : Palette::TextDim);
    ImGui::BeginDisabled(context.Mode() != EditorMode::Edit);
    if (ImGui::Button("##eye", ImVec2(size, size))) {
        context.SetHiddenInEditor(entity, !hidden);
    }
    EditorTheme::DrawIcon(ImGui::GetWindowDrawList(), ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()),
                          hidden ? ICON_VT_HIDDEN : ICON_VT_VISIBLE, ImGui::GetColorU32(ImGuiCol_Text));
    ImGui::EndDisabled();
    ImGui::PopStyleColor(5);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip(hidden ? "Hidden in the editor (with its children): click to show. The game still shows it."
                                 : "Hide in the editor (with its children); the game still shows it.");
    }
}

void OutlinerPanel::DrawNode(EditorContext& context, Entity entity, bool filtering) {
    World& world = context.GetWorld();
    const std::vector<Entity> children = context.Hierarchy().ChildrenOf(entity);
    const bool selected = context.GetSelection().Contains(entity);

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick |
                               ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_FramePadding |
                               ImGuiTreeNodeFlags_AllowOverlap; // the eye button sits on the row
    if (children.empty()) {
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }
    if (selected) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }
    if (filtering) {
        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    }
    // Open the path to a selected node selected elsewhere (viewport pick).
    if (!children.empty()) {
        for (const Entity s : context.GetSelection().Entities()) {
            if (s != entity && IsSelfOrAncestor(world, entity, s)) {
                ImGui::SetNextItemOpen(true, ImGuiCond_Once);
                break;
            }
        }
    }

    ImGui::PushID(static_cast<int>(entity.index));
    const std::string name = DisplayName(world, entity);
    const bool hiddenInEditor = context.HiddenInEditor(entity);
    bool open = false;
    if (m_renaming == entity) {
        // Inline rename field in place of the label.
        open = ImGui::TreeNodeEx("##node", flags | ImGuiTreeNodeFlags_AllowOverlap, "%s", "");
        ImGui::SameLine();
        if (m_focusRename) {
            ImGui::SetKeyboardFocusHere();
            m_focusRename = false;
        }
        ImGui::SetNextItemWidth(-1.0f);
        const bool done = ImGui::InputText("##rename", m_renameBuffer, sizeof(m_renameBuffer),
                                           ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if (done || ImGui::IsItemDeactivated()) {
            if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && name != m_renameBuffer) {
                context.Rename(entity, m_renameBuffer);
            }
            m_renaming = kNullEntity;
        }
    } else {
        // Hidden in the editor: a dimmed name (and the closed eye at the right).
        if (hiddenInEditor) {
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
        }
        open = ImGui::TreeNodeEx("##node", flags, "%s", name.c_str());
        if (hiddenInEditor) {
            ImGui::PopStyleColor();
        }
        const bool rowClicked = ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen();
        const bool rowDoubleClicked = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        DrawRowInteractions(context, entity, name);
        const f32 rowTop = ImGui::GetItemRectMin().y;
        if (selected) {
            // Beam outline of the selected row (VisualDesign 3: Header colour + outline at 55 %).
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), Palette::Rgb(0xf59e0b, 140), 4.0f);
        }
        // No selection while the scene plays (Play and Pause), as in the viewport.
        if (rowClicked && context.Mode() == EditorMode::Edit) {
            const ImGuiIO& io = ImGui::GetIO();
            if (io.KeyCtrl || io.KeySuper) {
                context.GetSelection().Toggle(entity);
            } else if (io.KeyShift) {
                context.GetSelection().Add(entity);
            } else {
                context.GetSelection().Set(entity);
            }
        }
        if (rowDoubleClicked && children.empty()) {
            BeginRename(context, entity);
        }
        const f32 eye = ImGui::GetFrameHeight();
        bool gpu = false;
        if (const char* tag = TagOf(world, entity, gpu)) {
            EditorTheme::TypeTag(tag, gpu, eye);
        }
        DrawEye(context, entity, hiddenInEditor, rowTop, eye);
    }
    if (m_scrollTo == entity) {
        ImGui::SetScrollHereY(0.5f);
        m_scrollTo = kNullEntity;
    }

    if (open && !children.empty()) {
        for (const Entity child : children) {
            if (world.IsAlive(child) && (!filtering || MatchesFilter(context, child))) {
                DrawNode(context, child, filtering);
            }
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void OutlinerPanel::DrawRowInteractions(EditorContext& context, Entity entity, const std::string& name) {
    // Drag source and drop target (reparenting: drop onto a group or any entity to move it inside).
    if (context.Mode() == EditorMode::Edit && ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
        ImGui::SetDragDropPayload(kDragType, &entity, sizeof(Entity));
        const usize count = context.GetSelection().Contains(entity) ? context.TopmostSelected().size() : 1;
        if (count > 1) {
            ImGui::Text("Move %zu entities", count);
        } else {
            ImGui::Text("Move %s", name.c_str());
        }
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kDragType)) {
            Entity dragged;
            std::memcpy(&dragged, payload->Data, sizeof(Entity));
            context.MoveInto(dragged, entity);
        }
        ImGui::EndDragDropTarget();
    }
    if (context.Mode() == EditorMode::Edit && ImGui::BeginPopupContextItem("##menu")) {
        if (!context.GetSelection().Contains(entity)) {
            context.GetSelection().Set(entity);
        }
        DrawContextMenu(context, entity);
        ImGui::EndPopup();
    }
}

void OutlinerPanel::DrawContextMenu(EditorContext& context, Entity entity) {
    if (ImGui::BeginMenu(entity.IsNull() ? "Create" : "Create child")) {
        if (ImGui::MenuItem("Empty")) {
            context.CreateEmpty("Empty", entity);
        }
        if (ImGui::MenuItem("Group")) {
            context.CreateEmpty("Group", entity);
        }
        for (const AssetCatalog::Prototype& prototype : context.Catalog().Prototypes()) {
            if (ImGui::MenuItem(prototype.name.c_str())) {
                context.CreateFromPrototype(prototype, entity);
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Point Light")) {
            context.CreateLight(LightType::Point, entity);
        }
        if (ImGui::MenuItem("Spot Light")) {
            context.CreateLight(LightType::Spot, entity);
        }
        if (ImGui::MenuItem("Directional Light")) {
            context.CreateLight(LightType::Directional, entity);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Particle emitter")) {
            context.CreateParticleEmitter(entity);
        }
        ImGui::EndMenu();
    }
    if (entity.IsNull()) {
        ImGui::Separator();
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, context.CanPaste())) {
            context.Paste(kNullEntity);
        }
        return;
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Cut", "Ctrl+X")) {
        context.CutSelection();
    }
    if (ImGui::MenuItem("Copy", "Ctrl+C")) {
        context.CopySelection();
    }
    if (ImGui::MenuItem("Paste", "Ctrl+V", false, context.CanPaste())) {
        context.Paste(ParentOf(context.GetWorld(), entity));
    }
    if (ImGui::MenuItem("Paste as child", nullptr, false, context.CanPaste())) {
        context.Paste(entity);
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Rename", "F2")) {
        context.Events().Post(RenameEntityEvent{entity});
    }
    if (ImGui::MenuItem("Duplicate", "Ctrl+D")) {
        context.DuplicateSelection();
    }
    if (ImGui::MenuItem("Group selection", "Ctrl+G")) {
        context.GroupSelection();
    }
    if (ImGui::MenuItem("Focus", "F")) {
        context.FocusSelection();
    }
    if (ImGui::MenuItem("Unparent", nullptr, false, !ParentOf(context.GetWorld(), entity).IsNull())) {
        context.Reparent(entity, kNullEntity);
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Delete", "Del")) {
        context.DeleteSelection();
    }
}

} // namespace vt::editor
