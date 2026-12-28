#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <numeric>
#include <set>
#include <thread>
#include <vector>

#include "core/jobs/JobSystem.h"

namespace vt {
namespace {

class JobSystemTest : public ::testing::TestWithParam<u32> {};

TEST_P(JobSystemTest, RunsEverySubmittedJob) {
    JobSystem jobs(GetParam());
    std::atomic<int> sum{0};
    JobCounter counter;
    for (int i = 1; i <= 100; ++i) {
        jobs.Submit([&sum, i] { sum.fetch_add(i); }, &counter);
    }
    jobs.Wait(counter);
    EXPECT_EQ(sum.load(), 5050);
}

TEST_P(JobSystemTest, ParallelForCoversTheRangeOnce) {
    JobSystem jobs(GetParam());
    std::vector<int> hits(10'000, 0);
    jobs.ParallelFor(static_cast<u32>(hits.size()), 64, [&](u32 begin, u32 end) {
        for (u32 i = begin; i < end; ++i) {
            ++hits[i];
        }
    });
    EXPECT_EQ(std::accumulate(hits.begin(), hits.end(), 0), 10'000);
    EXPECT_TRUE(std::all_of(hits.begin(), hits.end(), [](int h) { return h == 1; }));
}

TEST_P(JobSystemTest, NestedJobsComplete) {
    JobSystem jobs(GetParam());
    std::atomic<int> count{0};
    JobCounter outer;
    for (int i = 0; i < 8; ++i) {
        jobs.Submit(
            [&] {
                JobCounter inner;
                for (int j = 0; j < 8; ++j) {
                    jobs.Submit([&count] { count.fetch_add(1); }, &inner);
                }
                jobs.Wait(inner);
            },
            &outer);
    }
    jobs.Wait(outer);
    EXPECT_EQ(count.load(), 64);
}

TEST_P(JobSystemTest, RunOnEachWorkerReachesEveryWorkerThreadOnce) {
    JobSystem jobs(GetParam());
    for (int round = 0; round < 20; ++round) {
        std::mutex mutex;
        std::vector<u32> indices;
        std::set<std::thread::id> threads;
        jobs.RunOnEachWorker([&](u32 index) {
            std::lock_guard lock(mutex);
            indices.push_back(index);
            threads.insert(std::this_thread::get_id());
        });
        std::sort(indices.begin(), indices.end());
        std::vector<u32> expected(jobs.WorkerCount());
        std::iota(expected.begin(), expected.end(), 0u);
        EXPECT_EQ(indices, expected);
        EXPECT_EQ(threads.size(), jobs.WorkerCount());
        EXPECT_EQ(threads.count(std::this_thread::get_id()), 0u);
        // Ordinary jobs keep working between rounds.
        std::atomic<int> sum{0};
        jobs.ParallelFor(100, 7, [&](u32 begin, u32 end) { sum.fetch_add(static_cast<int>(end - begin)); });
        EXPECT_EQ(sum.load(), 100);
    }
}

INSTANTIATE_TEST_SUITE_P(WorkerCounts, JobSystemTest, ::testing::Values(0u, 1u, 3u));

} // namespace
} // namespace vt
