#include "core/UndoStack.h"

namespace vt::editor {

void UndoStack::Execute(CommandContext& context, std::unique_ptr<IUndoableCommand> command) {
    command->Execute(context);
    ++m_revision;
    if (!m_recording) {
        return;
    }
    // A new command discards the redo branch.
    m_entries.resize(m_position);
    if (m_mergeOpen && !m_entries.empty() && m_entries.back()->MergeWith(*command)) {
        return;
    }
    m_entries.push_back(std::move(command));
    if (m_entries.size() > m_capacity) {
        m_entries.erase(m_entries.begin());
    }
    m_position = m_entries.size();
    m_mergeOpen = true;
}

bool UndoStack::Undo(CommandContext& context) {
    if (!CanUndo()) {
        return false;
    }
    --m_position;
    m_entries[m_position]->Undo(context);
    m_mergeOpen = false;
    ++m_revision;
    return true;
}

bool UndoStack::Redo(CommandContext& context) {
    if (!CanRedo()) {
        return false;
    }
    m_entries[m_position]->Execute(context);
    ++m_position;
    m_mergeOpen = false;
    ++m_revision;
    return true;
}

void UndoStack::Clear() {
    m_entries.clear();
    m_position = 0;
    m_mergeOpen = false;
    ++m_revision;
}

std::string_view UndoStack::UndoName() const {
    return CanUndo() ? m_entries[m_position - 1]->Name() : std::string_view();
}

std::string_view UndoStack::RedoName() const {
    return CanRedo() ? m_entries[m_position]->Name() : std::string_view();
}

} // namespace vt::editor
