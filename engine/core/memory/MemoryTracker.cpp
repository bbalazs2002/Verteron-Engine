#include "core/memory/MemoryTracker.h"

#include "core/Log.h"

namespace vt {

std::string_view ToString(MemoryTag tag) {
    switch (tag) {
    case MemoryTag::General:
        return "General";
    case MemoryTag::Core:
        return "Core";
    case MemoryTag::Ecs:
        return "Ecs";
    case MemoryTag::Assets:
        return "Assets";
    case MemoryTag::Gpu:
        return "Gpu";
    case MemoryTag::Commands:
        return "Commands";
    case MemoryTag::Jobs:
        return "Jobs";
    case MemoryTag::UserModule:
        return "UserModule";
    case MemoryTag::Temporary:
        return "Temporary";
    case MemoryTag::Tests:
        return "Tests";
    case MemoryTag::Count:
        break;
    }
    return "Unknown";
}

std::array<MemoryTracker::Counters, static_cast<usize>(MemoryTag::Count)>& MemoryTracker::Table() {
    static std::array<Counters, static_cast<usize>(MemoryTag::Count)> table;
    return table;
}

void MemoryTracker::OnAllocate(MemoryTag tag, usize bytes) {
    Counters& c = Table()[static_cast<usize>(tag)];
    const u64 now = c.currentBytes.fetch_add(bytes, std::memory_order_relaxed) + bytes;
    c.liveAllocations.fetch_add(1, std::memory_order_relaxed);
    c.totalAllocations.fetch_add(1, std::memory_order_relaxed);
    u64 peak = c.peakBytes.load(std::memory_order_relaxed);
    while (now > peak && !c.peakBytes.compare_exchange_weak(peak, now, std::memory_order_relaxed)) {
    }
}

void MemoryTracker::OnFree(MemoryTag tag, usize bytes) {
    Counters& c = Table()[static_cast<usize>(tag)];
    c.currentBytes.fetch_sub(bytes, std::memory_order_relaxed);
    c.liveAllocations.fetch_sub(1, std::memory_order_relaxed);
}

MemoryTagStats MemoryTracker::Stats(MemoryTag tag) {
    const Counters& c = Table()[static_cast<usize>(tag)];
    return {c.currentBytes.load(std::memory_order_relaxed), c.peakBytes.load(std::memory_order_relaxed),
            c.liveAllocations.load(std::memory_order_relaxed), c.totalAllocations.load(std::memory_order_relaxed)};
}

bool MemoryTracker::ReportLeaks() {
    bool clean = true;
    for (usize i = 0; i < static_cast<usize>(MemoryTag::Count); ++i) {
        const auto tag = static_cast<MemoryTag>(i);
        const MemoryTagStats s = Stats(tag);
        if (s.liveAllocations != 0) {
            clean = false;
            VT_LOG_ERROR("Memory leak: tag {} holds {} allocation(s), {} byte(s)", ToString(tag), s.liveAllocations,
                         s.currentBytes);
        }
    }
    return clean;
}

} // namespace vt
