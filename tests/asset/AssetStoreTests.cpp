#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

#include "asset/AssetStore.h"

namespace vt {
namespace {

struct TextAsset {
    std::string text;
};

class AssetStoreTest : public ::testing::Test {
protected:
    JobSystem jobs{2};
    std::atomic<int> loads{0};

    AssetStore<TextAsset>::Loader MakeLoader() {
        return [this](const std::string& path, std::string& error) -> std::optional<TextAsset> {
            ++loads;
            if (path == "missing") {
                error = "not found";
                return std::nullopt;
            }
            return TextAsset{"content of " + path};
        };
    }

    // Runs "frames" until the store has no pending work. Bounded by time, not iterations: worker threads
    // (WebAssembly pthreads on CI runners in particular) may take a while to pick up the first job.
    static void PumpUntilIdle(AssetStore<TextAsset>& store) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (store.HasPendingWork() && std::chrono::steady_clock::now() < deadline) {
            store.ProcessCompletions();
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
        store.ProcessCompletions();
        ASSERT_FALSE(store.HasPendingWork()) << "loads did not finish in time";
    }
};

TEST_F(AssetStoreTest, LoadsAsynchronouslyAndAppliesOnTheMainThread) {
    AssetStore<TextAsset> store(jobs, MakeLoader());
    AssetRef<TextAsset> ref = store.Load("a.txt");
    ASSERT_TRUE(ref);
    // Not ready until the completion command has run, even if the worker already finished.
    EXPECT_EQ(ref.Get() == nullptr, ref.State() == AssetState::Loading);
    PumpUntilIdle(store);
    ASSERT_TRUE(ref.IsReady());
    EXPECT_EQ(ref.Get()->text, "content of a.txt");
}

TEST_F(AssetStoreTest, DeduplicatesByPath) {
    AssetStore<TextAsset> store(jobs, MakeLoader());
    AssetRef<TextAsset> a = store.Load("same");
    AssetRef<TextAsset> b = store.Load("same");
    PumpUntilIdle(store);
    EXPECT_EQ(loads.load(), 1);
    EXPECT_EQ(a.Get(), b.Get());
    EXPECT_EQ(store.Count(), 1u);
}

TEST_F(AssetStoreTest, ReportsFailures) {
    AssetStore<TextAsset> store(jobs, MakeLoader());
    AssetRef<TextAsset> ref = store.Load("missing");
    PumpUntilIdle(store);
    EXPECT_EQ(ref.State(), AssetState::Failed);
    EXPECT_EQ(ref.Error(), "not found");
    EXPECT_EQ(ref.Get(), nullptr);
}

TEST_F(AssetStoreTest, ReleasesUnreferencedAssetsOnlyInGarbageCollection) {
    AssetStore<TextAsset> store(jobs, MakeLoader());
    {
        AssetRef<TextAsset> ref = store.Load("temp");
        AssetRef<TextAsset> copy = ref;
        PumpUntilIdle(store);
    }
    EXPECT_EQ(store.Count(), 1u); // still there until the end-of-frame collection
    EXPECT_EQ(store.CollectGarbage(), 1u);
    EXPECT_EQ(store.Count(), 0u);

    AssetRef<TextAsset> again = store.Load("temp"); // a fresh load after release
    PumpUntilIdle(store);
    EXPECT_EQ(loads.load(), 2);
    EXPECT_TRUE(again.IsReady());
}

TEST_F(AssetStoreTest, KeepsLoadingAssetsDuringCollection) {
    AssetStore<TextAsset> store(jobs, MakeLoader());
    store.Load("dropped-while-loading").Reset();
    store.CollectGarbage(); // must not destroy an entry that a worker is still loading
    PumpUntilIdle(store);
    EXPECT_EQ(store.CollectGarbage(), 1u);
    EXPECT_EQ(store.Count(), 0u);
}

TEST_F(AssetStoreTest, ReloadSwapsTheValueAndKeepsTheOldOneOnFailure) {
    std::atomic<int> version{1};
    std::atomic<bool> broken{false};
    AssetStore<TextAsset> store(jobs, [&](const std::string& path, std::string& error) -> std::optional<TextAsset> {
        if (broken) {
            error = "syntax error";
            return std::nullopt;
        }
        return TextAsset{path + " v" + std::to_string(version.load())};
    });
    AssetRef<TextAsset> ref = store.Load("shader.wgsl");
    PumpUntilIdle(store);
    ASSERT_TRUE(ref.IsReady());
    EXPECT_EQ(ref.Get()->text, "shader.wgsl v1");
    EXPECT_EQ(ref.Revision(), 1u);

    version = 2;
    ASSERT_TRUE(store.Reload("shader.wgsl"));
    EXPECT_TRUE(ref.IsReady()); // the old value stays usable while reloading
    PumpUntilIdle(store);
    EXPECT_EQ(ref.Get()->text, "shader.wgsl v2");
    EXPECT_EQ(ref.Revision(), 2u);

    broken = true;
    store.Reload("shader.wgsl");
    PumpUntilIdle(store);
    EXPECT_TRUE(ref.IsReady());
    EXPECT_EQ(ref.Get()->text, "shader.wgsl v2"); // failed reload: previous value kept
    EXPECT_EQ(ref.Error(), "syntax error");
    EXPECT_EQ(ref.Revision(), 2u);

    EXPECT_FALSE(store.Reload("not-loaded"));
}

TEST_F(AssetStoreTest, DestroyingTheStoreDropsUnappliedResults) {
    {
        AssetStore<TextAsset> store(jobs, MakeLoader());
        store.Load("never-applied").Reset();
        // No ProcessCompletions(): the destructor must wait for the worker and free its result.
    }
    SUCCEED(); // reaching this line means the destructor neither aborted nor deadlocked
}

} // namespace
} // namespace vt
