#pragma once

// The ECS world: owns entities, archetypes and component chunks.

#include <cstring>
#include <memory>
#include <tuple>
#include <type_traits>
#include <utility>
#include <unordered_map>
#include <vector>

#include "core/Assert.h"
#include "core/Base.h"
#include "core/jobs/JobSystem.h"
#include "core/memory/Allocator.h"
#include "core/memory/MemoryStats.h"
#include "core/memory/PoolAllocator.h"
#include "ecs/Archetype.h"
#include "ecs/ComponentRegistry.h"
#include "ecs/Entity.h"

namespace vt {

template <typename... Ts>
class Query;

class World final : public IMemoryStatsSource {
public:
    explicit World(ComponentRegistry& registry, IAllocator& parent = HeapFor(MemoryTag::Ecs));
    ~World();
    VT_NON_MOVABLE(World);

    Entity Create();
    void Destroy(Entity entity);
    bool IsAlive(Entity entity) const;
    // Recreates `entity` with exactly this index and generation, without components (editor undo, Play
    // mode restore: references to it become valid again). The index must not be in use. Returns false if it is.
    bool Revive(Entity entity);
    // Components of a live entity.
    const ComponentMask& ComponentsOf(Entity entity) const;
    // Calls fn(Entity) for every live entity (archetype order). Do not create or destroy entities inside.
    template <typename Fn>
    void ForEachEntity(Fn&& fn) const {
        for (const auto& archetype : m_archetypes) {
            for (const Chunk& chunk : std::as_const(*archetype).Chunks()) {
                const Entity* entities = archetype->Entities(chunk);
                for (u32 row = 0; row < chunk.count; ++row) {
                    fn(entities[row]);
                }
            }
        }
    }

    // Adds (or overwrites) a component.
    template <ComponentType T>
    T& Add(Entity entity, const T& value = T{}) {
        const ComponentId id = m_registry.Register<T>();
        void* slot = AddRaw(entity, id);
        std::memcpy(slot, &value, sizeof(T));
        return *static_cast<T*>(slot);
    }

    template <ComponentType T>
    void Remove(Entity entity) {
        if (const auto id = m_registry.TryIdOf<T>()) {
            RemoveRaw(entity, *id);
        }
    }

    template <ComponentType T>
    bool Has(Entity entity) const {
        const auto id = m_registry.TryIdOf<T>();
        return id.has_value() && HasRaw(entity, *id);
    }

    // Mutable access marks the column as changed in the current world version.
    template <ComponentType T>
    T* Get(Entity entity) {
        const auto id = m_registry.TryIdOf<T>();
        return id ? static_cast<T*>(GetRaw(entity, *id, true)) : nullptr;
    }

    template <ComponentType T>
    const T* GetConst(Entity entity) const {
        const auto id = m_registry.TryIdOf<T>();
        return id ? static_cast<const T*>(const_cast<World*>(this)->GetRaw(entity, *id, false)) : nullptr;
    }

    // Query<const A, B>: iterates every entity that has all listed components.
    template <typename... Ts>
    Query<Ts...> Select() {
        return Query<Ts...>(*this);
    }

    // Type-erased access (editor, serialization, hot reload).
    void* AddRaw(Entity entity, ComponentId id);
    void RemoveRaw(Entity entity, ComponentId id);
    bool HasRaw(Entity entity, ComponentId id) const;
    void* GetRaw(Entity entity, ComponentId id, bool markChanged);

    // Change counter: advances at least once per frame, and whenever a change consumer (e.g. SceneSync) has
    // read the current state; change detection compares column versions against it.
    u32 Version() const { return m_version; }
    void AdvanceVersion() { ++m_version; }

    // Deletes archetypes that hold no entity (except the empty root) and clears transition caches.
    // Required before a component type is unregistered (user module unload).
    void ReleaseEmptyArchetypes();

    // True if any archetype (empty or not) still uses the component.
    bool UsesComponent(ComponentId id) const;

    usize EntityCount() const { return m_aliveCount; }
    usize ArchetypeCount() const { return m_archetypes.size(); }
    usize ChunkCount() const;
    const PoolAllocator& ChunkPool() const { return m_chunkPool; }
    ComponentRegistry& Registry() { return m_registry; }
    const std::vector<std::unique_ptr<Archetype>>& Archetypes() const { return m_archetypes; }

    // "ECS chunk pool": pool pages vs chunks in use; "ECS chunk rows": chunk bytes vs occupied rows.
    void CollectMemoryStats(std::vector<AllocatorStats>& out) const override;

private:
    template <typename...>
    friend class Query;

    struct Record {
        Archetype* archetype = nullptr;
        u32 chunk = 0;
        u32 row = 0;
        u32 generation = 1;
        u32 nextFree = 0;
        bool alive = false;
    };

    Archetype* FindOrCreateArchetype(const ComponentMask& mask);
    Archetype* Transition(Archetype* from, ComponentId id, bool add);
    // Appends a row for `entity`; returns {chunk, row}. Component data is left uninitialized.
    std::pair<u32, u32> AllocateRow(Archetype& archetype, Entity entity);
    // Removes a row by moving the archetype's last row into it.
    void FreeRow(Archetype& archetype, u32 chunk, u32 row);
    void MoveEntity(Entity entity, Archetype& target);
    const Record& RecordOf(Entity entity) const;

