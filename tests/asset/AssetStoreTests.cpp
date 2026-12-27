#include <gtest/gtest.h>

#include <atomic>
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
    CommandQueue commands;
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

    // Runs frames until the store has no pending work (bounded).
    void PumpUntilIdle(AssetStore<TextAsset>& store) {
        for (int i = 0; i < 1000 && store.HasPendingWork(); ++i) {
            commands.Execute();
            std::this_thread::yield();
        }
        commands.Execute();
    }
};

TEST_F(AssetStoreTest, LoadsAsynchronouslyAndAppliesOnTheMainThread) {
    AssetStore<TextAsset> store(jobs, commands, MakeLoader());
    AssetRef<TextAsset> ref = store.Load("a.txt");
    ASSERT_TRUE(ref);
    // Not ready until the completion command has run, even if the worker already finished.
    EXPECT_EQ(ref.Get() == nullptr, ref.State() == AssetState::Loading);
    PumpUntilIdle(store);
    ASSERT_TRUE(ref.IsReady());
    EXPECT_EQ(ref.Get()->text, "content of a.txt");
}

TEST_F(AssetStoreTest, DeduplicatesByPath) {
    AssetStore<TextAsset> store(jobs, commands, MakeLoader());
    AssetRef<TextAsset> a = store.Load("same");
    AssetRef<TextAsset> b = store.Load("same");
    PumpUntilIdle(store);
    EXPECT_EQ(loads.load(), 1);
    EXPECT_EQ(a.Get(), b.Get());
    EXPECT_EQ(store.Count(), 1u);
}

TEST_F(AssetStoreTest, ReportsFailures) {
    AssetStore<TextAsset> store(jobs, commands, MakeLoader());
    AssetRef<TextAsset> ref = store.Load("missing");
    PumpUntilIdle(store);
    EXPECT_EQ(ref.State(), AssetState::Failed);
    EXPECT_EQ(ref.Error(), "not found");
    EXPECT_EQ(ref.Get(), nullptr);
}

TEST_F(AssetStoreTest, ReleasesUnreferencedAssetsOnlyInGarbageCollection) {
    AssetStore<TextAsset> store(jobs, commands, MakeLoader());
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
    AssetStore<TextAsset> store(jobs, commands, MakeLoader());
    store.Load("dropped-while-loading").Reset();
    store.CollectGarbage(); // must not destroy an entry that a worker is still loading
    PumpUntilIdle(store);
    EXPECT_EQ(store.CollectGarbage(), 1u);
    EXPECT_EQ(store.Count(), 0u);
}

} // namespace
} // namespace vt
