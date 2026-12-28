#pragma once

// The user's game module in a running world (Architecture 11.4, 11.5): loads it, runs its systems, and
// replaces it on a hot reload without losing the scene:
//   new module instantiated -> state of the old module's components captured (by component and field name)
//   -> old registrations taken back, old module unloaded -> new module registers -> state restored.
// If the new module fails at any step, the previous one is loaded again with its state, so a broken build
// never takes the game down.

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "module/ModuleLoader.h"
#include "script/ScriptHost.h"

namespace vt {

class GameCode {
public:
    GameCode(World& world, ModuleLoader& loader);
    ~GameCode();
    VT_NON_COPYABLE(GameCode);

    // Loads `wasm` (replacing the current module, if any). On failure the current module keeps running.
    // `warnings` receives state-transfer notes (dropped components or fields).
    bool Load(std::span<const u8> wasm, std::string_view name, std::string& error,
              std::vector<std::string>* warnings = nullptr);
    // Unloads the module and removes its components from the world.
    void Unload();

    bool Loaded() const { return !m_module.IsNull(); }
    const std::string& ModuleName() const { return m_name; }
    ScriptHost& Host() { return m_host; }
    const ScriptHost& Host() const { return m_host; }

    // Game time: BeginPlay resets it; the first Update after it runs the Start systems first.
    void BeginPlay();
    // Runs Start (once), Update and LateUpdate. On a trap the module's systems stop until the next BeginPlay
    // or Load, and the reason is returned.
    bool Update(f32 deltaSeconds, std::string& error);
    // A system trapped since the last BeginPlay/Load.
    bool Failed() const { return m_failed; }

private:
    struct CapturedComponent {
        ComponentInfo info; // copy: keeps its field names alive after the type is unregistered
        std::vector<std::pair<Entity, std::vector<u8>>> values;
    };

    std::vector<CapturedComponent> Capture() const;
    void Restore(const std::vector<CapturedComponent>& captured, std::vector<std::string>* warnings);
    // Registers an instantiated module; on failure takes back what it registered.
    bool Register(ModuleHandle module, std::string& error);

    World& m_world;
    ModuleLoader& m_loader;
    ScriptHost m_host;
    ModuleHandle m_module;
    std::string m_name;
    std::vector<u8> m_bytes; // of the loaded module, to fall back to after a failed reload
    VtFrame m_frame{};
    bool m_started = false;
    bool m_failed = false;
};

} // namespace vt
