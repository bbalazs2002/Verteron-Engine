#include "core/jobs/JobSystem.h"

#include "core/Assert.h"

namespace vt {

namespace {
constexpr usize kInitialCapacity = 256;
}

JobSystem::JobSystem(u32 workerCount) {
    if (workerCount == 0) {
        return;
    }
    m_ring.resize(kInitialCapacity);
    m_workers.reserve(workerCount);
    for (u32 i = 0; i < workerCount; ++i) {
        m_workers.emplace_back([this] { WorkerLoop(); });
    }
}

JobSystem::~JobSystem() {
    {
        std::lock_guard lock(m_mutex);
        m_stopping = true;
    }
    m_wakeUp.notify_all();
    for (std::thread& worker : m_workers) {
        worker.join();
    }
    VT_ASSERT(m_count == 0, "job system destroyed with pending jobs");
}

u32 JobSystem::DefaultWorkerCount() {
    const unsigned hardware = std::thread::hardware_concurrency();
    return hardware > 1 ? static_cast<u32>(hardware - 1) : 0u;
}

void JobSystem::Execute(Job& job) {
    job.function();
    job.function.Reset();
    if (job.counter != nullptr) {
        job.counter->m_pending.fetch_sub(1, std::memory_order_acq_rel);
    }
}

void JobSystem::Push(Job&& job) {
    if (m_count == m_ring.size()) {
        std::vector<Job> grown(m_ring.size() * 2);
        for (usize i = 0; i < m_count; ++i) {
            grown[i] = std::move(m_ring[(m_head + i) % m_ring.size()]);
        }
        m_ring.swap(grown);
        m_head = 0;
    }
    m_ring[(m_head + m_count) % m_ring.size()] = std::move(job);
    ++m_count;
}

bool JobSystem::TryPop(Job& out) {
    std::lock_guard lock(m_mutex);
    if (m_count == 0) {
        return false;
    }
    out = std::move(m_ring[m_head]);
    m_head = (m_head + 1) % m_ring.size();
    --m_count;
    return true;
}

void JobSystem::Submit(JobFunction job, JobCounter* counter) {
    if (counter != nullptr) {
        counter->m_pending.fetch_add(1, std::memory_order_relaxed);
    }
    Job entry{std::move(job), counter};
    if (m_workers.empty()) {
        Execute(entry);
        return;
    }
    {
        std::lock_guard lock(m_mutex);
        Push(std::move(entry));
    }
    m_wakeUp.notify_one();
}

void JobSystem::Wait(JobCounter& counter) {
    Job job;
    while (!counter.IsDone()) {
        if (TryPop(job)) {
            Execute(job);
        } else {
            std::this_thread::yield();
        }
    }
}

void JobSystem::WorkerLoop() {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_wakeUp.wait(lock, [this] { return m_stopping || m_count > 0; });
            if (m_count == 0) {
                return; // stopping and drained
            }
            job = std::move(m_ring[m_head]);
            m_head = (m_head + 1) % m_ring.size();
            --m_count;
        }
        Execute(job);
    }
}

} // namespace vt
