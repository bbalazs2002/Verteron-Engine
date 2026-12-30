#pragma once

// Platform backend of ImGui on top of the engine's platform layer: feeds vt::Event input into ImGuiIO
// and connects cursor shapes and the clipboard to the platform services. Renderer-independent (the web
// editor pairs it with imgui_impl_wgpu, tests with imgui_impl_null).

#include <string>

#include "core/Base.h"
#include "platform/Event.h"

namespace vt::editor {

class ImGuiPlatform {
public:
    // Call after ImGui::CreateContext().
    void Init(u32 width, u32 height);
    void Shutdown();

    // Returns true if the event is input that may change the UI (the editor redraws).
    bool OnEvent(const Event& event);
    // Before ImGui::NewFrame(): time step, pasted text.
    void NewFrame(f32 deltaSeconds);
    // After the UI was built: applies the requested mouse cursor.
    void UpdateCursor();
    // After the UI was built: hands the focused text field's selection to the browser's copy event.
    void PublishSelection();

    // DOM KeyboardEvent.keyCode to ImGuiKey (ImGuiKey_None if unmapped).
    static int KeyFromDomCode(u32 keyCode);

private:
    bool m_pasteShortcut = false; // Ctrl/Cmd+V pressed since the last NewFrame
    std::string m_copyCandidate;  // last published selection
};

} // namespace vt::editor
