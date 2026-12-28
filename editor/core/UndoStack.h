#pragma once

// Undo/redo of editor operations (Architecture 5.7: IUndoableCommand with Undo and MergeWith). Commands
// change the world directly when executed; continuous edits (gizmo drags, slider drags) merge into one
// entry until the interaction ends (BreakMerge).

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/Selection.h"
#include "ecs/World.h"

namespace vt::editor {

struct CommandContext {
    World& world;
    Selection& selection;
};

class IUndoableCommand {
public:
    virtual ~IUndoableCommand() = default;
    virtual std::string_view Name() const = 0;
    virtual void Execute(CommandContext& context) = 0;
    virtual void Undo(CommandContext& context) = 0;
    // Called on the newest entry with the command that was just executed after it. Returning true means
    // this entry absorbed `next` (so that one undo reverts both); `next` is then dropped.
    virtual bool MergeWith(const IUndoableCommand& next) {
        (void)next;
        return false;
    }
};

class UndoStack {
public:
    explicit UndoStack(usize capacity = 256) : m_capacity(capacity) {}

    // Executes `command` and records it (merging with the newest entry when allowed). When recording is
    // off (Play mode) the command is executed and dropped.
    void Execute(CommandContext& context, std::unique_ptr<IUndoableCommand> command);
    bool Undo(CommandContext& context);
    bool Redo(CommandContext& context);
    // The next command starts a new entry even if it could merge (end of a drag).
    void BreakMerge() { m_mergeOpen = false; }
    void Clear();

    void SetRecording(bool recording) { m_recording = recording; }
    bool Recording() const { return m_recording; }

    bool CanUndo() const { return m_position > 0; }
    bool CanRedo() const { return m_position < m_entries.size(); }
    std::string_view UndoName() const;
    std::string_view RedoName() const;
    usize Size() const { return m_entries.size(); }
    // Changes on every execute/undo/redo: compare it with a saved value to know whether the scene is dirty.
    u64 Revision() const { return m_revision; }

private:
    std::vector<std::unique_ptr<IUndoableCommand>> m_entries;
    usize m_position = 0; // entries before it are done, the rest can be redone
    usize m_capacity;
    bool m_mergeOpen = false;
    bool m_recording = true;
    u64 m_revision = 0;
};

} // namespace vt::editor
