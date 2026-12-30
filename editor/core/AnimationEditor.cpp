#include "core/AnimationEditor.h"

#include <vector>

#include "animation/AnimationComponents.h"
#include "core/Format.h"
#include "scene/SceneComponents.h"

namespace vt::editor {
namespace {

// Sets a clip; merges continuous edits of the same clip (one undo per drag).
class SetClipCommand final : public IUndoableCommand {
public:
    SetClipCommand(AnimationEditor& editor, u32 clip, AnimationClip before, AnimationClip after, std::string name,
                   bool continuous)
        : m_editor(editor), m_clip(clip), m_before(std::move(before)), m_after(std::move(after)), m_name(std::move(name)),
          m_continuous(continuous) {}

    std::string_view Name() const override { return m_name; }
    void Execute(CommandContext&) override { m_editor.Apply(m_clip, m_after); }
    void Undo(CommandContext&) override { m_editor.Apply(m_clip, m_before); }
    bool MergeWith(const IUndoableCommand& next) override {
        const auto* other = dynamic_cast<const SetClipCommand*>(&next);
        if (other == nullptr || !m_continuous || !other->m_continuous || other->m_clip != m_clip) {
            return false;
        }
        m_after = other->m_after;
        return true;
    }

private:
    AnimationEditor& m_editor;
    u32 m_clip;
    AnimationClip m_before;
    AnimationClip m_after;
    std::string m_name;
    bool m_continuous;
};

// The entity's parent if it is alive (any entity, with or without a LocalTransform).
Entity ParentEntity(const World& world, Entity entity) {
    const Parent* parent = world.GetConst<Parent>(entity);
    return parent != nullptr && world.IsAlive(parent->entity) ? parent->entity : kNullEntity;
}

} // namespace

AnimationEditor::AnimationEditor(AnimationLibrary& library, AssetCatalog& catalog) : m_library(library), m_catalog(catalog) {}

Entity AnimationEditor::AnimatorOf(const World& world, Entity entity) {
    // Bounded walk: a parent cycle must not hang the editor.
    for (u32 depth = 0; depth < 1024 && world.IsAlive(entity); ++depth) {
        if (world.Has<Animator>(entity)) {
            return entity;
        }
        entity = ParentEntity(world, entity);
    }
    return kNullEntity;
}

std::optional<std::string> AnimationEditor::PathFrom(const World& world, Entity root, Entity target) {
    std::vector<Entity> chain; // target up to (not including) root
    Entity current = target;
    for (u32 depth = 0; current != root; ++depth) {
        if (depth >= 1024 || !world.IsAlive(current)) {
            return std::nullopt;
        }
        chain.push_back(current);
        current = ParentEntity(world, current);
    }
    std::string path;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const Name* name = world.GetConst<Name>(*it);
        if (name == nullptr || name->value.Empty() || name->value.View().find('/') != std::string_view::npos) {
            return std::nullopt;
        }
        // A sibling with the same name would be found instead.
        const Entity parent = ParentEntity(world, *it);
        bool clash = false;
        World& mutableWorld = const_cast<World&>(world); // Select over const components only reads
        mutableWorld.Select<const Parent, const Name>().EachWithEntity([&](Entity other, const Parent& p, const Name& n) {
            clash = clash || (other != *it && p.entity == parent && n.value.View() == name->value.View());
        });
        if (clash) {
            return std::nullopt;
        }
        if (!path.empty()) {
            path += '/';
        }
        path += name->value.View();
    }
    return path;
}

std::unique_ptr<IUndoableCommand> AnimationEditor::MakeEdit(u32 clip, AnimationClip after, std::string name, bool continuous) {
    const AnimationAsset* asset = m_library.Get(clip);
    if (asset == nullptr || !ValidateClip(after).empty()) {
        return nullptr;
    }
    return std::make_unique<SetClipCommand>(*this, clip, asset->clip, std::move(after), std::move(name), continuous);
}

bool AnimationEditor::Apply(u32 clip, const AnimationClip& data) {
    if (!m_library.Update(clip, data)) {
        return false;
    }
    if (m_project != nullptr) {
        m_project->MarkDirty(m_library.Get(clip)->name);
    }
    return true;
}

bool AnimationEditor::AddKey(const World& world, AnimationClip& clip, Entity root, Entity target, ComponentId component,
                             std::string_view field, f32 time, std::string& error) {
    const std::optional<std::string> path = PathFrom(world, root, target);
    if (!path) {
        error = "Name every entity between the Animator and this one, with names unique among siblings";
        return false;
    }
    World& mutableWorld = const_cast<World&>(world); // GetRaw(markChanged = false) does not modify
    if (!mutableWorld.HasRaw(target, component)) {
        error = "The entity lacks the component";
        return false;
    }
    const ComponentInfo& info = mutableWorld.Registry().Info(component);
    for (const FieldInfo& fieldInfo : info.fields) {
        if (fieldInfo.name != field) {
            continue;
        }
        const u32 width = AnimatableWidth(fieldInfo.type);
        f32 values[4] = {};
        if (width == 0 || !ReadFieldFloats(fieldInfo, static_cast<const u8*>(mutableWorld.GetRaw(target, component, false)), values)) {
            error = Format("{} cannot be animated", field);
            return false;
        }
        const bool stepped = fieldInfo.type == FieldType::Bool || fieldInfo.type == FieldType::I32 ||
                             fieldInfo.type == FieldType::U32;
        if (!SetKey(clip, *path, info.name, field, width, stepped, time, std::span<const f32>(values, width))) {
            error = "The track holds a different kind of value";
            return false;
        }
        return true;
    }
    error = Format("{} has no field {}", info.name, field);
    return false;
}

u32 AnimationEditor::CreateClip(f32 duration) {
    AnimationClip clip;
    clip.duration = duration;
    if (m_project != nullptr) {
        return m_project->Create(m_project->FreePath("assets/animations/Animation"), std::move(clip));
    }
    for (u32 n = 1;; ++n) {
        std::string name = Format("Animation {}", n);
        if (!m_library.Find(name)) {
            const u32 id = m_library.Add(name, std::move(clip));
            if (id != 0) {
                m_catalog.SetAnimationName(id, std::move(name));
            }
            return id;
        }
    }
}

const std::string* AnimationEditor::ClipName(u32 clip) const {
    const AnimationAsset* asset = m_library.Get(clip);
    return asset != nullptr ? &asset->name : nullptr;
}

bool AnimationEditor::IsProjectClip(u32 clip) const {
    const AnimationAsset* asset = m_library.Get(clip);
    return asset != nullptr && m_project != nullptr && m_project->Owns(asset->name);
}

} // namespace vt::editor
