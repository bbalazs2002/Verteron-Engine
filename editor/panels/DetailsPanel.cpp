#include "panels/DetailsPanel.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include "core/EditorTheme.h"
#include "core/EntityType.h"
#include "core/IconsVerteron.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

namespace {

// Splits a reflected field name into words: "innerConeDegrees" -> "Inner cone degrees".
std::string Label(std::string_view name) {
    std::string out;
    for (usize i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (i == 0) {
            out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        } else if (std::isupper(static_cast<unsigned char>(c))) {
            out += ' ';
            out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        } else {
            out += c;
        }
    }
    return out;
}

// Pretty component name: "vt::MeshRenderer" -> "Mesh Renderer".
std::string ComponentTitle(std::string_view name) {
    if (const usize colon = name.rfind("::"); colon != std::string_view::npos) {
        name = name.substr(colon + 2);
    }
    std::string out;
    for (usize i = 0; i < name.size(); ++i) {
        if (i > 0 && std::isupper(static_cast<unsigned char>(name[i])) && std::islower(static_cast<unsigned char>(name[i - 1]))) {
            out += ' ';
        }
        out += name[i];
    }
    return out;
}

// Label in the left column, widget in the right one (a two-column property table).
void BeginRow(const char* label) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextMuted);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-1.0f);
}

template <typename T>
T Read(const u8* data, u32 offset) {
    T value;
    std::memcpy(&value, data + offset, sizeof(T));
    return value;
}

template <typename T>
void Write(u8* data, u32 offset, const T& value) {
    std::memcpy(data + offset, &value, sizeof(T));
}

// Items of a '\0'-separated list ending with "\0\0".
std::vector<const char*> EnumItems(const char* names) {
    std::vector<const char*> items;
    for (const char* p = names; *p != '\0'; p += std::strlen(p) + 1) {
        items.push_back(p);
    }
    return items;
}

} // namespace

void DetailsPanel::OnGui(EditorContext& context) {
    World& world = context.GetWorld();
    const Entity entity = context.GetSelection().Primary();
    if (!world.IsAlive(entity)) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
        ImGui::TextWrapped("Select an entity in the Outliner or the Viewport to edit its components.");
        ImGui::PopStyleColor();
        return;
    }

    // Header: name, id, selection count.
    char name[64];
    std::snprintf(name, sizeof(name), "%s", DisplayName(world, entity).c_str());
    ImGui::PushFont(EditorTheme::Fonts().uiBold, 0.0f);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##name", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue)) {
        context.Rename(entity, name);
    }
    ImGui::PopFont();
    ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Micro);
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    // The exact type first (accent), then the id.
    const std::string type = EntityTypeName(world, entity, !context.Hierarchy().ChildrenOf(entity).empty(), context.Geometry());
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Beam);
    ImGui::TextUnformatted(type.c_str());
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::Text("· entity %u:%u", entity.index, entity.generation);
    if (context.GetSelection().Count() > 1) {
        ImGui::SameLine();
        ImGui::Text("· %zu selected, editing the last one", context.GetSelection().Count());
    }
    if (context.Mode() != EditorMode::Edit) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Warn);
        ImGui::TextUnformatted("· play state (not saved)");
        ImGui::PopStyleColor();
    }
    ImGui::PopStyleColor();
    ImGui::PopFont();
    // Hiding (the Visibility component, edited here instead of as a card).
    bool hiddenInGame = context.HiddenInGame(entity);
    if (ImGui::Checkbox("Hidden in game", &hiddenInGame)) {
        context.SetHiddenInGame(entity, hiddenInGame);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("Not drawn in the game (Play mode and exported games), but it still exists: transforms, "
                          "game code and later collisions use it, e.g. an invisible wall. The editor shows it while "
                          "editing.");
    }
    if (context.HiddenInEditor(entity)) {
        ImGui::SameLine(0.0f, 14.0f * EditorTheme::Scale());
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Beam);
        ImGui::TextUnformatted(ICON_VT_HIDDEN " hidden in the editor");
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("The Outliner's eye hides it while editing; click the eye there to show it.");
        }
    }
    ImGui::Spacing();

    const ComponentMask mask = world.ComponentsOf(entity);
    const ComponentId nameId = world.Registry().Register<Name>();
    const ComponentId visibilityId = world.Registry().Register<Visibility>();
    for (u32 id = 0; id < kMaxComponents; ++id) {
        if (mask.test(id) && id != nameId && id != visibilityId) { // edited in the header
            DrawComponent(context, entity, static_cast<ComponentId>(id));
            if (!world.IsAlive(entity)) {
                return;
            }
        }
    }
    m_geometry.Draw(context, entity); // the curve or surface the entity shows
    ImGui::Spacing();
    DrawAddComponent(context, entity);
}

