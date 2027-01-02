#pragma once

// The editor's clipboard for entities (Outliner and Edit menu: Copy, Cut, Paste). It holds copies of whole
// subtrees, not references, so a paste works after the originals were deleted (Cut) and pastes the same
// content any number of times. Components are kept by type name with their bytes: a game code reload that
// renumbers component ids does not break it; a type that no longer exists (or changed size) is skipped.
// Components are trivially copyable (as CopySubtree assumes); only the Parent reference is remapped.

#include <string>
#include <vector>

#include <glm/mat4x4.hpp>

#include "ecs/World.h"

namespace vt {
class SceneHierarchy;
}

namespace vt::editor {

class EntityClipboard {
public:
    // Replaces the content with `roots` and their descendants (roots that are dead are skipped; a root that
    // descends from another root is copied once, with its ancestor). Returns the number of copied roots.
    usize Copy(const World& world, const SceneHierarchy& hierarchy, const std::vector<Entity>& roots);

    // Creates the copies in `world`: the roots under `parent` (null: at the root), keeping their world
    // placement. Returns the created entities, the roots first.
    std::vector<Entity> Paste(World& world, Entity parent) const;

    bool Empty() const { return m_roots == 0; }
    usize RootCount() const { return m_roots; }
    void Clear();

private:
    struct StoredComponent {
        std::string type;
        std::vector<u8> bytes;
    };
    struct StoredEntity {
        i64 parent = -1;        // index into m_entities, -1 for a copied root
        glm::mat4 world{1.0f};  // world matrix at copy time (roots only)
        std::vector<StoredComponent> components;
    };
    std::vector<StoredEntity> m_entities; // roots first, then the descendants
    usize m_roots = 0;
};

} // namespace vt::editor
