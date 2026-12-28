#pragma once

// An archetype stores every entity that has exactly the same set of components, in fixed-size
// chunks with one column per component (structure of arrays). Rows are kept dense across the whole
// archetype: removing a row moves the archetype's last row into the hole, so only the last chunk is
// ever partially filled and an empty chunk is returned to the pool immediately (no fragmentation).

#include <array>
#include <bitset>
#include <unordered_map>
#include <vector>

#include "core/Base.h"
#include "ecs/ComponentRegistry.h"
#include "ecs/Entity.h"

namespace vt {

using ComponentMask = std::bitset<kMaxComponents>;

constexpr usize kChunkSize = 16 * 1024;
constexpr usize kChunkAlignment = 64;

struct Chunk {
    u8* memory = nullptr;
    u32 count = 0;
    std::vector<u32> columnVersions; // world version of the last mutable access, per column
};

class Archetype {
public:
    Archetype(const ComponentRegistry& registry, const ComponentMask& mask);

    const ComponentMask& Mask() const { return m_mask; }
    const std::vector<ComponentId>& Components() const { return m_components; }
    u32 Capacity() const { return m_capacity; }
    u32 EntityCount() const { return m_entityCount; }
    std::vector<Chunk>& Chunks() { return m_chunks; }
    const std::vector<Chunk>& Chunks() const { return m_chunks; }

    // Column index of a component in this archetype, or -1.
    i32 ColumnOf(ComponentId id) const { return m_columnOf[id]; }
    u32 ColumnSize(u32 column) const { return m_columnSizes[column]; }

    Entity* Entities(Chunk& chunk) const { return reinterpret_cast<Entity*>(chunk.memory); }
    const Entity* Entities(const Chunk& chunk) const { return reinterpret_cast<const Entity*>(chunk.memory); }
    u8* Column(Chunk& chunk, u32 column) const { return chunk.memory + m_columnOffsets[column]; }
    u8* Element(Chunk& chunk, u32 column, u32 row) const {
        return Column(chunk, column) + static_cast<usize>(row) * m_columnSizes[column];
    }

    // Cached transitions to the archetype with one component added / removed.
    std::unordered_map<ComponentId, Archetype*>& AddEdges() { return m_addEdges; }
    std::unordered_map<ComponentId, Archetype*>& RemoveEdges() { return m_removeEdges; }

private:
    friend class World;

    ComponentMask m_mask;
    std::vector<ComponentId> m_components; // sorted by id
    std::vector<u32> m_columnOffsets;
    std::vector<u32> m_columnSizes;
    std::array<i16, kMaxComponents> m_columnOf{};
    u32 m_capacity = 0;
    u32 m_entityCount = 0;
    std::vector<Chunk> m_chunks;
    std::unordered_map<ComponentId, Archetype*> m_addEdges;
    std::unordered_map<ComponentId, Archetype*> m_removeEdges;
};

} // namespace vt
