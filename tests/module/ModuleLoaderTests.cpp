#include <gtest/gtest.h>

#include <span>
#include <string>
#include <vector>

#include "core/memory/MemoryTracker.h"
#include "module/ModuleLoader.h"

#if VT_TEST_MODULE_FIXTURES
extern const unsigned char k_good_module_wasm[];
extern const std::size_t k_good_module_wasm_size;
extern const unsigned char k_trapping_module_wasm[];
extern const std::size_t k_trapping_module_wasm_size;
extern const unsigned char k_forbidden_module_wasm[];
extern const std::size_t k_forbidden_module_wasm_size;
#endif

namespace vt {
namespace {

TEST(ModuleLoader, NativeBuildRefusesGracefully) {
    if (ModuleLoader::IsSupported()) {
        GTEST_SKIP() << "WebAssembly build";
    }
    ModuleLoader loader(HeapFor(MemoryTag::Tests));
    const std::vector<u8> notWasm = {1, 2, 3};
    std::string error;
    EXPECT_FALSE(loader.Load(notWasm, "x", error));
    EXPECT_FALSE(error.empty());
}

#if VT_TEST_MODULE_FIXTURES

std::span<const u8> GoodModule() {
    return {k_good_module_wasm, k_good_module_wasm_size};
}

struct HostLog {
    std::vector<std::string> messages;
    static void Log(void* context, int32_t, const char* message) {
        static_cast<HostLog*>(context)->messages.emplace_back(message);
    }
    VtModuleHost Host() {
        VtModuleHost host{};
        host.abiVersion = VT_MODULE_ABI_VERSION;
        host.context = this;
        host.log = &HostLog::Log;
        return host;
    }
};

TEST(ModuleLoader, LoadsRelocatesRunsAndUnloadsAModule) {
    const u64 before = MemoryTracker::Stats(MemoryTag::Tests).currentBytes;
    HostLog log;
    {
        ModuleLoader loader(HeapFor(MemoryTag::Tests));
        std::string error;
        const ModuleHandle module = loader.Load(GoodModule(), "good", error);
        ASSERT_TRUE(module) << error;

        const VtModuleHost host = log.Host();
        const ModuleCallResult result = loader.Register(module, host);
        ASSERT_TRUE(result.ok) << result.error;
        EXPECT_EQ(result.value, 5141); // relocations, constructors, heap and stack all worked
        EXPECT_EQ(loader.HeapStats(module).liveAllocations, 3u); // data + stack + the leaked node

        loader.Unload(module);
        EXPECT_FALSE(loader.IsLoaded(module));
        ASSERT_EQ(log.messages.size(), 3u);
        EXPECT_EQ(log.messages[0], "registered");
        EXPECT_EQ(log.messages[1], "shutdown");
        EXPECT_EQ(log.messages[2], "static destructor");
    }
    // Everything the module held - including the node it leaked - went back to the parent allocator.
    EXPECT_EQ(MemoryTracker::Stats(MemoryTag::Tests).currentBytes, before);
}

TEST(ModuleLoader, RepeatedReloadsReachAPlateau) {
    ModuleLoader loader(HeapFor(MemoryTag::Tests));
    HostLog log;
    const VtModuleHost host = log.Host();
    u32 tableSizeAfterFirst = 0;
    u64 bytesAfterFirst = 0;
    for (int cycle = 0; cycle < 200; ++cycle) {
        std::string error;
        const ModuleHandle module = loader.Load(GoodModule(), "good", error);
        ASSERT_TRUE(module) << error;
        ASSERT_EQ(loader.Register(module, host).value, 5141);
        loader.Unload(module);
        if (cycle == 0) {
            tableSizeAfterFirst = loader.FunctionTableSize();
            bytesAfterFirst = MemoryTracker::Stats(MemoryTag::Tests).currentBytes;
        }
    }
    EXPECT_EQ(loader.FunctionTableSize(), tableSizeAfterFirst); // table slots are reused
    EXPECT_EQ(MemoryTracker::Stats(MemoryTag::Tests).currentBytes, bytesAfterFirst);
    EXPECT_EQ(loader.LoadedCount(), 0u);
}

TEST(ModuleLoader, LoaderInstancesShareTableSlots) {
    u32 sizeAfterFirst = 0;
    for (int i = 0; i < 5; ++i) {
        ModuleLoader loader(HeapFor(MemoryTag::Tests));
        std::string error;
        const ModuleHandle module = loader.Load(GoodModule(), "good", error);
        ASSERT_TRUE(module) << error;
        loader.Unload(module);
        if (i == 0) {
            sizeAfterFirst = loader.FunctionTableSize();
        }
        EXPECT_EQ(loader.FunctionTableSize(), sizeAfterFirst);
    }
}

TEST(ModuleLoader, TwoModulesAreIsolated) {
    // The hosts must outlive the modules (a module's shutdown logs through its host), so they are declared
    // before the loader, whose destructor unloads what is still loaded.
    HostLog logA;
    HostLog logB;
    const VtModuleHost hostA = logA.Host();
    const VtModuleHost hostB = logB.Host();
    ModuleLoader loader(HeapFor(MemoryTag::Tests));
    std::string error;
    const ModuleHandle a = loader.Load(GoodModule(), "a", error);
    const ModuleHandle b = loader.Load(GoodModule(), "b", error);
    ASSERT_TRUE(a && b) << error;
    EXPECT_EQ(loader.Register(a, hostA).value, 5141);
    EXPECT_EQ(loader.Register(b, hostB).value, 5141);
    loader.Unload(a);
    EXPECT_EQ(logA.messages.size(), 3u);
    EXPECT_EQ(logB.messages.size(), 1u); // b is untouched and still loaded
    EXPECT_TRUE(loader.IsLoaded(b));
    loader.Unload(b);
    EXPECT_EQ(logB.messages.size(), 3u);
}

TEST(ModuleLoader, ReportsATrapInsteadOfCrashing) {
    ModuleLoader loader(HeapFor(MemoryTag::Tests));
    std::string error;
    const ModuleHandle module =
        loader.Load({k_trapping_module_wasm, k_trapping_module_wasm_size}, "trapping", error);
    ASSERT_TRUE(module) << error;
    HostLog log;
    const VtModuleHost host = log.Host();
    const ModuleCallResult result = loader.Register(module, host);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("unreachable"), std::string::npos) << result.error;
    loader.Unload(module);
}

TEST(ModuleLoader, RefusesForbiddenImports) {
    ModuleLoader loader(HeapFor(MemoryTag::Tests));
    std::string error;
    const ModuleHandle module =
        loader.Load({k_forbidden_module_wasm, k_forbidden_module_wasm_size}, "forbidden", error);
    EXPECT_FALSE(module);
    EXPECT_NE(error.find("engine_internal_function"), std::string::npos) << error;
    EXPECT_EQ(loader.LoadedCount(), 0u);
}

#endif // VT_TEST_MODULE_FIXTURES

} // namespace
} // namespace vt
