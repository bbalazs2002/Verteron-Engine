#include "panels/FileManagerView.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string_view>

#include <imgui.h>

#include "core/DemoProject.h"
#include "core/EditorTheme.h"
#include "core/IconsVerteron.h"

namespace vt::editor {

namespace {

constexpr const char* kDragType = "VT_FILE";

bool EndsWith(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

const char* TypeOf(const FileNode& node) {
    if (node.folder) return "Folder";
    const std::string_view path = node.path;
    if (EndsWith(path, ".cpp") || EndsWith(path, ".cc") || EndsWith(path, ".h") || EndsWith(path, ".hpp")) return "C++";
    if (EndsWith(path, ".wgsl")) return "WGSL";
    if (EndsWith(path, ".vtscene")) return "Scene";
    if (EndsWith(path, ".vtcurve")) return "Curve";
    if (EndsWith(path, ".vtsurface")) return "Surface";
    if (EndsWith(path, ".obj")) return "Model";
    if (EndsWith(path, ".mtl")) return "Material";
    if (EndsWith(path, ".png") || EndsWith(path, ".jpg") || EndsWith(path, ".jpeg")) return "Image";
    if (EndsWith(path, ".wasm")) return "Module";
    if (EndsWith(path, ".md") || EndsWith(path, ".txt")) return "Text";
    if (EndsWith(path, ".json")) return "JSON";
    return "File";
}

std::string SizeText(u64 bytes) {
    char text[32];
    if (bytes < 1024) {
        std::snprintf(text, sizeof(text), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024 * 1024) {
        std::snprintf(text, sizeof(text), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return text;
}

bool Contains(std::string_view text, const char* filter) {
    if (filter[0] == '\0') {
        return true;
    }
    const std::string_view needle(filter);
    return std::search(text.begin(), text.end(), needle.begin(), needle.end(), [](char a, char b) {
               return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
           }) != text.end();
}

// The icon in front of a name: a folder or a file.
void Glyph(bool folder) {
    ImGui::PushStyleColor(ImGuiCol_Text, folder ? Palette::Beam : Palette::TextMuted);
    ImGui::TextUnformatted(folder ? ICON_VT_FOLDER : ICON_VT_FILE);
    ImGui::PopStyleColor();
    ImGui::SameLine(0.0f, 4.0f * EditorTheme::Scale());
}

void ProjectOnlyTooltip(bool available) {
    if (!available && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", kProjectOnlyHint);
    }
}

} // namespace

void FileManagerView::Refresh(EditorContext& context) {
    if (m_revision == context.ProjectFilesRevision()) {
        return;
    }
    m_revision = context.ProjectFilesRevision();
    m_nodes = context.Files().Store().List();
    m_folderCount = static_cast<usize>(std::count_if(m_nodes.begin(), m_nodes.end(), [](const FileNode& n) { return n.folder; }));
    m_fileCount = m_nodes.size() - m_folderCount;
    if (!m_folder.empty() && !context.Files().Store().IsFolder(m_folder)) {
        m_folder.clear(); // removed or renamed
    }
}

void FileManagerView::Finish(EditorContext& context, const FileChangeSet& changes, const std::string& error, const char* what) {
    if (!error.empty()) {
        context.SetStatus(std::string(what) + " failed: " + error);
        return;
    }
    context.FilesChanged(changes);
    Refresh(context);
}

void FileManagerView::StartRename(const std::string& path) {
    m_renamePath = path;
    const std::string_view name = FileNameOf(path);
    const usize length = std::min(name.size(), sizeof(m_renameBuffer) - 1);
    std::memcpy(m_renameBuffer, name.data(), length);
    m_renameBuffer[length] = '\0';
    m_openRename = true;
}

void FileManagerView::Open(EditorContext& context, const FileNode& node) {
    if (node.folder) {
        Navigate(node.path);
        return;
    }
    ProjectSession* project = context.Project();
    if (IsTextPath(node.path)) {
        if (project != nullptr) {
            project->OpenCode(node.path);
        } else {
            context.Events().Post(PreviewFileEvent{node.path});
        }
        return;
    }
    if (project != nullptr && EndsWith(node.path, ".obj")) {
        const std::string source = context.ProjectRoot() + "/" + node.path;
        for (const AssetCatalog::Model& model : context.Catalog().Models()) {
            if (model.source == source) {
                const Entity primary = context.GetSelection().Primary();
                const Entity parent = context.GetWorld().IsAlive(primary) ? ParentOf(context.GetWorld(), primary) : kNullEntity;
                context.InstantiateModel(model, parent);
                return;
            }
        }
    }
    context.Events().Post(PreviewFileEvent{node.path}); // a description of the file in the Code Editor panel
}

void FileManagerView::Paste(EditorContext& context, const std::string& folder) {
    if (!m_clipboard) {
        return;
    }
    FileChangeSet changes;
    std::string error;
    if (m_clipboard->cut) {
        if (const auto moved = context.Files().MoveInto(m_clipboard->path, folder, changes, error)) {
            m_selected = *moved;
            m_clipboard.reset();
        }
        Finish(context, changes, error, "Move");
    } else {
        if (const auto copied = context.Files().CopyInto(m_clipboard->path, folder, changes, error)) {
            m_selected = *copied;
        }
        Finish(context, changes, error, "Copy");
    }
}

void FileManagerView::DropTarget(EditorContext& context, const std::string& folder) {
    if (!ImGui::BeginDragDropTarget()) {
        return;
    }
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kDragType)) {
        const std::string path(static_cast<const char*>(payload->Data));
        FileChangeSet changes;
        std::string error;
        const bool copy = ImGui::GetIO().KeyCtrl;
        const auto result = copy ? context.Files().CopyInto(path, folder, changes, error)
                                 : context.Files().MoveInto(path, folder, changes, error);
        if (result) {
            m_selected = *result;
        }
        Finish(context, changes, error, copy ? "Copy" : "Move");
    }
    ImGui::EndDragDropTarget();
}

void FileManagerView::DrawToolbar(EditorContext& context) {
    const f32 s = EditorTheme::Scale();
    const bool project = context.Project() != nullptr;
    ImGui::BeginDisabled(m_folder.empty());
    if (EditorTheme::IconButton(ICON_VT_UP "##up", "Up to the parent folder")) {
        Navigate(ParentFolder(m_folder));
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    // Path bar: each part navigates there; folders are drop targets too.
    if (ImGui::SmallButton("Project")) {
        Navigate("");
    }
    DropTarget(context, "");
    std::string_view rest = m_folder;
    std::string prefix;
    while (!rest.empty()) {
        const usize slash = rest.find('/');
        const std::string_view part = rest.substr(0, slash);
        prefix = JoinPath(prefix, part);
        ImGui::SameLine(0.0f, 2.0f * s);
        ImGui::TextDisabled("/");
        ImGui::SameLine(0.0f, 2.0f * s);
        ImGui::PushID(prefix.c_str());
        if (ImGui::SmallButton(std::string(part).c_str())) {
            Navigate(prefix);
            ImGui::PopID();
            break;
        }
        DropTarget(context, prefix);
        ImGui::PopID();
        rest = slash == std::string_view::npos ? std::string_view{} : rest.substr(slash + 1);
    }
    // Right side: actions and the filter.
    const f32 right = ImGui::GetFrameHeight() * 2.0f + ImGui::GetStyle().ItemSpacing.x * 2.0f + 200.0f * s;
    const f32 pathEnd = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x; // end of the path bar (window x)
    const f32 contentRight = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    ImGui::SameLine(std::max(pathEnd + 12.0f * s, contentRight - right));
    if (EditorTheme::IconButton(ICON_VT_FOLDER_NEW "##newfolder", "New folder")) {
        FileChangeSet changes;
        std::string error;
        if (const auto folder = context.Files().NewFolder(m_folder, changes, error)) {
            m_selected = *folder;
            StartRename(*folder);
        }
        Finish(context, changes, error, "New folder");
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!project);
    if (EditorTheme::IconButton(ICON_VT_UPLOAD "##import", project ? "Upload files into assets/ (or drop files onto the editor)"
                                                                   : "Upload files\nAvailable inside a server project: open the editor from the Projects page.") &&
        project) {
        context.Project()->ImportFiles();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##filter", "Filter", m_filter, sizeof(m_filter));
}

void FileManagerView::DrawTree(EditorContext& context, const std::string& folder, int depth) {
    for (const FileNode& node : m_nodes) {
        if (!node.folder || ParentFolder(node.path) != folder) {
            continue;
        }
        const bool hasChildren = std::any_of(m_nodes.begin(), m_nodes.end(), [&](const FileNode& n) {
            return n.folder && ParentFolder(n.path) == node.path;
        });
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
        if (!hasChildren) {
            flags |= ImGuiTreeNodeFlags_Leaf;
        }
        if (node.path == m_folder) {
            flags |= ImGuiTreeNodeFlags_Selected;
        }
        // Folders on the way to the current one start open.
        if (m_folder.size() > node.path.size() && m_folder.compare(0, node.path.size(), node.path) == 0 &&
            m_folder[node.path.size()] == '/') {
            ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        }
        ImGui::PushID(node.path.c_str());
        const bool open = ImGui::TreeNodeEx("##folder", flags, "%s", std::string(FileNameOf(node.path)).c_str());
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            Navigate(node.path);
        }
        DropTarget(context, node.path);
        if (ImGui::BeginPopupContextItem("##menu")) {
            DrawItemMenu(context, node);
            ImGui::EndPopup();
        }
        if (open) {
            DrawTree(context, node.path, depth + 1);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
}

void FileManagerView::DrawItemMenu(EditorContext& context, const FileNode& node) {
    m_selected = node.path;
    if (ImGui::MenuItem(node.folder ? "Open folder" : "Open")) {
        Open(context, node);
    }
    ImGui::Separator();
    if (ImGui::MenuItem(ICON_VT_RENAME "  Rename...")) {
        StartRename(node.path);
    }
    if (ImGui::MenuItem(ICON_VT_CUT "  Cut")) {
        m_clipboard = Clipboard{node.path, true};
    }
    if (ImGui::MenuItem(ICON_VT_COPY "  Copy")) {
        m_clipboard = Clipboard{node.path, false};
    }
    if (node.folder && ImGui::MenuItem(ICON_VT_PASTE "  Paste into", nullptr, false, m_clipboard.has_value())) {
        Paste(context, node.path);
    }
    if (ImGui::MenuItem("Duplicate")) {
        FileChangeSet changes;
        std::string error;
        if (const auto copy = context.Files().CopyInto(node.path, ParentFolder(node.path), changes, error)) {
            m_selected = *copy;
        }
        Finish(context, changes, error, "Duplicate");
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Copy path")) {
        ImGui::SetClipboardText(node.path.c_str());
    }
    ImGui::Separator();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Err);
    if (ImGui::MenuItem(ICON_VT_DELETE "  Delete...")) {
        m_deletePath = node.path;
        m_openDelete = true;
    }
    ImGui::PopStyleColor();
}

void FileManagerView::DrawList(EditorContext& context) {
    const f32 s = EditorTheme::Scale();
    const std::vector<FileNode> children = context.Files().Children(m_folder);
    if (ImGui::BeginTable("contents", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 80.0f * s);
        ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 80.0f * s);
        ImGui::TableHeadersRow();
        for (const FileNode& node : children) {
            const std::string name(FileNameOf(node.path));
            if (!Contains(name, m_filter)) {
                continue;
            }
            ImGui::PushID(node.path.c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            Glyph(node.folder);
            const bool cut = m_clipboard && m_clipboard->cut && m_clipboard->path == node.path;
            if (cut) {
                ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
            }
            if (ImGui::Selectable(name.c_str(), m_selected == node.path,
                                  ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                m_selected = node.path;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    Open(context, node);
                }
            }
            if (cut) {
                ImGui::PopStyleColor();
            }
            if (ImGui::IsItemHovered() && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                ImGui::SetTooltip("%s\nDouble click: %s. Right click: more. Drag onto a folder to move it (Ctrl: copy).",
                                  node.path.c_str(), node.folder ? "open the folder" : "open");
            }
            if (ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload(kDragType, node.path.c_str(), node.path.size() + 1);
                ImGui::Text("%s %s", ImGui::GetIO().KeyCtrl ? "Copy" : "Move", name.c_str());
                ImGui::EndDragDropSource();
            }
            if (node.folder) {
                DropTarget(context, node.path);
            }
            if (ImGui::BeginPopupContextItem("##menu")) {
                DrawItemMenu(context, node);
                ImGui::EndPopup();
            }
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", TypeOf(node));
            ImGui::TableNextColumn();
            if (!node.folder) {
                ImGui::TextDisabled("%s", SizeText(node.size).c_str());
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (children.empty()) {
        ImGui::TextDisabled("This folder is empty. Right click for a new folder or Paste.");
    }
    // Right click beside the items: actions on the current folder.
    if (ImGui::BeginPopupContextWindow("##folder", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        if (ImGui::MenuItem(ICON_VT_FOLDER_NEW "  New folder")) {
            FileChangeSet changes;
            std::string error;
            if (const auto folder = context.Files().NewFolder(m_folder, changes, error)) {
                m_selected = *folder;
                StartRename(*folder);
            }
            Finish(context, changes, error, "New folder");
        }
        if (ImGui::MenuItem(ICON_VT_PASTE "  Paste", nullptr, false, m_clipboard.has_value())) {
            Paste(context, m_folder);
        }
        const bool project = context.Project() != nullptr;
        if (ImGui::MenuItem(ICON_VT_UPLOAD "  Upload files...", nullptr, false, project) && project) {
            context.Project()->ImportFiles();
        }
        ProjectOnlyTooltip(project);
        ImGui::EndPopup();
    }
}

void FileManagerView::DrawPopups(EditorContext& context) {
    const f32 s = EditorTheme::Scale();
    if (m_openRename) {
        ImGui::OpenPopup("Rename##file");
        m_openRename = false;
    }
    ImGui::SetNextWindowSize(ImVec2(360.0f * s, 0.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Rename##file", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextDisabled("%s", m_renamePath.c_str());
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(340.0f * s);
        const bool enter = ImGui::InputText("##name", m_renameBuffer, sizeof(m_renameBuffer), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if (enter || ImGui::Button("Rename")) {
            FileChangeSet changes;
            std::string error;
            if (const auto renamed = context.Files().Rename(m_renamePath, m_renameBuffer, changes, error)) {
                if (m_selected == m_renamePath) {
                    m_selected = *renamed;
                }
                if (m_clipboard && m_clipboard->path == m_renamePath) {
                    m_clipboard->path = *renamed;
                }
            }
            Finish(context, changes, error, "Rename");
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (m_openDelete) {
        ImGui::OpenPopup("Delete##file");
        m_openDelete = false;
    }
    if (ImGui::BeginPopupModal("Delete##file", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const bool folder = context.Files().Store().IsFolder(m_deletePath);
        ImGui::Text("Delete %s?", m_deletePath.c_str());
        if (folder) {
            ImGui::TextDisabled("The folder and everything in it.");
        }
        ImGui::TextDisabled(context.Project() != nullptr ? "The last save keeps it until the next save."
                                                         : "Demo: the sample files return when the page reloads.");
        if (ImGui::Button("Delete")) {
            FileChangeSet changes;
            std::string error;
            context.Files().Delete(m_deletePath, changes, error);
            if (m_clipboard && m_clipboard->path == m_deletePath) {
                m_clipboard.reset();
            }
            Finish(context, changes, error, "Delete");
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void FileManagerView::DrawFolders(EditorContext& context) {
    const f32 s = EditorTheme::Scale();
    Refresh(context);
    DrawToolbar(context);
    if (context.Project() == nullptr) {
        EditorTheme::Notice("DEMO", "A sample project in memory: the file operations work, but nothing is saved. In "
                                    "a server project this is the project's working copy; uploads and a local "
                                    "folder add files, and text files open in the code editor.");
    }
    ImGui::BeginChild("tree", ImVec2(200.0f * s, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
    ImGuiTreeNodeFlags rootFlags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (m_folder.empty()) {
        rootFlags |= ImGuiTreeNodeFlags_Selected;
    }
    const bool open = ImGui::TreeNodeEx("##root", rootFlags, "Project");
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        Navigate("");
    }
    DropTarget(context, "");
    if (open) {
        DrawTree(context, "", 0);
        ImGui::TreePop();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("list", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    DrawList(context);
    ImGui::EndChild();
    DrawPopups(context);
}

void FileManagerView::DrawAllFiles(EditorContext& context) {
    const f32 s = EditorTheme::Scale();
    Refresh(context);
    ImGui::SetNextItemWidth(220.0f * s);
    ImGui::InputTextWithHint("##filter", "Filter files", m_filter, sizeof(m_filter));
    if (context.Project() == nullptr) {
        ImGui::SameLine();
        ImGui::TextDisabled("Demo: a sample project in memory");
    }
    if (m_fileCount == 0) {
        ImGui::TextDisabled("The project has no files yet. Save once to write the scene, or import assets.");
        return;
    }
    if (!ImGui::BeginTable("files", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp)) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Path");
    ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 80.0f * s);
    ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 80.0f * s);
    ImGui::TableHeadersRow();
    ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Small);
    for (const FileNode& node : m_nodes) {
        if (node.folder || !Contains(node.path, m_filter)) {
            continue;
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::Selectable(node.path.c_str(), m_selected == node.path,
                              ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
            m_selected = node.path;
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                Open(context, node);
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Double click: open");
        }
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", TypeOf(node));
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", SizeText(node.size).c_str());
    }
    ImGui::PopFont();
    ImGui::EndTable();
}

} // namespace vt::editor
