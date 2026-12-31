#pragma once

// CPU-side helpers over the scene hierarchy (Parent components) for the editor and tools. The GPU
// derives world matrices for rendering; these evaluate single nodes on demand (gizmos, picking icons,
// focusing) and build the child lists the Outliner shows.

#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "ecs/World.h"
#include "scene/SceneComponents.h"

namespace vt {

glm::mat4 LocalMatrix(const LocalTransform& local);
// Product of the LocalTransforms from the root down to `entity` (identity for entities without one).
// A parent cycle stops the walk (matching SceneSync, which treats the node as a root).
glm::mat4 WorldMatrix(const World& world, Entity entity);
// The valid parent of `entity` (alive, with a LocalTransform), or null.
Entity ParentOf(const World& world, Entity entity);
// True if `ancestor` is `entity` or one of its ancestors.
bool IsSelfOrAncestor(const World& world, Entity ancestor, Entity entity);

// Splits a matrix into a LocalTransform (no shear; a negative determinant flips the x scale).
LocalTransform Decompose(const glm::mat4& matrix);
// The LocalTransform that gives `entity` the world matrix `target` under `parent` (null: root).
LocalTransform LocalForWorld(const World& world, Entity parent, const glm::mat4& target);

// Child lists of the scene nodes. Roots are the nodes without a valid parent, sorted by entity index
// (stable creation order); children likewise.
class SceneHierarchy {
public:
    void Build(const World& world);
    const std::vector<Entity>& Roots() const { return m_roots; }
    const std::vector<Entity>& ChildrenOf(Entity entity) const;
    // `entity` followed by all its descendants (depth first).
    std::vector<Entity> Subtree(Entity entity) const;

private:
    std::vector<Entity> m_roots;
    std::unordered_map<Entity, std::vector<Entity>> m_children;
};

// Copies `source` and its descendants: `target` (alive; normally a new, empty entity) receives the components of
// `source`, every descendant gets a new entity. Parent references inside the copy point to the copies, so the
// copy hangs under the same parent as `source`. `hierarchy` must describe the world before the call. Returns
// target followed by the copied descendants.
std::vector<Entity> CopySubtree(World& world, const SceneHierarchy& hierarchy, Entity source, Entity target);

// Display name: the Name component, or a generated one ("Light 12", "Mesh 7", "Entity 3").
std::string DisplayName(const World& world, Entity entity);

} // namespace vt
