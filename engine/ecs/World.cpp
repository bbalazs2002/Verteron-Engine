#include "ecs/World.h"

#include <algorithm>

namespace vt {

namespace {
constexpr u32 kNoFree = 0xFFFFFFFFu;

PoolAllocator::Config ChunkPoolConfig() {
    PoolAllocator::Config config;
    config.blockSize = kChunkSize;
    config.blockAlignment = kChunkAlignment;
    config.pageSize = 256 * 1024; // 15 chunks per page (the page header takes the first slot's room)
    config.maxEmptyPages = 1;
    return config;
}
} // namespace

World::World(ComponentRegistry& registry, IAllocator& parent)
    : m_registry(registry), m_chunkPool(parent, ChunkPoolConfig()) {
    m_root = FindOrCreateArchetype(ComponentMask{});
}

World::~World() {
    for (auto& archetype : m_archetypes) {
        for (Chunk& chunk : archetype->m_chunks) {
            m_chunkPool.Deallocate(chunk.memory);
        }
        archetype->m_chunks.clear();
    }
}

Archetype* World::FindOrCreateArchetype(const ComponentMask& mask) {
    if (const auto it = m_byMask.find(mask); it != m_byMask.end()) {
        return it->second;
    }
    m_archetypes.push_back(std::make_unique<Archetype>(m_registry, mask));
    Archetype* archetype = m_archetypes.back().get();
    m_byMask.emplace(mask, archetype);
    return archetype;
}

Archetype* World::Transition(Archetype* from, ComponentId id, bool add) {
    auto& edges = add ? from->AddEdges() : from->RemoveEdges();
    if (const auto it = edges.find(id); it != edges.end()) {
        return it->second;
    }
    ComponentMask mask = from->Mask();
    mask.set(id, add);
    Archetype* to = FindOrCreateArchetype(mask);
    edges.emplace(id, to);
    return to;
}

Entity World::Create() {
    u32 index;
    if (m_freeHead != kNoFree) {
        index = m_freeHead;
        m_freeHead = m_records[index].nextFree;
    } else {
        index = static_cast<u32>(m_records.size());
        m_records.emplace_back();
    }
    Record& record = m_records[index];
    record.alive = true;
    const Entity entity{index, record.generation};
    const auto [chunk, row] = AllocateRow(*m_root, entity);
    record.archetype = m_root;
    record.chunk = chunk;
    record.row = row;
    ++m_aliveCount;
    return entity;
}

void World::Destroy(Entity entity) {
    VT_VERIFY(IsAlive(entity), "destroying a dead entity");
    Record& record = m_records[entity.index];
    FreeRow(*record.archetype, record.chunk, record.row);
    record.alive = false;
    record.archetype = nullptr;
    record.generation = record.generation == 0xFFFFFFFFu ? 1u : record.generation + 1u;
    record.nextFree = m_freeHead;
    m_freeHead = entity.index;
    --m_aliveCount;
}

bool World::Revive(Entity entity) {
    if (entity.IsNull()) {
        return false;
    }
    if (entity.index < m_records.size() && m_records[entity.index].alive) {
        return false;
    }
    // Grow the record table: the skipped indices become free.
    while (m_records.size() <= entity.index) {
        const u32 index = static_cast<u32>(m_records.size());
        m_records.emplace_back();
        m_records[index].nextFree = m_freeHead;
        m_freeHead = index;
    }
    // Unlink the index from the free list (editor operation: a linear walk is fine).
    if (m_freeHead == entity.index) {
        m_freeHead = m_records[entity.index].nextFree;
    } else {
        u32 previous = m_freeHead;
        while (previous != kNoFree && m_records[previous].nextFree != entity.index) {
            previous = m_records[previous].nextFree;
        }
        VT_VERIFY(previous != kNoFree, "free entity index missing from the free list");
        m_records[previous].nextFree = m_records[entity.index].nextFree;
    }
    Record& record = m_records[entity.index];
    record.alive = true;
    record.generation = entity.generation;
    const auto [chunk, row] = AllocateRow(*m_root, entity);
    record.archetype = m_root;
    record.chunk = chunk;
    record.row = row;
    ++m_aliveCount;
    return true;
}

const ComponentMask& World::ComponentsOf(Entity entity) const {
    return RecordOf(entity).archetype->Mask();
}

bool World::IsAlive(Entity entity) const {
    return !entity.IsNull() && entity.index < m_records.size() && m_records[entity.index].alive &&
           m_records[entity.index].generation == entity.generation;
}

const World::Record& World::RecordOf(Entity entity) const {
    VT_VERIFY(IsAlive(entity), "entity is not alive");
    return m_records[entity.index];
}

std::pair<u32, u32> World::AllocateRow(Archetype& archetype, Entity entity) {
    if (archetype.m_chunks.empty() || archetype.m_chunks.back().count == archetype.m_capacity) {
        Chunk chunk;
        chunk.memory = static_cast<u8*>(m_chunkPool.Allocate());
        chunk.columnVersions.assign(archetype.m_components.size(), m_version);
        archetype.m_chunks.push_back(std::move(chunk));
    }
    const u32 chunkIndex = static_cast<u32>(archetype.m_chunks.size() - 1);
    Chunk& chunk = archetype.m_chunks.back();
    const u32 row = chunk.count++;
    archetype.Entities(chunk)[row] = entity;
    ++archetype.m_entityCount;
    return {chunkIndex, row};
}

void World::FreeRow(Archetype& archetype, u32 chunkIndex, u32 row) {
    Chunk& lastChunk = archetype.m_chunks.back();
    const u32 lastRow = lastChunk.count - 1;
    Chunk& chunk = archetype.m_chunks[chunkIndex];
    const bool isLast = (&chunk == &lastChunk) && row == lastRow;
    if (!isLast) {
        const Entity moved = archetype.Entities(lastChunk)[lastRow];
        archetype.Entities(chunk)[row] = moved;
        for (u32 column = 0; column < archetype.m_components.size(); ++column) {
            std::memcpy(archetype.Element(chunk, column, row), archetype.Element(lastChunk, column, lastRow),
                        archetype.ColumnSize(column));
        }
        Record& movedRecord = m_records[moved.index];
        movedRecord.chunk = chunkIndex;
        movedRecord.row = row;
    }
    --lastChunk.count;
    --archetype.m_entityCount;
    if (lastChunk.count == 0) {
        m_chunkPool.Deallocate(lastChunk.memory);
        archetype.m_chunks.pop_back();
    }
}

void World::MoveEntity(Entity entity, Archetype& target) {
    Record& record = m_records[entity.index];
    Archetype& source = *record.archetype;
    const auto [chunkIndex, row] = AllocateRow(target, entity);
    Chunk& dstChunk = target.m_chunks[chunkIndex];
    Chunk& srcChunk = source.m_chunks[record.chunk];
    for (u32 column = 0; column < target.m_components.size(); ++column) {
        const ComponentId id = target.m_components[column];
        const i32 srcColumn = source.ColumnOf(id);
        void* dst = target.Element(dstChunk, column, row);
        if (srcColumn >= 0) {
            std::memcpy(dst, source.Element(srcChunk, static_cast<u32>(srcColumn), record.row),
                        target.ColumnSize(column));
        } else {
            m_registry.Info(id).Construct(dst);
        }
        dstChunk.columnVersions[column] = m_version;
    }
    FreeRow(source, record.chunk, record.row);
    record.archetype = &target;
    record.chunk = chunkIndex;
    record.row = row;
}

void* World::AddRaw(Entity entity, ComponentId id) {
    const Record& record = RecordOf(entity);
    if (record.archetype->ColumnOf(id) < 0) {
        MoveEntity(entity, *Transition(record.archetype, id, true));
    }
    return GetRaw(entity, id, true);
}

void World::RemoveRaw(Entity entity, ComponentId id) {
    const Record& record = RecordOf(entity);
    if (record.archetype->ColumnOf(id) >= 0) {
        MoveEntity(entity, *Transition(record.archetype, id, false));
    }
}

bool World::HasRaw(Entity entity, ComponentId id) const {
    return IsAlive(entity) && m_records[entity.index].archetype->ColumnOf(id) >= 0;
}

void* World::GetRaw(Entity entity, ComponentId id, bool markChanged) {
    if (!IsAlive(entity)) {
        return nullptr;
    }
    const Record& record = m_records[entity.index];
    const i32 column = record.archetype->ColumnOf(id);
    if (column < 0) {
        return nullptr;
    }
    Chunk& chunk = record.archetype->m_chunks[record.chunk];
    if (markChanged) {
        chunk.columnVersions[static_cast<u32>(column)] = m_version;
    }
    return record.archetype->Element(chunk, static_cast<u32>(column), record.row);
}

void World::ReleaseEmptyArchetypes() {
    for (auto& archetype : m_archetypes) {
        archetype->m_addEdges.clear();
        archetype->m_removeEdges.clear();
    }
    std::erase_if(m_archetypes, [this](const std::unique_ptr<Archetype>& archetype) {
        if (archetype.get() == m_root || archetype->EntityCount() != 0) {
            return false;
        }
        m_byMask.erase(archetype->Mask());
        return true;
    });
}

bool World::UsesComponent(ComponentId id) const {
    return std::any_of(m_archetypes.begin(), m_archetypes.end(),
                       [id](const std::unique_ptr<Archetype>& archetype) { return archetype->Mask().test(id); });
}

usize World::ChunkCount() const {
    usize count = 0;
    for (const auto& archetype : m_archetypes) {
        count += archetype->Chunks().size();
    }
    return count;
}

void World::CollectMemoryStats(std::vector<AllocatorStats>& out) const {
    out.push_back(StatsOf(m_chunkPool, "ECS chunk pool", MemoryTag::Ecs));
    AllocatorStats rows;
    rows.name = "ECS chunk rows";
    rows.tag = MemoryTag::Ecs;
    for (const auto& archetype : m_archetypes) {
        usize rowBytes = sizeof(Entity);
        for (usize column = 0; column < archetype->Components().size(); ++column) {
            rowBytes += archetype->ColumnSize(static_cast<u32>(column));
        }
        rows.reservedBytes += archetype->Chunks().size() * kChunkSize;
        rows.usedBytes += static_cast<usize>(archetype->EntityCount()) * rowBytes;
    }
    out.push_back(rows);
}

} // namespace vt
