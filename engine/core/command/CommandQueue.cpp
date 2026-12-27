#include "core/command/CommandQueue.h"

namespace vt {

CommandQueue::CommandQueue(IAllocator& parent, usize arenaBlockSize)
    : m_buffers{Buffer(parent, arenaBlockSize), Buffer(parent, arenaBlockSize)} {}

CommandQueue::~CommandQueue() {
    Clear();
}

void CommandQueue::EnqueueRaw(Constructor constructor, void* context, usize size, usize alignment) {
    std::lock_guard lock(m_mutex);
    Buffer& buffer = m_buffers[m_writeIndex];
    void* memory = buffer.arena.Allocate(size, alignment);
    buffer.commands.push_back(constructor(context, memory));
}

void CommandQueue::Destroy(Buffer& buffer, bool run) {
    for (ICommand* command : buffer.commands) {
        if (run) {
            command->Execute();
        }
        command->~ICommand();
    }
    buffer.commands.clear();
    buffer.arena.Reset();
}

void CommandQueue::Execute() {
    u32 readIndex;
    {
        std::lock_guard lock(m_mutex);
        readIndex = m_writeIndex;
        m_writeIndex ^= 1u;
    }
    Destroy(m_buffers[readIndex], true);
}

void CommandQueue::Clear() {
    std::lock_guard lock(m_mutex);
    Destroy(m_buffers[0], false);
    Destroy(m_buffers[1], false);
}

usize CommandQueue::PendingCount() const {
    std::lock_guard lock(m_mutex);
    return m_buffers[m_writeIndex].commands.size();
}

} // namespace vt
