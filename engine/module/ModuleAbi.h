#pragma once

// C ABI between the engine and a user module (a relocatable WebAssembly side module).
// This header is compiled into both sides, so it must stay plain C-compatible and stable within a
// major version: add fields only at the end and bump VT_MODULE_ABI_VERSION.
//
// A module exports (extern "C"):
//   int32_t vt_module_register(const VtModuleHost* host);  // required; non-negative = success
//   void    vt_module_shutdown(void);                        // optional; called before unloading
// Engine services are reached through the function pointers in VtModuleHost (direct call_indirect
// through the shared function table; no JavaScript in between).

#include <stdint.h>

#define VT_MODULE_ABI_VERSION 1u

#ifdef __cplusplus
#define VT_MODULE_EXPORT extern "C" __attribute__((used, visibility("default")))
extern "C" {
#else
#define VT_MODULE_EXPORT __attribute__((used, visibility("default")))
#endif

typedef struct VtModuleHost {
    uint32_t abiVersion;
    void* context; // passed back to every host function
    void (*log)(void* context, int32_t level, const char* message); // level: 0 trace .. 4 error
} VtModuleHost;

#ifdef __cplusplus
}
#endif
