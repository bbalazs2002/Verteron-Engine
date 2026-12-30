#include "core/EntityCommands.h"

#include <cstring>
#include <unordered_map>

#include "core/Format.h"
#include "scene/Hierarchy.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

// ---- SetComponentCommand ----

SetComponentCommand::SetComponentCommand(std::string name, Entity entity, ComponentId component,
                                         std::optional<std::vector<u8>> before, std::optional<std::vector<u8>> after,
                                         bool continuous)
    : m_name(std::move(name)), m_entity(entity), m_component(component), m_before(std::move(before)),
      m_after(std::move(after)), m_continuous(continuous) {}

std::optional<std::vector<u8>> SetComponentCommand::Capture(World& world, Entity entity, ComponentId component) {
    if (!world.IsAlive(entity) || !world.HasRaw(entity, component)) {
        return std::nullopt;
    }
    const ComponentInfo& info = world.Registry().Info(component);
    std::vector<u8> bytes(info.size);
    std::memcpy(bytes.data(), world.GetRaw(entity, component, false), info.size);
    return bytes;
}

void SetComponentCommand::Apply(World& world, const std::optional<std::vector<u8>>& state) const {
    if (!world.IsAlive(m_entity)) {
        return;
    }
    if (!state) {
        world.RemoveRaw(m_entity, m_component);
        return;
    }
    void* slot = world.AddRaw(m_entity, m_component);
    std::memcpy(slot, state->data(), state->size());
}

bool SetComponentCommand::MergeWith(const IUndoableCommand& next) {
    const auto* other = dynamic_cast<const SetComponentCommand*>(&next);
    if (other == nullptr || !m_continuous || !other->m_continuous || other->m_entity != m_entity ||
        other->m_component != m_component) {
        return false;
    }
    m_after = other->m_after; // keep our `before`: one undo returns to the state before the drag
    return true;
}

// ---- CompositeCommand ----

void CompositeCommand::Execute(CommandContext& context) {
    for (const auto& command : m_commands) {
        command->Execute(context);
    }
}

void CompositeCommand::Undo(CommandContext& context) {
    for (auto it = m_commands.rbegin(); it != m_commands.rend(); ++it) {
        (*it)->Undo(context);
    }
}

// ---- CreateEntitiesCommand ----

CreateEntitiesCommand::CreateEntitiesCommand(std::string name, Builder builder, usize rootCount)
    : m_name(std::move(name)), m_builder(std::move(builder)), m_rootCount(rootCount) {}

void CreateEntitiesCommand::Execute(CommandContext& context) {
    if (!m_built) {
        m_created = m_builder(context.world);
        for (const Entity e : m_created) {
            m_snapshot.Capture(context.world, e);
        }
        m_built = true;
        m_builder = nullptr; // releases whatever the builder captured
    } else {
        m_snapshot.Restore(context.world);
    }
    const usize roots = std::min(m_rootCount, m_created.size());
    context.selection.Set(std::span<const Entity>(m_created.data(), roots));
}

void CreateEntitiesCommand::Undo(CommandContext& context) {
    for (auto it = m_created.rbegin(); it != m_created.rend(); ++it) {
        if (context.world.IsAlive(*it)) {
            context.world.Destroy(*it);
        }
    }
    context.selection.Prune(context.world);
}

// ---- GroupEntitiesCommand ----

GroupEntitiesCommand::GroupEntitiesCommand(std::vector<Entity> entities, Entity parent, glm::vec3 position)
    : m_name(Format("Group {} entities", entities.size())), m_entities(std::move(entities)),
      m_create("Create Group", [parent, position](World& world) {
          const Entity e = world.Create();
          LocalTransform local;
          local.position = position;
          world.Add(e, local);
          world.Add(e, vt::Name{"Group"});
          if (!parent.IsNull() && world.IsAlive(parent)) {
              world.Add(e, Parent{parent});
          }
          return std::vector<Entity>{e};
      }) {}

void GroupEntitiesCommand::Execute(CommandContext& context) {
    m_create.Execute(context);
    if (!m_built) {
        // The moves are computed once, against the world with the group in it; redo replays them.
        const Entity group = Group();
        for (const Entity e : m_entities) {
            if (std::unique_ptr<IUndoableCommand> move = MakeReparent(context.world, e, group)) {
                move->Execute(context);
                m_moves.Add(std::move(move));
            }
        }
        m_built = true;
    } else {
        m_moves.Execute(context);
    }
    context.selection.Set(Group());
}

void GroupEntitiesCommand::Undo(CommandContext& context) {
    m_moves.Undo(context);
    m_create.Undo(context);
    context.selection.Set(std::span<const Entity>(m_entities.data(), m_entities.size()));
    context.selection.Prune(context.world);
}

