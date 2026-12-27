#pragma once

// Per-subsystem allocation statistics. Every engine allocator reports here, so that leaks and
// fragmentation can be observed per tag (Profiler panel, soak tests, leak reports at shutdown).

#include <array>
#include <atomic>
#include <string_view>

#include "core/Base.h"

namespace vt {

enum class MemoryTag : u8 {
    General,
    Core,
    Ecs,
    Assets,
    Gpu,
    Commands,
    Jobs,
    UserModule,
    Temporary,
    Tests,
    Count
};

std::string_view ToString(MemoryTag tag);

struct MemoryTagStats {
    u64 currentBytes = 0;    // bytes currently allocated
    u64 peakBytes = 0;       // high-water mark of currentBytes
    u64 liveAllocations = 0; // allocations not yet freed
    u64 totalAllocations = 0;
};

class MemoryTracker {
public:
    static void OnAllocate(MemoryTag tag, usize bytes);
    static void OnFree(MemoryTag tag, usize bytes);

    static MemoryTagStats Stats(MemoryTag tag);

    // Logs every tag that still holds live allocations; returns true if none do.
    static bool ReportLeaks();

private:
    struct Counters {
        std::atomic<u64> currentBytes{0};
        std::atomic<u64> peakBytes{0};
        std::atomic<u64> liveAllocations{0};
        std::atomic<u64> totalAllocations{0};
    };
    static std::array<Counters, static_cast<usize>(MemoryTag::Count)>& Table();
};

} // namespace vt
