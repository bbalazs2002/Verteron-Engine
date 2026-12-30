#include "core/ImGuiPlatform.h"

#include <optional>
#include <string>
#include <type_traits>
#include <variant>

#include <imgui.h>
#include <imgui_internal.h>

#include "platform/PlatformServices.h"

namespace vt::editor {

namespace {

void SetClipboard(ImGuiContext*, const char* text) {
    platform::SetClipboardText(text != nullptr ? text : "");
}

// The browser gives the clipboard only to a paste event, which arrives with the Ctrl+V key press (the same JS
// task) and is collected in NewFrame before ImGui processes that key. ImGui's own Ctrl+V handling then reads it
// here: text typed as characters would be dropped, because InputText ignores characters while Ctrl is held.
std::string g_pasted;

const char* GetClipboard(ImGuiContext*) {
    return g_pasted.c_str();
}

} // namespace

void ImGuiPlatform::Init(u32 width, u32 height) {
    ImGuiIO& io = ImGui::GetIO();
    io.BackendPlatformName = "verteron_platform";
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
    io.DisplaySize = ImVec2(static_cast<f32>(width), static_cast<f32>(height));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f); // sizes are in drawing-buffer pixels already
    io.ConfigInputTextCursorBlink = false;             // a blinking caret would need continuous redraws
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    ImGuiPlatformIO& platformIo = ImGui::GetPlatformIO();
    platformIo.Platform_SetClipboardTextFn = SetClipboard;
    platformIo.Platform_GetClipboardTextFn = GetClipboard;
}

void ImGuiPlatform::Shutdown() {
    ImGuiIO& io = ImGui::GetIO();
    io.BackendPlatformName = nullptr;
    io.BackendFlags &= ~ImGuiBackendFlags_HasMouseCursors;
}

int ImGuiPlatform::KeyFromDomCode(u32 code) {
    if (code >= 65 && code <= 90) {
        return ImGuiKey_A + static_cast<int>(code - 65);
    }
    if (code >= 48 && code <= 57) {
        return ImGuiKey_0 + static_cast<int>(code - 48);
    }
    if (code >= 96 && code <= 105) {
        return ImGuiKey_Keypad0 + static_cast<int>(code - 96);
    }
    if (code >= 112 && code <= 123) {
        return ImGuiKey_F1 + static_cast<int>(code - 112);
    }
    switch (code) {
    case 8: return ImGuiKey_Backspace;
    case 9: return ImGuiKey_Tab;
    case 13: return ImGuiKey_Enter;
    case 16: return ImGuiKey_LeftShift;
    case 17: return ImGuiKey_LeftCtrl;
    case 18: return ImGuiKey_LeftAlt;
    case 19: return ImGuiKey_Pause;
    case 20: return ImGuiKey_CapsLock;
    case 27: return ImGuiKey_Escape;
    case 32: return ImGuiKey_Space;
    case 33: return ImGuiKey_PageUp;
    case 34: return ImGuiKey_PageDown;
    case 35: return ImGuiKey_End;
    case 36: return ImGuiKey_Home;
    case 37: return ImGuiKey_LeftArrow;
    case 38: return ImGuiKey_UpArrow;
    case 39: return ImGuiKey_RightArrow;
    case 40: return ImGuiKey_DownArrow;
    case 45: return ImGuiKey_Insert;
    case 46: return ImGuiKey_Delete;
    case 91: return ImGuiKey_LeftSuper;
    case 93: return ImGuiKey_Menu;
    case 106: return ImGuiKey_KeypadMultiply;
    case 107: return ImGuiKey_KeypadAdd;
    case 109: return ImGuiKey_KeypadSubtract;
    case 110: return ImGuiKey_KeypadDecimal;
    case 111: return ImGuiKey_KeypadDivide;
    case 186: return ImGuiKey_Semicolon;
    case 187: return ImGuiKey_Equal;
    case 188: return ImGuiKey_Comma;
    case 189: return ImGuiKey_Minus;
    case 190: return ImGuiKey_Period;
    case 191: return ImGuiKey_Slash;
    case 192: return ImGuiKey_GraveAccent;
    case 219: return ImGuiKey_LeftBracket;
    case 220: return ImGuiKey_Backslash;
    case 221: return ImGuiKey_RightBracket;
    case 222: return ImGuiKey_Apostrophe;
    default: return ImGuiKey_None;
    }
}

