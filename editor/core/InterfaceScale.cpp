#include "core/InterfaceScale.h"

#include <algorithm>
#include <charconv>
#include <cmath>

#include "platform/PlatformServices.h"

namespace vt::editor {

f32 InterfaceScale::AutomaticFor(u32 width, u32 height) {
    if (width == 0 || height == 0) {
        return 1.0f;
    }
    // CSS pixels already include the operating system's display scaling, so this only reacts to how much
    // room there is: a 1920 x 1080 screen gets 15 px text instead of 13 px, a 2560 x 1440 one 17 px.
    const u32 shortSide = std::min(width, height);
    if (shortSide < 900) {
        return 1.0f;
    }
    if (shortSide < 1200) {
        return 1.15f;
    }
    if (shortSide < 1600) {
        return 1.3f;
    }
    return 1.5f;
}

void InterfaceScale::Load() {
    const platform::ScreenSize screen = platform::Screen();
    m_automatic = AutomaticFor(screen.width, screen.height);
    m_manual = 0.0f;
    if (const std::optional<std::string> saved = platform::LoadSetting(kSettingKey); saved && *saved != "auto") {
        int percent = 0;
        const auto [end, error] = std::from_chars(saved->data(), saved->data() + saved->size(), percent);
        if (error == std::errc() && percent > 0) {
            m_manual = std::clamp(static_cast<f32>(percent) / 100.0f, kMin, kMax);
        }
    }
}

void InterfaceScale::SetManual(f32 factor) {
    m_manual = std::clamp(std::round(factor * 100.0f) / 100.0f, kMin, kMax);
    Save();
}

void InterfaceScale::SetAutomatic() {
    m_manual = 0.0f;
    Save();
}

void InterfaceScale::Save() const {
    platform::SaveSetting(kSettingKey, Automatic() ? std::string("auto") : std::to_string(static_cast<int>(std::lround(m_manual * 100.0f))));
}

} // namespace vt::editor
