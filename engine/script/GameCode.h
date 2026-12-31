#pragma once

// The user's game module in a running world (Architecture 11.4, 11.5): loads it, runs its systems, and
// replaces it on a hot reload without losing the scene:
//   new module instantiated -> state of the old module's components captured (by component and field name)
//   -> old registrations taken back, old module unloaded -> new module registers -> state restored.
// If the new module fails at any step, the previous one is loaded again with its state, so a broken build
// never takes the game down. BeginLoad/PollLoad/FinishLoad do the same with a background compilation; the
// caller decides when to swap (FinishLoad), e.g. after stopping Play.

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "module/ModuleLoader.h"
#include "script/ScriptHost.h"

namespace vt {

class GameCode {
public:
    enum class LoadProgress : u8 { Idle, Compiling, Ready, Failed };

    // `jobs`: the job system the loader instantiates modules on (parallel queries); may be null.
    GameCode(World& world, ModuleLoader& loader, JobSystem* jobs = nullptr);
    ~GameCode();
    VT_NON_COPYABLE(GameCode);

    // Loads `wasm` (replacing the current module, if any). On failure the current module keeps running.
    // `warnings` receives state-transfer notes (dropped components or fields).
    bool Load(std::span<const u8> wasm, std::string_view name, std::string& error,
              std::vector<std::string>* warnings = nullptr);
    // Starts loading `wasm` in the background (replacing a load still in progress). The current module keeps
    // running until FinishLoad.
    bool BeginLoad(std::span<const u8> wasm, std::string_view name, std::string& error);
    // Compiling: call again later. Ready: call FinishLoad. Failed: `error` says why (the current module keeps
    // running). Idle: no load in progress.
    LoadProgress PollLoad(std::string& error);
    // Swaps in the module that PollLoad reported Ready (state transfer as in Load).
    bool FinishLoad(std::string& error, std::vector<std::string>* warnings = nullptr);
    bool Loading() const { return !m_next.IsNull(); }
    // Unloads the module (and a load in progress) and removes its components from the world.
    void Unload();

    bool Loaded() const { return !m_module.IsNull(); }
    const std::string& ModuleName() const { return m_name; }
    ScriptHost& Host() { return m_host; }
    const ScriptHost& Host() const { return m_host; }

    // Game time: BeginPlay resets it (and the time scale); the first Update after it runs the Start systems
    // first. A scene reset keeps the keys held (clearInput = false).
    void BeginPlay(bool clearInput = true);
    // Runs Start (once), Update and LateUpdate; the systems see deltaSeconds scaled by the module's time scale. On a trap the module's systems stop until the next BeginPlay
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
    // Replaces the current module with an instantiated one (capture, unregister, unload, register, restore).
    bool Adopt(ModuleHandle next, std::span<const u8> wasm, std::string_view name, std::string& error,
               std::vector<std::string>* warnings);

    World& m_world;
    ModuleLoader& m_loader;
    ScriptHost m_host;
    ModuleHandle m_module;
    std::string m_name;
    std::vector<u8> m_bytes; // of the loaded module, to fall back to after a failed reload
    ModuleHandle m_next;     // BeginLoad in progress
    std::vector<u8> m_nextBytes;
    std::string m_nextName;
    VtFrame m_frame{};
    bool m_started = false;
    bool m_failed = false;
};

} // namespace vt
