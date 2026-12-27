#pragma once

// Fragmentation and occupancy metrics (Architecture 5.2.1).
//
// WebAssembly memory never shrinks, so memory that is reserved but unused is as costly as a leak. Every
// allocator that holds memory in bulk (pools, arenas, module heaps, ECS chunks) reports how much it
// reserved and how much of that is in use; the Profiler panel and soak tests read these numbers.

#include <mutex>
#include <string>
#include <vector>

#include "core/Base.h"
#include "core/memory/MemoryTracker.h"

namespace vt {

class LinearArena;
class PoolAllocator;

struct AllocatorStats {
    std::string name;
    MemoryTag tag = MemoryTag::General;
    usize reservedBytes = 0; // taken from the parent allocator
    usize usedBytes = 0;     // handed out to users

    // Fraction of the reservation that is unused (0 = none): internal fragmentation plus caching.
    double Waste() const {
        return reservedBytes == 0 ? 0.0
                                  : 1.0 - static_cast<double>(usedBytes) / static_cast<double>(reservedBytes);
    }
};

// The process heap (malloc) and the WebAssembly linear memory as a whole.
struct ProcessHeapStats {
    usize linearMemoryBytes = 0; // web: size of the WebAssembly memory (never shrinks); native: 0
    usize heapReservedBytes = 0; // obtained by malloc from the system (sbrk/mmap)
    usize heapUsedBytes = 0;     // in live malloc allocations
    usize heapFreeBytes = 0;     // free inside malloc's reservation (reusable, but fragmented)

    double Fragmentation() const {
        return heapReservedBytes == 0
                   ? 0.0
                   : static_cast<double>(heapFreeBytes) / static_cast<double>(heapReservedBytes);
    }
};

ProcessHeapStats QueryProcessHeap();

AllocatorStats StatsOf(const PoolAllocator& pool, std::string name, MemoryTag tag);
AllocatorStats StatsOf(const LinearArena& arena, std::string name, MemoryTag tag);

class IMemoryStatsSource {
public:
    virtual ~IMemoryStatsSource() = default;
    virtual void CollectMemoryStats(std::vector<AllocatorStats>& out) const = 0;
};

// Process-wide list of statistics sources. Sources register themselves for their lifetime
// (see MemoryStatsRegistration), so the registry never holds a dangling pointer.
class MemoryStatsRegistry {
public:
    static void Register(const IMemoryStatsSource* source);
    static void Unregister(const IMemoryStatsSource* source);
    static std::vector<AllocatorStats> CollectAll();
    static usize SourceCount();
};

// RAII registration.
class MemoryStatsRegistration {
public:
    explicit MemoryStatsRegistration(const IMemoryStatsSource* source) : m_source(source) {
        MemoryStatsRegistry::Register(source);
    }
    ~MemoryStatsRegistration() { MemoryStatsRegistry::Unregister(m_source); }
    VT_NON_MOVABLE(MemoryStatsRegistration);

private:
    const IMemoryStatsSource* m_source;
};

} // namespace vt
