#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <cstdlib>
#include <string>

#include "core/Log.h"
#include "platform/Application.h"
#include "platform/PlatformServices.h"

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

// Decodes `text` if it is exactly one UTF-8 encoded code point (KeyboardEvent.key of a printable key).
u32 SingleCodepoint(const char* text) {
    const auto* s = reinterpret_cast<const unsigned char*>(text);
    u32 codepoint = 0;
    usize length = 0;
    if (s[0] < 0x80) {
        codepoint = s[0];
        length = 1;
    } else if ((s[0] & 0xE0) == 0xC0) {
        codepoint = s[0] & 0x1Fu;
        length = 2;
    } else if ((s[0] & 0xF0) == 0xE0) {
        codepoint = s[0] & 0x0Fu;
        length = 3;
    } else if ((s[0] & 0xF8) == 0xF0) {
        codepoint = s[0] & 0x07u;
        length = 4;
    } else {
        return 0;
    }
    for (usize i = 1; i < length; ++i) {
        if ((s[i] & 0xC0) != 0x80) {
            return 0;
        }
        codepoint = (codepoint << 6) | (s[i] & 0x3Fu);
    }
    return s[length] == 0 ? codepoint : 0;
}

// True while an HTML text field outside the canvas has the focus (the code editor overlay, dialogs of the
// page): its keys and pastes belong to the browser, not to the application. Monaco takes text through the
// EditContext API where the browser has it: its focused element is then a plain div with an editContext,
// and a prevented keydown would stop the characters (Backspace and Ctrl+Z, handled by Monaco's own keydown
// listener, would still work). Anything inside the code editor overlay (#vt-code) counts as well.
EM_JS(int, vt_html_text_focus, (), {
    const element = document.activeElement;
    if (!element || element === document.body || element.tagName === 'CANVAS') {
        return 0;
    }
    return element.isContentEditable || element.editContext || element.tagName === 'INPUT' ||
           element.tagName === 'TEXTAREA' || element.tagName === 'SELECT' ||
           (element.closest && element.closest('#vt-code')) ? 1 : 0;
});

EM_BOOL OnKey(int type, const EmscriptenKeyboardEvent* e, void*) {
    if (vt_html_text_focus() != 0) {
        return EM_FALSE;
    }
    KeyEvent event;
    event.keyCode = e->keyCode;
    event.pressed = type == EMSCRIPTEN_EVENT_KEYDOWN;
    event.repeat = e->repeat;
    event.shift = e->shiftKey;
    event.control = e->ctrlKey;
    event.alt = e->altKey;
    event.meta = e->metaKey;
    g_state.app->OnEvent(event);
    // Text comes from KeyboardEvent.key of key presses (no deprecated keypress event, so preventing the
    // default action below does not suppress it). Shortcuts with Ctrl/Cmd produce no text.
    const bool command = e->ctrlKey || e->metaKey;
    if (event.pressed && !command) {
        if (const u32 codepoint = SingleCodepoint(e->key); codepoint >= 32 && codepoint != 127) {
            g_state.app->OnEvent(TextInputEvent{codepoint});
        }
    }
    if (!g_state.app->CapturesKeyboard()) {
        return EM_FALSE; // let the browser handle shortcuts we do not consume
    }
    // Keep copy/cut/paste (their clipboard events need the default action) and developer keys.
    const bool clipboard = command && (e->keyCode == 67 || e->keyCode == 86 || e->keyCode == 88);
    const bool developer = e->keyCode == 116 || e->keyCode == 123; // F5, F12
    return clipboard || developer ? EM_FALSE : EM_TRUE;
}

EM_BOOL OnFocus(int type, const EmscriptenFocusEvent*, void*) {
    g_state.app->OnEvent(FocusEvent{type == EMSCRIPTEN_EVENT_FOCUS});
    return EM_FALSE;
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
    // To notches: browsers report about 100 pixels or 3 lines per notch.
    f64 scale = 1.0;
    if (e->deltaMode == DOM_DELTA_PIXEL) {
        scale = 1.0 / 100.0;
    } else if (e->deltaMode == DOM_DELTA_LINE) {
        scale = 1.0 / 3.0;
    }
    g_state.app->OnEvent(MouseWheelEvent{static_cast<f32>(e->deltaX * scale), static_cast<f32>(e->deltaY * scale)});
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
    emscripten_set_focus_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
    emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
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
    emscripten_set_focus_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, OnFocus);
    emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, OnFocus);

    emscripten_request_animation_frame_loop(OnAnimationFrame, nullptr);
    return 0;
}

} // namespace vt

