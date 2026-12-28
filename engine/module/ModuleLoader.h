#pragma once

// Loads relocatable WebAssembly user modules into the running engine and unloads them completely
// (Architecture 11.4). Emscripten's dlclose never frees a module's memory; this loader owns the whole
// life cycle instead:
//   Load:   validate imports (allowlist) -> module heap (static data + stack + every malloc/new) ->
//           function-table slot range -> instantiate (JS) -> data relocations -> static constructors
//           -> the same instance on every job-system worker (WebAssembly tables and globals are per thread:
//           same memory and table bases, own shadow stack; data and constructors are not run again)
//   Unload: vt_module_shutdown -> static destructors (__cxa_atexit, reverse order) -> drop the instance
//           and null its table slots on every thread -> release the table range for reuse -> release the
//           module heap
//
// BeginLoad/Poll compile in the background (WebAssembly.compile) so that a large module never blocks the
// browser's main thread; Load compiles synchronously. Loading and unloading must happen while no job runs
// module code (the editor does it at a frame boundary).

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/jobs/JobSystem.h"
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

enum class ModuleState : u8 {
    Compiling, // BeginLoad: compiling in the background; Poll again later
    Ready,     // instantiated on every thread, data relocated, static constructors run
    Failed,    // the load failed; the handle is no longer valid
};

struct ModuleCallResult {
    bool ok = false;
    i32 value = 0;
    std::string error; // trap or exception message when !ok
};

class ModuleLoader final : public IMemoryStatsSource {
public:
    static constexpr u32 kStackSize = 64 * 1024;

    // `jobs` (optional, must outlive the loader): every module is also instantiated on its workers, so that
    // module functions can run in jobs (ScriptHost parallel queries).
    explicit ModuleLoader(IAllocator& parent = HeapFor(MemoryTag::UserModule), JobSystem* jobs = nullptr);
    ~ModuleLoader(); // unloads every module
    VT_NON_MOVABLE(ModuleLoader);

    static bool IsSupported(); // false on native builds (no WebAssembly runtime)

    // Validates, compiles and instantiates at once (blocks while the module compiles).
    ModuleHandle Load(std::span<const u8> wasm, std::string_view name, std::string& error);
    // Validates now and compiles in the background; Poll instantiates the module when it is compiled.
    ModuleHandle BeginLoad(std::span<const u8> wasm, std::string_view name, std::string& error);
    ModuleState Poll(ModuleHandle module, std::string& error);
    // BeginLoad compiles synchronously, so the next Poll completes (tests: the JS event loop never runs
    // while a test body does).
    void SetSynchronousCompile(bool synchronous) { m_synchronousCompile = synchronous; }

    // Calls vt_module_register. A trap inside the module is reported, not propagated.
    // `host` (and the context it points to) must stay valid until the module is unloaded: the module keeps
    // the pointer and uses it up to and including its shutdown call.
    ModuleCallResult Register(ModuleHandle module, const VtModuleHost& host);
    // Unloads a loaded module, or cancels one that is still compiling.
    void Unload(ModuleHandle module);
    // Resets the module's stack pointers on every thread: a trap unwinds the module's frames without
    // restoring them. Call when no module code runs (after a trapped call returned).
    void ResetStacks(ModuleHandle module);

    bool IsLoaded(ModuleHandle module) const {
        const Record* record = m_modules.Get(module);
        return record != nullptr && record->state == ModuleState::Ready;
    }
    // Threads the module is instantiated on (the main thread + every worker).
    u32 ThreadCount() const { return 1 + (m_jobs != nullptr ? m_jobs->WorkerCount() : 0); }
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
        ModuleState state = ModuleState::Compiling;
        std::vector<u8> bytes;          // BeginLoad: kept until the module is instantiated on every thread
        std::vector<u32> stackTops;     // [0] main thread, [1 + i] worker i
        usize baselineAllocations = 0; // static data + stacks
        usize baselineBytes = 0;
        std::vector<std::pair<u32, u32>> atExit; // (function table index, argument)
        WasmModuleInfo info;
    };

    // Calls a module function `void f(u32, u32)` by its function-table index (a function pointer value of the
    // module). A trap inside is caught and returned as an error instead of unwinding through the engine.
    static bool CallFunction(u32 function, u32 first, u32 second, std::string& error);

    // Called by the module runtime (JS imports); not part of the public API.
    static void RecordAtExit(Record* record, u32 function, u32 argument);

    // Ends the module call that is running on this thread with an error carrying `message`: the trap reaches
    // the CallFunction that started the call. Only for engine functions the module called (the host table);
    // they must not hold objects with destructors when they call this.
    [[noreturn]] static void AbortModuleCall(const char* message);

private:
    // Validates the module and creates its record (state Compiling).
    ModuleHandle CreateRecord(std::span<const u8> wasm, std::string_view name, std::string& error);
    // Instantiates a compiled (compiled = true) or not yet compiled module on every thread and runs its data
    // relocations and constructors. On failure the record is gone and `error` says why.
    bool Instantiate(ModuleHandle handle, std::span<const u8> wasm, bool compiled, std::string& error);

    // The function table is process-wide, so its slot bookkeeping is shared by every loader instance.
    TableAllocator& m_tableAllocator;
    IAllocator& m_parent;
    JobSystem* m_jobs;
    HandlePool<Record, ModuleTag> m_modules;
    u32 m_nextId = 1;
    bool m_synchronousCompile = false;
};

} // namespace vt
