#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/memory/MemoryTracker.h"
#include "module/ModuleHeap.h"
#include "module/ModuleLoader.h"
#include "module/TableAllocator.h"
#include "module/WasmBinary.h"

namespace vt {
namespace {

// ----------------------------------------------------------------------------------------- ModuleHeap

TEST(ModuleHeap, AllocatesAlignedBlocksAcrossSizeClasses) {
    ModuleHeap heap(HeapFor(MemoryTag::Tests));
    for (usize size : {1u, 16u, 17u, 100u, 2048u, 2049u, 70000u}) {
        void* p = heap.Allocate(size);
        ASSERT_NE(p, nullptr) << size;
        EXPECT_EQ(reinterpret_cast<uintptr_t>(p) % 16, 0u) << size;
        EXPECT_GE(heap.UsableSize(p), size);
        EXPECT_TRUE(heap.Owns(p));
        std::memset(p, 0xAB, size);
        heap.Free(p);
    }
    void* aligned = heap.Allocate(24, 256);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(aligned) % 256, 0u);
    void* alignedLarge = heap.Allocate(10000, 4096);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(alignedLarge) % 4096, 0u);
    heap.Free(aligned);
    heap.Free(alignedLarge);
    EXPECT_EQ(heap.Stats().liveAllocations, 0u);
    EXPECT_EQ(heap.Allocate(0), nullptr);
    EXPECT_EQ(heap.Allocate(16, 3), nullptr); // not a power of two
}

TEST(ModuleHeap, ReturnsEmptyPagesAndKeepsOnePerClass) {
    ModuleHeap heap(HeapFor(MemoryTag::Tests));
    std::vector<void*> blocks;
    for (int i = 0; i < 20000; ++i) { // ~5 pages of 64-byte blocks
        blocks.push_back(heap.Allocate(64));
    }
    EXPECT_GE(heap.Stats().smallPages, 5u);
    for (void* p : blocks) {
        heap.Free(p);
    }
    const ModuleHeapStats stats = heap.Stats();
    EXPECT_EQ(stats.liveAllocations, 0u);
    EXPECT_EQ(stats.smallPages, 1u); // one cached page
    EXPECT_EQ(stats.reservedBytes, ModuleHeap::kRegionAlignment);
}

TEST(ModuleHeap, ReallocatePreservesContent) {
    ModuleHeap heap(HeapFor(MemoryTag::Tests));
    auto* p = static_cast<char*>(heap.Allocate(10));
    std::memcpy(p, "verteron", 9);
    p = static_cast<char*>(heap.Reallocate(p, 5000));
    ASSERT_NE(p, nullptr);
    EXPECT_STREQ(p, "verteron");
    p = static_cast<char*>(heap.Reallocate(p, 20));
    EXPECT_STREQ(p, "verteron");
    heap.Free(p);
    EXPECT_EQ(heap.Stats().liveAllocations, 0u);
}

TEST(ModuleHeap, ReleaseAllFreesLeakedMemoryToTheParent) {
    const u64 before = MemoryTracker::Stats(MemoryTag::Tests).currentBytes;
    {
        ModuleHeap heap(HeapFor(MemoryTag::Tests));
        for (int i = 0; i < 1000; ++i) {
            (void)heap.Allocate(static_cast<usize>(16 + (i * 37) % 4000)); // never freed
        }
        EXPECT_GT(MemoryTracker::Stats(MemoryTag::Tests).currentBytes, before);
        heap.ReleaseAll();
        EXPECT_EQ(heap.Stats().reservedBytes, 0u);
        EXPECT_EQ(MemoryTracker::Stats(MemoryTag::Tests).currentBytes, before);
        (void)heap.Allocate(100); // usable again after ReleaseAll; freed by the destructor
    }
    EXPECT_EQ(MemoryTracker::Stats(MemoryTag::Tests).currentBytes, before);
}

TEST(ModuleHeap, ReportsWaste) {
    ModuleHeap heap(HeapFor(MemoryTag::Tests));
    EXPECT_EQ(heap.Stats().Waste(), 0.0);
    void* p = heap.Allocate(16);
    EXPECT_GT(heap.Stats().Waste(), 0.99); // one 16-byte block in a 64 KB page
    heap.Free(p);
}

// ------------------------------------------------------------------------------------- TableAllocator

class FakeTable final : public IFunctionTable {
public:
    u32 Size() const override { return static_cast<u32>(slots.size()); }
    u32 Grow(u32 count) override {
        const u32 first = Size();
        slots.resize(slots.size() + count, 0);
        return first;
    }
    void Clear(u32 first, u32 count) override {
        for (u32 i = first; i < first + count; ++i) {
            slots[i] = 0;
        }
    }
    std::vector<int> slots = std::vector<int>(1, 0); // slot 0 is the null function
};

TEST(TableAllocator, ReusesReleasedRangesSoTheTableStopsGrowing) {
    FakeTable table;
    TableAllocator allocator(table);
    const u32 a = allocator.Allocate(10);
    const u32 b = allocator.Allocate(5);
    EXPECT_EQ(a, 1u);
    EXPECT_EQ(b, 11u);
    table.slots[a] = 42;
    allocator.Release(a, 10);
    EXPECT_EQ(table.slots[a], 0); // references dropped
    EXPECT_EQ(allocator.Allocate(4), 1u);
    EXPECT_EQ(allocator.Allocate(6), 5u);
    EXPECT_EQ(table.Size(), 16u);

    // Hot-reload pattern: the table reaches a plateau.
    for (int i = 0; i < 100; ++i) {
        const u32 slot = allocator.Allocate(7);
        allocator.Release(slot, 7);
    }
    EXPECT_EQ(table.Size(), 23u);
    EXPECT_EQ(allocator.FreeRangeCount(), 1u);
}

