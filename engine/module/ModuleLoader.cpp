#include "module/ModuleLoader.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>

#include "core/Assert.h"
#include "core/Log.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace vt {

namespace {

// C/C++ runtime functions a module may import; the JS glue provides each of them (bound to the
// module's own heap where memory is involved).
// Math functions without a WebAssembly instruction come from JavaScript's Math (f32 versions round).
constexpr std::string_view kAllowedFunctions[] = {
    "malloc", "free", "calloc", "realloc", "aligned_alloc", "posix_memalign",
    "_Znwm", "_Znam", "_ZnwmSt11align_val_t", "_ZnamSt11align_val_t",
    "_ZdlPv", "_ZdlPvm", "_ZdaPv", "_ZdaPvm",
    "_ZdlPvSt11align_val_t", "_ZdlPvmSt11align_val_t", "_ZdaPvSt11align_val_t", "_ZdaPvmSt11align_val_t",
    "__cxa_atexit", "atexit", "__cxa_pure_virtual", "abort", "__assert_fail",
    "_ZNSt3__122__libcpp_verbose_abortEPKcz",
    "memcpy", "memmove", "memset", "memcmp", "strlen",
    "sinf", "cosf", "tanf", "asinf", "acosf", "atanf", "atan2f", "sinhf", "coshf", "tanhf",
    "expf", "exp2f", "logf", "log2f", "log10f", "powf", "fmodf", "roundf", "cbrtf", "hypotf", "lroundf",
    "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sinh", "cosh", "tanh",
    "exp", "exp2", "log", "log2", "log10", "pow", "fmod", "round", "cbrt", "hypot", "lround",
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

// Instantiates the module and keeps the instance in a JS map keyed by module id.
EM_JS(int, vt_js_module_instantiate,
      (const u8* bytes, u32 length, u32 moduleId, u32 memoryBase, u32 tableBase, u32 stackTop, void* heap,
       void* record, char* error, u32 errorCapacity),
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
                  _ZNSt3__122__libcpp_verbose_abortEPKcz: (format) => {
                      throw new Error('user module aborted: ' + UTF8ToString(format));
                  },
              };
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
              const module = new WebAssembly.Module(HEAPU8.slice(bytes, bytes + length));
              const instance = new WebAssembly.Instance(module, {env: env});
              if (!Module.vtModules) Module.vtModules = new Map();
              Module.vtModules.set(moduleId, instance);
              return 1;
          } catch (e) {
              stringToUTF8(String(e && e.message ? e.message : e), error, errorCapacity);
              return 0;
          }
      });

// Calls an export by name. Returns 1 on success, 0 on a trap/exception, 2 if the export is missing.
EM_JS(int, vt_js_module_call,
      (u32 moduleId, const char* exportName, u32 argument, int* result, char* error, u32 errorCapacity), {
          const instance = Module.vtModules && Module.vtModules.get(moduleId);
          const fn = instance && instance.exports[UTF8ToString(exportName)];
          if (typeof fn !== 'function') return 2;
          try {
              const value = fn(argument);
              HEAP32[result >> 2] = (value === undefined) ? 0 : value;
              return 1;
          } catch (e) {
              stringToUTF8(String(e && e.message ? e.message : e), error, errorCapacity);
              return 0;
          }
      });

// Calls a function-table entry with one pointer argument (static destructors).
EM_JS(int, vt_js_call_table_entry, (u32 index, u32 argument, char* error, u32 errorCapacity), {
    try {
        wasmTable.get(index)(argument);
        return 1;
    } catch (e) {
        stringToUTF8(String(e && e.message ? e.message : e), error, errorCapacity);
        return 0;
    }
});

// Calls a function-table entry with two pointer arguments (user systems).
EM_JS(int, vt_js_call_table_entry2, (u32 index, u32 first, u32 second, char* error, u32 errorCapacity), {
    try {
        wasmTable.get(index)(first, second);
        return 1;
    } catch (e) {
        stringToUTF8(String(e && e.message ? e.message : e), error, errorCapacity);
        return 0;
    }
});

EM_JS(void, vt_js_module_release, (u32 moduleId), {
    if (Module.vtModules) Module.vtModules.delete(moduleId);
});

EM_JS(u32, vt_js_table_size, (), { return wasmTable.length; });
EM_JS(u32, vt_js_table_grow, (u32 count), { return wasmTable.grow(count); });
EM_JS(void, vt_js_table_clear, (u32 first, u32 count), {
    for (let i = first; i < first + count; ++i) wasmTable.set(i, null);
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

ModuleLoader::ModuleLoader(IAllocator& parent)
    : m_tableAllocator(SharedTableAllocator()), m_parent(parent) {}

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

#if VT_PLATFORM_WEB

ModuleHandle ModuleLoader::Load(std::span<const u8> wasm, std::string_view name, std::string& error) {
    WasmModuleInfo info;
    if (!ParseWasmModuleInfo(wasm, info, error) || !ValidateModuleImports(info, kSharedMemory, error)) {
        error = "module '" + std::string(name) + "': " + error;
        return {};
    }
    const DylinkInfo& dylink = info.dylink;
    if (dylink.memoryAlignment > 12) {
        error = "module '" + std::string(name) + "': static data alignment is too large";
        return {};
    }

    const ModuleHandle handle = m_modules.Create();
    Record& record = *m_modules.Get(handle);
    record.id = m_nextId++;
    record.name = name;
    record.heap = std::make_unique<ModuleHeap>(m_parent);

    // Static data and the module's own shadow stack live in the module heap, so they go with it.
    void* data = record.heap->Allocate(std::max<u32>(dylink.memorySize, 1), usize{1} << dylink.memoryAlignment);
    void* stack = record.heap->Allocate(kStackSize, 16);
    if (data == nullptr || stack == nullptr) {
        error = "module '" + std::string(name) + "': out of memory";
        m_modules.Destroy(handle);
        return {};
    }
    std::memset(data, 0, std::max<u32>(dylink.memorySize, 1));
    record.memoryBase = static_cast<u32>(reinterpret_cast<uintptr_t>(data));
    record.baselineAllocations = record.heap->Stats().liveAllocations;
    record.baselineBytes = record.heap->Stats().requestedBytes;
    const u32 stackTop = static_cast<u32>(reinterpret_cast<uintptr_t>(stack)) + kStackSize;

    record.tableCount = dylink.tableSize;
    record.tableBase = m_tableAllocator.Allocate(record.tableCount, dylink.tableAlignment);

    std::array<char, kErrorCapacity> message{};
    if (vt_js_module_instantiate(wasm.data(), static_cast<u32>(wasm.size()), record.id, record.memoryBase,
                                 record.tableBase, stackTop, record.heap.get(), &record, message.data(),
                                 static_cast<u32>(message.size())) == 0) {
        error = "module '" + std::string(name) + "': instantiation failed: " + message.data();
        m_tableAllocator.Release(record.tableBase, record.tableCount);
        m_modules.Destroy(handle);
        return {};
    }
    record.info = std::move(info);

    // Relocations and static constructors run before anything else in the module.
    for (const char* step : {"__wasm_apply_data_relocs", "__wasm_call_ctors"}) {
        int ignored = 0;
        if (vt_js_module_call(record.id, step, 0, &ignored, message.data(), static_cast<u32>(message.size())) ==
            0) {
            error = "module '" + std::string(name) + "': " + step + " failed: " + message.data();
            Unload(handle);
            return {};
        }
    }
    VT_LOG_INFO("Module '{}' loaded: {} B data, {} table slots at {}", record.name, dylink.memorySize,
                record.tableCount, record.tableBase);
    return handle;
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
