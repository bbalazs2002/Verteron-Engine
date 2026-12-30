#include "panels/PhysicsPanel.h"

#include <cstdio>
#include <string>

#include <imgui.h>

#include "core/EditorTheme.h"

namespace vt::editor {

namespace {

// Label in the left column, widget in the right one (as in the Details panel).
void Row(const char* label) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextMuted);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-1.0f);
}

// Tracks one frame's edit: whether something changed, and whether it was a drag (merged into one undo step).
struct Edit {
    bool changed = false;
    bool continuous = false;
    bool finished = false;

    void Drag(bool edited) {
        changed |= edited;
        if (ImGui::IsItemActive()) {
            continuous = true;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            finished = true;
        }
    }
};

void BeginCard(const char* id, f32 scale) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::Elevated);
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::BorderBeam);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 8.0f * scale));
    ImGui::BeginChild(id, ImVec2(0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
}

void EndCard() {
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::Spacing();
}

void DrawGravity(ScenePhysics& physics, Edit& edit, f32 scale) {
    BeginCard("gravity", scale);
    EditorTheme::SectionTitle("Gravity");
    if (ImGui::BeginTable("fields", 2, ImGuiTableFlags_SizingStretchProp)) {
        Row("Direction");
        edit.Drag(ImGui::DragFloat3("##direction", &physics.gravityDirection.x, 0.01f, -1.0f, 1.0f, "%.2f"));
        Row("Strength");
        edit.Drag(ImGui::DragFloat("##strength", &physics.gravityStrength, 0.05f, 0.0f, 1000.0f, "%.2f m/s²"));
        ImGui::EndTable();
    }
    if (ImGui::SmallButton("Earth (down, 9.81)")) {
        physics.gravityDirection = {0.0f, -1.0f, 0.0f};
        physics.gravityStrength = 9.81f;
        edit.changed = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Off")) {
        physics.gravityStrength = 0.0f;
        edit.changed = true;
    }
    EndCard();
}

// Returns true if the force was removed.
bool DrawForce(GlobalForce& force, usize index, Edit& edit, f32 scale) {
    ImGui::PushID(static_cast<int>(index));
    BeginCard("force", scale);
    edit.changed |= ImGui::Checkbox("##enabled", &force.enabled);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(force.enabled ? "On (click to switch off)" : "Off (click to switch on)");
    }
    ImGui::SameLine();
    char name[64];
    std::snprintf(name, sizeof(name), "%s", force.name.c_str());
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::InputText("##name", name, sizeof(name))) {
        force.name = name;
        edit.changed = true;
        edit.continuous = true; // typing merges into one step
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        edit.finished = true;
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, 0);
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    const bool remove = ImGui::Button("x", ImVec2(ImGui::GetFrameHeight(), 0.0f));
    ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Remove %s", force.name.c_str());
    }
    if (ImGui::BeginTable("fields", 2, ImGuiTableFlags_SizingStretchProp)) {
        Row("Mode");
        int mode = static_cast<int>(force.mode);
        if (ImGui::Combo("##mode", &mode, "Acceleration (every body alike)\0Force (lighter bodies move more)\0")) {
            force.mode = static_cast<GlobalForceMode>(mode);
            edit.changed = true;
        }
        Row("Direction");
        edit.Drag(ImGui::DragFloat3("##direction", &force.direction.x, 0.01f, -1.0f, 1.0f, "%.2f"));
        Row("Strength");
        edit.Drag(ImGui::DragFloat("##strength", &force.strength, 0.05f, 0.0f, 10000.0f,
                                   force.mode == GlobalForceMode::Force ? "%.2f N" : "%.2f m/s²"));
        ImGui::EndTable();
    }
    EndCard();
    ImGui::PopID();
    return remove;
}

} // namespace

void PhysicsPanel::OnGui(EditorContext& context) {
    const f32 scale = ImGui::GetFontSize() / FontSize::Ui;
    ScenePhysics physics = context.GetScenePhysics();
    Edit edit;
    std::string name = "Edit physics";

    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::TextWrapped("Scene-wide settings, saved with the scene.%s",
                       context.Mode() == EditorMode::Edit ? "" : " Changes apply to the running game until Stop.");
    ImGui::PopStyleColor();
    ImGui::Spacing();

    DrawGravity(physics, edit, scale);

    EditorTheme::SectionTitle("Global forces");
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::TextWrapped("Push every dynamic body (wind, a current). A body's Gravity scale affects the gravity only.");
    ImGui::PopStyleColor();
    for (usize i = 0; i < physics.forces.size();) {
        if (DrawForce(physics.forces[i], i, edit, scale)) {
            name = "Remove " + physics.forces[i].name;
            physics.forces.erase(physics.forces.begin() + static_cast<std::ptrdiff_t>(i));
            edit.changed = true;
            edit.continuous = false;
        } else {
            ++i;
        }
    }
    if (EditorTheme::ToolButton("+ Add global force", false, ImVec2(-1.0f, 0.0f))) {
        GlobalForce wind;
        wind.name = physics.forces.empty() ? "Wind" : "Force " + std::to_string(physics.forces.size() + 1);
        physics.forces.push_back(wind);
        name = "Add global force";
        edit.changed = true;
        edit.continuous = false;
    }

    if (edit.changed) {
        context.EditScenePhysics(std::move(physics), edit.continuous, std::move(name));
    }
    if (edit.finished) {
        context.EndContinuousEdit();
    }
}

} // namespace vt::editor