TEST(TableAllocator, HonoursAlignmentAndCoalesces) {
    FakeTable table;
    TableAllocator allocator(table);
    const u32 a = allocator.Allocate(3, 2); // aligned to 4
    EXPECT_EQ(a % 4, 0u);
    const u32 b = allocator.Allocate(1);
    EXPECT_EQ(b, 1u); // the alignment padding was kept as a free range
    allocator.Release(a, 3);
    allocator.Release(b, 1);
    EXPECT_EQ(allocator.FreeRangeCount(), 1u);
}

// ---------------------------------------------------------------------------------------- WasmBinary

class WasmBuilder {
public:
    WasmBuilder() { bytes = {0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00}; }
    static void Leb(std::vector<u8>& out, u32 value) {
        do {
            u8 byte = value & 0x7F;
            value >>= 7;
            out.push_back(value != 0 ? (byte | 0x80) : byte);
        } while (value != 0);
    }
    static void Name(std::vector<u8>& out, const std::string& name) {
        Leb(out, static_cast<u32>(name.size()));
        out.insert(out.end(), name.begin(), name.end());
    }
    void Section(u8 id, const std::vector<u8>& payload) {
        bytes.push_back(id);
        Leb(bytes, static_cast<u32>(payload.size()));
        bytes.insert(bytes.end(), payload.begin(), payload.end());
    }
    std::vector<u8> bytes;
};

std::vector<u8> BuildModule(const std::string& forbiddenImport = {}, bool sharedMemory = true) {
    WasmBuilder builder;
    std::vector<u8> dylink;
    WasmBuilder::Name(dylink, "dylink.0");
    std::vector<u8> memInfo;
    for (u32 v : {100u, 3u, 2u, 0u}) {
        WasmBuilder::Leb(memInfo, v);
    }
    dylink.push_back(1);
    WasmBuilder::Leb(dylink, static_cast<u32>(memInfo.size()));
    dylink.insert(dylink.end(), memInfo.begin(), memInfo.end());
    builder.Section(0, dylink);

    std::vector<u8> imports;
    WasmBuilder::Leb(imports, forbiddenImport.empty() ? 3 : 4);
    WasmBuilder::Name(imports, "env");
    WasmBuilder::Name(imports, "memory");
    imports.push_back(2);
    imports.push_back(sharedMemory ? 0x03 : 0x01);
    WasmBuilder::Leb(imports, 1);
    WasmBuilder::Leb(imports, 10);
    WasmBuilder::Name(imports, "env");
    WasmBuilder::Name(imports, "__stack_pointer");
    imports.push_back(3);
    imports.push_back(0x7F); // i32
    imports.push_back(1);    // mutable
    WasmBuilder::Name(imports, "env");
    WasmBuilder::Name(imports, "malloc");
    imports.push_back(0);
    WasmBuilder::Leb(imports, 0);
    if (!forbiddenImport.empty()) {
        WasmBuilder::Name(imports, "env");
        WasmBuilder::Name(imports, forbiddenImport);
        imports.push_back(0);
        WasmBuilder::Leb(imports, 0);
    }
    builder.Section(2, imports);

    std::vector<u8> exports;
    WasmBuilder::Leb(exports, 1);
    WasmBuilder::Name(exports, "vt_module_register");
    exports.push_back(0);
    WasmBuilder::Leb(exports, 0);
    builder.Section(7, exports);
    return builder.bytes;
}

TEST(WasmBinary, ReadsDylinkImportsAndExports) {
    const std::vector<u8> bytes = BuildModule();
    WasmModuleInfo info;
    std::string error;
    ASSERT_TRUE(ParseWasmModuleInfo(bytes, info, error)) << error;
    ASSERT_TRUE(info.hasDylink);
    EXPECT_EQ(info.dylink.memorySize, 100u);
    EXPECT_EQ(info.dylink.memoryAlignment, 3u);
    EXPECT_EQ(info.dylink.tableSize, 2u);
    ASSERT_EQ(info.imports.size(), 3u);
    EXPECT_EQ(info.imports[0].kind, WasmExternalKind::Memory);
    EXPECT_TRUE(info.imports[0].sharedMemory);
    EXPECT_TRUE(info.imports[1].mutableGlobal);
    EXPECT_EQ(info.imports[2].name, "malloc");
    EXPECT_NE(info.FindExport("vt_module_register"), nullptr);
    EXPECT_TRUE(ValidateModuleImports(info, true, error)) << error;
}

TEST(WasmBinary, RejectsTruncatedAndForeignInput) {
    std::vector<u8> bytes = BuildModule();
    WasmModuleInfo info;
    std::string error;
    for (usize cut : {usize{4}, usize{9}, bytes.size() / 2, bytes.size() - 1}) {
        EXPECT_FALSE(ParseWasmModuleInfo(std::span(bytes.data(), cut), info, error)) << cut;
    }
    const std::string text = "<html>not wasm</html>";
    EXPECT_FALSE(ParseWasmModuleInfo(std::span(reinterpret_cast<const u8*>(text.data()), text.size()), info, error));
}

TEST(ModuleValidation, RejectsImportsOutsideTheAllowlist) {
    WasmModuleInfo info;
    std::string error;
    ASSERT_TRUE(ParseWasmModuleInfo(BuildModule("emscripten_run_script"), info, error));
    EXPECT_FALSE(ValidateModuleImports(info, true, error));
    EXPECT_NE(error.find("emscripten_run_script"), std::string::npos) << error;

    ASSERT_TRUE(ParseWasmModuleInfo(BuildModule({}, false), info, error));
    EXPECT_FALSE(ValidateModuleImports(info, true, error));
    EXPECT_NE(error.find("shared"), std::string::npos) << error;
}

} // namespace
} // namespace vt
