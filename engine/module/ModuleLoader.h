#pragma once

// Loads relocatable WebAssembly user modules into the running engine and unloads them completely
// (Architecture 11.4). Emscripten's dlclose never frees a module's memory; this loader owns the whole
// life cycle instead:
//   Load:   validate imports (allowlist) -> module heap (static data + stack + every malloc/new) ->
//           function-table slot range -> instantiate (JS) -> data relocations -> static constructors
//   Unload: vt_module_shutdown -> static destructors (__cxa_atexit, reverse order) -> drop the instance
//           and null its table slots -> release the table range for reuse -> release the module heap
//
// Prototype scope (M1): modules run on the main thread only. Per-thread instantiation (WebAssembly
// tables are per thread) and asynchronous compilation follow with the hot-reload work in M5.

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/memory/Allocator.h"
#include "core/memory/Handle.h"
#include "core/memory/MemoryStats.h"
#include "module/ModuleAbi.h"
#include "module/ModuleHeap.h"
#include "module/TableAllocator.h"
#include "module/WasmBinary.h"

namespace vt {

struct ModuleTag;
using ModuleHandle = Handle<ModuleTag>;

// Checks every import of a module against the loader's allowlist (memory, table, the base/stack
// globals and a fixed set of C/C++ runtime functions). Anything else - including GOT imports, which
// would let a module reach arbitrary engine symbols - is rejected with a message listing the names.
bool ValidateModuleImports(const WasmModuleInfo& info, bool sharedMemory, std::string& error);

struct ModuleCallResult {
    bool ok = false;
    i32 value = 0;
    std::string error; // trap or exception message when !ok
};

class ModuleLoader final : public IMemoryStatsSource {
public:
    static constexpr u32 kStackSize = 64 * 1024;

    explicit ModuleLoader(IAllocator& parent = HeapFor(MemoryTag::UserModule));
    ~ModuleLoader(); // unloads every module
    VT_NON_MOVABLE(ModuleLoader);

    static bool IsSupported(); // false on native builds (no WebAssembly runtime)

    ModuleHandle Load(std::span<const u8> wasm, std::string_view name, std::string& error);
    // Calls vt_module_register. A trap inside the module is reported, not propagated.
    // `host` (and the context it points to) must stay valid until the module is unloaded: the module keeps
    // the pointer and uses it up to and including its shutdown call.
    ModuleCallResult Register(ModuleHandle module, const VtModuleHost& host);
    void Unload(ModuleHandle module);

    bool IsLoaded(ModuleHandle module) const { return m_modules.IsValid(module); }
    usize LoadedCount() const { return m_modules.Size(); }
    ModuleHeapStats HeapStats(ModuleHandle module) const;
    u32 FunctionTableSize() const;

    // One entry per loaded module: "Module <name>" (module heap reservation vs live allocations).
    void CollectMemoryStats(std::vector<AllocatorStats>& out) const override;

    // Bookkeeping of one loaded module (public only for the JS runtime glue).
    struct Record {
        u32 id = 0;
        std::string name;
        std::unique_ptr<ModuleHeap> heap;
        u32 memoryBase = 0;
        u32 tableBase = 0;
        u32 tableCount = 0;
        usize baselineAllocations = 0; // static data + stack
        usize baselineBytes = 0;
        std::vector<std::pair<u32, u32>> atExit; // (function table index, argument)
        WasmModuleInfo info;
    };

    // Calls a module function `void f(u32, u32)` by its function-table index (a function pointer value of the
    // module). A trap inside is caught and returned as an error instead of unwinding through the engine.
    static bool CallFunction(u32 function, u32 first, u32 second, std::string& error);

    // Called by the module runtime (JS imports); not part of the public API.
    static void RecordAtExit(Record* record, u32 function, u32 argument);

private:
    // The function table is process-wide, so its slot bookkeeping is shared by every loader instance.
    TableAllocator& m_tableAllocator;
    IAllocator& m_parent;
    HandlePool<Record, ModuleTag> m_modules;
    u32 m_nextId = 1;
};

} // namespace vt
