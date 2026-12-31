#include "script/GameCode.h"

#include <algorithm>
#include <cstring>

#include "core/Format.h"
#include "core/Log.h"
#include "scene/SceneComponents.h"

namespace vt {

GameCode::GameCode(World& world, ModuleLoader& loader, JobSystem* jobs)
    : m_world(world), m_loader(loader), m_host(world, jobs) {
    // Engine components a module may look up by name.
    ComponentRegistry& registry = world.Registry();
    registry.Register<LocalTransform>();
    registry.Register<Parent>();
    registry.Register<MeshRenderer>();
    registry.Register<Light>();
    registry.Register<Name>();
    registry.Register<Spin>();
}

GameCode::~GameCode() {
    Unload();
}

std::vector<GameCode::CapturedComponent> GameCode::Capture() const {
    std::vector<CapturedComponent> captured;
    World& world = const_cast<World&>(m_world); // GetRaw(markChanged = false) does not modify
    std::vector<Entity> entities;
    world.ForEachEntity([&entities](Entity e) { entities.push_back(e); });
    for (const ComponentId id : m_host.Components()) {
        CapturedComponent item;
        item.info = world.Registry().Info(id);
        for (const Entity e : entities) {
            if (world.HasRaw(e, id)) {
                const auto* data = static_cast<const u8*>(world.GetRaw(e, id, false));
                item.values.emplace_back(e, std::vector<u8>(data, data + item.info.size));
            }
        }
        captured.push_back(std::move(item));
    }
    return captured;
}

void GameCode::Restore(const std::vector<CapturedComponent>& captured, std::vector<std::string>* warnings) {
    auto warn = [warnings](std::string text) {
        if (warnings != nullptr) {
            warnings->push_back(std::move(text));
        }
    };
    ComponentRegistry& registry = m_world.Registry();
    for (const CapturedComponent& old : captured) {
        if (old.values.empty()) {
            continue;
        }
        const std::optional<ComponentId> id = registry.FindByName(old.info.name);
        if (!id) {
            warn(Format("component '{}' no longer exists: removed from {} entities", old.info.name, old.values.size()));
            continue;
        }
        const ComponentInfo& info = registry.Info(*id);
        // Fields are matched by name; a field whose type changed starts from its default value.
        std::vector<std::pair<const FieldInfo*, const FieldInfo*>> matches;
        for (const FieldInfo& newField : info.fields) {
            const auto it = std::find_if(old.info.fields.begin(), old.info.fields.end(),
                                         [&](const FieldInfo& f) { return f.name == newField.name; });
            if (it == old.info.fields.end()) {
                continue;
            }
            if (it->type != newField.type || (it->type != FieldType::String && it->size != newField.size)) {
                warn(Format("{}.{}: type changed, reset to the default", info.name, newField.name));
                continue;
            }
            matches.emplace_back(&*it, &newField);
        }
        for (const FieldInfo& oldField : old.info.fields) {
            const bool kept = std::any_of(info.fields.begin(), info.fields.end(),
                                          [&](const FieldInfo& f) { return f.name == oldField.name; });
            if (!kept) {
                warn(Format("{}.{}: field removed", info.name, oldField.name));
            }
        }
        for (const auto& [entity, bytes] : old.values) {
            if (!m_world.IsAlive(entity)) {
                continue;
            }
            auto* data = static_cast<u8*>(m_world.AddRaw(entity, *id)); // default-constructed
            for (const auto& [from, to] : matches) {
                const u32 size = std::min(from->size, to->size);
                std::memcpy(data + to->offset, bytes.data() + from->offset, size);
                if (to->type == FieldType::String) {
                    data[to->offset + to->size - 1] = 0; // a shorter string field keeps its terminator
                }
            }
        }
    }
}

bool GameCode::Register(ModuleHandle module, std::string& error) {
    const ModuleCallResult result = m_loader.Register(module, m_host.Host());
    if (!result.ok || result.value < 0) {
        error = result.ok ? Format("vt_module_register returned {}", result.value) : result.error;
        m_host.ClearRegistrations();
        return false;
    }
    return true;
}

bool GameCode::Load(std::span<const u8> wasm, std::string_view name, std::string& error,
                    std::vector<std::string>* warnings) {
    // 1. Instantiate the new module first: a module that cannot even be loaded changes nothing.
    const ModuleHandle next = m_loader.Load(wasm, name, error);
    if (next.IsNull()) {
        return false;
    }
    return Adopt(next, wasm, name, error, warnings);
}

bool GameCode::BeginLoad(std::span<const u8> wasm, std::string_view name, std::string& error) {
    if (!m_next.IsNull()) {
        m_loader.Unload(m_next); // a newer build replaces the one still compiling
        m_next = {};
    }
    m_next = m_loader.BeginLoad(wasm, name, error);
    if (m_next.IsNull()) {
        return false;
    }
    m_nextBytes.assign(wasm.begin(), wasm.end());
    m_nextName = name;
    return true;
}

GameCode::LoadProgress GameCode::PollLoad(std::string& error) {
    if (m_next.IsNull()) {
        return LoadProgress::Idle;
    }
    switch (m_loader.Poll(m_next, error)) {
    case ModuleState::Compiling:
        return LoadProgress::Compiling;
    case ModuleState::Ready:
        return LoadProgress::Ready;
    case ModuleState::Failed:
        break;
    }
    m_next = {}; // the loader already dropped it
    m_nextBytes.clear();
    m_nextName.clear();
    return LoadProgress::Failed;
}

bool GameCode::FinishLoad(std::string& error, std::vector<std::string>* warnings) {
    if (m_next.IsNull() || !m_loader.IsLoaded(m_next)) {
        error = "no module is ready to load";
        return false;
    }
    const ModuleHandle next = m_next;
    const std::vector<u8> bytes = std::move(m_nextBytes);
    const std::string name = std::move(m_nextName);
    m_next = {};
    m_nextBytes.clear();
    m_nextName.clear();
    return Adopt(next, bytes, name, error, warnings);
}

bool GameCode::Adopt(ModuleHandle next, std::span<const u8> wasm, std::string_view name, std::string& error,
                     std::vector<std::string>* warnings) {
    // 2. Take the old module out, keeping the state of its components.
    const std::vector<CapturedComponent> captured = Capture();
    m_host.ClearRegistrations();
    if (!m_module.IsNull()) {
        m_loader.Unload(m_module);
        m_module = {};
    }
    // 3. The new module registers its components and systems.
    if (!Register(next, error)) {
        m_loader.Unload(next);
        error = Format("module '{}': {}", name, error);
        // Fall back to the previous module (if there was one) with its state.
        if (!m_bytes.empty()) {
            std::string fallbackError;
            const ModuleHandle previous = m_loader.Load(m_bytes, m_name, fallbackError);
            if (!previous.IsNull() && Register(previous, fallbackError)) {
                m_module = previous;
                Restore(captured, nullptr);
            } else {
                if (!previous.IsNull()) {
                    m_loader.Unload(previous);
                }
                VT_LOG_ERROR("game: the previous module could not be restored: {}", fallbackError);
                m_bytes.clear();
                m_name.clear();
            }
        }
        return false;
    }
    m_module = next;
    m_name = name;
    m_bytes.assign(wasm.begin(), wasm.end());
    Restore(captured, warnings);
    m_failed = false;
    VT_LOG_INFO("game: '{}' loaded: {} components, {} systems", m_name, m_host.Components().size(),
                m_host.Systems().size());
    return true;
}

void GameCode::Unload() {
    if (!m_next.IsNull()) {
        m_loader.Unload(m_next);
        m_next = {};
        m_nextBytes.clear();
        m_nextName.clear();
    }
    m_host.ClearRegistrations();
    if (!m_module.IsNull()) {
        m_loader.Unload(m_module);
        m_module = {};
    }
    m_bytes.clear();
    m_name.clear();
}

void GameCode::BeginPlay(bool clearInput) {
    m_frame = VtFrame{};
    m_started = false;
    m_failed = false;
    m_host.ResetGameFlow();
    if (clearInput) {
        m_host.ClearKeys();
    }
}

bool GameCode::Update(f32 deltaSeconds, std::string& error) {
    if (m_module.IsNull() || m_failed) {
        return true;
    }
    m_frame.unscaledDeltaTime = std::clamp(deltaSeconds, 0.0f, 0.1f);
    m_frame.deltaTime = m_frame.unscaledDeltaTime * m_host.TimeScale();
    if (!m_started) {
        m_started = true;
        m_frame.deltaTime = 0.0f;
        m_frame.unscaledDeltaTime = 0.0f;
        if (!m_host.RunPhase(VT_PHASE_START, m_frame, error)) {
            m_failed = true;
            m_loader.ResetStacks(m_module); // the trap left the module's stack pointer where it was
            return false;
        }
    }
    if (!m_host.RunPhase(VT_PHASE_UPDATE, m_frame, error) || !m_host.RunPhase(VT_PHASE_LATE_UPDATE, m_frame, error)) {
        m_failed = true;
        m_loader.ResetStacks(m_module);
        return false;
    }
    m_frame.time += static_cast<double>(m_frame.deltaTime);
    ++m_frame.frame;
    return true;
}

} // namespace vt
