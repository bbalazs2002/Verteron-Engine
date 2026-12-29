#include "panels/OutlinerPanel.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include <imgui.h>

#include "core/EditorTheme.h"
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
            context.Reparent(dragged, kNullEntity);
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

void OutlinerPanel::DrawNode(EditorContext& context, Entity entity, bool filtering) {
    World& world = context.GetWorld();
    const std::vector<Entity> children = context.Hierarchy().ChildrenOf(entity);
    const bool selected = context.GetSelection().Contains(entity);

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick |
                               ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_FramePadding;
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
        open = ImGui::TreeNodeEx("##node", flags, "%s", name.c_str());
        if (selected) {
            // Beam outline of the selected row (VisualDesign 3: Header colour + outline at 55 %).
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), Palette::Rgb(0xf59e0b, 140), 4.0f);
        }
        // No selection while the scene plays (Play and Pause), as in the viewport.
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen() && context.Mode() == EditorMode::Edit) {
            const ImGuiIO& io = ImGui::GetIO();
            if (io.KeyCtrl || io.KeySuper) {
                context.GetSelection().Toggle(entity);
            } else if (io.KeyShift) {
                context.GetSelection().Add(entity);
            } else {
                context.GetSelection().Set(entity);
            }
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && children.empty()) {
            BeginRename(context, entity);
        }
        bool gpu = false;
        if (const char* tag = TagOf(world, entity, gpu)) {
            EditorTheme::TypeTag(tag, gpu);
        }
    }
    if (m_scrollTo == entity) {
        ImGui::SetScrollHereY(0.5f);
        m_scrollTo = kNullEntity;
    }

    // Drag source and drop target (reparenting).
    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
        ImGui::SetDragDropPayload(kDragType, &entity, sizeof(Entity));
        ImGui::Text("Move %s", name.c_str());
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kDragType)) {
            Entity dragged;
            std::memcpy(&dragged, payload->Data, sizeof(Entity));
            context.Reparent(dragged, entity);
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

void OutlinerPanel::DrawContextMenu(EditorContext& context, Entity entity) {
    if (ImGui::BeginMenu(entity.IsNull() ? "Create" : "Create child")) {
        if (ImGui::MenuItem("Empty")) {
            context.CreateEmpty("Empty", entity);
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
        ImGui::EndMenu();
    }
    if (entity.IsNull()) {
        return;
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Rename", "F2")) {
        context.Events().Post(RenameEntityEvent{entity});
    }
    if (ImGui::MenuItem("Duplicate", "Ctrl+D")) {
        context.DuplicateSelection();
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
