#pragma once

// The editor's access to animation clips (docs/Architecture.md 5.8): which Animator an entity belongs to,
// the Name paths of its animated descendants, undoable clip edits (before/after snapshots on the UndoStack),
// keying a component field from its current value and new clips. Project clips are written when the project
// is saved (ProjectAnimations::WriteDirty); without a project new clips live in memory only.

#include <memory>
#include <optional>
#include <string>

#include "animation/AnimationLibrary.h"
#include "asset/AssetCatalog.h"
#include "core/UndoStack.h"
#include "ecs/World.h"
#include "project/ProjectAnimations.h"

namespace vt::editor {

class AnimationEditor {
public:
    AnimationEditor(AnimationLibrary& library, AssetCatalog& catalog);
    VT_NON_COPYABLE(AnimationEditor);

    void SetProject(ProjectAnimations* project) { m_project = project; }
    AnimationLibrary& Library() { return m_library; }
    const AnimationLibrary& Library() const { return m_library; }

    // `entity` or its nearest ancestor that has an Animator, or null.
    static Entity AnimatorOf(const World& world, Entity entity);
    // The Name path from `root` down to `target` ("" for root itself); nullopt if `target` is not below `root`,
    // or a node on the way has no name or shares it with a sibling (the path would not find it again).
    static std::optional<std::string> PathFrom(const World& world, Entity root, Entity target);

    // ---- Edits (undoable) ----
    // A command that sets a clip; `continuous` ones (drags) merge until the undo stack breaks the merge.
    std::unique_ptr<IUndoableCommand> MakeEdit(u32 clip, AnimationClip after, std::string name, bool continuous);
    // Used by the commands: replaces the clip and marks the project file dirty.
    bool Apply(u32 clip, const AnimationClip& data);

    // Sets a key at `time` in `clip` from the field's current value on `target` (an entity at or below the
    // Animator's entity `root`). Fails with a message in `error` (the clip is then unchanged).
    static bool AddKey(const World& world, AnimationClip& clip, Entity root, Entity target, ComponentId component,
                       std::string_view field, f32 time, std::string& error);

    // A new empty clip ("assets/animations/Animation N.vtanim" in a project); returns its id, 0 on failure.
    u32 CreateClip(f32 duration = 2.0f);
    const std::string* ClipName(u32 clip) const;
    bool IsProjectClip(u32 clip) const;

    u64 Revision() const { return m_library.Revision(); }

private:
    AnimationLibrary& m_library;
    AssetCatalog& m_catalog;
    ProjectAnimations* m_project = nullptr;
};

} // namespace vt::editor
