#pragma once

// Small services of the host environment that UI code needs besides events: cursor shape, clipboard,
// persistent settings and page parameters. Web: browser APIs (localStorage, navigator.clipboard, URL);
// native headless: in-memory stand-ins (tests).

#include <optional>
#include <string>
#include <string_view>

#include "core/Base.h"

namespace vt {

enum class CursorShape : u8 { Arrow, TextInput, ResizeAll, ResizeEW, ResizeNS, ResizeNESW, ResizeNWSE, Hand, NotAllowed, Hidden };

namespace platform {

void SetCursorShape(CursorShape shape);
// Copies text to the system clipboard (asynchronous on the web; needs a recent user gesture).
void SetClipboardText(std::string_view text);
// The text a copy or cut shortcut would take right now (the selection of the focused text field; empty: none).
// The browser hands the clipboard to the page's copy event synchronously, before the application's next frame
// could react to the key, so the selection is published ahead of time.
void SetCopyCandidate(std::string_view text);
// Text pasted into the page since the last call (the browser only exposes it through paste events).
std::optional<std::string> TakePastedText();
// CSS pixels to drawing-buffer pixels.
f32 DevicePixelRatio();
// Size of the whole screen in CSS pixels (web: window.screen; native headless: 1920 x 1080).
struct ScreenSize {
    u32 width = 0;
    u32 height = 0;
};
ScreenSize Screen();
// Persistent per-user settings (web: localStorage).
std::optional<std::string> LoadSetting(std::string_view key);
void SaveSetting(std::string_view key, std::string_view value);
// A query parameter of the page URL (?name=value), empty if absent.
std::string QueryParameter(std::string_view name);
// Full screen for the whole page (web: the Fullscreen API on the document, so page overlays stay visible;
// entering needs a recent user gesture, Esc leaves). Native headless: a flag only.
bool IsFullscreen();
void SetFullscreen(bool on);
// Pointer lock on the canvas (hidden pointer, movement still reported; web: needs a recent user gesture, Esc
// releases it). Native headless: a flag only.
bool IsPointerLocked();
void SetPointerLock(bool locked);

} // namespace platform
} // namespace vt
