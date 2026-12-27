// Test module that imports a function outside the allowlist: loading must be refused.

#include "module/ModuleAbi.h"

extern "C" int engine_internal_function(int);

VT_MODULE_EXPORT int32_t vt_module_register(const VtModuleHost*) {
    return engine_internal_function(1);
}
