#include "panels/InputPanel.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include <imgui.h>

#include "core/EditorTheme.h"
#include "core/Format.h"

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

void FieldLabel(const char* label) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-1.0f);
}

std::string UsesText(usize count) {
    return count == 0 ? std::string("not used in code") : count == 1 ? std::string("used in 1 place") : Format("used in {} places", count);
}

constexpr const char* kExample =
    "vt::Action g_jump;\n"
    "VT_GAME_MODULE(game) {\n"
    "    g_jump = game.Action(\"Jump\");\n"
    "}\n"
    "// In a system: if (g_jump.Pressed()) ...  (an axis: g_move.Value())";

} // namespace

std::string InputPanel::AddAction(EditorContext& context, std::string name) {
    InputMap map = context.GetInputMap();
    if (name.empty()) {
        for (int n = 1; name.empty() || map.Find(name) != nullptr; ++n) {
            name = n == 1 ? std::string("New action") : "New action " + std::to_string(n);
        }
    } else if (map.Find(name) != nullptr) {
        return name;
    }
    map.actions[name] = InputAction{};
    context.EditInputMap(std::move(map), false, "Add input action " + name);
    return name;
}

bool InputPanel::RenameAction(EditorContext& context, const std::string& from, const std::string& to) {
    if (to == from) {
        return true;
    }
    const InputMap& current = context.GetInputMap();
    if (to.empty() || current.Find(to) != nullptr || current.Find(from) == nullptr) {
        context.SetStatus(to.empty() ? "An input action needs a name" : "There is already an input action named " + to);
        return false;
    }
    InputMap map = current;
    auto node = map.actions.extract(from);
    node.key() = to;
    map.actions.insert(std::move(node));
    context.EditInputMap(std::move(map), false, "Rename " + from + " to " + to);
    return true;
}

void InputPanel::RemoveAction(EditorContext& context, const std::string& name) {
    InputMap map = context.GetInputMap();
    if (map.actions.erase(name) > 0) {
        context.EditInputMap(std::move(map), false, "Remove input action " + name);
    }
}

void InputPanel::ApplyCapturedKey(EditorContext& context) {
    if (m_captureAction.empty()) {
        return;
    }
    if (const std::optional<u32> key = context.TakeCapturedKey()) {
        if (const InputAction* action = context.GetInputMap().Find(m_captureAction)) {
            const InputBinding added{InputSource::Key, *key, 1.0f};
            if (std::find(action->bindings.begin(), action->bindings.end(), added) == action->bindings.end()) {
                InputMap map = context.GetInputMap();
                map.actions[m_captureAction].bindings.push_back(added);
                context.EditInputMap(std::move(map), false, "Bind " + InputName(InputSource::Key, *key) + " to " + m_captureAction);
            }
        }
        m_captureAction.clear();
    } else if (!context.CapturingKey()) {
        m_captureAction.clear(); // cancelled (Escape)
    }
}

void InputPanel::OnGui(EditorContext& context) {
    ApplyCapturedKey(context);
    Dim("The game's input actions (settings/input.vtinput, exported with the game). The game code asks for them by "
        "name: game.Action(\"Jump\").");
    ImGui::Spacing();
    const InputMap map = context.GetInputMap(); // a copy: the cards edit the context's map
    int index = 0;
    for (const auto& [name, action] : map.actions) {
        ImGui::PushID(index++);
        DrawAction(context, name, action);
        ImGui::PopID();
    }
    if (EditorTheme::ToolButton("+ Add action", false)) {
        AddAction(context);
    }
    if (map.actions.empty()) {
        ImGui::Spacing();
        Dim("No input actions yet. Add one here, give it keys, and ask for it in the game code:");
        ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Mono);
        ImGui::TextUnformatted(kExample);
        ImGui::PopFont();
        Dim("Systems can also read keys and the mouse directly: vt::KeyPressed(vt::Key::E), vt::MouseDelta(), "
            "vt::MousePressed(vt::MouseButton::Left), vt::LockPointer(true).");
    }
    DrawUndefined(context);
    DrawRemoveConfirmation(context);
}

