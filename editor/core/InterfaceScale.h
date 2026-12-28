#pragma once

// The size of the editor interface (text, spacing, icons) as a factor on top of the device pixel ratio.
// By default it follows the screen size (larger screens get larger text); the user can set it by hand in
// the Settings panel or with Ctrl+= / Ctrl+- / Ctrl+0. The choice is a per-user setting (localStorage on
// the web). The theme is re-applied between frames when the effective scale changes.

#include <string>

#include "core/Base.h"

namespace vt::editor {

class InterfaceScale {
public:
    static constexpr f32 kMin = 0.75f;
    static constexpr f32 kMax = 2.0f;
    static constexpr f32 kStep = 0.1f;
    static constexpr const char* kSettingKey = "verteron.editor.uiScale";

    // Default factor for a screen `width` x `height` CSS pixels (0: unknown).
    static f32 AutomaticFor(u32 width, u32 height);

    // Reads the saved choice and the screen size from the platform.
    void Load();

    bool Automatic() const { return m_manual <= 0.0f; }
    f32 AutomaticValue() const { return m_automatic; }
    // The factor in use (automatic or manual), without the device pixel ratio.
    f32 Value() const { return Automatic() ? m_automatic : m_manual; }

    // A manual factor (clamped, rounded to whole percents) or back to automatic; both are saved.
    void SetManual(f32 factor);
    void SetAutomatic();
    void StepBy(f32 delta) { SetManual(Value() + delta); }

    // The automatic value for another screen (e.g. after a screen change; tests).
    void SetScreen(u32 width, u32 height) { m_automatic = AutomaticFor(width, height); }

private:
    void Save() const;

    f32 m_automatic = 1.0f;
    f32 m_manual = 0.0f; // 0: automatic
};

} // namespace vt::editor
