// Test module whose registration traps: the loader must report it instead of crashing the engine.

#include "module/ModuleAbi.h"

VT_MODULE_EXPORT int32_t vt_module_register(const VtModuleHost*) {
    __builtin_trap();
}
