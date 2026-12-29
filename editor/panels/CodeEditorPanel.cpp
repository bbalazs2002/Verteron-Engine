#include "panels/CodeEditorPanel.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

#include <imgui.h>

#include "core/DemoProject.h"
#include "core/EditorTheme.h"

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

void DisabledButton(const char* label) {
    ImGui::BeginDisabled();
    ImGui::Button(label);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", kProjectOnlyHint);
    }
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
        return;
    }
    DrawPreview();
}

void CodeEditorPanel::DrawPreview() {
    const f32 s = EditorTheme::Scale();
    DisabledButton("Save  Ctrl+S");
    ImGui::SameLine();
    DisabledButton("Build game code  Ctrl+B");
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::TextUnformatted("read-only preview");
    ImGui::PopStyleColor();
    EditorTheme::Notice("DEMO", "A sample project's files. In a server project the code editor (Monaco, C++ and "
                                "WGSL) edits the project's files, and saving a file under src/ builds and "
                                "hot-reloads the game code.");
    ImGui::Spacing();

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
        if (ImGui::BeginTabItem(name.c_str(), m_open.size() > 1 ? &keep : nullptr, flags)) {
            if (!m_select) {
                m_active = path;
            }
            const DemoFile* file = FindDemoFile(path);
            ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Micro);
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
            ImGui::Text("%s  ·  %s  ·  %s", path.c_str(), LanguageOf(path), file != nullptr ? "UTF-8" : "missing");
            ImGui::PopStyleColor();
            ImGui::PopFont();

            ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::Bg);
            ImGui::BeginChild("code", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
            ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Mono);
            if (file != nullptr) {
                std::vector<std::string_view> lines;
                std::string_view text = file->text;
                while (!text.empty()) {
                    const usize newline = text.find('\n');
                    lines.push_back(text.substr(0, newline));
                    text = newline == std::string_view::npos ? std::string_view{} : text.substr(newline + 1);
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
        if (m_active == closed) {
            m_active = m_open.front();
        }
    }
}

} // namespace vt::editor
