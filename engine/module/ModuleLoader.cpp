#include "module/ModuleLoader.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>

#include "core/Assert.h"
#include "core/Log.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#include <emscripten/em_js.h>

// The runtime helpers the EM_JS glue below calls (linked into the JS library, not exported on Module).
// The calls into a module restore the engine's stack pointer when they catch a trap: the exception may
// have unwound engine frames too (a host function that ended the call, ModuleLoader::AbortModuleCall).
EM_JS_DEPS(vt_module_loader, "$UTF8ToString,$stringToUTF8,$stackSave,$stackRestore");
#endif

namespace vt {

namespace {

// C/C++ runtime functions a module may import (sdk/module-imports.txt, generated into a list of string
// literals at configure time); the JS glue provides each of them.
constexpr std::string_view kAllowedFunctions[] = {
#include "module/AllowedImports.inc"
};

constexpr std::array<std::string_view, 5> kAllowedGlobals = {
    "__memory_base", "__table_base", "__stack_pointer", "__memory_base32", "__table_base32",
};

constexpr usize kErrorCapacity = 512;

} // namespace

bool ValidateModuleImports(const WasmModuleInfo& info, bool sharedMemory, std::string& error) {
    if (!info.hasDylink) {
        error = "not a relocatable module (no dylink.0 section); build it as a side module";
        return false;
    }
    std::string rejected;
    auto reject = [&rejected](const WasmImport& item, std::string_view why) {
        if (!rejected.empty()) {
            rejected += ", ";
        }
        rejected += item.module + "." + item.name + " (" + std::string(why) + ")";
    };
    for (const WasmImport& item : info.imports) {
        if (item.module != "env") {
            reject(item, "only 'env' imports are allowed");
            continue;
        }
        switch (item.kind) {
        case WasmExternalKind::Memory:
            if (item.name != "memory") {
                reject(item, "unknown memory");
            } else if (item.sharedMemory != sharedMemory) {
                reject(item, sharedMemory ? "memory must be shared (build with -matomics -mbulk-memory)"
                                          : "memory must not be shared");
            }
            break;
        case WasmExternalKind::Table:
            if (item.name != "__indirect_function_table") {
                reject(item, "unknown table");
            }
            break;
        case WasmExternalKind::Global:
            if (std::find(kAllowedGlobals.begin(), kAllowedGlobals.end(), item.name) == kAllowedGlobals.end()) {
                reject(item, "global not allowed");
            }
            break;
        case WasmExternalKind::Function:
            if (std::find(std::begin(kAllowedFunctions), std::end(kAllowedFunctions), item.name) == std::end(kAllowedFunctions)) {
                reject(item, "function not allowed; use the engine API");
            }
            break;
        default:
            reject(item, "import kind not allowed");
            break;
        }
    }
    if (info.FindExport("vt_module_register") == nullptr) {
        error = "the module does not export vt_module_register";
        return false;
    }
    if (!rejected.empty()) {
        error = "rejected imports: " + rejected;
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------
// Runtime glue
// ---------------------------------------------------------------------------------------------------

#if VT_PLATFORM_WEB

extern "C" {

EMSCRIPTEN_KEEPALIVE void* vt_module_heap_alloc(ModuleHeap* heap, u32 size, u32 alignment) {
    return heap->Allocate(size, std::max<u32>(alignment, 16));
}
EMSCRIPTEN_KEEPALIVE void vt_module_heap_free(ModuleHeap* heap, void* pointer) {
    heap->Free(pointer);
}
EMSCRIPTEN_KEEPALIVE void* vt_module_heap_realloc(ModuleHeap* heap, void* pointer, u32 size) {
    return heap->Reallocate(pointer, size);
}
EMSCRIPTEN_KEEPALIVE void vt_module_record_atexit(ModuleLoader::Record* record, u32 function, u32 argument) {
    ModuleLoader::RecordAtExit(record, function, argument);
}

} // extern "C"

// Compiles a module: in the background (WebAssembly.compile; the result is picked up by
// vt_js_module_compile_state) or at once. Main thread only.
EM_JS(void, vt_js_module_compile, (const u8* bytes, u32 length, u32 moduleId, int synchronous), {
    if (!Module.vtCompiling) Module.vtCompiling = new Map();
    const entry = {state: 0, module: null, error: ""};
    Module.vtCompiling.set(moduleId, entry);
    const copy = HEAPU8.slice(bytes, bytes + length);
    const fail = (e) => { entry.state = 2; entry.error = String(e && e.message ? e.message : e); };
    if (synchronous) {
        try {
            entry.module = new WebAssembly.Module(copy);
            entry.state = 1;
        } catch (e) {
            fail(e);
        }
        return;
    }
    WebAssembly.compile(copy).then((module) => {
        entry.module = module;
        entry.state = 1;
    }, fail);
});

// 0 = compiling, 1 = compiled, 2 = failed (message in `error`), 3 = unknown module.
EM_JS(int, vt_js_module_compile_state, (u32 moduleId, char* error, u32 errorCapacity), {
    const entry = Module.vtCompiling && Module.vtCompiling.get(moduleId);
    if (!entry) return 3;
    if (entry.state === 2) stringToUTF8(entry.error, error, errorCapacity);
    return entry.state;
});

// Instantiates the module on the calling thread and keeps the instance (with its stack pointer global) in a
// per-thread JS map keyed by module id. length == 0: use the module vt_js_module_compile compiled (main
// thread). The table is grown to tableEnd first: each thread has its own table, and a worker's has not
// grown with the main thread's.
EM_JS(int, vt_js_module_instantiate,
      (const u8* bytes, u32 length, u32 moduleId, u32 memoryBase, u32 tableBase, u32 tableEnd, u32 stackTop,
       void* heap, void* record, char* error, u32 errorCapacity),
      {
          try {
              const heapPtr = heap;
              const alloc = (size, alignment) => _vt_module_heap_alloc(heapPtr, size, alignment);
              const allocOrThrow = (size, alignment) => {
                  const p = alloc(size, alignment);
                  if (!p) throw new Error('user module: out of memory (' + size + ' bytes)');
                  return p;
              };
              const free = (p) => _vt_module_heap_free(heapPtr, p);
              const trap = (what) => () => { throw new Error('user module called ' + what); };
              const i32 = (value, mutable) => new WebAssembly.Global({value: 'i32', mutable: mutable}, value);
              const env = {
                  memory: wasmMemory,
                  __indirect_function_table: wasmTable,
                  __memory_base: i32(memoryBase, false),
                  __table_base: i32(tableBase, false),
                  __stack_pointer: i32(stackTop, true),
                  malloc: (size) => alloc(size, 16),
                  free: free,
                  calloc: (count, size) => {
                      const total = count * size;
                      const p = alloc(total, 16);
                      if (p) HEAPU8.fill(0, p, p + total);
                      return p;
                  },
                  realloc: (p, size) => _vt_module_heap_realloc(heapPtr, p, size),
                  aligned_alloc: (alignment, size) => alloc(size, alignment),
                  posix_memalign: (out, alignment, size) => {
                      const p = alloc(size, alignment);
                      if (!p) return 48; // ENOMEM
                      HEAPU32[out >> 2] = p;
                      return 0;
                  },
                  _Znwm: (size) => allocOrThrow(size, 16),
                  _Znam: (size) => allocOrThrow(size, 16),
                  _ZnwmSt11align_val_t: (size, alignment) => allocOrThrow(size, alignment),
                  _ZnamSt11align_val_t: (size, alignment) => allocOrThrow(size, alignment),
                  _ZdlPv: free, _ZdlPvm: free, _ZdaPv: free, _ZdaPvm: free,
                  _ZdlPvSt11align_val_t: free, _ZdlPvmSt11align_val_t: free,
                  _ZdaPvSt11align_val_t: free, _ZdaPvmSt11align_val_t: free,
                  __cxa_atexit: (fn, arg, dso) => { _vt_module_record_atexit(record, fn, arg); return 0; },
                  atexit: (fn) => { _vt_module_record_atexit(record, fn, 0); return 0; },
                  __cxa_pure_virtual: trap('a pure virtual function'),
                  abort: trap('abort()'),
                  __assert_fail: (expr, file, line, fn) => {
                      throw new Error('user module assertion failed: ' + UTF8ToString(expr) + ' at ' +
                                      UTF8ToString(file) + ':' + line);
                  },
                  memcpy: (d, s, n) => { HEAPU8.copyWithin(d, s, s + n); return d; },
                  memmove: (d, s, n) => { HEAPU8.copyWithin(d, s, s + n); return d; },
                  memset: (d, v, n) => { HEAPU8.fill(v, d, d + n); return d; },
                  memcmp: (a, b, n) => {
                      for (let i = 0; i < n; ++i) {
                          const diff = HEAPU8[a + i] - HEAPU8[b + i];
                          if (diff) return diff;
                      }
                      return 0;
                  },
                  strlen: (p) => { let n = 0; while (HEAPU8[p + n]) ++n; return n; },
              };
              // libc++'s abort with a message, in both ABI namespaces (std::__1, std::__2).
              const verboseAbort = (format) => { throw new Error('user module aborted: ' + UTF8ToString(format)); };
              env._ZNSt3__122__libcpp_verbose_abortEPKcz = verboseAbort;
              env._ZNSt3__222__libcpp_verbose_abortEPKcz = verboseAbort;
              // Math: the f32 versions return doubles that the module rounds to f32.
              const unary = ['sin', 'cos', 'tan', 'asin', 'acos', 'atan', 'sinh', 'cosh', 'tanh', 'exp', 'log',
                             'log2', 'log10', 'cbrt'];
              for (const name of unary) { env[name] = Math[name]; env[name + 'f'] = Math[name]; }
              const binary = {atan2: Math.atan2, pow: Math.pow, hypot: Math.hypot, fmod: (a, b) => a % b};
              for (const name in binary) { env[name] = binary[name]; env[name + 'f'] = binary[name]; }
              const exp2 = (x) => Math.pow(2, x);
              const round = (x) => (x < 0 ? -Math.round(-x) : Math.round(x)); // halfway away from zero
              env.exp2 = exp2; env.exp2f = exp2; env.round = round; env.roundf = round;
              env.lround = round; env.lroundf = round;
              let module;
              if (length === 0) {
                  const compiled = Module.vtCompiling && Module.vtCompiling.get(moduleId);
                  if (!compiled || !compiled.module) throw new Error('the module is not compiled');
                  module = compiled.module;
              } else {
                  module = new WebAssembly.Module(HEAPU8.slice(bytes, bytes + length));
              }
              if (wasmTable.length < tableEnd) wasmTable.grow(tableEnd - wasmTable.length);
              const instance = new WebAssembly.Instance(module, {env: env});
              if (!Module.vtModules) Module.vtModules = new Map();
              Module.vtModules.set(moduleId, {instance: instance, stack: env.__stack_pointer, stackTop: stackTop});
              return 1;
          } catch (e) {
              stringToUTF8(String(e && e.message ? e.message : e), error, errorCapacity);
              return 0;
          }
      });

// Calls an export by name. Returns 1 on success, 0 on a trap/exception, 2 if the export is missing.
EM_JS(int, vt_js_module_call,
      (u32 moduleId, const char* exportName, u32 argument, int* result, char* error, u32 errorCapacity), {
          const entry = Module.vtModules && Module.vtModules.get(moduleId);
          const fn = entry && entry.instance.exports[UTF8ToString(exportName)];
          if (typeof fn !== 'function') return 2;
          const sp = stackSave();
          try {
              const value = fn(argument);
              HEAP32[result >> 2] = (value === undefined) ? 0 : value;
              return 1;
          } catch (e) {
              stackRestore(sp);
              stringToUTF8(String(e && e.message ? e.message : e), error, errorCapacity);
              return 0;
          }
      });

// Calls a function-table entry with one pointer argument (static destructors).
EM_JS(int, vt_js_call_table_entry, (u32 index, u32 argument, char* error, u32 errorCapacity), {
    const sp = stackSave();
    try {
        wasmTable.get(index)(argument);
        return 1;
    } catch (e) {
        stackRestore(sp);
        stringToUTF8(String(e && e.message ? e.message : e), error, errorCapacity);
        return 0;
    }
});

// Calls a function-table entry with two pointer arguments (user systems).
EM_JS(int, vt_js_call_table_entry2, (u32 index, u32 first, u32 second, char* error, u32 errorCapacity), {
    const sp = stackSave();
    try {
        wasmTable.get(index)(first, second);
        return 1;
    } catch (e) {
        stackRestore(sp);
        stringToUTF8(String(e && e.message ? e.message : e), error, errorCapacity);
        return 0;
    }
});

// Drops this thread's instance (and, on the main thread, a compiled or compiling module).
EM_JS(void, vt_js_module_release, (u32 moduleId), {
    if (Module.vtModules) Module.vtModules.delete(moduleId);
    if (Module.vtCompiling) Module.vtCompiling.delete(moduleId);
});

EM_JS(void, vt_js_module_reset_stack, (u32 moduleId), {
    const entry = Module.vtModules && Module.vtModules.get(moduleId);
    if (entry) entry.stack.value = entry.stackTop;
});

// Throws into the module call running on this thread (see ModuleLoader::AbortModuleCall).
EM_JS(void, vt_js_abort_module_call, (const char* message), {
    throw new Error(UTF8ToString(message));
});

EM_JS(u32, vt_js_table_size, (), { return wasmTable.length; });
EM_JS(u32, vt_js_table_grow, (u32 count), { return wasmTable.grow(count); });
// A worker's table may be shorter than the range (its instantiation failed before growing it).
EM_JS(void, vt_js_table_clear, (u32 first, u32 count), {
    const end = Math.min(first + count, wasmTable.length);
    for (let i = first; i < end; ++i) wasmTable.set(i, null);
});

namespace {

class WasmFunctionTable final : public IFunctionTable {
public:
    u32 Size() const override { return vt_js_table_size(); }
    u32 Grow(u32 count) override { return vt_js_table_grow(count); }
    void Clear(u32 first, u32 count) override { vt_js_table_clear(first, count); }
};

TableAllocator& SharedTableAllocator() {
    static WasmFunctionTable table;
    static TableAllocator allocator(table);
    return allocator;
}

constexpr bool kSharedMemory =
#if defined(__EMSCRIPTEN_PTHREADS__)
    true;
#else
    false;
#endif

} // namespace

#else // native: no WebAssembly runtime

namespace {

class NullFunctionTable final : public IFunctionTable {
public:
    u32 Size() const override { return 0; }
    u32 Grow(u32) override { return 0; }
    void Clear(u32, u32) override {}
};

TableAllocator& SharedTableAllocator() {
    static NullFunctionTable table;
    static TableAllocator allocator(table);
    return allocator;
}

} // namespace

#endif

// ---------------------------------------------------------------------------------------------------
// ModuleLoader
// ---------------------------------------------------------------------------------------------------

ModuleLoader::ModuleLoader(IAllocator& parent, JobSystem* jobs)
    : m_tableAllocator(SharedTableAllocator()), m_parent(parent), m_jobs(jobs) {}

ModuleLoader::~ModuleLoader() {
    std::vector<ModuleHandle> handles;
    m_modules.ForEach([&handles](ModuleHandle handle, Record&) { handles.push_back(handle); });
    for (const ModuleHandle handle : handles) {
        Unload(handle);
    }
}

bool ModuleLoader::IsSupported() {
    return VT_PLATFORM_WEB != 0;
}

u32 ModuleLoader::FunctionTableSize() const {
    return m_tableAllocator.Table().Size();
}

ModuleHeapStats ModuleLoader::HeapStats(ModuleHandle module) const {
    const Record* record = m_modules.Get(module);
    return record != nullptr ? record->heap->Stats() : ModuleHeapStats{};
}

void ModuleLoader::CollectMemoryStats(std::vector<AllocatorStats>& out) const {
    m_modules.ForEach([&out](ModuleHandle, const Record& record) {
        const ModuleHeapStats heap = record.heap->Stats();
        AllocatorStats stats;
        stats.name = "Module " + record.name;
        stats.tag = MemoryTag::UserModule;
        stats.reservedBytes = heap.reservedBytes;
        stats.usedBytes = heap.requestedBytes;
        out.push_back(std::move(stats));
    });
}

bool ModuleLoader::CallFunction(u32 function, u32 first, u32 second, std::string& error) {
#if VT_PLATFORM_WEB
    std::array<char, kErrorCapacity> message{};
    if (vt_js_call_table_entry2(function, first, second, message.data(), static_cast<u32>(message.size())) == 0) {
        error = message.data();
        return false;
    }
    return true;
#else
    (void)function;
    (void)first;
    (void)second;
    error = "user modules are not supported on this platform";
    return false;
#endif
}

void ModuleLoader::RecordAtExit(Record* record, u32 function, u32 argument) {
    record->atExit.emplace_back(function, argument);
}

void ModuleLoader::AbortModuleCall(const char* message) {
#if VT_PLATFORM_WEB
    vt_js_abort_module_call(message);
#else
    VT_LOG_ERROR("{}", message);
#endif
    std::abort(); // not reached on the web: the JS exception unwinds to the module call's caller
}

#if VT_PLATFORM_WEB

ModuleHandle ModuleLoader::CreateRecord(std::span<const u8> wasm, std::string_view name, std::string& error) {
    WasmModuleInfo info;
    if (!ParseWasmModuleInfo(wasm, info, error) || !ValidateModuleImports(info, kSharedMemory, error)) {
        error = "module '" + std::string(name) + "': " + error;
        return {};
    }
    if (info.dylink.memoryAlignment > 12) {
        error = "module '" + std::string(name) + "': static data alignment is too large";
        return {};
    }
    const ModuleHandle handle = m_modules.Create();
    Record& record = *m_modules.Get(handle);
    record.id = m_nextId++;
    record.name = name;
    record.info = std::move(info);
    return handle;
}

ModuleHandle ModuleLoader::Load(std::span<const u8> wasm, std::string_view name, std::string& error) {
    const ModuleHandle handle = CreateRecord(wasm, name, error);
    if (handle.IsNull() || !Instantiate(handle, wasm, false, error)) {
        return {};
    }
    return handle;
}

ModuleHandle ModuleLoader::BeginLoad(std::span<const u8> wasm, std::string_view name, std::string& error) {
    const ModuleHandle handle = CreateRecord(wasm, name, error);
    if (handle.IsNull()) {
        return {};
    }
    Record& record = *m_modules.Get(handle);
    record.bytes.assign(wasm.begin(), wasm.end()); // the workers compile their own copy at instantiation
    vt_js_module_compile(record.bytes.data(), static_cast<u32>(record.bytes.size()), record.id,
                         m_synchronousCompile ? 1 : 0);
    return handle;
}

ModuleState ModuleLoader::Poll(ModuleHandle module, std::string& error) {
    Record* record = m_modules.Get(module);
    if (record == nullptr) {
        error = "invalid module handle";
        return ModuleState::Failed;
    }
    if (record->state != ModuleState::Compiling) {
        return record->state;
    }
    std::array<char, kErrorCapacity> message{};
    const int state = vt_js_module_compile_state(record->id, message.data(), static_cast<u32>(message.size()));
    if (state == 0) {
        return ModuleState::Compiling;
    }
    if (state != 1) {
        error = "module '" + record->name + "': compilation failed: " + (state == 2 ? message.data() : "lost");
        vt_js_module_release(record->id);
        m_modules.Destroy(module);
        return ModuleState::Failed;
    }
    const std::vector<u8> bytes = std::move(record->bytes);
    record->bytes = {};
    return Instantiate(module, bytes, true, error) ? ModuleState::Ready : ModuleState::Failed;
}

bool ModuleLoader::Instantiate(ModuleHandle handle, std::span<const u8> wasm, bool compiled, std::string& error) {
    Record& record = *m_modules.Get(handle);
    const DylinkInfo& dylink = record.info.dylink;
    const u32 threads = ThreadCount();
    record.heap = std::make_unique<ModuleHeap>(m_parent);

    // Static data and one shadow stack per thread live in the module heap, so they go with it.
    void* data = record.heap->Allocate(std::max<u32>(dylink.memorySize, 1), usize{1} << dylink.memoryAlignment);
    bool ok = data != nullptr;
    for (u32 i = 0; i < threads && ok; ++i) {
        void* stack = record.heap->Allocate(kStackSize, 16);
        ok = stack != nullptr;
        record.stackTops.push_back(ok ? static_cast<u32>(reinterpret_cast<uintptr_t>(stack)) + kStackSize : 0);
    }
    if (!ok) {
        error = "module '" + record.name + "': out of memory";
        vt_js_module_release(record.id);
        m_modules.Destroy(handle);
        return false;
    }
    std::memset(data, 0, std::max<u32>(dylink.memorySize, 1));
    record.memoryBase = static_cast<u32>(reinterpret_cast<uintptr_t>(data));
    record.baselineAllocations = record.heap->Stats().liveAllocations;
    record.baselineBytes = record.heap->Stats().requestedBytes;
    record.tableCount = dylink.tableSize;
    record.tableBase = m_tableAllocator.Allocate(record.tableCount, dylink.tableAlignment);
    const u32 tableEnd = record.tableBase + record.tableCount;

    std::array<char, kErrorCapacity> message{};
    if (vt_js_module_instantiate(compiled ? nullptr : wasm.data(), compiled ? 0u : static_cast<u32>(wasm.size()),
                                 record.id, record.memoryBase, record.tableBase, tableEnd, record.stackTops[0],
                                 record.heap.get(), &record, message.data(), static_cast<u32>(message.size())) == 0) {
        error = "module '" + record.name + "': instantiation failed: " + message.data();
        vt_js_module_release(record.id);
        m_tableAllocator.Release(record.tableBase, record.tableCount);
        m_modules.Destroy(handle);
        return false;
    }
    record.state = ModuleState::Ready; // from here on Unload takes everything back

    // Relocations and static constructors run once, on the main thread, before anything else in the module.
    for (const char* step : {"__wasm_apply_data_relocs", "__wasm_call_ctors"}) {
        int ignored = 0;
        if (vt_js_module_call(record.id, step, 0, &ignored, message.data(), static_cast<u32>(message.size())) ==
            0) {
            error = "module '" + record.name + "': " + step + " failed: " + message.data();
            Unload(handle);
            return false;
        }
    }

    // The same module on every worker: same memory and table bases (the instantiation fills the worker's
    // table slots), its own stack. The data segments are initialized once (a shared-memory module guards
    // its memory initialization), so the workers only instantiate.
    if (threads > 1) {
        struct WorkerLoad {
            const Record* record;
            std::span<const u8> wasm;
            u32 tableEnd;
            std::vector<std::string> errors;
        } load{&record, wasm, tableEnd, std::vector<std::string>(threads - 1)};
        m_jobs->RunOnEachWorker([&load](u32 worker) {
            std::array<char, kErrorCapacity> text{};
            const Record& r = *load.record;
            if (vt_js_module_instantiate(load.wasm.data(), static_cast<u32>(load.wasm.size()), r.id, r.memoryBase,
                                         r.tableBase, load.tableEnd, r.stackTops[1 + worker], r.heap.get(),
                                         const_cast<Record*>(&r), text.data(), static_cast<u32>(text.size())) == 0) {
                load.errors[worker] = text.data();
            }
        });
        for (usize i = 0; i < load.errors.size(); ++i) {
            if (!load.errors[i].empty()) {
                error = "module '" + record.name + "': instantiation on worker " + std::to_string(i) +
                        " failed: " + load.errors[i];
                Unload(handle);
                return false;
            }
        }
    }
    VT_LOG_INFO("Module '{}' loaded: {} B data, {} table slots at {}, {} thread(s)", record.name, dylink.memorySize,
                record.tableCount, record.tableBase, threads);
    return true;
}

ModuleCallResult ModuleLoader::Register(ModuleHandle module, const VtModuleHost& host) {
    ModuleCallResult result;
    const Record* record = m_modules.Get(module);
    if (record == nullptr) {
        result.error = "invalid module handle";
        return result;
    }
    std::array<char, kErrorCapacity> message{};
    int value = 0;
    const int status =
        vt_js_module_call(record->id, "vt_module_register", static_cast<u32>(reinterpret_cast<uintptr_t>(&host)),
                          &value, message.data(), static_cast<u32>(message.size()));
    result.ok = status == 1;
    result.value = value;
    if (status == 0) {
        result.error = message.data();
    } else if (status == 2) {
        result.error = "vt_module_register is missing";
    }
    return result;
}

void ModuleLoader::Unload(ModuleHandle module) {
    Record* record = m_modules.Get(module);
    if (record == nullptr) {
        return;
    }
    if (record->state == ModuleState::Compiling) {
        vt_js_module_release(record->id); // a background compilation that finishes later is dropped
        m_modules.Destroy(module);
        return;
    }
    std::array<char, kErrorCapacity> message{};
    int ignored = 0;
    if (vt_js_module_call(record->id, "vt_module_shutdown", 0, &ignored, message.data(),
                          static_cast<u32>(message.size())) == 0) {
        VT_LOG_WARN("Module '{}': vt_module_shutdown failed: {}", record->name, message.data());
    }
    // Static destructors in reverse registration order, like exit() would.
    for (auto it = record->atExit.rbegin(); it != record->atExit.rend(); ++it) {
        if (vt_js_call_table_entry(it->first, it->second, message.data(), static_cast<u32>(message.size())) == 0) {
            VT_LOG_WARN("Module '{}': static destructor failed: {}", record->name, message.data());
        }
    }
    // Every thread drops its instance and the references in its table.
    if (m_jobs != nullptr) {
        const Record* r = record;
        m_jobs->RunOnEachWorker([r](u32) {
            vt_js_module_release(r->id);
            vt_js_table_clear(r->tableBase, r->tableCount);
        });
    }
    vt_js_module_release(record->id);
    m_tableAllocator.Release(record->tableBase, record->tableCount);
    const ModuleHeapStats stats = record->heap->Stats();
    if (stats.liveAllocations > record->baselineAllocations) {
        VT_LOG_WARN("Module '{}' leaked {} allocations ({} B); released with the module heap", record->name,
                    stats.liveAllocations - record->baselineAllocations,
                    stats.requestedBytes - record->baselineBytes);
    }
    record->heap->ReleaseAll();
    VT_LOG_INFO("Module '{}' unloaded", record->name);
    m_modules.Destroy(module);
}

void ModuleLoader::ResetStacks(ModuleHandle module) {
    const Record* record = m_modules.Get(module);
    if (record == nullptr || record->state != ModuleState::Ready) {
        return;
    }
    vt_js_module_reset_stack(record->id);
    if (m_jobs != nullptr) {
        const u32 id = record->id;
        m_jobs->RunOnEachWorker([id](u32) { vt_js_module_reset_stack(id); });
    }
}

#else

ModuleHandle ModuleLoader::Load(std::span<const u8> wasm, std::string_view name, std::string& error) {
    WasmModuleInfo info;
    if (!ParseWasmModuleInfo(wasm, info, error)) {
        error = "module '" + std::string(name) + "': " + error;
        return {};
    }
    error = "module '" + std::string(name) + "': user modules can only be loaded in the WebAssembly build";
    return {};
}

ModuleHandle ModuleLoader::BeginLoad(std::span<const u8> wasm, std::string_view name, std::string& error) {
    return Load(wasm, name, error);
}

ModuleState ModuleLoader::Poll(ModuleHandle module, std::string& error) {
    if (!m_modules.IsValid(module)) {
        error = "invalid module handle";
        return ModuleState::Failed;
    }
    return m_modules.Get(module)->state;
}

void ModuleLoader::ResetStacks(ModuleHandle) {}

ModuleHandle ModuleLoader::CreateRecord(std::span<const u8>, std::string_view, std::string& error) {
    error = "user modules can only be loaded in the WebAssembly build";
    return {};
}

bool ModuleLoader::Instantiate(ModuleHandle, std::span<const u8>, bool, std::string& error) {
    error = "user modules can only be loaded in the WebAssembly build";
    return false;
}

ModuleCallResult ModuleLoader::Register(ModuleHandle, const VtModuleHost&) {
    ModuleCallResult result;
    result.error = "user modules are not supported on this platform";
    return result;
}

void ModuleLoader::Unload(ModuleHandle module) {
    m_modules.Destroy(module);
}

#endif

} // namespace vt
