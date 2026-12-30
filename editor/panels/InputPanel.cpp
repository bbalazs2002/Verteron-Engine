#include "panels/InputPanel.h"

#include <algorithm>
#include <cstdio>
#include <set>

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
    "vt::Action g_jump, g_moveX;\n"
    "VT_GAME_MODULE(registry) {\n"
    "    g_jump = registry.ButtonAction(\"Jump\", \"Jump up\",\n"
    "        {vt::Binding::Key(vt::Key::Space)});\n"
    "    g_moveX = registry.AxisAction(\"Move X\", \"Left and right\",\n"
    "        {vt::Binding::Key(vt::Key::D), vt::Binding::Key(vt::Key::A, -1.0f)});\n"
    "}\n"
    "// In a system: if (g_jump.Pressed()) ...; float x = g_moveX.Value();";

} // namespace

void InputPanel::SetBindings(EditorContext& context, const std::string& action, std::vector<InputBinding> list,
                             bool continuous, std::string name) {
    InputBindings bindings = context.GetInputBindings();
    bindings.actions[action] = std::move(list);
    context.EditInputBindings(std::move(bindings), continuous, std::move(name));
}

void InputPanel::OnGui(EditorContext& context) {
    // A key captured for "+ Key" (the application handed it over), or the capture was cancelled (Escape).
    if (!m_captureAction.empty()) {
        if (const std::optional<u32> key = context.TakeCapturedKey()) {
            for (const InputAction& action : context.InputActions()) {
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

    Dim("Keys and mouse inputs of the actions your game code declares. Changes are saved with the project "
        "(settings/input.vtinput) and go with the exported game.");
    ImGui::Spacing();
    const std::vector<InputAction>& actions = context.InputActions();
    if (actions.empty()) {
        Dim("The game code declares no input actions yet (or it is not built). Declare them in the module body:");
        ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Mono);
        ImGui::TextUnformatted(kExample);
        ImGui::PopFont();
        Dim("Without actions, systems can still read keys and the mouse directly: vt::KeyPressed(vt::Key::E), "
            "vt::MouseDelta(), vt::MousePressed(vt::MouseButton::Left), vt::LockPointer(true).");
    }
    for (const InputAction& action : actions) {
        ImGui::PushID(action.name.c_str());
        DrawAction(context, action);
        ImGui::PopID();
    }
    DrawUndeclared(context);
}

void InputPanel::DrawAction(EditorContext& context, const InputAction& action) {
    const f32 scale = ImGui::GetFontSize() / FontSize::Ui;
    const bool axis = action.kind == InputActionKind::Axis;
    const bool custom = context.GetInputBindings().Overrides(action.name);
    const std::span<const InputBinding> current = context.GetInputBindings().For(action);
    std::vector<InputBinding> list(current.begin(), current.end());

    BeginCard(scale);
    EditorTheme::SectionTitle(action.name.c_str());
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::Text("%s%s", axis ? "axis" : "button", custom ? " · changed" : "");
    ImGui::PopStyleColor();
    if (custom) {
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("Reset").x -
                             ImGui::GetStyle().FramePadding.x * 2.0f);
        if (ImGui::SmallButton("Reset")) {
            InputBindings bindings = context.GetInputBindings();
            bindings.actions.erase(action.name);
            context.EditInputBindings(std::move(bindings), false, "Reset " + action.name);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Back to the game code's default bindings");
        }
    }
    if (!action.description.empty()) {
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
        Dim("Not bound: the action never fires.");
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
    EditorTheme::SectionTitle("Not declared by the game code");
    Dim("Bindings of actions the loaded game code does not declare (renamed or removed?). They are kept until you "
        "remove them.");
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
