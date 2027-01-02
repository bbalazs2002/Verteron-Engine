#include "core/GameCodeController.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "asset/FileReader.h"
#include "core/Format.h"
#include "core/Log.h"
#include "platform/PlatformServices.h"

namespace vt::editor {

namespace {

constexpr f64 kBuildDebounceSeconds = 0.8;
// Workers for game code jobs (parallel queries): enough for typical game code without taking the whole
// browser thread pool.
constexpr u32 kMaxGameWorkers = 4;

bool IsSourcePath(const std::string& path) {
    if (path.rfind(kGameSourceDir, 0) != 0) {
        return false;
    }
    for (const char* extension : {".cpp", ".cc", ".h", ".hpp", ".inl"}) {
        const std::string_view ext(extension);
        if (path.size() > ext.size() && path.compare(path.size() - ext.size(), ext.size(), ext) == 0) {
            return true;
        }
    }
    return false;
}

} // namespace

GameCodeController::GameCodeController(EditorContext& context, const AssetNameResolver& assets)
    : m_context(context), m_assets(assets),
      m_jobs(std::make_unique<JobSystem>(ModuleLoader::IsSupported() ? std::min(JobSystem::DefaultWorkerCount(), kMaxGameWorkers) : 0u)),
      m_loader(std::make_unique<ModuleLoader>(HeapFor(MemoryTag::UserModule), m_jobs.get())),
      m_game(std::make_unique<GameCode>(context.GetWorld(), *m_loader, m_jobs.get())) {
    m_game->Host().SetInputMap(&context.GetInputMap()); // the context outlives this controller
}

GameCodeController::~GameCodeController() {
    m_game.reset(); // unloads the module before the loader goes
    m_loader.reset();
    m_jobs.reset();
}

bool GameCodeController::LoadFromProject(const std::string& root) {
    return LoadFile(root + "/" + kGameModulePath, false);
}

bool GameCodeController::LoadFile(const std::string& path, bool reload) {
    NativeFileReader files;
    const std::optional<std::string> text = files.ReadText(path); // whole file, bytes unchanged
    if (!text) {
        return false;
    }
    const std::vector<u8> bytes(text->begin(), text->end());
    if (!ModuleLoader::IsSupported()) {
        m_statusText = "Game code needs the web editor";
        return false;
    }
    std::string error;
    if (!m_game->BeginLoad(bytes, "game", error)) {
        VT_LOG_ERROR("game: {}", error);
        m_statusText = "Game code not loaded";
        m_context.SetStatus(reload ? "Game code reload failed (the previous version keeps running)" : "Game code failed to load");
        return false;
    }
    m_loadIsReload = reload;
    m_statusText = "Game code: compiling...";
    Poll(); // a synchronous compilation (or a very fast one) finishes at once
    return true;
}

bool GameCodeController::Poll() {
    std::string error;
    switch (m_game->PollLoad(error)) {
    case GameCode::LoadProgress::Idle:
    case GameCode::LoadProgress::Compiling:
        return false;
    case GameCode::LoadProgress::Failed:
        VT_LOG_ERROR("game: {}", error);
        m_statusText = "Game code not loaded";
        m_context.SetStatus(m_loadIsReload ? "Game code reload failed (the previous version keeps running)" : "Game code failed to load");
        return true;
    case GameCode::LoadProgress::Ready:
        FinishLoad();
        return true;
    }
    return false;
}

void GameCodeController::FinishLoad() {
    if (m_context.Mode() != EditorMode::Edit) {
        m_context.Stop(); // the Play snapshot refers to the old component ids
        m_context.SetStatus("Play stopped for the game code reload");
    }
    std::string error;
    std::vector<std::string> warnings;
    if (!m_game->FinishLoad(error, &warnings)) {
        VT_LOG_ERROR("game: {}", error);
        m_statusText = "Game code not loaded";
        m_context.SetStatus(m_loadIsReload ? "Game code reload failed (the previous version keeps running)" : "Game code failed to load");
        return;
    }
    for (const std::string& warning : warnings) {
        VT_LOG_WARN("game: {}", warning);
    }
    ApplyPending();
    if (m_loadIsReload) {
        m_context.Undo().Clear(); // undo entries hold component ids of the old module
        m_context.SetStatus("Game code reloaded");
    }
    m_statusText = Format("Game code: {} components, {} systems", m_game->Host().Components().size(),
                          m_game->Host().Systems().size());
    m_context.MarkSceneChanged();
}

void GameCodeController::OnFilesChanged(const std::string& root, const std::vector<std::string>& paths, f64 now) {
    bool moduleChanged = false;
    bool sourcesChanged = false;
    for (const std::string& path : paths) {
        moduleChanged = moduleChanged || path == kGameModulePath;
        sourcesChanged = sourcesChanged || IsSourcePath(path);
    }
    if (moduleChanged) {
        LoadFile(root + "/" + kGameModulePath, true);
    }
    if (sourcesChanged && m_autoBuild) {
        m_buildAt = now + kBuildDebounceSeconds;
    }
}

std::string_view GameCodeController::StarterCode() {
    static constexpr std::string_view kTemplate =
#include "core/GameTemplate.inc"
        ;
    return kTemplate;
}

std::string_view GameCodeController::StarterInputMap() {
    static constexpr std::string_view kTemplate =
#include "core/InputTemplate.inc"
        ;
    return kTemplate;
}

std::string GameCodeController::WriteStarterInputMap(const std::string& root) {
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path path = fs::path(root) / kInputMapPath;
    if (fs::exists(path, error)) {
        return {};
    }
    fs::create_directories(path.parent_path(), error);
    NativeFileWriter writer;
    if (!writer.WriteText(path.string(), StarterInputMap())) {
        VT_LOG_WARN("game: could not write the starter input map {}", kInputMapPath);
        return {};
    }
    return kInputMapPath;
}

std::string GameCodeController::WriteStarterCode(const std::string& root) {
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path sources = fs::path(root) / "src";
    if (fs::exists(sources, error)) {
        for (const fs::directory_entry& entry : fs::recursive_directory_iterator(sources, error)) {
            if (entry.is_regular_file(error) && IsSourcePath("src/" + entry.path().filename().string())) {
                return {}; // the project has game code
            }
        }
    }
    const std::string path = std::string(kGameSourceDir) + "game.cpp";
    NativeFileWriter writer;
    fs::create_directories(sources, error);
    if (!writer.WriteText(root + "/" + path, StarterCode())) {
        VT_LOG_WARN("game: could not write the starter code {}", path);
        return {};
    }
    return path;
}

std::string GameCodeController::OutdatedModule(const std::string& root, const std::string& engineVersion) {
    namespace fs = std::filesystem;
    std::error_code error;
    if (engineVersion.empty() || !fs::is_regular_file(fs::path(root) / kGameModulePath, error)) {
        return {};
    }
    bool sources = false;
    const fs::path sourceDir = fs::path(root) / "src";
    if (fs::is_directory(sourceDir, error)) {
        for (fs::recursive_directory_iterator it(sourceDir, error), end; !error && it != end; it.increment(error)) {
            if (it->is_regular_file(error) && IsSourcePath(it->path().lexically_relative(root).generic_string())) {
                sources = true;
                break;
            }
        }
    }
    if (!sources) {
        return {}; // nothing to build it from (a module made with the SDK): it runs as it is
    }
    NativeFileReader files;
    std::string stamp = files.ReadText(root + "/" + kGameModuleStampPath).value_or(std::string());
    while (!stamp.empty() && (stamp.back() == '\n' || stamp.back() == '\r' || stamp.back() == ' ')) {
        stamp.pop_back();
    }
    if (stamp == engineVersion) {
        return {};
    }
    return stamp.empty() ? std::string("none") : stamp;
}

bool GameCodeController::TakeBuildRequest(f64 now) {
    if (m_buildAt < 0.0 || now < m_buildAt) {
        return false;
    }
    m_buildAt = -1.0;
    return true;
}

void GameCodeController::Unload() {
    m_game->Unload();
    m_pending.clear();
    m_playing = false;
    m_statusText.clear();
}

void GameCodeController::Tick(f32 deltaSeconds) {
    ScriptHost& host = m_game->Host();
    const EditorMode mode = m_context.Mode();
    EditorContext::GameMouse& mouse = m_context.GetGameMouse();
    if (mode == EditorMode::Edit) {
        mouse.focused = false;
        if (m_playing) {
            ReleaseMouseButtons();
            m_playing = false;
            host.ClearKeys();
            host.EndInputFrame();
            if (platform::IsPointerLocked()) {
                platform::SetPointerLock(false); // Stop gives the pointer back
            }
        }
        mouse.delta = glm::vec2(0.0f);
        mouse.wheel = 0.0f;
        return;
    }
    if (!m_playing) {
        m_playing = true;
        mouse.focused = true; // Play gives the game the input
        m_game->BeginPlay();
    }
    if (mode != EditorMode::Play || !m_game->Loaded()) {
        mouse.delta = glm::vec2(0.0f); // paused: movement does not pile up for the resume
        mouse.wheel = 0.0f;
        return;
    }
    // The mouse over the viewport (written by the Viewport panel during the previous UI frame).
    InputState& input = host.Input();
    const bool locked = platform::IsPointerLocked();
    // While the pointer is locked the browser keeps Escape for itself and only the lost lock arrives: with Shift
    // held (Shift+Esc) that is the editor's key, not the game's.
    const bool lockLost = m_wasLocked && !locked;
    m_wasLocked = locked;
    if (lockLost && mouse.focused && input.KeyDown(16)) {
        ReleaseInput();
        return;
    }
    host.SetPointerLocked(locked);
    input.SetMousePosition(mouse.position, mouse.inside || locked);
    // The buttons went in with their events (OnMouseButton).
    input.AddMouseDelta(mouse.delta);
    input.AddWheel(glm::vec2(0.0f, mouse.wheel));
    mouse.delta = glm::vec2(0.0f);
    mouse.wheel = 0.0f;
    std::string error;
    if (!m_game->Update(deltaSeconds, error)) {
        VT_LOG_ERROR("game: {}", error);
        m_statusText = "Game code stopped: " + error;
        m_context.SetStatus("Game code stopped (see the Output Log)");
    }
    host.EndInputFrame(); // pressed/released and the movement were this frame's
    if (const std::optional<bool> lock = host.TakePointerLockRequest()) {
        if (mouse.focused || !*lock) {
            platform::SetPointerLock(*lock); // without the focus the game cannot take the pointer
        }
    }
}

namespace {

bool OverImage(const EditorContext::GameMouse& mouse, glm::vec2 canvas) {
    const glm::vec2 local = canvas - mouse.imageOrigin;
    return local.x >= 0.0f && local.y >= 0.0f && local.x < mouse.imageSize.x && local.y < mouse.imageSize.y;
}

} // namespace

void GameCodeController::OnMouseMove(glm::vec2 canvas) {
    EditorContext::GameMouse& mouse = m_context.GetGameMouse();
    mouse.position = canvas - mouse.imageOrigin;
    const bool playing = m_playing && m_context.Mode() == EditorMode::Play;
    mouse.inside = playing && mouse.focused && !m_context.Blocked() && mouse.imageHovered && OverImage(mouse, canvas);
    UiPointer& pointer = m_context.GameUiPointer();
    pointer.position = mouse.position;
    pointer.inside = mouse.inside;
}

void GameCodeController::OnMouseButton(u32 button, bool down, glm::vec2 canvas) {
    if (button >= kInputMouseButtons) {
        return;
    }
    OnMouseMove(canvas);
    EditorContext::GameMouse& mouse = m_context.GetGameMouse();
    UiPointer& pointer = m_context.GameUiPointer();
    const auto which = static_cast<InputMouseButton>(button);
    if (!down) {
        if (mouse.held[button]) { // the release of a press the game got, wherever the pointer is now
            mouse.held[button] = false;
            m_game->Host().Input().SetMouseButton(which, false);
            if (button == 0) {
                pointer.down = false;
                pointer.released = true;
            }
        }
        return;
    }
    if (!m_playing || m_context.Mode() != EditorMode::Play || m_context.Blocked()) {
        return;
    }
    const bool over = platform::IsPointerLocked() || (mouse.imageHovered && OverImage(mouse, canvas));
    if (!over) {
        return;
    }
    if (!mouse.focused) {
        if (button == 0) { // this click only gives the input back to the game
            mouse.focused = true;
            mouse.inside = true;
            pointer.inside = true;
            m_context.SetStatus("The game has the mouse and keyboard: Shift+Esc gives them back");
        }
        return;
    }
    mouse.held[button] = true;
    m_game->Host().Input().SetMouseButton(which, true);
    if (button == 0) {
        pointer.down = true;
        pointer.pressed = true;
    }
}

void GameCodeController::OnMouseWheel(f32 notches) {
    const EditorContext::GameMouse& mouse = m_context.GetGameMouse();
    if (m_playing && mouse.focused && (mouse.inside || platform::IsPointerLocked())) {
        m_context.GetGameMouse().wheel += notches;
    }
}

void GameCodeController::OnKey(u32 keyCode, bool down) {
    if (m_playing && (m_context.GetGameMouse().focused || !down)) {
        m_game->Host().SetKeyDown(keyCode, down);
    }
}

void GameCodeController::ReleaseMouseButtons() {
    EditorContext::GameMouse& mouse = m_context.GetGameMouse();
    for (u32 b = 0; b < kInputMouseButtons; ++b) {
        if (mouse.held[b]) {
            mouse.held[b] = false;
            m_game->Host().Input().SetMouseButton(static_cast<InputMouseButton>(b), false);
        }
    }
    UiPointer& pointer = m_context.GameUiPointer();
    pointer.down = false;
    pointer.inside = false;
    pointer.ClearEdges();
}

bool GameCodeController::ReleaseInput() {
    EditorContext::GameMouse& mouse = m_context.GetGameMouse();
    if (!m_playing || !mouse.focused) {
        return false;
    }
    mouse.focused = false;
    mouse.inside = false;
    mouse.delta = glm::vec2(0.0f);
    mouse.wheel = 0.0f;
    ReleaseMouseButtons();
    m_game->Host().ClearKeys();
    if (platform::IsPointerLocked()) {
        platform::SetPointerLock(false);
    }
    m_context.SetStatus("The editor has the mouse and keyboard: click the viewport to return to the game");
    return true;
}

void GameCodeController::SetPendingComponents(std::vector<PendingComponent> pending) {
    m_pending = std::move(pending);
    ApplyPending();
}

void GameCodeController::ApplyPending() {
    World& world = m_context.GetWorld();
    std::vector<std::string> warnings;
    auto it = std::remove_if(m_pending.begin(), m_pending.end(), [&](const PendingComponent& item) {
        if (!world.IsAlive(item.entity)) {
            return true; // the entity is gone: nothing to keep
        }
        if (!world.Registry().FindByName(item.type)) {
            return false;
        }
        AddSceneComponent(world, item.entity, item.component, m_assets, item.localIds.get(), &warnings);
        return true;
    });
    m_pending.erase(it, m_pending.end());
    for (const std::string& warning : warnings) {
        VT_LOG_WARN("game: {}", warning);
    }
}

} // namespace vt::editor
