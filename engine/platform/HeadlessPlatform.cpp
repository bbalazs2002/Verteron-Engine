// Native platform without a window: runs a fixed number of frames. Used for native builds without a
// GPU backend (tests, tools). A windowed SDL3 platform is added together with the Dawn backend.

#include <chrono>

#include "core/Log.h"
#include "platform/Application.h"

namespace vt {

int RunApplication(IApplication& app, const PlatformConfig& config) {
    constexpr u32 kWidth = 1280;
    constexpr u32 kHeight = 720;
    if (!app.Init(kWidth, kHeight)) {
        VT_LOG_ERROR("Application initialization failed");
        app.Shutdown();
        return 1;
    }
    const auto start = std::chrono::steady_clock::now();
    auto previous = start;
    for (u64 i = 0; i < config.headlessFrames; ++i) {
        const auto now = std::chrono::steady_clock::now();
        FrameInfo frame;
        frame.timeSeconds = std::chrono::duration<f64>(now - start).count();
        frame.deltaSeconds = std::chrono::duration<f32>(now - previous).count();
        frame.frameIndex = i;
        previous = now;
        if (!app.Frame(frame)) {
            break;
        }
    }
    app.Shutdown();
    return 0;
}

} // namespace vt

// ---- Platform services: in-memory stand-ins -------------------------------------------------------------

#include <map>
#include <mutex>

#include "platform/PlatformServices.h"

namespace vt::platform {

namespace {
struct HeadlessServices {
    std::mutex mutex;
    std::map<std::string, std::string, std::less<>> settings;
    std::string clipboard;
};
HeadlessServices& Services() {
    static HeadlessServices services;
    return services;
}
} // namespace

void SetCursorShape(CursorShape) {}

void SetClipboardText(std::string_view text) {
    const std::lock_guard lock(Services().mutex);
    Services().clipboard = std::string(text);
}

void SetCopyCandidate(std::string_view) {}

std::optional<std::string> TakePastedText() {
    return std::nullopt;
}

f32 DevicePixelRatio() {
    return 1.0f;
}

ScreenSize Screen() {
    return ScreenSize{1920, 1080};
}

std::optional<std::string> LoadSetting(std::string_view key) {
    const std::lock_guard lock(Services().mutex);
    const auto it = Services().settings.find(key);
    return it != Services().settings.end() ? std::optional<std::string>(it->second) : std::nullopt;
}

void SaveSetting(std::string_view key, std::string_view value) {
    const std::lock_guard lock(Services().mutex);
    Services().settings[std::string(key)] = std::string(value);
}

std::string QueryParameter(std::string_view) {
    return {};
}

namespace {
bool g_fullscreen = false;
}

bool IsFullscreen() {
    return g_fullscreen;
}

void SetFullscreen(bool on) {
    g_fullscreen = on;
}

namespace {
bool g_pointerLocked = false;
}

bool IsPointerLocked() {
    return g_pointerLocked;
}

void SetPointerLock(bool locked) {
    g_pointerLocked = locked;
}

} // namespace vt::platform