// ---- Platform services ----------------------------------------------------------------------------------

namespace vt::platform {

namespace {

// JS library functions the EM_JS helpers below use (linked in only when referenced like this).
EM_JS_DEPS(vt_platform_services, "$stringToNewUTF8,$UTF8ToString");

EM_JS(void, vt_set_cursor, (const char* selector, const char* cursor), {
    const canvas = document.querySelector(UTF8ToString(selector));
    if (canvas) {
        canvas.style.cursor = UTF8ToString(cursor);
    }
});

EM_JS(void, vt_clipboard_write, (const char* text), {
    if (navigator.clipboard && navigator.clipboard.writeText) {
        navigator.clipboard.writeText(UTF8ToString(text)).catch(() => {});
    }
});

EM_JS(void, vt_set_copy_candidate, (const char* text), {
    Module.verteronCopy = UTF8ToString(text);
});

// Paste events are collected in JS; the application polls them once per frame.
EM_JS(char*, vt_take_pasted, (), {
    if (!Module.verteronPaste) {
        Module.verteronPaste = [];
        window.addEventListener('paste', (event) => {
            const element = document.activeElement;
            if (element && element.tagName !== 'CANVAS' && element !== document.body) {
                return; // a page text field (code editor) takes its own paste
            }
            const text = event.clipboardData ? event.clipboardData.getData('text/plain') : "";
            if (text) {
                Module.verteronPaste.push(text);
                event.preventDefault();
            }
        });
        // Copy and cut of the canvas's text fields: the selection published by vt_set_copy_candidate. (The
        // asynchronous Clipboard API write of the application may be refused without a user gesture.)
        const onCopy = (event) => {
            const element = document.activeElement;
            if (element && element.tagName !== 'CANVAS' && element !== document.body) {
                return;
            }
            if (Module.verteronCopy && event.clipboardData) {
                event.clipboardData.setData('text/plain', Module.verteronCopy);
                event.preventDefault();
            }
        };
        window.addEventListener('copy', onCopy);
        window.addEventListener('cut', onCopy);
        // Right-click is a viewport camera control: no browser context menu over the canvas.
        window.addEventListener('contextmenu', (event) => {
            if (event.target && event.target.tagName === 'CANVAS') {
                event.preventDefault();
            }
        });
    }
    if (Module.verteronPaste.length === 0) {
        return 0;
    }
    const text = Module.verteronPaste.join("");
    Module.verteronPaste = [];
    return stringToNewUTF8(text);
});

EM_JS(int, vt_screen_width, (), { return globalThis.window && window.screen ? window.screen.width | 0 : 0; });
EM_JS(int, vt_screen_height, (), { return globalThis.window && window.screen ? window.screen.height | 0 : 0; });

EM_JS(char*, vt_storage_get, (const char* key), {
    try {
        const value = window.localStorage.getItem(UTF8ToString(key));
        return value === null ? 0 : stringToNewUTF8(value);
    } catch (e) {
        return 0;
    }
});

EM_JS(void, vt_storage_set, (const char* key, const char* value), {
    try {
        window.localStorage.setItem(UTF8ToString(key), UTF8ToString(value));
    } catch (e) {
    }
});

EM_JS(int, vt_is_fullscreen, (), { return globalThis.document && document.fullscreenElement ? 1 : 0; });
EM_JS(void, vt_set_fullscreen, (int on), {
    if (!globalThis.document) return;
    if (on && !document.fullscreenElement && document.documentElement.requestFullscreen) {
        document.documentElement.requestFullscreen().catch(function (e) { console.warn("full screen refused: " + e.message); });
    } else if (!on && document.fullscreenElement) {
        document.exitFullscreen().catch(function () {});
    }
});

EM_JS(int, vt_is_pointer_locked, (), { return globalThis.document && document.pointerLockElement ? 1 : 0; });
EM_JS(void, vt_set_pointer_lock, (const char* selector, int on), {
    if (!globalThis.document) return;
    const canvas = document.querySelector(UTF8ToString(selector));
    if (!globalThis.verteronPointerLockLog) {
        // The lock's changes in the console (with the time: a report can relate them to other events).
        globalThis.verteronPointerLockLog = true;
        document.addEventListener("pointerlockchange", function () {
            console.info("pointer lock " + (document.pointerLockElement ? "on" : "off") + " at " + Math.round(performance.now()) + " ms");
        });
        document.addEventListener("pointerlockerror", function () {
            console.warn("pointer lock error at " + Math.round(performance.now()) + " ms");
        });
    }
    if (on && canvas && document.pointerLockElement !== canvas && canvas.requestPointerLock) {
        // Raw mouse movement (no OS acceleration): Chromium's adjusted movement while locked sometimes reports a
        // large jump in one event, which turns a first-person camera by a sudden step. Where raw movement is not
        // supported the request is repeated without it. ?rawpointer=0 in the URL asks for the plain lock only.
        // The request's time is kept for the GPU device lost message (EditorApp).
        const raw = new URLSearchParams(location.search).get("rawpointer") !== "0";
        globalThis.verteronPointerLockAt = performance.now();
        globalThis.verteronPointerLockRaw = raw;
        const plain = function () {
            try {
                const request = canvas.requestPointerLock();
                if (request && request.catch) request.catch(function (e) { console.warn("pointer lock refused: " + e.message); });
            } catch (e) {
                console.warn("pointer lock refused: " + e.message);
            }
        };
        if (!raw) {
            plain();
            return;
        }
        try {
            const request = canvas.requestPointerLock({ unadjustedMovement: true });
            if (request && request.catch) {
                request.catch(function (e) {
                    if (e && e.name === "NotSupportedError") plain();
                    else console.warn("pointer lock refused: " + e.message);
                });
            }
        } catch (e) {
            plain();
        }
    } else if (!on && document.pointerLockElement) {
        document.exitPointerLock();
    }
});

EM_JS(char*, vt_query_parameter, (const char* name), {
    const value = new URLSearchParams(window.location.search).get(UTF8ToString(name));
    return stringToNewUTF8(value === null ? "" : value);
});

std::string TakeJsString(char* text) {
    if (text == nullptr) {
        return {};
    }
    std::string result(text);
    std::free(text);
    return result;
}

} // namespace

void SetCursorShape(CursorShape shape) {
    static CursorShape current = CursorShape::Arrow;
    if (shape == current) {
        return;
    }
    current = shape;
    static const char* const kNames[] = {"default",     "text",        "move",        "ew-resize", "ns-resize",
                                         "nesw-resize", "nwse-resize", "pointer",     "not-allowed", "none"};
    vt_set_cursor(g_state.canvas.c_str(), kNames[static_cast<u32>(shape)]);
}

void SetClipboardText(std::string_view text) {
    vt_clipboard_write(std::string(text).c_str());
}

void SetCopyCandidate(std::string_view text) {
    vt_set_copy_candidate(std::string(text).c_str());
}

std::optional<std::string> TakePastedText() {
    char* text = vt_take_pasted();
    if (text == nullptr) {
        return std::nullopt;
    }
    return TakeJsString(text);
}

f32 DevicePixelRatio() {
    return static_cast<f32>(emscripten_get_device_pixel_ratio());
}

ScreenSize Screen() {
    return ScreenSize{static_cast<u32>(std::max(vt_screen_width(), 0)), static_cast<u32>(std::max(vt_screen_height(), 0))};
}

std::optional<std::string> LoadSetting(std::string_view key) {
    char* value = vt_storage_get(std::string(key).c_str());
    if (value == nullptr) {
        return std::nullopt;
    }
    return TakeJsString(value);
}

void SaveSetting(std::string_view key, std::string_view value) {
    vt_storage_set(std::string(key).c_str(), std::string(value).c_str());
}

std::string QueryParameter(std::string_view name) {
    return TakeJsString(vt_query_parameter(std::string(name).c_str()));
}

bool IsFullscreen() {
    return vt_is_fullscreen() != 0;
}

void SetFullscreen(bool on) {
    vt_set_fullscreen(on ? 1 : 0);
}

bool IsPointerLocked() {
    return vt_is_pointer_locked() != 0;
}

void SetPointerLock(bool locked) {
    vt_set_pointer_lock(g_state.canvas.c_str(), locked ? 1 : 0);
}

} // namespace vt::platform