// ---- SetScenePhysicsCommand ----

bool SetScenePhysicsCommand::MergeWith(const IUndoableCommand& next) {
    const auto* other = dynamic_cast<const SetScenePhysicsCommand*>(&next);
    if (other == nullptr || !m_continuous || !other->m_continuous || &other->m_target != &m_target) {
        return false;
    }
    m_after = other->m_after; // keep our `before`: one undo returns to the state before the drag
    return true;
}

// ---- DestroyEntitiesCommand ----

DestroyEntitiesCommand::DestroyEntitiesCommand(std::vector<Entity> roots) : m_roots(std::move(roots)) {
    m_name = m_roots.size() == 1 ? "Delete entity" : Format("Delete {} entities", m_roots.size());
}

void DestroyEntitiesCommand::Execute(CommandContext& context) {
    World& world = context.world;
    if (!m_captured) {
        SceneHierarchy hierarchy;
        hierarchy.Build(world);
        for (const Entity root : m_roots) {
            if (!world.IsAlive(root)) {
                continue;
            }
            for (const Entity e : hierarchy.Subtree(root)) {
                if (std::find(m_destroyed.begin(), m_destroyed.end(), e) == m_destroyed.end()) {
                    m_destroyed.push_back(e);
                }
            }
        }
        for (const Entity e : m_destroyed) {
            m_snapshot.Capture(world, e);
        }
        m_captured = true;
    }
    for (auto it = m_destroyed.rbegin(); it != m_destroyed.rend(); ++it) {
        if (world.IsAlive(*it)) {
            world.Destroy(*it);
        }
    }
    context.selection.Prune(world);
}

void DestroyEntitiesCommand::Undo(CommandContext& context) {
    m_snapshot.Restore(context.world);
    context.selection.Set(m_roots);
}

// ---- Helpers ----

std::unique_ptr<IUndoableCommand> MakeReparent(World& world, Entity entity, Entity parent) {
    if (!world.IsAlive(entity) || (!parent.IsNull() && (!world.IsAlive(parent) || IsSelfOrAncestor(world, entity, parent)))) {
        return nullptr;
    }
    if (ParentOf(world, entity) == parent) {
        return nullptr;
    }
    auto composite = std::make_unique<CompositeCommand>("Reparent");
    if (world.Has<LocalTransform>(entity)) {
        const LocalTransform local = LocalForWorld(world, parent, WorldMatrix(world, entity));
        composite->Add(MakeSetComponent(world, entity, local, false, "Reparent"));
    }
    if (parent.IsNull()) {
        composite->Add(MakeRemoveComponent<Parent>(world, entity, "Reparent"));
    } else {
        composite->Add(MakeSetComponent(world, entity, Parent{parent}, false, "Reparent"));
    }
    return composite;
}

std::vector<Entity> DuplicateSubtrees(World& world, const std::vector<Entity>& roots) {
    SceneHierarchy hierarchy;
    hierarchy.Build(world);
    std::vector<Entity> copiedRoots;
    std::vector<Entity> others;
    const ComponentId parentId = world.Registry().Register<Parent>();
    for (const Entity root : roots) {
        if (!world.IsAlive(root)) {
            continue;
        }
        std::unordered_map<Entity, Entity> remap;
        const std::vector<Entity> subtree = hierarchy.Subtree(root);
        for (const Entity source : subtree) {
            const Entity copy = world.Create();
            remap.emplace(source, copy);
            const ComponentMask mask = world.ComponentsOf(source); // copy: AddRaw may move archetypes
            for (u32 id = 0; id < kMaxComponents; ++id) {
                if (!mask.test(id)) {
                    continue;
                }
                const ComponentInfo& info = world.Registry().Info(static_cast<ComponentId>(id));
                std::vector<u8> bytes(info.size);
                std::memcpy(bytes.data(), world.GetRaw(source, static_cast<ComponentId>(id), false), info.size);
                std::memcpy(world.AddRaw(copy, static_cast<ComponentId>(id)), bytes.data(), info.size);
            }
            (source == root ? copiedRoots : others).push_back(copy);
        }
        // Parents inside the copied subtree point to the copies.
        for (const auto& [source, copy] : remap) {
            if (world.HasRaw(copy, parentId)) {
                Parent* parent = world.Get<Parent>(copy);
                if (const auto it = remap.find(parent->entity); it != remap.end()) {
                    parent->entity = it->second;
                }
            }
        }
        if (Name* name = world.Get<Name>(remap.at(root)); name != nullptr && !name->value.Empty()) {
            name->value.Assign(std::string(name->value.View()) + " (copy)");
        }
    }
    copiedRoots.insert(copiedRoots.end(), others.begin(), others.end());
    return copiedRoots;
}

} // namespace vt::editor
