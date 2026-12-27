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
