#include "scene/Hierarchy.h"

#include <algorithm>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/Format.h"

namespace vt {

namespace {
const std::vector<Entity> kNoChildren;

bool ByIndex(Entity a, Entity b) {
    return a.index < b.index;
}
} // namespace

glm::mat4 LocalMatrix(const LocalTransform& local) {
    glm::mat4 m = glm::mat4_cast(local.rotation);
    m[0] *= local.scale.x;
    m[1] *= local.scale.y;
    m[2] *= local.scale.z;
    m[3] = glm::vec4(local.position, 1.0f);
    return m;
}

Entity ParentOf(const World& world, Entity entity) {
    const Parent* parent = world.GetConst<Parent>(entity);
    if (parent == nullptr || !world.IsAlive(parent->entity) || !world.Has<LocalTransform>(parent->entity)) {
        return kNullEntity;
    }
    return parent->entity;
}

glm::mat4 WorldMatrix(const World& world, Entity entity) {
    glm::mat4 result(1.0f);
    Entity current = entity;
    // The depth bound breaks parent cycles.
    for (usize depth = 0; !current.IsNull() && depth <= world.EntityCount(); ++depth) {
        if (const LocalTransform* local = world.GetConst<LocalTransform>(current)) {
            result = LocalMatrix(*local) * result;
        }
        current = ParentOf(world, current);
    }
    return result;
}

bool IsSelfOrAncestor(const World& world, Entity ancestor, Entity entity) {
    Entity current = entity;
    for (usize depth = 0; !current.IsNull() && depth <= world.EntityCount(); ++depth) {
        if (current == ancestor) {
            return true;
        }
        current = ParentOf(world, current);
    }
    return false;
}

LocalTransform Decompose(const glm::mat4& matrix) {
    LocalTransform t;
    t.position = glm::vec3(matrix[3]);
    glm::vec3 axes[3] = {glm::vec3(matrix[0]), glm::vec3(matrix[1]), glm::vec3(matrix[2])};
    t.scale = {glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2])};
    if (glm::dot(glm::cross(axes[0], axes[1]), axes[2]) < 0.0f) {
        t.scale.x = -t.scale.x;
    }
    for (int i = 0; i < 3; ++i) {
        axes[i] = t.scale[i] != 0.0f ? axes[i] / t.scale[i] : glm::vec3(i == 0, i == 1, i == 2);
    }
    t.rotation = glm::normalize(glm::quat_cast(glm::mat3(axes[0], axes[1], axes[2])));
    return t;
}

LocalTransform LocalForWorld(const World& world, Entity parent, const glm::mat4& target) {
    if (parent.IsNull()) {
        return Decompose(target);
    }
    return Decompose(glm::inverse(WorldMatrix(world, parent)) * target);
}

void SceneHierarchy::Build(const World& world) {
    m_roots.clear();
    for (auto& [entity, children] : m_children) {
        children.clear(); // keeps capacity: the Outliner rebuilds this often
    }
    world.ForEachEntity([&](Entity e) {
        const Entity parent = ParentOf(world, e);
        if (parent.IsNull() || IsSelfOrAncestor(world, e, parent)) {
            m_roots.push_back(e);
        } else {
            m_children[parent].push_back(e);
        }
    });
    std::sort(m_roots.begin(), m_roots.end(), ByIndex);
    for (auto it = m_children.begin(); it != m_children.end();) {
        if (it->second.empty() || !world.IsAlive(it->first)) {
            it = m_children.erase(it);
        } else {
            std::sort(it->second.begin(), it->second.end(), ByIndex);
            ++it;
        }
    }
}

const std::vector<Entity>& SceneHierarchy::ChildrenOf(Entity entity) const {
    const auto it = m_children.find(entity);
    return it != m_children.end() ? it->second : kNoChildren;
}

std::vector<Entity> SceneHierarchy::Subtree(Entity entity) const {
    std::vector<Entity> result;
    std::vector<Entity> stack{entity};
    while (!stack.empty()) {
        const Entity e = stack.back();
        stack.pop_back();
        result.push_back(e);
        const std::vector<Entity>& children = ChildrenOf(e);
        for (auto it = children.rbegin(); it != children.rend(); ++it) {
            stack.push_back(*it);
        }
    }
    return result;
}

std::string DisplayName(const World& world, Entity entity) {
    if (const Name* name = world.GetConst<Name>(entity); name != nullptr && !name->value.Empty()) {
        return std::string(name->value.View());
    }
    const char* kind = world.Has<Light>(entity) ? "Light" : world.Has<MeshRenderer>(entity) ? "Mesh" : "Entity";
    return Format("{} {}", kind, entity.index);
}

} // namespace vt
