// Test module for ModuleLoader: exercises data relocations, function-pointer (table) relocations,
// static constructors/destructors, the module heap (new/delete, malloc/free) and host callbacks.

#include <stdlib.h>

#include "module/ModuleAbi.h"

namespace {

const VtModuleHost* g_host = nullptr;
int g_value = 42;
int* g_pointer = &g_value; // needs a data relocation (address depends on __memory_base)

int Twice(int x) {
    return 2 * x;
}
int (*g_function)(int) = &Twice; // needs a table relocation (index depends on __table_base)

void Log(const char* message) {
    if (g_host != nullptr) {
        g_host->log(g_host->context, 2, message);
    }
}

struct StaticObject {
    int value;
    StaticObject() : value(7) {}
    ~StaticObject() { Log("static destructor"); }
};
StaticObject g_static;

struct Node {
    int value;
    Node* next;
};

Node* g_leaked = nullptr;

__attribute__((noinline)) int SumList(int count) {
    Node* head = nullptr;
    for (int i = 1; i <= count; ++i) {
        head = new Node{i, head};
    }
    int sum = 0;
    while (head != nullptr) {
        Node* next = head->next;
        sum += head->value;
        delete head;
        head = next;
    }
    return sum;
}

} // namespace

// Returns 2*42 + 7 + (1+...+100) = 5141.
VT_MODULE_EXPORT int32_t vt_module_register(const VtModuleHost* host) {
    if (host->abiVersion != VT_MODULE_ABI_VERSION) {
        return -1;
    }
    g_host = host;
    Log("registered");
    volatile int buffer[256]; // uses the module's own shadow stack
    for (int i = 0; i < 256; ++i) {
        buffer[i] = i;
    }
    // Deliberately leaked: unloading must release it with the module heap.
    g_leaked = new Node{buffer[255], nullptr};
    void* big = malloc(100000); // large-block path
    free(big);
    return g_function(*g_pointer) + g_static.value + SumList(100);
}

VT_MODULE_EXPORT void vt_module_shutdown(void) {
    Log("shutdown");
}
