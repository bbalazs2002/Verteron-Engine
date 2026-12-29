#include "panels/CodeEditorPanel.h"

#include <algorithm>
#include <array>
#include <optional>
#include <cctype>
#include <string_view>

#include <imgui.h>

#include "core/DemoProject.h"
#include "core/EditorTheme.h"
#include "core/IconsVerteron.h"

namespace vt::editor {

namespace {

bool EndsWith(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

const char* LanguageOf(std::string_view path) {
    if (EndsWith(path, ".cpp") || EndsWith(path, ".cc") || EndsWith(path, ".h") || EndsWith(path, ".hpp")) return "C++";
    if (EndsWith(path, ".wgsl")) return "WGSL";
    if (EndsWith(path, ".md")) return "Markdown";
    if (EndsWith(path, ".mtl")) return "MTL";
    return "JSON";
}

bool IsKeyword(std::string_view word) {
    static constexpr std::array<std::string_view, 36> kKeywords = {
        "auto",   "bool",    "break",     "case",     "const",  "constexpr", "continue", "double", "else",
        "enum",   "false",   "float",     "for",      "if",     "include",   "inline",   "int",    "namespace",
        "nullptr", "pragma", "private",   "public",   "return", "static",    "struct",   "switch", "template",
        "true",   "typename", "uint32_t", "unsigned", "using",  "var",       "void",     "while",  "fn"};
    return std::find(kKeywords.begin(), kKeywords.end(), word) != kKeywords.end();
}

// Draws one line with simple colouring: comments, strings, numbers, keywords and preprocessor lines.
void DrawCodeLine(std::string_view line) {
    struct Segment {
        usize begin, end;
        ImU32 color;
    };
    std::vector<Segment> segments;
    const usize firstChar = line.find_first_not_of(" \t");
    if (firstChar != std::string_view::npos && line[firstChar] == '#') {
        segments.push_back({0, line.size(), Palette::Beam});
    } else {
        usize i = 0;
        while (i < line.size()) {
            const char c = line[i];
            usize end = i + 1;
            ImU32 color = Palette::Text;
            if (c == '/' && i + 1 < line.size() && line[i + 1] == '/') {
                end = line.size();
                color = Palette::TextDim;
            } else if (c == '"') {
                while (end < line.size() && line[end] != '"') {
                    end += line[end] == '\\' ? 2 : 1;
                }
                end = std::min(end + 1, line.size());
                color = Palette::Ok;
            } else if (std::isdigit(static_cast<unsigned char>(c)) != 0) {
                while (end < line.size() && (std::isalnum(static_cast<unsigned char>(line[end])) != 0 || line[end] == '.')) {
                    ++end;
                }
                color = Palette::AccentSky;
            } else if (std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_') {
                while (end < line.size() && (std::isalnum(static_cast<unsigned char>(line[end])) != 0 || line[end] == '_')) {
                    ++end;
                }
                if (IsKeyword(line.substr(i, end - i))) {
                    color = Palette::ParticleHover;
                }
            }
            if (!segments.empty() && segments.back().color == color && segments.back().end == i) {
                segments.back().end = end;
            } else {
                segments.push_back({i, end, color});
            }
            i = end;
        }
    }
    if (segments.empty()) {
        ImGui::NewLine();
        return;
    }
    for (usize k = 0; k < segments.size(); ++k) {
        if (k > 0) {
            ImGui::SameLine(0.0f, 0.0f);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, segments[k].color);
        ImGui::TextUnformatted(line.data() + segments[k].begin, line.data() + segments[k].end);
        ImGui::PopStyleColor();
    }
}

// What a file the code editor does not open is, and how it is used.
const char* DescriptionOf(std::string_view path) {
    if (EndsWith(path, ".wasm")) {
        return "The game module: the code under src/ compiled to WebAssembly by Build game code (Ctrl+B), or by "
               "vt build in a local folder. The editor loads it by itself after each build; it is not edited by "
               "hand. Exported games carry it in game.pak.";
    }
    if (EndsWith(path, ".png") || EndsWith(path, ".jpg") || EndsWith(path, ".jpeg")) {
        return "An image. Materials use it as a texture through their MTL file (for example map_Kd). Edit it in an "
               "image editor and import it again, or change it in a connected local folder.";
    }
    if (EndsWith(path, ".obj")) {
        return "A 3D model (Wavefront OBJ) with its materials in the MTL file next to it. In a project a double "
               "click adds it to the scene; edit it in a modelling tool and import it again.";
    }
    return "A binary file: the editor has no viewer for it. It is saved and exported with the project.";
}

void DisabledIconButton(const char* icon, const char* action) {
    ImGui::BeginDisabled();
    const std::string tooltip = std::string(action) + "\n" + kProjectOnlyHint;
    EditorTheme::IconButton(icon, tooltip.c_str());
    ImGui::EndDisabled();
}

} // namespace

void CodeEditorPanel::OnEvent(EditorContext&, const EditorEvent& event) {
    if (const auto* preview = std::get_if<PreviewFileEvent>(&event)) {
        if (std::find(m_open.begin(), m_open.end(), preview->path) == m_open.end()) {
            m_open.push_back(preview->path);
        }
        m_active = preview->path;
        m_select = true;
    }
}

void CodeEditorPanel::OnGui(EditorContext& context) {
    if (context.Project() != nullptr) {
        EditorTheme::Notice("MONACO", "Text files open in the code editor above the editor: double click one in "
                                      "Content Browser > Files. Saving a file under src/ builds the game code.");
        // Other files previewed from the file manager show their description here.
        std::erase_if(m_open, [](const std::string& path) { return IsTextPath(path); });
        if (m_open.empty()) {
            return;
        }
        if (std::find(m_open.begin(), m_open.end(), m_active) == m_open.end()) {
            m_active = m_open.front();
        }
        ImGui::Spacing();
        DrawTabs(context);
        return;
    }
    DrawPreview(context);
}

void CodeEditorPanel::DrawPreview(EditorContext& context) {
    DisabledIconButton(ICON_VT_SAVE "##save", "Save (Ctrl+S)");
    ImGui::SameLine();
    DisabledIconButton(ICON_VT_BUILD "##build", "Build game code (Ctrl+B)");
    ImGui::SameLine();
    if (EditorTheme::IconButton(ICON_VT_MAXIMIZE "##maximize", "Maximize the code editor (Shift+Space)")) {
        context.Events().Post(MaximizePanelEvent{kId});
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::TextUnformatted("read-only preview");
    ImGui::PopStyleColor();
    EditorTheme::Notice("DEMO", "A sample project's files. In a server project the code editor (Monaco, C++ and "
                                "WGSL) edits the project's files, and saving a file under src/ builds and "
                                "hot-reloads the game code.");
    ImGui::Spacing();
    if (m_open.empty()) {
        ImGui::TextDisabled("No file open: double click one in Content Browser > Files.");
        return;
    }
    DrawTabs(context);
}

void CodeEditorPanel::DrawTabs(EditorContext& context) {
    const f32 s = EditorTheme::Scale();
    if (!ImGui::BeginTabBar("files", ImGuiTabBarFlags_AutoSelectNewTabs | ImGuiTabBarFlags_FittingPolicyScroll)) {
        return;
    }
    std::string closed;
    for (const std::string& path : m_open) {
        bool keep = true;
        const usize slash = path.find_last_of('/');
        const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        ImGui::PushID(path.c_str());
        const ImGuiTabItemFlags flags = m_select && path == m_active ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem(name.c_str(), &keep, flags)) {
            if (!m_select) {
                m_active = path;
            }
            const std::optional<std::string> text = IsTextPath(path) ? context.Files().Store().Read(path) : std::nullopt;
            if (!text) {
                DrawFileInfo(context, path);
                ImGui::EndTabItem();
                ImGui::PopID();
                if (!keep) {
                    closed = path;
                }
                continue;
            }
            ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Micro);
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
            ImGui::Text("%s  ·  %s  ·  UTF-8", path.c_str(), LanguageOf(path));
            ImGui::PopStyleColor();
            ImGui::PopFont();

            ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::Bg);
            ImGui::BeginChild("code", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
            ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Mono);
            {
                std::vector<std::string_view> lines;
                std::string_view rest = *text;
                while (!rest.empty()) {
                    const usize newline = rest.find('\n');
                    lines.push_back(rest.substr(0, newline));
                    rest = newline == std::string_view::npos ? std::string_view{} : rest.substr(newline + 1);
                }
                const f32 gutter = ImGui::CalcTextSize("0000").x + 10.0f * s;
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(lines.size()));
                while (clipper.Step()) {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
                        ImGui::Text("%4d", i + 1);
                        ImGui::PopStyleColor();
                        ImGui::SameLine(gutter);
                        DrawCodeLine(lines[static_cast<usize>(i)]);
                    }
                }
            }
            ImGui::PopFont();
            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::EndTabItem();
        }
        ImGui::PopID();
        if (!keep) {
            closed = path;
        }
    }
    m_select = false;
    ImGui::EndTabBar();
    if (!closed.empty()) {
        m_open.erase(std::find(m_open.begin(), m_open.end(), closed));
        if (m_active == closed && !m_open.empty()) {
            m_active = m_open.front();
        }
    }
}

void CodeEditorPanel::DrawFileInfo(EditorContext& context, const std::string& path) {
    u64 size = 0;
    bool found = false;
    for (const FileNode& node : context.Files().Store().List()) {
        if (node.path == path && !node.folder) {
            size = node.size;
            found = true;
        }
    }
    ImGui::Spacing();
    EditorTheme::SectionTitle(found ? "File" : "File (no longer in the project)");
    ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Small);
    ImGui::TextUnformatted(path.c_str());
    ImGui::PopFont();
    if (found) {
        ImGui::TextDisabled("%.1f KB", static_cast<double>(size) / 1024.0);
    }
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(DescriptionOf(path));
    ImGui::PopTextWrapPos();
}

} // namespace vt::editor
