#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <string>

#include "core/Log.h"
#include "platform/Application.h"

namespace vt {

namespace {

struct WebState {
    IApplication* app = nullptr;
    std::string canvas;
    f64 startMs = 0.0;
    f64 previousMs = 0.0;
    u64 frameIndex = 0;
    u32 width = 0;
    u32 height = 0;
};

WebState g_state;

// Matches the canvas drawing buffer to its CSS size times the device pixel ratio.
bool SyncCanvasSize(u32& width, u32& height) {
    double cssWidth = 0.0;
    double cssHeight = 0.0;
    emscripten_get_element_css_size(g_state.canvas.c_str(), &cssWidth, &cssHeight);
    const double ratio = emscripten_get_device_pixel_ratio();
    const u32 w = std::max(1u, static_cast<u32>(cssWidth * ratio));
    const u32 h = std::max(1u, static_cast<u32>(cssHeight * ratio));
    int currentW = 0;
    int currentH = 0;
    emscripten_get_canvas_element_size(g_state.canvas.c_str(), &currentW, &currentH);
    if (static_cast<u32>(currentW) != w || static_cast<u32>(currentH) != h) {
        emscripten_set_canvas_element_size(g_state.canvas.c_str(), static_cast<int>(w), static_cast<int>(h));
    }
    const bool changed = w != width || h != height;
    width = w;
    height = h;
    return changed;
}

EM_BOOL OnKey(int type, const EmscriptenKeyboardEvent* e, void*) {
    KeyEvent event;
    event.keyCode = e->keyCode;
    event.pressed = type == EMSCRIPTEN_EVENT_KEYDOWN;
    event.repeat = e->repeat;
    event.shift = e->shiftKey;
    event.control = e->ctrlKey;
    event.alt = e->altKey;
    g_state.app->OnEvent(event);
    return EM_FALSE; // let the browser handle shortcuts we do not consume
}

MouseButton ToButton(unsigned short button) {
    switch (button) {
    case 0:
        return MouseButton::Left;
    case 1:
        return MouseButton::Middle;
    case 2:
        return MouseButton::Right;
    default:
        return MouseButton::Other;
    }
}

EM_BOOL OnMouse(int type, const EmscriptenMouseEvent* e, void*) {
    const double ratio = emscripten_get_device_pixel_ratio();
    const auto x = static_cast<f32>(e->targetX * ratio);
    const auto y = static_cast<f32>(e->targetY * ratio);
    if (type == EMSCRIPTEN_EVENT_MOUSEMOVE) {
        g_state.app->OnEvent(MouseMoveEvent{x, y, static_cast<f32>(e->movementX * ratio),
                                            static_cast<f32>(e->movementY * ratio)});
    } else {
        g_state.app->OnEvent(MouseButtonEvent{ToButton(e->button), type == EMSCRIPTEN_EVENT_MOUSEDOWN, x, y});
    }
    return EM_TRUE;
}

EM_BOOL OnWheel(int, const EmscriptenWheelEvent* e, void*) {
    g_state.app->OnEvent(MouseWheelEvent{static_cast<f32>(e->deltaX), static_cast<f32>(e->deltaY)});
    return EM_TRUE;
}

EM_BOOL OnResize(int, const EmscriptenUiEvent*, void*) {
    if (SyncCanvasSize(g_state.width, g_state.height)) {
        g_state.app->OnEvent(ResizeEvent{g_state.width, g_state.height});
    }
    return EM_FALSE;
}

void RemoveCallbacks() {
    const char* canvas = g_state.canvas.c_str();
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
    emscripten_set_mousemove_callback(canvas, nullptr, EM_FALSE, nullptr);
    emscripten_set_mousedown_callback(canvas, nullptr, EM_FALSE, nullptr);
    emscripten_set_mouseup_callback(canvas, nullptr, EM_FALSE, nullptr);
    emscripten_set_wheel_callback(canvas, nullptr, EM_FALSE, nullptr);
    emscripten_set_resize_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
}

EM_BOOL OnAnimationFrame(double nowMs, void*) {
    if (g_state.frameIndex == 0) {
        g_state.startMs = nowMs;
        g_state.previousMs = nowMs;
    }
    FrameInfo frame;
    frame.timeSeconds = (nowMs - g_state.startMs) / 1000.0;
    frame.deltaSeconds = static_cast<f32>(std::clamp((nowMs - g_state.previousMs) / 1000.0, 0.0, 0.25));
    frame.frameIndex = g_state.frameIndex++;
    g_state.previousMs = nowMs;

    if (!g_state.app->Frame(frame)) {
        RemoveCallbacks();
        g_state.app->Shutdown();
        g_state.app = nullptr;
        return EM_FALSE; // stops the loop
    }
    return EM_TRUE;
}

} // namespace

int RunApplication(IApplication& app, const PlatformConfig& config) {
    g_state = WebState{};
    g_state.app = &app;
    g_state.canvas = config.canvasSelector;
    SyncCanvasSize(g_state.width, g_state.height);

    if (!app.Init(g_state.width, g_state.height)) {
        VT_LOG_ERROR("Application initialization failed");
        app.Shutdown();
        return 1;
    }

    const char* canvas = g_state.canvas.c_str();
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, OnKey);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, OnKey);
    emscripten_set_mousemove_callback(canvas, nullptr, EM_FALSE, OnMouse);
    emscripten_set_mousedown_callback(canvas, nullptr, EM_FALSE, OnMouse);
    emscripten_set_mouseup_callback(canvas, nullptr, EM_FALSE, OnMouse);
    emscripten_set_wheel_callback(canvas, nullptr, EM_FALSE, OnWheel);
    emscripten_set_resize_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, OnResize);

    emscripten_request_animation_frame_loop(OnAnimationFrame, nullptr);
    return 0;
}

} // namespace vt
