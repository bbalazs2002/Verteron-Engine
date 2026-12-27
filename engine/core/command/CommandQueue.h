#pragma once

// Deferred mutations. Systems, the editor and asynchronous loaders push commands; they run together
// at the start of the next frame (the first step of the update), so no GPU resource or ECS structure
// changes during a frame's work. Commands are allocated from a per-frame arena (no heap traffic).

#include <mutex>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

#include "core/Base.h"
#include "core/memory/LinearArena.h"

namespace vt {

class ICommand {
public:
    virtual ~ICommand() = default;
    virtual void Execute() = 0;
};

// Producer-side interface: the only thing most code needs (interface segregation).
class ICommandQueue {
public:
    virtual ~ICommandQueue() = default;

    // Constructs a command of type T in queue-owned storage and enqueues it. Thread-safe.
    template <typename T, typename... Args>
    void Push(Args&&... args) {
        static_assert(std::is_base_of_v<ICommand, T>, "T must derive from ICommand");
        Enqueue([&](void* memory) -> ICommand* { return ::new (memory) T(std::forward<Args>(args)...); },
                sizeof(T), alignof(T));
    }

protected:
    using Constructor = ICommand* (*)(void*, void*);

    // Allocates `size` bytes, calls construct(memory) under the queue lock and enqueues the result.
    template <typename Fn>
    void Enqueue(Fn&& construct, usize size, usize alignment) {
        EnqueueRaw(
            [](void* context, void* memory) -> ICommand* { return (*static_cast<Fn*>(context))(memory); }, &construct,
            size, alignment);
    }
    virtual void EnqueueRaw(Constructor constructor, void* context, usize size, usize alignment) = 0;
};

class CommandQueue final : public ICommandQueue {
public:
    explicit CommandQueue(IAllocator& parent = HeapFor(MemoryTag::Commands), usize arenaBlockSize = 64 * 1024);
    ~CommandQueue() override;
    VT_NON_MOVABLE(CommandQueue);

    // Runs and destroys every command pushed before this call. Commands pushed while executing
    // (including by the commands themselves) run on the next call.
    void Execute();

    // Destroys pending commands without running them.
    void Clear();

    usize PendingCount() const;

private:
    struct Buffer {
        explicit Buffer(IAllocator& parent, usize blockSize) : arena(parent, blockSize) {}
        LinearArena arena;
        std::vector<ICommand*> commands;
    };

    void EnqueueRaw(Constructor constructor, void* context, usize size, usize alignment) override;
    static void Destroy(Buffer& buffer, bool run);

    mutable std::mutex m_mutex;
    Buffer m_buffers[2];
    u32 m_writeIndex = 0;
};

} // namespace vt
