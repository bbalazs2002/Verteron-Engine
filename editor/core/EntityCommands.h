#pragma once

// The undoable scene operations of the editor. Every change of the authored scene goes through one of
// these (Details edits, gizmo drags, Outliner operations, Content Browser instantiation).

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <glm/vec3.hpp>

#include "core/UndoStack.h"
#include "ecs/EntitySnapshot.h"

namespace vt::editor {

// Sets, adds or removes one component of one entity (nullopt = component absent).
class SetComponentCommand final : public IUndoableCommand {
public:
    // `continuous`: part of a drag; merges with the next continuous edit of the same component.
    SetComponentCommand(std::string name, Entity entity, ComponentId component, std::optional<std::vector<u8>> before,
                        std::optional<std::vector<u8>> after, bool continuous);

    std::string_view Name() const override { return m_name; }
    void Execute(CommandContext& context) override { Apply(context.world, m_after); }
    void Undo(CommandContext& context) override { Apply(context.world, m_before); }
    bool MergeWith(const IUndoableCommand& next) override;

    // Captures the current state of a component (nullopt if absent).
    static std::optional<std::vector<u8>> Capture(World& world, Entity entity, ComponentId component);

private:
    void Apply(World& world, const std::optional<std::vector<u8>>& state) const;

    std::string m_name;
    Entity m_entity;
    ComponentId m_component;
    std::optional<std::vector<u8>> m_before;
    std::optional<std::vector<u8>> m_after;
    bool m_continuous;
};

// Several commands as one undo step (executed in order, undone in reverse).
class CompositeCommand final : public IUndoableCommand {
public:
    explicit CompositeCommand(std::string name) : m_name(std::move(name)) {}
    void Add(std::unique_ptr<IUndoableCommand> command) { m_commands.push_back(std::move(command)); }
    bool Empty() const { return m_commands.empty(); }

    std::string_view Name() const override { return m_name; }
    void Execute(CommandContext& context) override;
    void Undo(CommandContext& context) override;

private:
    std::string m_name;
    std::vector<std::unique_ptr<IUndoableCommand>> m_commands;
};

// Creates entities. The builder runs on the first execution and returns every entity it created (roots
// first); redo restores the same entities with the same ids. The created roots become the selection.
class CreateEntitiesCommand final : public IUndoableCommand {
public:
    using Builder = std::function<std::vector<Entity>(World&)>;
    CreateEntitiesCommand(std::string name, Builder builder, usize rootCount = 1);

    std::string_view Name() const override { return m_name; }
    void Execute(CommandContext& context) override;
    void Undo(CommandContext& context) override;
    const std::vector<Entity>& Created() const { return m_created; }

private:
    std::string m_name;
    Builder m_builder;
    usize m_rootCount;
    std::vector<Entity> m_created;
    EntitySnapshot m_snapshot;
    bool m_built = false;
};

// Destroys entities together with their descendants; undo brings them back with the same ids and
// components (references to them stay valid).
class DestroyEntitiesCommand final : public IUndoableCommand {
public:
    explicit DestroyEntitiesCommand(std::vector<Entity> roots);

    std::string_view Name() const override { return m_name; }
    void Execute(CommandContext& context) override;
    void Undo(CommandContext& context) override;

private:
    std::string m_name;
    std::vector<Entity> m_roots;
    std::vector<Entity> m_destroyed;
    EntitySnapshot m_snapshot;
    bool m_captured = false;
};

// Groups entities: creates an empty "Group" entity under `parent` at `position` (local to the parent) and moves
// the entities into it keeping their world transforms, as one undo step. The group becomes the selection.
class GroupEntitiesCommand final : public IUndoableCommand {
public:
    GroupEntitiesCommand(std::vector<Entity> entities, Entity parent, glm::vec3 position);

    std::string_view Name() const override { return m_name; }
    void Execute(CommandContext& context) override;
    void Undo(CommandContext& context) override;
    Entity Group() const { return m_create.Created().empty() ? kNullEntity : m_create.Created().front(); }

private:
    std::string m_name;
    std::vector<Entity> m_entities;
    CreateEntitiesCommand m_create;
    CompositeCommand m_moves{"Group"};
    bool m_built = false;
};

// Replaces a settings value the editor keeps outside the world (the scene's physics settings, the project's input
// bindings) and bumps its revision. Continuous edits (drags, typing) merge into one undo step.
template <typename T>
class SetValueCommand final : public IUndoableCommand {
public:
    SetValueCommand(std::string name, T& target, u64& revision, T after, bool continuous)
        : m_name(std::move(name)), m_target(target), m_revision(revision), m_before(target), m_after(std::move(after)),
          m_continuous(continuous) {}

    std::string_view Name() const override { return m_name; }
    void Execute(CommandContext&) override { Apply(m_after); }
    void Undo(CommandContext&) override { Apply(m_before); }
    bool MergeWith(const IUndoableCommand& next) override {
        const auto* other = dynamic_cast<const SetValueCommand*>(&next);
        if (other == nullptr || !m_continuous || !other->m_continuous || &other->m_target != &m_target) {
            return false;
        }
        m_after = other->m_after; // keep our `before`: one undo returns to the state before the drag
        return true;
    }

private:
    void Apply(const T& value) {
        m_target = value;
        ++m_revision;
    }

    std::string m_name;
    T& m_target;
    u64& m_revision;
    T m_before;
    T m_after;
    bool m_continuous;
};

// ---- Builders and helpers used by the editor ----

// Typed convenience for SetComponentCommand: sets `value` (adds the component if missing).
template <ComponentType T>
std::unique_ptr<IUndoableCommand> MakeSetComponent(World& world, Entity entity, const T& value, bool continuous,
                                                   std::string name) {
    const ComponentId id = world.Registry().Register<T>();
    std::vector<u8> after(sizeof(T));
    std::memcpy(after.data(), &value, sizeof(T));
    return std::make_unique<SetComponentCommand>(std::move(name), entity, id,
                                                 SetComponentCommand::Capture(world, entity, id), std::move(after),
                                                 continuous);
}

template <ComponentType T>
std::unique_ptr<IUndoableCommand> MakeRemoveComponent(World& world, Entity entity, std::string name) {
    const ComponentId id = world.Registry().Register<T>();
    return std::make_unique<SetComponentCommand>(std::move(name), entity, id,
                                                 SetComponentCommand::Capture(world, entity, id), std::nullopt, false);
}

// Moves `entity` under `parent` (null: to the root) keeping its world transform. Returns null if the move
// is not allowed (into itself or a descendant) or changes nothing.
std::unique_ptr<IUndoableCommand> MakeReparent(World& world, Entity entity, Entity parent);

// Copies `roots` with their subtrees (Parent references inside the copied subtree are remapped; the copies
// get the same parents as the originals). Returns the copies' roots first, then the other created entities.
std::vector<Entity> DuplicateSubtrees(World& world, const std::vector<Entity>& roots);

} // namespace vt::editor
