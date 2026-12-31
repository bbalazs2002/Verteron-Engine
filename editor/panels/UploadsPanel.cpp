#include "panels/UploadsPanel.h"

#include <algorithm>
#include <cstdio>
#include <span>
#include <string>

#include <imgui.h>

#include "core/DemoProject.h"
#include "core/EditorTheme.h"
#include "core/IconsVerteron.h"

namespace vt::editor {

namespace {

void SizeText(char* out, usize capacity, u64 bytes) {
    if (bytes < 1024 * 1024) {
        std::snprintf(out, capacity, "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(out, capacity, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
}

// A dashed rectangle with the drop hint in the middle. The page itself takes the dropped files (the
// overlay of the project page); this only shows where and what.
void DrawDropZone(bool available) {
    const f32 s = EditorTheme::Scale();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, 64.0f * s);
    ImGui::Dummy(size);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 end(start.x + size.x, start.y + size.y);
    draw->AddRectFilled(start, end, available ? Palette::BeamSoft : Palette::Elevated, 6.0f * s);
    const ImU32 dash = available ? Palette::Beam : Palette::Border;
    const f32 step = 9.0f * s;
    const f32 length = 5.0f * s;
    for (f32 x = start.x; x < end.x; x += step) {
        const f32 x2 = std::min(x + length, end.x);
        draw->AddLine(ImVec2(x, start.y), ImVec2(x2, start.y), dash, 1.2f * s);
        draw->AddLine(ImVec2(x, end.y), ImVec2(x2, end.y), dash, 1.2f * s);
    }
    for (f32 y = start.y; y < end.y; y += step) {
        const f32 y2 = std::min(y + length, end.y);
        draw->AddLine(ImVec2(start.x, y), ImVec2(start.x, y2), dash, 1.2f * s);
        draw->AddLine(ImVec2(end.x, y), ImVec2(end.x, y2), dash, 1.2f * s);
    }
    const char* title = "Drop files onto the editor";
    const char* detail = available ? "models (OBJ + MTL), textures, game code and other project files"
                                   : "unavailable in the demo: no project to upload into";
    ImGui::PushFont(EditorTheme::Fonts().uiBold, FontSize::Ui);
    const ImVec2 titleSize = ImGui::CalcTextSize(title);
    draw->AddText(ImVec2(start.x + (size.x - titleSize.x) * 0.5f, start.y + size.y * 0.5f - titleSize.y), available ? Palette::Text : Palette::TextMuted, title);
    ImGui::PopFont();
    ImGui::PushFont(EditorTheme::Fonts().ui, FontSize::Small);
    const ImVec2 detailSize = ImGui::CalcTextSize(detail);
    draw->AddText(ImVec2(start.x + (size.x - detailSize.x) * 0.5f, start.y + size.y * 0.5f + 2.0f * s), Palette::TextDim, detail);
    ImGui::PopFont();
    if (!available && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", kProjectOnlyHint);
    }
}

void DrawUploads(std::span<const UploadEntry> uploads) {
    const f32 s = EditorTheme::Scale();
    if (uploads.empty()) {
        ImGui::TextDisabled("No uploads in this session.");
        return;
    }
    if (!ImGui::BeginTable("uploads", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp)) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("File");
    ImGui::TableSetupColumn("Progress", ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 220.0f * s);
    ImGui::TableHeadersRow();
    for (const UploadEntry& upload : uploads) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Small);
        ImGui::TextUnformatted(upload.name.c_str());
        ImGui::PopFont();
        ImGui::TableNextColumn();
        const f32 fraction = upload.total > 0 ? static_cast<f32>(static_cast<double>(upload.loaded) / static_cast<double>(upload.total)) : 0.0f;
        char loaded[24];
        char total[24];
        SizeText(loaded, sizeof(loaded), upload.loaded);
        SizeText(total, sizeof(total), upload.total);
        char overlay[64];
        std::snprintf(overlay, sizeof(overlay), "%s / %s", loaded, total);
        const ImU32 bar = upload.state == UploadEntry::State::Failed ? Palette::Err
                          : upload.state == UploadEntry::State::Done ? Palette::Ok
                                                                     : Palette::Beam;
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, bar);
        ImGui::ProgressBar(fraction, ImVec2(-1.0f, 0.0f), overlay);
        ImGui::PopStyleColor();
        ImGui::TableNextColumn();
        switch (upload.state) {
        case UploadEntry::State::Done: {
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::Ok);
            // Where the file went inside the project.
            const usize slash = upload.path.rfind('/');
            const std::string folder = slash == std::string::npos ? std::string() : upload.path.substr(0, slash + 1);
            if (folder.empty()) {
                ImGui::TextUnformatted("Done");
            } else {
                ImGui::Text("Done: in %s", folder.c_str());
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Project/%s", upload.path.c_str());
                }
            }
            break;
        }
        case UploadEntry::State::Running:
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::Beam);
            ImGui::Text("Uploading %d%%", static_cast<int>(fraction * 100.0f));
            break;
        case UploadEntry::State::Failed:
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::Err);
            ImGui::Text("Failed: %s", upload.error.c_str());
            break;
        }
        ImGui::PopStyleColor();
    }
    ImGui::EndTable();
}

} // namespace

void UploadsPanel::OnGui(EditorContext& context) {
    ProjectSession* project = context.Project();
    const bool available = project != nullptr;
    ImGui::BeginDisabled(!available);
    const std::string suffix = available ? std::string() : std::string("\n") + kProjectOnlyHint;
    if (EditorTheme::IconButton(ICON_VT_UPLOAD "##import", ("Upload files into assets/" + suffix).c_str()) && project != nullptr) {
        project->ImportFiles();
    }
    ImGui::SameLine();
    if (EditorTheme::IconButton(ICON_VT_CHECK "##clear", ("Clear finished uploads" + suffix).c_str()) && project != nullptr) {
        project->ClearFinishedUploads();
    }
    ImGui::EndDisabled();
    if (!available) {
        EditorTheme::Notice("DEMO", "Sample uploads. In a server project files go up in chunks, continue after a "
                                    "lost connection and count against the project's storage quota.");
    }
    ImGui::Spacing();
    DrawDropZone(available);
    ImGui::Spacing();
    if (available) {
        DrawUploads(project->Uploads());
    } else {
        DrawUploads(DemoUploads());
    }
}

} // namespace vt::editor
