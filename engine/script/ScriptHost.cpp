#include "script/ScriptHost.h"

#include <cstring>

#include "core/Format.h"
#include "core/Log.h"
#include "module/ModuleLoader.h"

namespace vt {

namespace {

Entity ToEntity(const VtEntity* entity) {
    return entity != nullptr ? Entity{entity->index, entity->generation} : kNullEntity;
}

// A bounded copy of a module string (the module may pass anything).
std::string ModuleString(const char* text, usize limit = 256) {
    if (text == nullptr) {
        return {};
    }
    return std::string(text, ::strnlen(text, limit));
}

constexpr u32 kMaxQueries = 64;

} // namespace

ScriptHost::ScriptHost(World& world) : m_world(world) {
    m_host.abiVersion = VT_MODULE_ABI_VERSION;
    m_host.context = this;
    m_host.log = &Log;
    m_host.componentRegister = &ComponentRegister;
    m_host.componentFind = &ComponentFind;
    m_host.systemRegister = &SystemRegister;
    m_host.queryBegin = &QueryBegin;
    m_host.queryNext = &QueryNext;
    m_host.queryEnd = &QueryEnd;
    m_host.entityCreate = &EntityCreate;
    m_host.entityDestroy = &EntityDestroy;
    m_host.entityAlive = &EntityAlive;
    m_host.componentGet = &ComponentGet;
    m_host.componentAdd = &ComponentAdd;
    m_host.componentRemove = &ComponentRemove;
    m_host.keyDown = &KeyDown;
}

ScriptHost::~ScriptHost() {
    ClearRegistrations();
}

void ScriptHost::Log(void*, i32 level, const char* message) {
    const std::string text = ModuleString(message, 2048);
    if (level >= 4) {
        VT_LOG_ERROR("game: {}", text);
    } else if (level == 3) {
        VT_LOG_WARN("game: {}", text);
    } else {
        VT_LOG_INFO("game: {}", text);
    }
}

i32 ScriptHost::ComponentRegister(void* context, const VtComponentDesc* desc) {
    ScriptHost& self = Self(context);
    if (desc == nullptr || desc->fieldCount > 64) {
        VT_LOG_ERROR("game: invalid component description");
        return -1;
    }
    RuntimeComponentDesc runtime;
    runtime.name = ModuleString(desc->name, 128);
    runtime.version = desc->version;
    runtime.size = desc->size;
    runtime.alignment = desc->alignment;
    for (u32 i = 0; i < desc->fieldCount; ++i) {
        const VtFieldDesc& field = desc->fields[i];
        RuntimeFieldDesc out;
        out.name = ModuleString(field.name, 64);
        out.type = static_cast<FieldType>(field.type <= static_cast<u32>(FieldType::String) ? field.type : 0);
        out.offset = field.offset;
        out.size = field.size;
        out.attributes.hasRange = (field.flags & VT_FIELD_RANGE) != 0;
        out.attributes.rangeMin = field.rangeMin;
        out.attributes.rangeMax = field.rangeMax;
        out.attributes.hidden = (field.flags & VT_FIELD_HIDDEN) != 0;
        out.attributes.readOnly = (field.flags & VT_FIELD_READ_ONLY) != 0;
        out.attributes.color = (field.flags & VT_FIELD_COLOR) != 0;
        out.attributes.enumNames = field.enumNames; // copied by RegisterRuntime
        runtime.fields.push_back(std::move(out));
    }
    if (desc->defaults != nullptr && desc->size <= 4096) {
        const auto* bytes = static_cast<const u8*>(desc->defaults);
        runtime.defaults.assign(bytes, bytes + desc->size);
    }
    std::string error;
    const std::optional<ComponentId> id = self.m_world.Registry().RegisterRuntime(runtime, error);
    if (!id) {
        VT_LOG_ERROR("game: {}", error);
        return -1;
    }
    self.m_components.push_back(*id);
    return *id;
}

i32 ScriptHost::ComponentFind(void* context, const char* name) {
    const std::optional<ComponentId> id = Self(context).m_world.Registry().FindByName(ModuleString(name, 128));
    return id ? static_cast<i32>(*id) : -1;
}

i32 ScriptHost::SystemRegister(void* context, const char* name, u32 phase, VtSystemFn function, void* user) {
    ScriptHost& self = Self(context);
    if (function == nullptr || phase > VT_PHASE_LATE_UPDATE) {
        VT_LOG_ERROR("game: system '{}' has no function or an unknown phase", ModuleString(name));
        return -1;
    }
    self.m_systems.push_back(System{ModuleString(name, 64), phase, static_cast<u32>(reinterpret_cast<uintptr_t>(function)),
                                    static_cast<u32>(reinterpret_cast<uintptr_t>(user))});
    return 0;
}

bool ScriptHost::ValidComponent(u32 component) const {
    return component < kMaxComponents && m_world.Registry().IsRegistered(static_cast<ComponentId>(component));
}

u32 ScriptHost::QueryBegin(void* context, const u32* components, u32 count, u32 writeMask) {
    ScriptHost& self = Self(context);
    if (components == nullptr || count == 0 || count > VT_QUERY_MAX_COMPONENTS) {
        return 0;
    }
    ComponentMask required;
    std::array<ComponentId, VT_QUERY_MAX_COMPONENTS> ids{};
    for (u32 i = 0; i < count; ++i) {
        if (!self.ValidComponent(components[i])) {
            return 0;
        }
        ids[i] = static_cast<ComponentId>(components[i]);
        required.set(ids[i]);
    }
    u32 slot = 0;
    while (slot < self.m_queries.size() && self.m_queries[slot].active) {
        ++slot;
    }
    if (slot == self.m_queries.size()) {
        if (slot >= kMaxQueries) {
            VT_LOG_ERROR("game: too many open queries (missing queryEnd?)");
            return 0;
        }
        self.m_queries.emplace_back();
    }
    Query& query = self.m_queries[slot];
    query.active = true;
    query.next = 0;
    query.chunks.clear();
    const u32 version = self.m_world.Version();
    for (const auto& archetype : self.m_world.Archetypes()) {
        if ((archetype->Mask() & required) != required || archetype->EntityCount() == 0) {
            continue;
        }
        for (Chunk& chunk : archetype->Chunks()) {
            if (chunk.count == 0) {
                continue;
            }
            VtChunk out{};
            out.count = chunk.count;
            out.entities = reinterpret_cast<const VtEntity*>(archetype->Entities(chunk));
            for (u32 i = 0; i < count; ++i) {
                const auto column = static_cast<u32>(archetype->ColumnOf(ids[i]));
                if ((writeMask & (1u << i)) != 0) {
                    chunk.columnVersions[column] = version;
                }
                out.columns[i] = archetype->Column(chunk, column);
            }
            query.chunks.push_back(out);
        }
    }
    return slot + 1;
}

i32 ScriptHost::QueryNext(void* context, u32 query, VtChunk* chunk) {
    ScriptHost& self = Self(context);
    if (query == 0 || query > self.m_queries.size() || chunk == nullptr) {
        return 0;
    }
    Query& state = self.m_queries[query - 1];
    if (!state.active || state.next >= state.chunks.size()) {
        return 0;
    }
    *chunk = state.chunks[state.next++];
    return 1;
}

void ScriptHost::QueryEnd(void* context, u32 query) {
    ScriptHost& self = Self(context);
    if (query != 0 && query <= self.m_queries.size()) {
        self.m_queries[query - 1].active = false;
    }
}

void ScriptHost::EntityCreate(void* context, VtEntity* out) {
    // Creating is safe during a system: a new entity has no components, so no query can see it yet.
    const Entity entity = Self(context).m_world.Create();
    if (out != nullptr) {
        *out = VtEntity{entity.index, entity.generation};
    }
}

void ScriptHost::EntityDestroy(void* context, const VtEntity* entity) {
    ScriptHost& self = Self(context);
    const Entity e = ToEntity(entity);
    if (!self.m_world.IsAlive(e)) {
        return;
    }
    if (self.m_inSystem) {
        self.m_deferred.push_back(Deferred{Op::Destroy, e, 0, {}});
    } else {
        self.m_world.Destroy(e);
    }
}

i32 ScriptHost::EntityAlive(void* context, const VtEntity* entity) {
    return Self(context).m_world.IsAlive(ToEntity(entity)) ? 1 : 0;
}

void* ScriptHost::ComponentGet(void* context, const VtEntity* entity, u32 component, i32 write) {
    ScriptHost& self = Self(context);
    const Entity e = ToEntity(entity);
    if (!self.ValidComponent(component) || !self.m_world.IsAlive(e) ||
        !self.m_world.HasRaw(e, static_cast<ComponentId>(component))) {
        return nullptr;
    }
    return self.m_world.GetRaw(e, static_cast<ComponentId>(component), write != 0);
}

void ScriptHost::ComponentAdd(void* context, const VtEntity* entity, u32 component, const void* value) {
    ScriptHost& self = Self(context);
    const Entity e = ToEntity(entity);
    if (!self.ValidComponent(component) || !self.m_world.IsAlive(e)) {
        return;
    }
    const auto id = static_cast<ComponentId>(component);
    std::vector<u8> bytes;
    if (value != nullptr) {
        const u32 size = self.m_world.Registry().Info(id).size;
        bytes.assign(static_cast<const u8*>(value), static_cast<const u8*>(value) + size);
    }
    if (self.m_inSystem) {
        self.m_deferred.push_back(Deferred{Op::Add, e, id, std::move(bytes)});
        return;
    }
    void* slot = self.m_world.AddRaw(e, id);
    if (!bytes.empty()) {
        std::memcpy(slot, bytes.data(), bytes.size());
    }
}

void ScriptHost::ComponentRemove(void* context, const VtEntity* entity, u32 component) {
    ScriptHost& self = Self(context);
    const Entity e = ToEntity(entity);
    if (!self.ValidComponent(component) || !self.m_world.IsAlive(e)) {
        return;
    }
    const auto id = static_cast<ComponentId>(component);
    if (self.m_inSystem) {
        self.m_deferred.push_back(Deferred{Op::Remove, e, id, {}});
    } else if (self.m_world.HasRaw(e, id)) {
        self.m_world.RemoveRaw(e, id);
    }
}

i32 ScriptHost::KeyDown(void* context, u32 key) {
    return key < 256 && Self(context).m_keys.test(key) ? 1 : 0;
}

void ScriptHost::SetKeyDown(u32 key, bool down) {
    if (key < 256) {
        m_keys.set(key, down);
    }
}

void ScriptHost::ApplyDeferred() {
    std::vector<Deferred> pending;
    pending.swap(m_deferred);
    for (Deferred& item : pending) {
        if (!m_world.IsAlive(item.entity) ||
            (item.op != Op::Destroy && !m_world.Registry().IsRegistered(item.component))) {
            continue;
        }
        switch (item.op) {
        case Op::Destroy:
            m_world.Destroy(item.entity);
            break;
        case Op::Add: {
            void* slot = m_world.AddRaw(item.entity, item.component);
            if (!item.value.empty()) {
                std::memcpy(slot, item.value.data(), item.value.size());
            }
            break;
        }
        case Op::Remove:
            if (m_world.HasRaw(item.entity, item.component)) {
                m_world.RemoveRaw(item.entity, item.component);
            }
            break;
        }
    }
}

bool ScriptHost::RunPhase(u32 phase, const VtFrame& frame, std::string& error) {
    m_frame = frame;
    const u32 framePointer = static_cast<u32>(reinterpret_cast<uintptr_t>(&m_frame));
    for (usize i = 0; i < m_systems.size(); ++i) {
        const System system = m_systems[i]; // copy: the list must not be touched during the call
        if (system.phase != phase) {
            continue;
        }
        m_inSystem = true;
        std::string reason;
        const bool ok = ModuleLoader::CallFunction(system.function, system.user, framePointer, reason);
        m_inSystem = false;
        for (Query& query : m_queries) {
            query.active = false; // a system that forgot queryEnd (or trapped) must not leak its query
        }
        ApplyDeferred();
        if (!ok) {
            error = Format("system '{}': {}", system.name, reason);
            return false;
        }
    }
    return true;
}

void ScriptHost::ClearRegistrations() {
    m_systems.clear();
    m_deferred.clear();
    m_queries.clear();
    if (m_components.empty()) {
        return;
    }
    std::vector<Entity> entities;
    m_world.ForEachEntity([&entities](Entity e) { entities.push_back(e); });
    for (const ComponentId id : m_components) {
        for (const Entity e : entities) {
            if (m_world.HasRaw(e, id)) {
                m_world.RemoveRaw(e, id);
            }
        }
    }
    m_world.ReleaseEmptyArchetypes();
    for (const ComponentId id : m_components) {
        if (!m_world.UsesComponent(id)) {
            m_world.Registry().Unregister(id);
        } else {
            VT_LOG_ERROR("game: component '{}' is still in use and stays registered", m_world.Registry().Info(id).name);
        }
    }
    m_components.clear();
}

} // namespace vt
