#pragma once

// Thread pool for CPU-side control work (user systems, asset decoding, import).
// Jobs are small inline callables; waiting threads help execute pending jobs instead of blocking,
// which is required on the browser main thread (it must never sleep).

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "core/Base.h"
#include "core/InplaceFunction.h"

namespace vt {

using JobFunction = InplaceFunction<void(), 64>;
using WorkerFunction = InplaceFunction<void(u32 workerIndex), 64>;

// Tracks completion of a group of jobs.
class JobCounter {
public:
    bool IsDone() const { return m_pending.load(std::memory_order_acquire) == 0; }

private:
    friend class JobSystem;
    std::atomic<u32> m_pending{0};
};

class JobSystem {
public:
    // workerCount == 0 runs every job inline on the submitting thread (single-threaded mode).
    explicit JobSystem(u32 workerCount);
    ~JobSystem();
    VT_NON_MOVABLE(JobSystem);

    // Suggested worker count: hardware threads minus the main thread.
    static u32 DefaultWorkerCount();

    void Submit(JobFunction job, JobCounter* counter = nullptr);

    // Returns when every job of the counter has finished; executes pending jobs meanwhile.
    void Wait(JobCounter& counter);

    // Calls fn(begin, end) over [0, count) in batches of at most batchSize, and waits for all of them.
    template <typename Fn>
    void ParallelFor(u32 count, u32 batchSize, Fn&& fn) {
        if (count == 0) {
            return;
        }
        if (batchSize == 0) {
            batchSize = 1;
        }
        JobCounter counter;
        for (u32 begin = 0; begin < count; begin += batchSize) {
            const u32 end = begin + batchSize < count ? begin + batchSize : count;
            Submit([&fn, begin, end] { fn(begin, end); }, &counter);
        }
        Wait(counter);
    }

    u32 WorkerCount() const { return static_cast<u32>(m_workers.size()); }

    // Runs fn(workerIndex) exactly once on every worker thread and returns when all calls have finished
    // (per-thread state, e.g. a user module's instance on each thread's function table). The workers finish
    // the jobs they are running first. Call from the submitting (main) thread, never from a job; with no
    // workers it does nothing.
    void RunOnEachWorker(WorkerFunction fn); // fn is called on all workers at once: it must be thread-safe

private:
    struct Job {
        JobFunction function;
        JobCounter* counter = nullptr;
    };

    bool TryPop(Job& out);
    void Push(Job&& job);
    static void Execute(Job& job);
    void WorkerLoop(u32 index);

    std::vector<std::thread> m_workers;
    std::mutex m_mutex;
    std::condition_variable m_wakeUp;
    std::vector<Job> m_ring; // circular buffer, grows when full, released in the destructor
    usize m_head = 0;
    usize m_count = 0;
    bool m_stopping = false;
    // RunOnEachWorker: the function of the current round (valid while m_broadcastPending > 0).
    WorkerFunction* m_broadcast = nullptr;
    u64 m_broadcastRound = 0;
    std::atomic<u32> m_broadcastPending{0};
};

} // namespace vt