bool ImGuiPlatform::OnEvent(const Event& event) {
    ImGuiIO& io = ImGui::GetIO();
    return std::visit(
        [&io, &pasteShortcut = m_pasteShortcut](const auto& e) -> bool {
            using T = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<T, KeyEvent>) {
                if (e.pressed && e.keyCode == 86 && (e.control || e.meta)) {
                    pasteShortcut = true; // ImGui pastes on this key from GetClipboard
                }
                // Cmd counts as Ctrl too, so the text shortcuts (copy, paste, undo, select all) work on a Mac.
                io.AddKeyEvent(ImGuiMod_Ctrl, e.control || e.meta);
                io.AddKeyEvent(ImGuiMod_Shift, e.shift);
                io.AddKeyEvent(ImGuiMod_Alt, e.alt);
                io.AddKeyEvent(ImGuiMod_Super, e.meta);
                if (const int key = KeyFromDomCode(e.keyCode); key != ImGuiKey_None) {
                    io.AddKeyEvent(static_cast<ImGuiKey>(key), e.pressed);
                }
                return true;
            } else if constexpr (std::is_same_v<T, MouseMoveEvent>) {
                io.AddMousePosEvent(e.x, e.y);
                return true;
            } else if constexpr (std::is_same_v<T, MouseButtonEvent>) {
                io.AddMousePosEvent(e.x, e.y);
                int button = -1;
                switch (e.button) {
                case MouseButton::Left: button = 0; break;
                case MouseButton::Right: button = 1; break;
                case MouseButton::Middle: button = 2; break;
                case MouseButton::Other: break;
                }
                if (button >= 0) {
                    io.AddMouseButtonEvent(button, e.pressed);
                }
                return true;
            } else if constexpr (std::is_same_v<T, MouseWheelEvent>) {
                io.AddMouseWheelEvent(-e.deltaX, -e.deltaY);
                return true;
            } else if constexpr (std::is_same_v<T, ResizeEvent>) {
                io.DisplaySize = ImVec2(static_cast<f32>(e.width), static_cast<f32>(e.height));
                return true;
            } else if constexpr (std::is_same_v<T, TextInputEvent>) {
                io.AddInputCharacter(e.codepoint);
                return true;
            } else if constexpr (std::is_same_v<T, FocusEvent>) {
                io.AddFocusEvent(e.focused);
                return true;
            } else {
                return false;
            }
        },
        event);
}

void ImGuiPlatform::NewFrame(f32 deltaSeconds) {
    ImGuiIO& io = ImGui::GetIO();
    io.DeltaTime = deltaSeconds > 0.0f ? deltaSeconds : 1.0f / 60.0f;
    std::optional<std::string> pasted = platform::TakePastedText();
    if (pasted && !m_pasteShortcut) {
        // Pasted without the shortcut (the browser's menu): typed in as characters (Ctrl is not held).
        if (io.WantTextInput) {
            io.AddInputCharactersUTF8(pasted->c_str());
        }
        pasted.reset();
    }
    g_pasted = pasted ? std::move(*pasted) : std::string(); // read by ImGui's Ctrl+V in this frame only
    m_pasteShortcut = false;
}

void ImGuiPlatform::PublishSelection() {
    std::string selection;
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (const ImGuiInputTextState* state = ImGui::GetInputTextState(g.ActiveId);
        state != nullptr && (state->Flags & ImGuiInputTextFlags_Password) == 0 && state->HasSelection()) {
        const int a = state->GetSelectionStart();
        const int b = state->GetSelectionEnd();
        const int from = a < b ? a : b;
        const int to = a < b ? b : a;
        const char* text = state->TextSrc != nullptr ? state->TextSrc : state->TextA.Data;
        if (text != nullptr && from >= 0 && to <= state->TextLen) {
            selection.assign(text + from, static_cast<usize>(to - from));
        }
    }
    if (selection != m_copyCandidate) {
        m_copyCandidate = std::move(selection);
        platform::SetCopyCandidate(m_copyCandidate);
    }
}

void ImGuiPlatform::UpdateCursor() {
    switch (ImGui::GetMouseCursor()) {
    case ImGuiMouseCursor_None: platform::SetCursorShape(CursorShape::Hidden); break;
    case ImGuiMouseCursor_TextInput: platform::SetCursorShape(CursorShape::TextInput); break;
    case ImGuiMouseCursor_ResizeAll: platform::SetCursorShape(CursorShape::ResizeAll); break;
    case ImGuiMouseCursor_ResizeNS: platform::SetCursorShape(CursorShape::ResizeNS); break;
    case ImGuiMouseCursor_ResizeEW: platform::SetCursorShape(CursorShape::ResizeEW); break;
    case ImGuiMouseCursor_ResizeNESW: platform::SetCursorShape(CursorShape::ResizeNESW); break;
    case ImGuiMouseCursor_ResizeNWSE: platform::SetCursorShape(CursorShape::ResizeNWSE); break;
    case ImGuiMouseCursor_Hand: platform::SetCursorShape(CursorShape::Hand); break;
    case ImGuiMouseCursor_NotAllowed: platform::SetCursorShape(CursorShape::NotAllowed); break;
    default: platform::SetCursorShape(CursorShape::Arrow); break;
    }
}

} // namespace vt::editor
