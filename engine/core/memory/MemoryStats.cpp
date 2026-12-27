#include "core/memory/MemoryStats.h"

#include <algorithm>

#include <malloc.h>

#include "core/memory/LinearArena.h"
#include "core/memory/PoolAllocator.h"

#if VT_PLATFORM_WEB
#include <emscripten/heap.h>
#endif

namespace vt {

ProcessHeapStats QueryProcessHeap() {
    ProcessHeapStats stats;
#if VT_PLATFORM_WEB
    const struct mallinfo info = mallinfo();
    stats.linearMemoryBytes = emscripten_get_heap_size();
    stats.heapReservedBytes = static_cast<usize>(info.arena);
    stats.heapUsedBytes = static_cast<usize>(info.uordblks);
    stats.heapFreeBytes = static_cast<usize>(info.fordblks);
#elif defined(__GLIBC__)
    const struct mallinfo2 info = mallinfo2();
    stats.heapReservedBytes = info.arena + info.hblkhd;
    stats.heapUsedBytes = info.uordblks + info.hblkhd;
    stats.heapFreeBytes = info.fordblks;
#endif
    return stats;
}

AllocatorStats StatsOf(const PoolAllocator& pool, std::string name, MemoryTag tag) {
    AllocatorStats stats;
    stats.name = std::move(name);
    stats.tag = tag;
    stats.reservedBytes = pool.PageCount() * pool.PageSize();
    stats.usedBytes = pool.LiveBlocks() * pool.BlockSize();
    return stats;
}

AllocatorStats StatsOf(const LinearArena& arena, std::string name, MemoryTag tag) {
    AllocatorStats stats;
    stats.name = std::move(name);
    stats.tag = tag;
    stats.reservedBytes = arena.CapacityBytes();
    stats.usedBytes = arena.UsedBytes();
    return stats;
}

namespace {

struct Registry {
    std::mutex mutex;
    std::vector<const IMemoryStatsSource*> sources;
};

Registry& GetRegistry() {
    static Registry registry;
    return registry;
}

} // namespace

void MemoryStatsRegistry::Register(const IMemoryStatsSource* source) {
    Registry& registry = GetRegistry();
    std::lock_guard lock(registry.mutex);
    registry.sources.push_back(source);
}

void MemoryStatsRegistry::Unregister(const IMemoryStatsSource* source) {
    Registry& registry = GetRegistry();
    std::lock_guard lock(registry.mutex);
    std::erase(registry.sources, source);
}

std::vector<AllocatorStats> MemoryStatsRegistry::CollectAll() {
    Registry& registry = GetRegistry();
    std::lock_guard lock(registry.mutex);
    std::vector<AllocatorStats> stats;
    for (const IMemoryStatsSource* source : registry.sources) {
        source->CollectMemoryStats(stats);
    }
    return stats;
}

usize MemoryStatsRegistry::SourceCount() {
    Registry& registry = GetRegistry();
    std::lock_guard lock(registry.mutex);
    return registry.sources.size();
}

} // namespace vt
