#pragma once

// The animation clips of a project (docs/Architecture.md 5.8): every .vtanim file under <root>/assets is
// read into the AnimationLibrary and named in the catalog by its project path
// ("assets/animations/Door.vtanim"). Like ProjectGeometry: a changed file is read again in place (the id
// stays, so Animators keep working), a deleted one is removed; the editor creates and edits clips in memory
// (Create, MarkDirty) and writes the changed files when the project is saved (WriteDirty).

#include <string>
#include <string_view>
#include <vector>

#include "animation/AnimationLibrary.h"
#include "asset/AssetCatalog.h"

namespace vt {

struct ProjectAnimationsResult {
    std::vector<std::string> loaded; // project paths read (new or changed)
    std::vector<std::string> failed;
    std::vector<std::string> removed;
};

class ProjectAnimations {
public:
    ProjectAnimations(AnimationLibrary& library, AssetCatalog& catalog, std::string root);
    VT_NON_COPYABLE(ProjectAnimations);

    ProjectAnimationsResult LoadAll();
    // Reacts to changed project paths (new, changed or deleted .vtanim files).
    ProjectAnimationsResult Update(const std::vector<std::string>& changedPaths);
    // Removes every project clip (the working copy is about to be replaced).
    void ReleaseAll();

    // A new clip named `path` (written by the next WriteDirty). Returns its id, 0 on failure.
    u32 Create(const std::string& path, AnimationClip clip);
    // A free project path "<stem> N.vtanim" (N = 1, 2, ...) not used by a file or a clip.
    std::string FreePath(const std::string& stem) const;
    bool Owns(const std::string& path) const;
    void MarkDirty(const std::string& path);
    bool HasDirty() const { return !m_dirty.empty(); }
    // Writes the changed clips; returns the project paths written. A failed write stays dirty (and is listed in
    // `failed` if given).
    std::vector<std::string> WriteDirty(std::vector<std::string>* failed = nullptr);

    static bool IsAnimationFile(std::string_view path);

private:
    void Load(const std::string& path, ProjectAnimationsResult& result);
    void Remove(const std::string& path, ProjectAnimationsResult& result);

    AnimationLibrary& m_library;
    AssetCatalog& m_catalog;
    std::string m_root;
    std::vector<std::string> m_paths;
    std::vector<std::string> m_dirty;
};

} // namespace vt
