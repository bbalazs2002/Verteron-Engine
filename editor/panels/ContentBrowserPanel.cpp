#include "panels/ContentBrowserPanel.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

#include <imgui.h>

#include "core/DemoProject.h"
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

void ContentBrowserPanel::OnGui(EditorContext& context) {
    const f32 s = EditorTheme::Scale();
    AssetCatalog& catalog = context.Catalog();
    // Sections on the left, cards on the right.
    ImGui::BeginChild("sections", ImVec2(150.0f * s, 0), ImGuiChildFlags_None);
    // Without a project the Files section lists a sample project, read-only (DemoProject.h).
    ListFiles(context);
    const char* sections[] = {"Models", "Shapes", "Materials", "Files"};
    const usize counts[] = {catalog.Models().size(), catalog.Prototypes().size(), catalog.Materials().size(), m_files.size()};
    for (int i = 0; i < 4; ++i) {
        char label[48];
        std::snprintf(label, sizeof(label), "%s  (%zu)", sections[i], counts[i]);
        if (ImGui::Selectable(label, m_section == i)) {
            m_section = i;
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("cards", ImVec2(0, 0), ImGuiChildFlags_None);
    if (m_section == 3) {
        DrawFiles(context);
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

namespace {

bool EndsWith(const std::string& text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

} // namespace

void ContentBrowserPanel::ListFiles(const EditorContext& context) {
    if (m_filesRevision == context.ProjectFilesRevision()) {
        return;
    }
    m_filesRevision = context.ProjectFilesRevision();
    m_files.clear();
    if (context.ProjectRoot().empty()) {
        for (const DemoFile& file : DemoProjectFiles()) {
            m_files.push_back({std::string(file.path), file.size});
        }
        return;
    }
    namespace fs = std::filesystem;
    const fs::path root(context.ProjectRoot());
    std::error_code error;
    for (fs::recursive_directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        if (!it->is_regular_file(error)) {
            continue;
        }
        FileEntry entry;
        entry.path = it->path().lexically_relative(root).generic_string();
        entry.size = static_cast<u64>(it->file_size(error));
        m_files.push_back(std::move(entry));
    }
    std::sort(m_files.begin(), m_files.end(), [](const FileEntry& a, const FileEntry& b) { return a.path < b.path; });
}

void ContentBrowserPanel::DrawFiles(EditorContext& context) {
    const f32 s = EditorTheme::Scale();
    ProjectSession* project = context.Project();
    ImGui::SetNextItemWidth(220.0f * s);
    ImGui::InputTextWithHint("##filter", "Filter files", m_filter, sizeof(m_filter));
    ImGui::SameLine();
    ImGui::BeginDisabled(project == nullptr);
    if (ImGui::Button("Import files...") && project != nullptr) {
        project->ImportFiles();
    }
    ImGui::EndDisabled();
    if (project == nullptr && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", kProjectOnlyHint);
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::TextUnformatted("or drop files onto the editor");
    ImGui::PopStyleColor();
    if (project == nullptr) {
        EditorTheme::Notice("DEMO", "A sample project's files. In a server project this lists the project: text "
                                    "files open in the code editor, OBJ files add their model, and uploads and a "
                                    "local folder add files. Double click a text file for a read-only preview.");
    }
    if (m_files.empty()) {
        ImGui::TextDisabled("The project has no files yet. Save once to write the scene, or import assets.");
        return;
    }
    const Entity primary = context.GetSelection().Primary();
    const Entity parent = context.GetWorld().IsAlive(primary) ? ParentOf(context.GetWorld(), primary) : kNullEntity;
    if (!ImGui::BeginTable("files", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp)) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Path");
    ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 90.0f * s);
    ImGui::TableHeadersRow();
    ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Small);
    for (const FileEntry& file : m_files) {
        if (m_filter[0] != '\0' && file.path.find(m_filter) == std::string::npos) {
            continue;
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Selectable(file.path.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick);
        const bool open = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        const bool text = IsTextPath(file.path);
        if (ImGui::IsItemHovered()) {
            const char* tip = project == nullptr ? (text ? "Double click: read-only preview in the Code Editor panel"
                                                         : kProjectOnlyHint)
                              : EndsWith(file.path, ".obj") ? "Double click: add the model to the scene"
                              : text                        ? "Double click: open in the code editor"
                                                            : file.path.c_str();
            ImGui::SetTooltip("%s", tip);
        }
        if (open) {
            if (!context.ProjectRoot().empty() && EndsWith(file.path, ".obj")) {
                const std::string source = context.ProjectRoot() + "/" + file.path;
                for (const AssetCatalog::Model& model : context.Catalog().Models()) {
                    if (model.source == source) {
                        context.InstantiateModel(model, parent);
                        break;
                    }
                }
            } else if (text && project != nullptr) {
                project->OpenCode(file.path);
            } else if (text) {
                context.Events().Post(PreviewFileEvent{file.path});
            }
        }
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%.1f KB", static_cast<double>(file.size) / 1024.0);
    }
    ImGui::PopFont();
    ImGui::EndTable();
}

} // namespace vt::editor
