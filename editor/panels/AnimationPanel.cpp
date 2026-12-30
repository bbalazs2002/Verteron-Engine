#include "panels/AnimationPanel.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

#include <imgui.h>

#include "animation/AnimationComponents.h"
#include "animation/Animator.h"
#include "core/AnimationEditor.h"
#include "core/EditorTheme.h"
#include "core/EntityCommands.h"
#include "core/IconsVerteron.h"
#include "scene/Hierarchy.h"

namespace vt::editor {
namespace {

// "vt::LocalTransform" -> "Local Transform".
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

std::string TrackLabel(const AnimationTrack& track) {
    std::string label = track.target.empty() ? std::string() : track.target + " > ";
    return label + ComponentTitle(track.component) + "." + track.field;
}

// Keys closer than this to the preview time count as "at" it.
f32 KeyTolerance(f32 duration) {
    return std::max(1e-3f, duration * 0.002f);
}

bool HasKeyAt(const AnimationTrack& track, f32 time, f32 tolerance) {
    return std::any_of(track.times.begin(), track.times.end(), [&](f32 t) { return std::abs(t - time) <= tolerance; });
}

// The timeline's time span: the duration, or the last key if one lies beyond it.
f32 TimelineSpan(const AnimationClip& clip) {
    f32 span = clip.duration;
    for (const AnimationTrack& track : clip.tracks) {
        if (!track.times.empty()) {
            span = std::max(span, track.times.back());
        }
    }
    return std::max(span, 1e-3f);
}

// Runs a clip edit; MakeEdit refuses an invalid clip (null).
void Run(EditorContext& context, std::unique_ptr<IUndoableCommand> command) {
    if (command) {
        context.Execute(std::move(command));
    }
}

void Hint(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

} // namespace

void AnimationPanel::OnGui(EditorContext& context) {
    AnimationEditor* animation = context.Animation();
    World& world = context.GetWorld();
    const Entity selected = context.GetSelection().Primary();
    if (animation == nullptr) {
        Hint("Animation is not available here.");
        return;
    }
    if (!world.IsAlive(selected)) {
        Hint("Select an entity to animate it: an Animator plays a clip on its entity and on the entity's named "
             "children.");
        return;
    }
    const Entity root = AnimationEditor::AnimatorOf(world, selected);
    if (root.IsNull()) {
        DrawNoAnimator(context, selected);
        return;
    }
    const Animator animator = *world.GetConst<Animator>(root);
    const AnimationAsset* asset = animation->Library().Get(animator.clip);
    const std::string rootName = DisplayName(world, root);
    if (asset == nullptr) {
        ImGui::Text("The Animator on %s has no clip.", rootName.c_str());
        ImGui::BeginDisabled(context.Mode() != EditorMode::Edit);
        if (EditorTheme::ToolButton(ICON_VT_NEW " New clip", false)) {
            if (const u32 clip = animation->CreateClip(); clip != 0) {
                Animator changed = animator;
                changed.clip = clip;
                context.EditComponent(root, changed, false, "New animation clip");
            }
        }
        ImGui::EndDisabled();
        return;
    }
    if (animator.clip != m_clip) {
        m_clip = animator.clip;
        m_time = 0.0f;
    }
    const u32 clip = animator.clip;
    const bool editing = context.Mode() == EditorMode::Edit;

    // Header: the clip and where it plays.
    ImGui::PushFont(EditorTheme::Fonts().uiBold, 0.0f);
    ImGui::TextUnformatted(asset->name.c_str());
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::Text("on %s%s", rootName.c_str(), animation->IsProjectClip(clip) ? "" : " (in memory only)");
    ImGui::PopStyleColor();

    const f32 scale = EditorTheme::Scale();
    ImGui::BeginDisabled(!editing);
    f32 duration = asset->clip.duration;
    ImGui::SetNextItemWidth(110.0f * scale);
    if (ImGui::DragFloat("Duration", &duration, 0.01f, 0.05f, 3600.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp)) {
        AnimationClip changed = asset->clip;
        changed.duration = duration;
        Run(context, animation->MakeEdit(clip, std::move(changed), "Animation duration", true));
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        context.EndContinuousEdit();
    }
    ImGui::EndDisabled();
    asset = animation->Library().Get(clip); // the edit above replaced the clip
    if (asset == nullptr) {
        return;
    }

    ImGui::SameLine(0.0f, 16.0f * scale);
    if (editing) {
        ImGui::SetNextItemWidth(-1.0f);
        m_time = std::clamp(m_time, 0.0f, TimelineSpan(asset->clip));
        if (ImGui::SliderFloat("##time", &m_time, 0.0f, TimelineSpan(asset->clip), "Time %.2f s")) {
            Preview(context, clip, root);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("Preview time: dragging sets the animated values in the scene. Keys are set at this time.");
        }
    } else {
        const f32 shown = ClipTime(animator.time, asset->clip.duration, static_cast<AnimationWrap>(animator.wrap));
        ImGui::Text("Playing: %.2f s %s", static_cast<double>(shown), animator.playing ? "" : "(stopped)");
    }

    ImGui::BeginDisabled(!editing);
    DrawKeyButtons(context, clip, root, selected);
    ImGui::Separator();
    DrawTracks(context, clip, root);
    ImGui::EndDisabled();
    if (!editing) {
        Hint("Clips are edited in Edit mode.");
    }
}

void AnimationPanel::DrawNoAnimator(EditorContext& context, Entity selected) {
    World& world = context.GetWorld();
    const std::string name = DisplayName(world, selected);
    ImGui::Text("No Animator on %s or its parents.", name.c_str());
    ImGui::BeginDisabled(context.Mode() != EditorMode::Edit);
    const std::string label = std::string(ICON_VT_ADD " Animate ") + name;
    if (EditorTheme::ToolButton(label.c_str(), false)) {
        if (const u32 clip = context.Animation()->CreateClip(); clip != 0) {
            Animator animator;
            animator.clip = clip;
            context.EditComponent(selected, animator, false, "Add Animator");
            m_clip = clip;
            m_time = 0.0f;
        } else {
            context.SetStatus("Could not create an animation clip");
        }
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("Adds an Animator with a new clip; then set keys from the current values.");
    }
}

void AnimationPanel::DrawKeyButtons(EditorContext& context, u32 clip, Entity root, Entity selected) {
    AnimationEditor& animation = *context.Animation();
    World& world = context.GetWorld();
    const std::string name = DisplayName(world, selected);
    auto keyFields = [&](ComponentId component, std::initializer_list<std::string_view> fields, const char* what) {
        AnimationClip changed = animation.Library().Get(clip)->clip;
        std::string error;
        for (const std::string_view field : fields) {
            if (!AnimationEditor::AddKey(world, changed, root, selected, component, field, m_time, error)) {
                context.SetStatus(error);
                return;
            }
        }
        Run(context, animation.MakeEdit(clip, std::move(changed), what, false));
    };

    const ComponentId transformId = world.Registry().Register<LocalTransform>();
    ImGui::BeginDisabled(!world.Has<LocalTransform>(selected));
    if (EditorTheme::ToolButton(ICON_VT_ADD " Key transform", false)) {
        keyFields(transformId, {"position", "rotation", "scale"}, "Key transform");
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Keys the position, rotation and scale of %s at the preview time.", name.c_str());
    }
    ImGui::SameLine();
    if (EditorTheme::ToolButton(ICON_VT_ADD " Key field...", false)) {
        ImGui::OpenPopup("key_field");
    }
    if (ImGui::BeginPopup("key_field")) {
        const ComponentMask mask = world.ComponentsOf(selected);
        const ComponentRegistry& registry = world.Registry();
        bool any = false;
        for (u32 id = 0; id < kMaxComponents; ++id) {
            if (!mask.test(id)) {
                continue;
            }
            const ComponentInfo info = registry.Info(static_cast<ComponentId>(id)); // copy: the edit may register types
            if (info.name == "vt::Animator" || info.name == "vt::Name" || info.name == "vt::Parent") {
                continue;
            }
            for (const FieldInfo& field : info.fields) {
                if (field.attributes.hidden || field.attributes.asset != AssetKind::None || AnimatableWidth(field.type) == 0) {
                    continue;
                }
                const std::string label = ComponentTitle(info.name) + "." + std::string(field.name);
                if (ImGui::MenuItem(label.c_str())) {
                    keyFields(static_cast<ComponentId>(id), {field.name}, "Key field");
                }
                any = true;
            }
        }
        if (!any) {
            ImGui::TextDisabled("Nothing to animate on %s", name.c_str());
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::AlignTextToFramePadding();
    ImGui::Text("for %s at %.2f s", name.c_str(), static_cast<double>(m_time));
    ImGui::PopStyleColor();
}

void AnimationPanel::DrawTracks(EditorContext& context, u32 clip, Entity root) {
    AnimationEditor& animation = *context.Animation();
    World& world = context.GetWorld();
    const AnimationClip& current = animation.Library().Get(clip)->clip;
    if (current.tracks.empty()) {
        Hint("No keys yet: move the preview time, pose the entity (or a named child) and press Key transform.");
        return;
    }
    const f32 scale = EditorTheme::Scale();
    const f32 span = TimelineSpan(current);
    const f32 tolerance = KeyTolerance(span);
    std::optional<AnimationClip> edited; // applied after the table (the clip must not change while it is drawn)
    std::string editName;
    if (!ImGui::BeginTable("tracks", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        return;
    }
    ImGui::TableSetupColumn("track", ImGuiTableColumnFlags_WidthFixed, 220.0f * scale);
    ImGui::TableSetupColumn("interpolation", ImGuiTableColumnFlags_WidthFixed, 80.0f * scale);
    ImGui::TableSetupColumn("keys", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("actions", ImGuiTableColumnFlags_WidthFixed, 56.0f * scale);
    for (usize t = 0; t < current.tracks.size(); ++t) {
        const AnimationTrack& track = current.tracks[t];
        ImGui::PushID(static_cast<int>(t));
        ImGui::TableNextRow();

        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        const Entity target = track.target.empty() ? root : FindDescendant(world, root, track.target);
        const std::optional<ComponentId> component = world.Registry().FindByName(track.component);
        const bool found = !target.IsNull() && component && world.HasRaw(target, *component);
        ImGui::PushStyleColor(ImGuiCol_Text, found ? Palette::Text : Palette::TextDim);
        const std::string label = TrackLabel(track);
        ImGui::TextUnformatted(label.c_str());
        ImGui::PopStyleColor();
        if (!found && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("Not found under %s: the track is skipped.", DisplayName(world, root).c_str());
        }

        ImGui::TableSetColumnIndex(1);
        static const char* const kInterpolations[] = {"Step", "Linear", "Smooth"};
        int interpolation = static_cast<int>(track.interpolation);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::Combo("##interpolation", &interpolation, kInterpolations, 3)) {
            edited = current;
            edited->tracks[t].interpolation = static_cast<KeyInterpolation>(interpolation);
            editName = "Key interpolation";
        }

        // Keys on a timeline; a click moves the preview time (to a key if one is near).
        ImGui::TableSetColumnIndex(2);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const f32 width = std::max(ImGui::GetContentRegionAvail().x, 40.0f * scale);
        const f32 height = ImGui::GetFrameHeight();
        ImGui::InvisibleButton("##timeline", ImVec2(width, height));
        const f32 pad = 6.0f * scale;
        auto toX = [&](f32 time) { return origin.x + pad + (width - 2.0f * pad) * (time / span); };
        if (ImGui::IsItemClicked()) {
            const f32 mouse = std::clamp((ImGui::GetIO().MousePos.x - origin.x - pad) / (width - 2.0f * pad), 0.0f, 1.0f) * span;
            f32 pick = mouse;
            for (const f32 key : track.times) {
                if (std::abs(toX(key) - ImGui::GetIO().MousePos.x) <= 6.0f * scale) {
                    pick = key;
                }
            }
            m_time = pick;
            Preview(context, clip, root);
        }
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const f32 mid = origin.y + height * 0.5f;
        draw->AddLine(ImVec2(origin.x + pad, mid), ImVec2(origin.x + width - pad, mid), Palette::Border, 1.0f * scale);
        const f32 end = toX(current.duration);
        draw->AddLine(ImVec2(end, origin.y + 3.0f * scale), ImVec2(end, origin.y + height - 3.0f * scale), Palette::TextDim, 1.0f * scale);
        const f32 r = 4.5f * scale;
        for (const f32 key : track.times) {
            const f32 x = toX(key);
            const bool at = std::abs(key - m_time) <= tolerance;
            draw->AddQuadFilled(ImVec2(x, mid - r), ImVec2(x + r, mid), ImVec2(x, mid + r), ImVec2(x - r, mid),
                                at ? Palette::BeamHover : Palette::AccentSky);
        }
        const f32 now = toX(m_time);
        draw->AddLine(ImVec2(now, origin.y), ImVec2(now, origin.y + height), Palette::Beam, 1.5f * scale);

        ImGui::TableSetColumnIndex(3);
        const bool keyHere = HasKeyAt(track, m_time, tolerance);
        ImGui::BeginDisabled(!keyHere);
        if (EditorTheme::IconButton(ICON_VT_DELETE "##key", "Delete the key at the preview time")) {
            edited = current;
            RemoveKey(*edited, t, m_time, tolerance);
            editName = "Delete key";
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 2.0f * scale);
        if (EditorTheme::IconButton("x##track", "Delete the track")) {
            edited = current;
            edited->tracks.erase(edited->tracks.begin() + static_cast<std::ptrdiff_t>(t));
            editName = "Delete track";
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
    if (edited) {
        Run(context, animation.MakeEdit(clip, std::move(*edited), editName, false));
    }
}

void AnimationPanel::Preview(EditorContext& context, u32 clip, Entity root) {
    if (context.Mode() != EditorMode::Edit) {
        return;
    }
    const AnimationAsset* asset = context.Animation()->Library().Get(clip);
    if (asset != nullptr) {
        ApplyClip(context.GetWorld(), root, asset->clip, m_time);
    }
}

} // namespace vt::editor
