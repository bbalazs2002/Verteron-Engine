#include "panels/InputPanel.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <string>

#include <imgui.h>

#include "core/EditorTheme.h"

namespace vt::editor {

namespace {

void BeginCard(f32 scale) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::Elevated);
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::BorderBeam);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 8.0f * scale));
    ImGui::BeginChild("card", ImVec2(0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
}

void EndCard() {
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::Spacing();
}

void Dim(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

constexpr const char* kExample =
    "vt::Action g_jump, g_moveX, g_use;\n"
    "VT_GAME_MODULE(registry) {\n"
    "    g_jump = registry.ButtonAction(\"Jump\", \"Jump up\",\n"
    "        {vt::Binding::Key(vt::Key::Space)});\n"
    "    g_moveX = registry.AxisAction(\"Move X\"); // no default keys\n"
    "    g_use = registry.Action(\"Use\"); // defined in this panel\n"
    "}\n"
    "// In a system: if (g_jump.Pressed()) ...; float x = g_moveX.Value();";

std::string UniqueActionName(const InputBindings& bindings, const std::vector<InputAction>& declared) {
    for (int n = 1;; ++n) {
        const std::string name = n == 1 ? std::string("New action") : "New action " + std::to_string(n);
        const bool taken = bindings.Defines(name) || bindings.Overrides(name) ||
                           std::any_of(declared.begin(), declared.end(), [&](const InputAction& a) { return a.name == name; });
        if (!taken) {
            return name;
        }
    }
}

} // namespace

void InputPanel::SetBindings(EditorContext& context, const std::string& action, std::vector<InputBinding> list,
                             bool continuous, std::string name) {
    InputBindings bindings = context.GetInputBindings();
    bindings.actions[action] = std::move(list);
    context.EditInputBindings(std::move(bindings), continuous, std::move(name));
}

std::vector<InputPanel::Row> InputPanel::Rows(const EditorContext& context) {
    const InputBindings& bindings = context.GetInputBindings();
    std::vector<Row> rows;
    for (const InputAction& declared : context.InputActions()) {
        Row row;
        row.action = declared;
        row.declaredInCode = true;
        row.definedInProject = bindings.Defines(declared.name);
        if (declared.fromProject) {
            row.action.kind = bindings.KindOf(declared);
            if (const auto it = bindings.defined.find(declared.name); it != bindings.defined.end()) {
                row.action.description = it->second.description;
            }
        }
        rows.push_back(std::move(row));
    }
    for (const auto& [name, defined] : bindings.defined) {
        const bool inCode = std::any_of(rows.begin(), rows.end(), [&](const Row& r) { return r.action.name == name; });
        if (!inCode) {
            Row row;
            row.action.name = name;
            row.action.kind = defined.kind;
            row.action.description = defined.description;
            row.action.fromProject = true;
            row.definedInProject = true;
            rows.push_back(std::move(row));
        }
    }
    return rows;
}

void InputPanel::AddProjectAction(EditorContext& context) {
    InputBindings bindings = context.GetInputBindings();
    const std::string name = UniqueActionName(bindings, context.InputActions());
    bindings.defined[name] = ProjectInputAction{};
    context.EditInputBindings(std::move(bindings), false, "Add input action");
}

void InputPanel::RenameProjectAction(EditorContext& context, const std::string& from, const std::string& to) {
    if (to == from) {
        return;
    }
    const InputBindings& current = context.GetInputBindings();
    const bool taken = current.Defines(to) || current.Overrides(to) ||
                       std::any_of(context.InputActions().begin(), context.InputActions().end(),
                                   [&](const InputAction& a) { return a.name == to; });
    if (to.empty() || taken) {
        context.SetStatus(to.empty() ? "An input action needs a name" : "There is already an input action named " + to);
        return;
    }
    InputBindings bindings = current;
    auto defined = bindings.defined.extract(from);
    if (defined.empty()) {
        return;
    }
    defined.key() = to;
    bindings.defined.insert(std::move(defined));
    if (auto list = bindings.actions.extract(from); !list.empty()) {
        list.key() = to;
        bindings.actions.insert(std::move(list));
    }
    context.EditInputBindings(std::move(bindings), false, "Rename " + from + " to " + to);
}

void InputPanel::DrawProjectFields(EditorContext& context, const Row& row) {
    const std::string& name = row.action.name;
    ProjectInputAction defined;
    if (const auto it = context.GetInputBindings().defined.find(name); it != context.GetInputBindings().defined.end()) {
        defined = it->second;
    }
    ProjectInputAction edited = defined;
    bool continuous = false;
    bool finished = false;
    if (ImGui::BeginTable("fields", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
        // Name: typed into a buffer and applied when the field is left (the name is the action's key).
        if (!row.declaredInCode) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Name");
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-1.0f);
            char temp[64];
            const bool editing = m_renaming == name;
            if (!editing) {
                std::snprintf(temp, sizeof(temp), "%s", name.c_str());
            }
            ImGui::InputText("##name", editing ? m_renameBuffer : temp, sizeof(temp));
            if (ImGui::IsItemActivated()) {
                m_renaming = name;
                std::snprintf(m_renameBuffer, sizeof(m_renameBuffer), "%s", name.c_str());
            }
            if (ImGui::IsItemDeactivated() && m_renaming == name) {
                const std::string to = m_renameBuffer;
                m_renaming.clear();
                RenameProjectAction(context, name, to);
            }
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Kind");
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-1.0f);
        int kind = static_cast<int>(edited.kind);
        if (ImGui::Combo("##kind", &kind, "Button\0Axis\0")) {
            edited.kind = static_cast<InputActionKind>(kind);
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Description");
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-1.0f);
        char description[256];
        std::snprintf(description, sizeof(description), "%s", edited.description.c_str());
        if (ImGui::InputTextWithHint("##description", "optional", description, sizeof(description))) {
            edited.description = description;
            continuous = true; // typing merges into one step
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            finished = true;
        }
        ImGui::EndTable();
    }
    if (edited != defined || (!row.definedInProject && edited.kind != InputActionKind::Button)) {
        InputBindings bindings = context.GetInputBindings();
        bindings.defined[name] = edited;
        context.EditInputBindings(std::move(bindings), continuous, "Edit " + name);
    }
    if (finished) {
        context.EndContinuousEdit();
    }
}

