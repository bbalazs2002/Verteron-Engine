#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/command/CommandQueue.h"

namespace vt {
namespace {

struct Recorder {
    std::vector<std::string> log;
    int destroyed = 0;
};

class RecordCommand final : public ICommand {
public:
    RecordCommand(Recorder& recorder, std::string text) : m_recorder(recorder), m_text(std::move(text)) {}
    ~RecordCommand() override { ++m_recorder.destroyed; }
    void Execute() override { m_recorder.log.push_back(m_text); }

private:
    Recorder& m_recorder;
    std::string m_text; // non-trivial member: the queue must run destructors
};

class ChainCommand final : public ICommand {
public:
    ChainCommand(ICommandQueue& queue, Recorder& recorder) : m_queue(queue), m_recorder(recorder) {}
    void Execute() override { m_queue.Push<RecordCommand>(m_recorder, "chained"); }

private:
    ICommandQueue& m_queue;
    Recorder& m_recorder;
};

TEST(CommandQueue, ExecutesInOrderAndDestroys) {
    Recorder recorder;
    CommandQueue queue;
    queue.Push<RecordCommand>(recorder, "a");
    queue.Push<RecordCommand>(recorder, "b");
    EXPECT_EQ(queue.PendingCount(), 2u);
    queue.Execute();
    EXPECT_EQ(recorder.log, (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(recorder.destroyed, 2);
    EXPECT_EQ(queue.PendingCount(), 0u);
}

TEST(CommandQueue, CommandsPushedDuringExecuteRunNextTime) {
    Recorder recorder;
    CommandQueue queue;
    queue.Push<ChainCommand>(queue, recorder);
    queue.Execute();
    EXPECT_TRUE(recorder.log.empty());
    queue.Execute();
    EXPECT_EQ(recorder.log, (std::vector<std::string>{"chained"}));
}

TEST(CommandQueue, ClearDestroysWithoutRunning) {
    Recorder recorder;
    {
        CommandQueue queue;
        queue.Push<RecordCommand>(recorder, "never");
        queue.Clear();
    }
    EXPECT_TRUE(recorder.log.empty());
    EXPECT_EQ(recorder.destroyed, 1);
}

TEST(CommandQueue, ReleasesItsMemory) {
    const u64 before = MemoryTracker::Stats(MemoryTag::Commands).liveAllocations;
    {
        Recorder recorder;
        CommandQueue queue;
        for (int frame = 0; frame < 10; ++frame) {
            for (int i = 0; i < 1000; ++i) {
                queue.Push<RecordCommand>(recorder, "x");
            }
            queue.Execute();
        }
    }
    EXPECT_EQ(MemoryTracker::Stats(MemoryTag::Commands).liveAllocations, before);
}

} // namespace
} // namespace vt
