#pragma once

// Application contract driven by the platform layer (the thesis' IGraphicsApp, without SDL types).

#include <string>

#include "core/Base.h"
#include "platform/Event.h"

namespace vt {

struct FrameInfo {
    f64 timeSeconds = 0.0;  // since the application started
    f32 deltaSeconds = 0.0f; // since the previous frame (clamped)
    u64 frameIndex = 0;
};

class IApplication {
public:
    virtual ~IApplication() = default;

    // Called once before the first frame. Returning false stops the application.
    virtual bool Init(u32 width, u32 height) = 0;
    // Called once per display frame. Returning false stops the application.
    virtual bool Frame(const FrameInfo& frame) = 0;
    virtual void OnEvent(const Event& event) = 0;
    // Web: true makes the platform suppress the browser's default key actions (Backspace, Tab, Ctrl+S, ...)
    // except copy/cut/paste and developer keys, so that an editor UI receives them.
    virtual bool CapturesKeyboard() const { return false; }
    // Called once when the application stops; must release every resource it owns.
    virtual void Shutdown() = 0;
};

struct PlatformConfig {
    std::string canvasSelector = "#canvas"; // web: CSS selector of the canvas element
    u32 headlessFrames = 3;                   // native headless platform: frames to run
};

// Runs the application. Web: returns immediately after scheduling the frame loop (the browser drives
// it; Shutdown runs when Frame returns false). Native headless: runs `headlessFrames` frames.
// The application object must outlive the loop.
int RunApplication(IApplication& app, const PlatformConfig& config = {});

} // namespace vt
