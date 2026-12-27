#pragma once

// Minimal reader for the parts of a WebAssembly binary that the module loader needs: the dylink.0
// section (memory/table requirements of a relocatable module) and the import/export lists (validated
// against an allowlist before anything is instantiated).

#include <span>
#include <string>
#include <vector>

#include "core/Base.h"

namespace vt {

enum class WasmExternalKind : u8 { Function = 0, Table = 1, Memory = 2, Global = 3, Tag = 4 };

struct WasmImport {
    std::string module;
    std::string name;
    WasmExternalKind kind = WasmExternalKind::Function;
    bool sharedMemory = false; // Memory imports only
    bool mutableGlobal = false; // Global imports only
};

struct WasmExport {
    std::string name;
    WasmExternalKind kind = WasmExternalKind::Function;
};

struct DylinkInfo {
    u32 memorySize = 0;      // bytes of static data the module needs at __memory_base
    u32 memoryAlignment = 0; // log2
    u32 tableSize = 0;       // function-table slots the module needs at __table_base
    u32 tableAlignment = 0;  // log2
    std::vector<std::string> neededLibraries;
};

struct WasmModuleInfo {
    bool hasDylink = false;
    DylinkInfo dylink;
    std::vector<WasmImport> imports;
    std::vector<WasmExport> exports;

    const WasmExport* FindExport(std::string_view name) const;
};

// Parses `bytes`. Returns false and sets `error` on malformed input (never reads out of bounds).
bool ParseWasmModuleInfo(std::span<const u8> bytes, WasmModuleInfo& info, std::string& error);

} // namespace vt