    ComponentRegistry& m_registry;
    PoolAllocator m_chunkPool;
    std::vector<std::unique_ptr<Archetype>> m_archetypes;
    std::unordered_map<ComponentMask, Archetype*> m_byMask;
    Archetype* m_root = nullptr;
    std::vector<Record> m_records;
    u32 m_freeHead = 0xFFFFFFFFu;
    usize m_aliveCount = 0;
    u32 m_version = 1;
};

// A typed view over all archetypes that contain every component in Ts.
// A `const T` element gives read-only access; a non-const T marks the column as changed.
template <typename... Ts>
class Query {
public:
    explicit Query(World& world) : m_world(world) {
        m_ids = {world.m_registry.template Register<std::remove_const_t<Ts>>()...};
        for (ComponentId id : m_ids) {
            m_required.set(id);
        }
    }

    // fn(Ts&...)
    template <typename Fn>
    void Each(Fn&& fn) {
        ForEachChunk([&](Archetype&, Chunk& chunk, Entity*, std::tuple<Ts*...> columns) {
            for (u32 row = 0; row < chunk.count; ++row) {
                std::apply([&](auto*... column) { fn(column[row]...); }, columns);
            }
        });
    }

    // fn(Entity, Ts&...)
    template <typename Fn>
    void EachWithEntity(Fn&& fn) {
        ForEachChunk([&](Archetype&, Chunk& chunk, Entity* entities, std::tuple<Ts*...> columns) {
            for (u32 row = 0; row < chunk.count; ++row) {
                std::apply([&](auto*... column) { fn(entities[row], column[row]...); }, columns);
            }
        });
    }

    // Like Each, but distributes chunks over the job system. fn must be safe to call concurrently.
    template <typename Fn>
    void ParallelEach(JobSystem& jobs, Fn&& fn) {
        struct Work {
            Chunk* chunk;
            std::tuple<Ts*...> columns;
        };
        std::vector<Work> work;
        ForEachChunk([&](Archetype&, Chunk& chunk, Entity*, std::tuple<Ts*...> columns) {
            work.push_back({&chunk, columns});
        });
        jobs.ParallelFor(static_cast<u32>(work.size()), 1, [&](u32 begin, u32 end) {
            for (u32 i = begin; i < end; ++i) {
                for (u32 row = 0; row < work[i].chunk->count; ++row) {
                    std::apply([&](auto*... column) { fn(column[row]...); }, work[i].columns);
                }
            }
        });
    }

    // Chunk-level iteration for change detection: fn(const Entity* entities, u32 count,
    // const std::array<u32, N>& versions, Ts*... columns). `versions` holds each column's last-write
    // version as it was before this call (non-const Ts mark their column as changed now).
    template <typename Fn>
    void EachChunk(Fn&& fn) {
        for (const auto& archetype : m_world.m_archetypes) {
            if ((archetype->Mask() & m_required) != m_required || archetype->EntityCount() == 0) {
                continue;
            }
            for (Chunk& chunk : archetype->Chunks()) {
                std::array<u32, sizeof...(Ts)> versions{};
                for (usize i = 0; i < sizeof...(Ts); ++i) {
                    versions[i] = chunk.columnVersions[static_cast<u32>(archetype->ColumnOf(m_ids[i]))];
                }
                const Entity* entities = archetype->Entities(chunk);
                std::apply([&](auto*... column) { fn(entities, chunk.count, versions, column...); },
                           Columns(*archetype, chunk));
            }
        }
    }

    usize Count() {
        usize count = 0;
        ForEachChunk([&](Archetype&, Chunk& chunk, Entity*, std::tuple<Ts*...>) { count += chunk.count; });
        return count;
    }

private:
    template <typename Fn>
    void ForEachChunk(Fn&& fn) {
        for (const auto& archetype : m_world.m_archetypes) {
            if ((archetype->Mask() & m_required) != m_required || archetype->EntityCount() == 0) {
                continue;
            }
            for (Chunk& chunk : archetype->Chunks()) {
                fn(*archetype, chunk, archetype->Entities(chunk), Columns(*archetype, chunk));
            }
        }
    }

    std::tuple<Ts*...> Columns(Archetype& archetype, Chunk& chunk) {
        return ColumnsImpl(archetype, chunk, std::index_sequence_for<Ts...>{});
    }

    template <usize... I>
    std::tuple<Ts*...> ColumnsImpl(Archetype& archetype, Chunk& chunk, std::index_sequence<I...>) {
        return std::tuple<Ts*...>{ColumnFor<Ts>(archetype, chunk, m_ids[I])...};
    }

    template <typename T>
    T* ColumnFor(Archetype& archetype, Chunk& chunk, ComponentId id) {
        const auto column = static_cast<u32>(archetype.ColumnOf(id));
        if constexpr (!std::is_const_v<T>) {
            chunk.columnVersions[column] = m_world.m_version;
        }
        return reinterpret_cast<T*>(archetype.Column(chunk, column));
    }

    World& m_world;
    std::array<ComponentId, sizeof...(Ts)> m_ids{};
    ComponentMask m_required;
};

} // namespace vt