void InputPanel::DrawAction(EditorContext& context, const std::string& name, const InputAction& action) {
    const f32 scale = ImGui::GetFontSize() / FontSize::Ui;
    const bool axis = action.kind == InputActionKind::Axis;
    const std::vector<CodePlace>& places = context.GetInputUsage().PlacesOf(name);
    InputAction edited = action;
    bool continuous = false;
    bool finished = false;
    std::string editName = "Edit " + name;

    BeginCard(scale);
    EditorTheme::SectionTitle(name.c_str());
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, places.empty() ? Palette::TextDim : Palette::Beam);
    ImGui::Text("%s · %s", axis ? "axis" : "button", UsesText(places.size()).c_str());
    ImGui::PopStyleColor();
    if (!places.empty() && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", DescribePlaces(places, 12).c_str());
    }
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("Remove").x -
                         ImGui::GetStyle().FramePadding.x * 2.0f);
    if (ImGui::SmallButton("Remove")) {
        if (places.empty()) {
            RemoveAction(context, name);
            EndCard();
            return;
        }
        m_confirmRemove = name; // used by the code: ask first
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(places.empty() ? "Remove this action" : "Remove this action (the game code uses it: asks first)");
    }

    if (ImGui::BeginTable("fields", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
        // The name is the action's key: typed into a buffer and applied when the field is left.
        FieldLabel("Name");
        char temp[64];
        const bool typing = m_renaming == name;
        if (!typing) {
            std::snprintf(temp, sizeof(temp), "%s", name.c_str());
        }
        ImGui::InputText("##name", typing ? m_renameBuffer : temp, sizeof(temp));
        if (ImGui::IsItemActivated()) {
            m_renaming = name;
            std::snprintf(m_renameBuffer, sizeof(m_renameBuffer), "%s", name.c_str());
        }
        if (ImGui::IsItemDeactivated() && m_renaming == name) {
            const std::string to = m_renameBuffer;
            m_renaming.clear();
            if (to != name && RenameAction(context, name, to)) {
                ImGui::EndTable(); // the card's action has a new name: the rest of it draws next frame
                EndCard();
                return;
            }
        }
        if (ImGui::IsItemHovered() && !places.empty()) {
            ImGui::SetTooltip("The game code finds the action by this name: renaming it here does not change the code");
        }
        FieldLabel("Kind");
        int kind = static_cast<int>(edited.kind);
        if (ImGui::Combo("##kind", &kind, "Button\0Axis\0")) {
            edited.kind = static_cast<InputActionKind>(kind);
        }
        FieldLabel("Description");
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

    // The bindings: name, scale (axis actions), remove.
    std::vector<InputBinding>& list = edited.bindings;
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
            const bool mouseAxis = b.source == InputSource::MouseAxis;
            ImGui::DragFloat("##scale", &b.scale, mouseAxis ? 0.001f : 0.05f, -100.0f, 100.0f, mouseAxis ? "x %.3f" : "%+.2f");
            if (ImGui::IsItemActive()) {
                continuous = true;
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                finished = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(mouseAxis ? "Sensitivity: value per pixel moved" : "The axis value while it is held");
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
        editName = "Unbind " + InputName(list[removeIndex].source, list[removeIndex].code) + " from " + name;
        list.erase(list.begin() + static_cast<std::ptrdiff_t>(removeIndex));
        continuous = false;
    }

    // Adding: the next key press, or a mouse input from the menu.
    if (m_captureAction == name && context.CapturingKey()) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Beam);
        ImGui::TextUnformatted("Press a key... (Esc cancels)");
        ImGui::PopStyleColor();
    } else if (EditorTheme::ToolButton("+ Key", false)) {
        m_captureAction = name;
        context.SetCapturingKey(true);
    }
    ImGui::SameLine();
    if (EditorTheme::ToolButton("+ Mouse", false)) {
        ImGui::OpenPopup("mouse");
    }
    if (ImGui::BeginPopup("mouse")) {
        auto offer = [&](InputSource source, u32 code) {
            const bool present = std::any_of(list.begin(), list.end(), [&](const InputBinding& b) {
                return b.source == source && b.code == code;
            });
            if (ImGui::MenuItem(InputName(source, code).c_str(), nullptr, false, !present)) {
                list.push_back(InputBinding{source, code, source == InputSource::MouseAxis ? 0.01f : 1.0f});
                editName = "Bind " + InputName(source, code) + " to " + name;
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

    if (edited != action) {
        InputMap map = context.GetInputMap();
        map.actions[name] = std::move(edited);
        context.EditInputMap(std::move(map), continuous, std::move(editName));
    }
    if (finished) {
        context.EndContinuousEdit();
    }
}

void InputPanel::DrawRemoveConfirmation(EditorContext& context) {
    constexpr const char* kPopup = "Remove input action?";
    if (!m_confirmRemove.empty() && !ImGui::IsPopupOpen(kPopup)) {
        ImGui::OpenPopup(kPopup);
    }
    if (!ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    const std::vector<CodePlace>& places = context.GetInputUsage().PlacesOf(m_confirmRemove);
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
    ImGui::Text("The game code uses \"%s\" in %zu %s:", m_confirmRemove.c_str(), places.size(),
                places.size() == 1 ? "place" : "places");
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Beam);
    ImGui::TextWrapped("%s", DescribePlaces(places, 12).c_str());
    ImGui::PopStyleColor();
    Dim("Without the action those calls never fire. You can undo the removal (Ctrl+Z).");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if (EditorTheme::PrimaryButton("Remove")) {
        RemoveAction(context, m_confirmRemove);
        m_confirmRemove.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        m_confirmRemove.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void InputPanel::DrawUndefined(EditorContext& context) {
    std::vector<std::pair<std::string, const std::vector<CodePlace>*>> missing;
    for (const auto& [name, places] : context.GetInputUsage().requested) {
        if (context.GetInputMap().Find(name) == nullptr) {
            missing.emplace_back(name, &places);
        }
    }
    if (missing.empty()) {
        return;
    }
    ImGui::Spacing();
    EditorTheme::SectionTitle("Asked for by the code, not defined");
    Dim("The game code asks for these actions, but the input map has none of them: they never fire.");
    int index = 0;
    for (const auto& [name, places] : missing) {
        ImGui::PushID(index++);
        const f32 right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(name.c_str());
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
        ImGui::TextUnformatted(DescribePlaces(*places, 3).c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine(right - ImGui::CalcTextSize("Define").x - ImGui::GetStyle().FramePadding.x * 2.0f);
        if (ImGui::SmallButton("Define")) {
            AddAction(context, name);
        }
        ImGui::PopID();
    }
}

} // namespace vt::editor