void InputPanel::OnGui(EditorContext& context) {
    // A key captured for "+ Key" (the application handed it over), or the capture was cancelled (Escape).
    if (!m_captureAction.empty()) {
        if (const std::optional<u32> key = context.TakeCapturedKey()) {
            for (const Row& row : Rows(context)) {
                const InputAction& action = row.action;
                if (action.name == m_captureAction) {
                    const std::span<const InputBinding> current = context.GetInputBindings().For(action);
                    std::vector<InputBinding> list(current.begin(), current.end());
                    const InputBinding added{InputSource::Key, *key, 1.0f};
                    if (std::find(list.begin(), list.end(), added) == list.end()) {
                        list.push_back(added);
                        SetBindings(context, action.name, std::move(list), false,
                                    "Bind " + InputName(InputSource::Key, *key) + " to " + action.name);
                    }
                }
            }
            m_captureAction.clear();
        } else if (!context.CapturingKey()) {
            m_captureAction.clear();
        }
    }

    Dim("Input actions of the game: the ones the game code declares and the ones defined here, with their keys and "
        "mouse inputs. Saved with the project (settings/input.vtinput) and exported with the game.");
    ImGui::Spacing();
    const std::vector<Row> rows = Rows(context);
    for (usize i = 0; i < rows.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        DrawAction(context, rows[i], i);
        ImGui::PopID();
    }
    if (EditorTheme::ToolButton("+ Add action", false)) {
        AddProjectAction(context);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Define an action in the project; the game code finds it with registry.Action(\"name\")");
    }
    if (rows.empty()) {
        ImGui::Spacing();
        Dim("No actions yet. Add one here, or declare them in the game code's module body:");
        ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Mono);
        ImGui::TextUnformatted(kExample);
        ImGui::PopFont();
        Dim("Systems can also read keys and the mouse directly: vt::KeyPressed(vt::Key::E), vt::MouseDelta(), "
            "vt::MousePressed(vt::MouseButton::Left), vt::LockPointer(true).");
    }
    DrawUndeclared(context);
}