void DetailsPanel::DrawComponent(EditorContext& context, Entity entity, ComponentId id) {
    World& world = context.GetWorld();
    const ComponentInfo info = world.Registry().Info(id); // copy: commands below may register types
    const f32 scale = EditorTheme::Scale();

    ImGui::PushID(static_cast<int>(id));
    // Property section card (VisualDesign 3): elevated child with a beam-tinted border.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::Elevated);
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::BorderBeam);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 8.0f * scale));
    ImGui::BeginChild("card", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
    const std::string title = ComponentTitle(info.name);
    EditorTheme::SectionTitle(title.c_str());
    // Remove button on the right of the title.
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("x").x -
                         ImGui::GetStyle().FramePadding.x * 2.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, 0);
    ImGui::PushStyleColor(ImGuiCol_Border, 0);
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    const bool remove = ImGui::SmallButton("x");
    ImGui::PopStyleColor(3);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Remove %s", title.c_str());
    }

    m_buffer.resize(info.size);
    std::memcpy(m_buffer.data(), world.GetRaw(entity, id, false), info.size);
    bool changed = false;
    bool continuous = false;
    bool finished = false;
    if (ImGui::BeginTable("fields", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed, 96.0f * scale);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
        for (const FieldInfo& field : info.fields) {
            if (field.attributes.hidden) {
                continue;
            }
            ImGui::PushID(field.name.data(), field.name.data() + field.name.size());
            bool fieldContinuous = false;
            if (DrawField(context, field, m_buffer.data(), fieldContinuous, finished)) {
                changed = true;
                continuous = continuous || fieldContinuous;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::PopID();

    if (changed) {
        context.Execute(std::make_unique<SetComponentCommand>(
            "Edit " + title, entity, id, SetComponentCommand::Capture(world, entity, id), m_buffer, continuous));
    }
    if (finished) {
        context.EndContinuousEdit();
    }
    if (remove) {
        context.Execute(std::make_unique<SetComponentCommand>(
            "Remove " + title, entity, id, SetComponentCommand::Capture(world, entity, id), std::nullopt, false));
    }
}

bool DetailsPanel::DrawField(EditorContext& context, const FieldInfo& field, u8* data, bool& continuous,
                             bool& finished) {
    const FieldAttributes& a = field.attributes;
    const std::string label = Label(field.name);
    BeginRow(label.c_str());
    ImGui::BeginDisabled(a.readOnly);
    bool changed = false;
    auto drag = [&](bool edited) {
        continuous = true;
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            finished = true;
        }
        return edited;
    };

    switch (field.type) {
    case FieldType::Bool: {
        bool value = Read<bool>(data, field.offset);
        if (ImGui::Checkbox("##v", &value)) {
            Write(data, field.offset, value);
            changed = true;
        }
        break;
    }
    case FieldType::I32:
    case FieldType::U32: {
        const bool isU32 = field.type == FieldType::U32;
        i64 value = isU32 ? static_cast<i64>(Read<u32>(data, field.offset)) : Read<i32>(data, field.offset);
        auto store = [&](i64 v) {
            if (isU32) {
                Write(data, field.offset, static_cast<u32>(v));
            } else {
                Write(data, field.offset, static_cast<i32>(v));
            }
        };
        if (a.enumNames != nullptr) {
            const std::vector<const char*> items = EnumItems(a.enumNames);
            int current = static_cast<int>(value);
            if (ImGui::Combo("##v", &current, items.data(), static_cast<int>(items.size()))) {
                store(current);
                changed = true;
            }
        } else if (a.asset != AssetKind::None) {
            const AssetCatalog& catalog = context.Catalog();
            const auto& entries = catalog.Entries(a.asset);
            const std::string_view currentName = catalog.AssetName(a.asset, static_cast<u32>(value));
            const bool optional = a.asset == AssetKind::Curve || a.asset == AssetKind::Animation; // id 0 means "none"
            const std::string preview = currentName.empty() ? (optional && value == 0 ? std::string("(none)") : "#" + std::to_string(value))
                                                            : std::string(currentName);
            if (ImGui::BeginCombo("##v", preview.c_str())) {
                if (optional && ImGui::Selectable("(none)", value == 0)) {
                    store(0);
                    changed = true;
                }
                for (const AssetCatalog::Entry& entry : entries) {
                    if (ImGui::Selectable(entry.name.c_str(), entry.id == static_cast<u32>(value))) {
                        store(entry.id);
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
        } else if (isU32) {
            u32 v = static_cast<u32>(value);
            const u32 minimum = a.hasRange ? static_cast<u32>(a.rangeMin) : 0u;
            const u32 maximum = a.hasRange ? static_cast<u32>(a.rangeMax) : 0u;
            if (drag(ImGui::DragScalar("##v", ImGuiDataType_U32, &v, 0.2f, a.hasRange ? &minimum : nullptr,
                                       a.hasRange ? &maximum : nullptr))) {
                store(v);
                changed = true;
            }
        } else {
            int v = static_cast<int>(value);
            if (drag(ImGui::DragInt("##v", &v, 0.2f, a.hasRange ? static_cast<int>(a.rangeMin) : 0,
                                    a.hasRange ? static_cast<int>(a.rangeMax) : 0))) {
                store(v);
                changed = true;
            }
        }
        break;
    }
    case FieldType::F32: {
        f32 value = Read<f32>(data, field.offset);
        const f32 speed = a.hasRange ? std::max((a.rangeMax - a.rangeMin) / 500.0f, 0.001f) : 0.01f;
        if (drag(ImGui::DragFloat("##v", &value, speed, a.hasRange ? a.rangeMin : 0.0f, a.hasRange ? a.rangeMax : 0.0f,
                                  "%.3f", a.hasRange ? ImGuiSliderFlags_AlwaysClamp : 0))) {
            Write(data, field.offset, value);
            changed = true;
        }
        break;
    }
    case FieldType::F64: {
        f64 value = Read<f64>(data, field.offset);
        if (drag(ImGui::DragScalar("##v", ImGuiDataType_Double, &value, 0.01f))) {
            Write(data, field.offset, value);
            changed = true;
        }
        break;
    }
    case FieldType::Vec2:
    case FieldType::Vec3:
    case FieldType::Vec4: {
        const int count = field.type == FieldType::Vec2 ? 2 : field.type == FieldType::Vec3 ? 3 : 4;
        f32 values[4] = {};
        std::memcpy(values, data + field.offset, sizeof(f32) * static_cast<usize>(count));
        bool edited = false;
        if (a.color && count >= 3) {
            const ImGuiColorEditFlags flags = ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR;
            edited = count == 3 ? ImGui::ColorEdit3("##v", values, flags) : ImGui::ColorEdit4("##v", values, flags);
            edited = drag(edited);
        } else {
            edited = drag(ImGui::DragScalarN("##v", ImGuiDataType_Float, values, count, 0.02f, nullptr, nullptr, "%.3f"));
        }
        if (edited) {
            std::memcpy(data + field.offset, values, sizeof(f32) * static_cast<usize>(count));
            changed = true;
        }
        break;
    }
    case FieldType::Quat: {
        // Shown as Euler angles in degrees (pitch, yaw, roll about x, y, z).
        const glm::quat q = Read<glm::quat>(data, field.offset);
        const u64 key = (static_cast<u64>(context.GetSelection().Primary().index) << 16) ^ field.offset;
        glm::vec3 euler = glm::degrees(glm::eulerAngles(q));
        if (const auto it = m_euler.find(key); it != m_euler.end()) {
            euler = it->second; // the angles being dragged (cached only while the widget is active)
        }
        if (drag(ImGui::DragFloat3("##v", glm::value_ptr(euler), 0.5f, 0.0f, 0.0f, "%.1f°"))) {
            m_euler[key] = euler;
            Write(data, field.offset, glm::normalize(glm::quat(glm::radians(euler))));
            changed = true;
        }
        if (!ImGui::IsItemActive()) {
            m_euler.erase(key);
        }
        break;
    }
    case FieldType::Mat4:
        ImGui::TextDisabled("(matrix)");
        break;
    case FieldType::Entity: {
        const Entity target = Read<Entity>(data, field.offset);
        const World& world = context.GetWorld();
        if (target.IsNull()) {
            ImGui::TextDisabled("none");
        } else if (!world.IsAlive(target)) {
            ImGui::TextDisabled("missing (%u:%u)", target.index, target.generation);
        } else {
            const std::string name = DisplayName(world, target);
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::AccentSky);
            if (ImGui::Selectable(name.c_str())) {
                context.GetSelection().Set(target);
            }
            ImGui::PopStyleColor();
        }
        break;
    }
    case FieldType::String: {
        char text[256] = {};
        const usize capacity = std::min<usize>(field.size, sizeof(text));
        std::memcpy(text, data + field.offset, capacity - 1);
        if (ImGui::InputText("##v", text, capacity)) {
            std::memset(data + field.offset, 0, field.size);
            std::memcpy(data + field.offset, text, std::strlen(text));
            continuous = true;
            changed = true;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            finished = true;
        }
        break;
    }
    case FieldType::Unknown:
        ImGui::TextDisabled("(unsupported)");
        break;
    }
    ImGui::EndDisabled();
    return changed;
}

void DetailsPanel::DrawAddComponent(EditorContext& context, Entity entity) {
    World& world = context.GetWorld();
    if (EditorTheme::ToolButton("+ Add component", false, ImVec2(-1.0f, 0.0f))) {
        ImGui::OpenPopup("add_component");
    }
    if (ImGui::BeginPopup("add_component")) {
        const ComponentRegistry& registry = world.Registry();
        bool any = false;
        for (u32 id = 0; id < kMaxComponents; ++id) {
            if (!registry.IsRegistered(static_cast<ComponentId>(id)) || world.HasRaw(entity, static_cast<ComponentId>(id))) {
                continue;
            }
            const ComponentInfo& info = registry.Info(static_cast<ComponentId>(id));
            if (info.name == "vt::Visibility") {
                continue; // edited in the header
            }
            const std::string title = ComponentTitle(info.name);
            if (ImGui::MenuItem(title.c_str())) {
                std::vector<u8> bytes(info.size);
                info.Construct(bytes.data());
                context.Execute(std::make_unique<SetComponentCommand>("Add " + title, entity, static_cast<ComponentId>(id),
                                                                      std::nullopt, std::move(bytes), false));
            }
            any = true;
        }
        if (!any) {
            ImGui::TextDisabled("Every component is present");
        }
        ImGui::EndPopup();
    }
}

} // namespace vt::editor
