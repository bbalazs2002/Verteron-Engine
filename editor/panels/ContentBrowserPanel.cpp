#include "panels/ContentBrowserPanel.h"

#include <algorithm>

#include <imgui.h>

#include "core/EditorTheme.h"

namespace vt::editor {

namespace {

// One asset card: a square tile with a type tag and the name below. Returns true on double click.
bool Card(const char* name, const char* tag, bool gpu, f32 size, const char* tooltip) {
    const f32 s = EditorTheme::Scale();
    ImGui::BeginGroup();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(name, ImVec2(size, size));
    const bool hovered = ImGui::IsItemHovered();
    const bool activated = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 end(start.x + size, start.y + size);
    draw->AddRectFilled(start, end, Palette::Elevated, 6.0f * s);
    draw->AddRect(start, end, hovered ? Palette::Beam : Palette::Border, 6.0f * s);
    // A simple glyph: cube outline for meshes/models, a swatch circle for materials.
    const ImVec2 c(start.x + size * 0.5f, start.y + size * 0.45f);
    const f32 r = size * 0.22f;
    const ImU32 accent = gpu ? Palette::ParticleHover : Palette::Beam;
    if (tag[0] == 'M' && tag[1] == 'A') {
        draw->AddCircleFilled(c, r, accent);
    } else {
        draw->AddQuad(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y - r * 0.5f), ImVec2(c.x, c.y), ImVec2(c.x - r, c.y - r * 0.5f), accent, 1.5f * s);
        draw->AddLine(ImVec2(c.x - r, c.y - r * 0.5f), ImVec2(c.x - r, c.y + r * 0.5f), accent, 1.5f * s);
        draw->AddLine(ImVec2(c.x + r, c.y - r * 0.5f), ImVec2(c.x + r, c.y + r * 0.5f), accent, 1.5f * s);
        draw->AddLine(ImVec2(c.x, c.y), ImVec2(c.x, c.y + r), accent, 1.5f * s);
        draw->AddLine(ImVec2(c.x - r, c.y + r * 0.5f), ImVec2(c.x, c.y + r), accent, 1.5f * s);
        draw->AddLine(ImVec2(c.x + r, c.y + r * 0.5f), ImVec2(c.x, c.y + r), accent, 1.5f * s);
    }
    ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Micro);
    const ImVec2 tagSize = ImGui::CalcTextSize(tag);
    draw->AddText(ImVec2(end.x - tagSize.x - 5.0f * s, start.y + 4.0f * s), accent, tag);
    ImGui::PopFont();
    // Name, clipped to the card width.
    ImGui::PushFont(EditorTheme::Fonts().ui, FontSize::Small);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + size);
    ImGui::TextUnformatted(name);
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::EndGroup();
    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        ImGui::SetTooltip("%s", tooltip);
    }
    return activated;
}

} // namespace

void ContentBrowserPanel::OnEvent(EditorContext&, const EditorEvent& event) {
    if (const auto* browse = std::get_if<BrowseFolderEvent>(&event)) {
        m_section = 3;
        m_fileManager.Navigate(browse->folder);
    }
}

void ContentBrowserPanel::OnGui(EditorContext& context) {
    const f32 s = EditorTheme::Scale();
    AssetCatalog& catalog = context.Catalog();
    // Sections on the left, cards on the right.
    ImGui::BeginChild("sections", ImVec2(150.0f * s, 0), ImGuiChildFlags_None);
    m_fileManager.Refresh(context);
    const char* sections[] = {"Models", "Shapes", "Materials", "Files", "All files"};
    const usize counts[] = {catalog.Models().size(), catalog.Prototypes().size(), catalog.Materials().size(),
                            m_fileManager.FolderCount(), m_fileManager.FileCount()};
    for (int i = 0; i < 5; ++i) {
        char label[48];
        std::snprintf(label, sizeof(label), i == 3 ? "%s  (%zu folders)" : "%s  (%zu)", sections[i], counts[i]);
        if (ImGui::Selectable(label, m_section == i)) {
            m_section = i;
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("cards", ImVec2(0, 0), ImGuiChildFlags_None);
    if (m_section >= 3) {
        if (m_section == 3) {
            m_fileManager.DrawFolders(context);
        } else {
            m_fileManager.DrawAllFiles(context);
        }
        ImGui::EndChild();
        return;
    }

    // Where new instances go: next to the primary selection (same parent).
    const Entity primary = context.GetSelection().Primary();
    const Entity parent = context.GetWorld().IsAlive(primary) ? ParentOf(context.GetWorld(), primary) : kNullEntity;
    const f32 card = 92.0f * s;
    const f32 width = ImGui::GetContentRegionAvail().x;
    const int columns = std::max(1, static_cast<int>(width / (card + ImGui::GetStyle().ItemSpacing.x)));
    int column = 0;
    auto next = [&]() {
        if (++column < columns) {
            ImGui::SameLine();
        } else {
            column = 0;
        }
    };

    if (m_section == 0) {
        for (const AssetCatalog::Model& model : catalog.Models()) {
            ImGui::PushID(&model);
            if (Card(model.name.c_str(), "MODEL", true, card, model.source.c_str())) {
                context.InstantiateModel(model, parent);
            }
            if (ImGui::BeginDragDropSource()) {
                const AssetCatalog::Model* pointer = &model;
                ImGui::SetDragDropPayload("VT_MODEL", &pointer, sizeof(pointer));
                ImGui::Text("Add %s", model.name.c_str());
                ImGui::EndDragDropSource();
            }
            ImGui::PopID();
            next();
        }
    } else if (m_section == 1) {
        for (const AssetCatalog::Prototype& prototype : catalog.Prototypes()) {
            ImGui::PushID(&prototype);
            if (Card(prototype.name.c_str(), "MESH", true, card, "Double click to add")) {
                context.CreateFromPrototype(prototype, parent);
            }
            if (ImGui::BeginDragDropSource()) {
                const AssetCatalog::Prototype* pointer = &prototype;
                ImGui::SetDragDropPayload("VT_PROTOTYPE", &pointer, sizeof(pointer));
                ImGui::Text("Add %s", prototype.name.c_str());
                ImGui::EndDragDropSource();
            }
            ImGui::PopID();
            next();
        }
    } else {
        for (const AssetCatalog::Entry& material : catalog.Materials()) {
            ImGui::PushID(static_cast<int>(material.id));
            const bool apply = Card(material.name.c_str(), "MAT", false, card, "Double click: assign to the selection");
            if (apply) {
                // Assign to every selected mesh renderer (one undo step per entity, merged by the user's intent).
                for (const Entity e : std::vector<Entity>(context.GetSelection().Entities().begin(),
                                                          context.GetSelection().Entities().end())) {
                    if (const MeshRenderer* renderer = context.GetWorld().GetConst<MeshRenderer>(e)) {
                        MeshRenderer updated = *renderer;
                        updated.material = material.id;
                        context.EditComponent(e, updated, false, "Assign material");
                    }
                }
            }
            ImGui::PopID();
            next();
        }
    }
    if (column != 0) {
        ImGui::NewLine();
    }
    ImGui::EndChild();
}

} // namespace vt::editor