void InputPanel::DrawAction(EditorContext& context, const Row& row, usize index) {
    (void)index;
    const InputAction& action = row.action;
    const f32 scale = ImGui::GetFontSize() / FontSize::Ui;
    const bool axis = action.kind == InputActionKind::Axis;
    const bool projectAction = action.fromProject; // kind and text from the project
    const bool custom = context.GetInputBindings().Overrides(action.name);
    const std::span<const InputBinding> current = context.GetInputBindings().For(action);
    std::vector<InputBinding> list(current.begin(), current.end());

    BeginCard(scale);
    EditorTheme::SectionTitle(action.name.c_str());
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    const char* origin = !projectAction ? "game code" : row.declaredInCode ? "project · used by game code" : "project";
    ImGui::Text("%s · %s%s", axis ? "axis" : "button", origin, custom && !projectAction ? " · changed" : "");
    ImGui::PopStyleColor();
    // Right side: Reset (a changed game code action) or remove (a project action the game code does not use).
    const char* rightButton = !projectAction && custom ? "Reset" : projectAction && !row.declaredInCode ? "Remove" : nullptr;
    if (rightButton != nullptr) {
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(rightButton).x -
                             ImGui::GetStyle().FramePadding.x * 2.0f);
        if (ImGui::SmallButton(rightButton)) {
            InputBindings bindings = context.GetInputBindings();
            bindings.actions.erase(action.name);
            if (projectAction) {
                bindings.defined.erase(action.name);
            }
            context.EditInputBindings(std::move(bindings), false,
                                      (projectAction ? "Remove " : "Reset ") + action.name);
            EndCard();
            return;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(projectAction ? "Remove this action and its bindings"
                                            : "Back to the game code's default bindings");
        }
    }
    if (projectAction) {
        if (row.declaredInCode && !row.definedInProject) {
            Dim("The game code asks for this project action; set its kind here (button until then).");
        }
        DrawProjectFields(context, row);
    } else if (!action.description.empty()) {
        Dim(action.description.c_str());
    }

    // The bindings: name, scale (axis actions), remove.
    bool changed = false;
    bool continuous = false;
    bool finished = false;
    std::string editName = "Edit " + action.name;
    usize removeIndex = list.size();
    for (usize i = 0; i < list.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        InputBinding& b = list[i];
        const f32 right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x; // the row's right edge
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Beam);
        ImGui::TextUnformatted(InputName(b.source, b.code).c_str());
        ImGui::PopStyleColor();
        if (axis) {
            ImGui::SameLine(right - 120.0f * scale);
            ImGui::SetNextItemWidth(90.0f * scale);
            if (ImGui::DragFloat("##scale", &b.scale, b.source == InputSource::MouseAxis ? 0.001f : 0.05f, -100.0f,
                                 100.0f, b.source == InputSource::MouseAxis ? "x %.3f" : "%+.2f")) {
                changed = true;
            }
            if (ImGui::IsItemActive()) {
                continuous = true;
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                finished = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(b.source == InputSource::MouseAxis ? "Sensitivity: value per pixel moved"
                                                                    : "The axis value while it is held");
            }
        }
        ImGui::SameLine(right - ImGui::GetFrameHeight());
        ImGui::PushStyleColor(ImGuiCol_Button, 0);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
        if (ImGui::Button("x", ImVec2(ImGui::GetFrameHeight(), 0.0f))) {
            removeIndex = i;
        }
        ImGui::PopStyleColor(2);
        ImGui::PopID();
    }
    if (list.empty()) {
        Dim("Not bound yet: add a key or a mouse input.");
    }
    if (removeIndex < list.size()) {
        editName = "Unbind " + InputName(list[removeIndex].source, list[removeIndex].code) + " from " + action.name;
        list.erase(list.begin() + static_cast<std::ptrdiff_t>(removeIndex));
        changed = true;
        continuous = false;
    }

    // Adding: the next key press, or a mouse input from the menu.
    const bool waiting = m_captureAction == action.name && context.CapturingKey();
    if (waiting) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Beam);
        ImGui::TextUnformatted("Press a key... (Esc cancels)");
        ImGui::PopStyleColor();
    } else if (EditorTheme::ToolButton("+ Key", false)) {
        m_captureAction = action.name;
        context.SetCapturingKey(true);
    }
    ImGui::SameLine();
    if (EditorTheme::ToolButton("+ Mouse", false)) {
        ImGui::OpenPopup("mouse");
    }
    if (ImGui::BeginPopup("mouse")) {
        auto offer = [&](InputSource source, u32 code) {
            const InputBinding added{source, code, source == InputSource::MouseAxis ? 0.01f : 1.0f};
            const bool present = std::any_of(list.begin(), list.end(), [&](const InputBinding& b) {
                return b.source == source && b.code == code;
            });
            if (ImGui::MenuItem(InputName(source, code).c_str(), nullptr, false, !present)) {
                list.push_back(added);
                editName = "Bind " + InputName(source, code) + " to " + action.name;
                changed = true;
                continuous = false;
            }
        };
        for (u32 b = 0; b < kInputMouseButtons; ++b) {
            offer(InputSource::MouseButton, b);
        }
        if (axis) {
            ImGui::Separator();
            for (u32 a = 0; a < 3; ++a) {
                offer(InputSource::MouseAxis, a);
            }
        }
        ImGui::EndPopup();
    }
    EndCard();

    if (changed) {
        SetBindings(context, action.name, std::move(list), continuous, std::move(editName));
    }
    if (finished) {
        context.EndContinuousEdit();
    }
}

void InputPanel::DrawUndeclared(EditorContext& context) {
    std::set<std::string> declared;
    for (const InputAction& action : context.InputActions()) {
        declared.insert(action.name);
    }
    for (const auto& [name, defined] : context.GetInputBindings().defined) {
        declared.insert(name);
    }
    std::vector<std::string> undeclared;
    for (const auto& [name, list] : context.GetInputBindings().actions) {
        if (!declared.contains(name)) {
            undeclared.push_back(name);
        }
    }
    if (undeclared.empty()) {
        return;
    }
    ImGui::Spacing();
    EditorTheme::SectionTitle("Bindings of unknown actions");
    Dim("Bindings of actions that neither the loaded game code nor the project declares (renamed or removed?). "
        "They are kept until you remove them.");
    for (const std::string& name : undeclared) {
        ImGui::PushID(name.c_str());
        const f32 right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(name.c_str());
        ImGui::SameLine(right - ImGui::CalcTextSize("Remove").x -
                        ImGui::GetStyle().FramePadding.x * 2.0f);
        if (ImGui::SmallButton("Remove")) {
            InputBindings bindings = context.GetInputBindings();
            bindings.actions.erase(name);
            context.EditInputBindings(std::move(bindings), false, "Remove " + name + " bindings");
        }
        ImGui::PopID();
    }
}

} // namespace vt::editor
