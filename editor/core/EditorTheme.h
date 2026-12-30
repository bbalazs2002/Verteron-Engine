#pragma once

// The Verteron look in ImGui (docs/design/VisualDesign.md): design tokens, the ImGui colour mapping and
// style, and the fonts (Inter for UI text, JetBrains Mono for numbers, code and logs).

#include <string>

#include <imgui.h>

struct ImRect;

#include "core/Base.h"

namespace vt::editor {

// Design tokens (sRGB, as written in the design document).
namespace Palette {
constexpr ImU32 Rgb(u32 rgb, u32 alpha = 255) {
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, alpha);
}
inline constexpr ImU32 Bg = Rgb(0x0b0d12);
inline constexpr ImU32 Surface = Rgb(0x121620);
inline constexpr ImU32 Elevated = Rgb(0x1a2030);
inline constexpr ImU32 Border = Rgb(0x273046);
inline constexpr ImU32 BorderBeam = Rgb(0xf59e0b, 92); // rgba(245,158,11,0.36)
inline constexpr ImU32 Text = Rgb(0xf1f5f9);
inline constexpr ImU32 TextMuted = Rgb(0x9aa6bd);
inline constexpr ImU32 TextDim = Rgb(0x64708a);
inline constexpr ImU32 Beam = Rgb(0xf59e0b);
inline constexpr ImU32 BeamHover = Rgb(0xfbbf24);
inline constexpr ImU32 BeamSoft = Rgb(0xf59e0b, 41); // 0.16
inline constexpr ImU32 Particle = Rgb(0x7c6cf0);
inline constexpr ImU32 ParticleHover = Rgb(0x9a8df7);
inline constexpr ImU32 AccentSky = Rgb(0x38bdf8);
inline constexpr ImU32 Ok = Rgb(0x10b981);
inline constexpr ImU32 Warn = Rgb(0xeab308);
inline constexpr ImU32 Err = Rgb(0xef4444);
ImVec4 ToVec4(ImU32 color);
} // namespace Palette

struct EditorFonts {
    ImFont* ui = nullptr;     // Inter Regular
    ImFont* uiBold = nullptr; // Inter SemiBold
    ImFont* mono = nullptr;   // JetBrains Mono
    ImFont* display = nullptr; // Verteron Display (the logo's titling face: the wordmark)
};

// Sizes in logical pixels (multiplied by the DPI scale).
namespace FontSize {
inline constexpr f32 Ui = 13.0f;
inline constexpr f32 Small = 12.0f;
inline constexpr f32 Mono = 11.5f;
inline constexpr f32 Micro = 10.5f;
} // namespace FontSize

class EditorTheme {
public:
    // Colours and style, scaled for `dpiScale` (device pixels per CSS pixel).
    static void Apply(f32 dpiScale);
    // Loads the fonts from `directory` (Inter-Regular.ttf, Inter-SemiBold.ttf, JetBrainsMono-Regular.ttf,
    // VerteronDisplay-Regular.ttf).
    // Missing files fall back to ImGui's built-in font. Font data stays owned by the atlas.
    static EditorFonts LoadFonts(const std::string& directory, f32 dpiScale);
    static const EditorFonts& Fonts();
    static f32 Scale();

    // Section title (uppercase, bold, beam-hover), as the property cards in the mockup.
    static void SectionTitle(const char* text);
    // Right-aligned type tag on the current line (MESH, LIGHT, COMPUTE ...). `gpu` uses the particle colour.
    // `rightInset`: space kept free at the right edge (e.g. for a button after the tag).
    static void TypeTag(const char* text, bool gpu, f32 rightInset = 0.0f);
    // Primary (beam) button.
    static bool PrimaryButton(const char* label, ImVec2 size = ImVec2(0, 0));
    // Toggle-style tool button (active: beam-soft background and beam border).
    static bool ToolButton(const char* label, bool active, ImVec2 size = ImVec2(0, 0));
    // A square button showing an icon (IconsVerteron.h; give the label a "##id" when the icon repeats) with a
    // tooltip that names the action and its shortcut. `primary`: the beam style (Play).
    // The VERTERON wordmark in Verteron Display, caps `capHeight` tall, centred on a line from `origin`
    // that is `lineHeight` tall. Returns the size it takes.
    static ImVec2 DrawWordmark(ImDrawList* draw, ImVec2 origin, f32 capHeight, f32 lineHeight, ImU32 color);
    // Draws an icon (the text before any "##") centred on `rect` by the glyph's own bounds.
    static void DrawIcon(ImDrawList* draw, const ImRect& rect, const char* icon, ImU32 color);
    static bool IconButton(const char* label, const char* tooltip, bool active = false, bool primary = false);
    // A full-width notice strip: a tag ("DEMO") and a wrapped, muted text (features shown but unavailable).
    static void Notice(const char* tag, const char* text);
};

} // namespace vt::editor
