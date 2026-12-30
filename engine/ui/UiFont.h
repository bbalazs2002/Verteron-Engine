#pragma once

// The game UI's font (docs/Architecture.md 10): a TrueType font baked at load time into a signed distance field
// atlas (one 8-bit channel; 0.5 is the glyph edge), so one atlas draws crisp text at every size (no kerning
// yet: glyphs advance by their widths). Covers ASCII, Latin-1 and Latin Extended-A (e.g. Hungarian ő, ű);
// other characters show as '?'. CPU side only: the UiRenderer uploads the atlas.

#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <glm/vec2.hpp>

#include "core/Base.h"

namespace vt {

// Where the player embeds the default UI font (Inter, SIL Open Font License; the editor uses its own copy).
inline constexpr const char* kUiFontPath = "/engine/fonts/Inter-Regular.ttf";

struct UiGlyph {
    glm::vec2 uvMin{0.0f};  // atlas texture coordinates (0..1)
    glm::vec2 uvMax{0.0f};
    glm::vec2 offset{0.0f}; // top-left of the quad relative to the pen on the baseline, in em units (+y down)
    glm::vec2 size{0.0f};   // quad size in em units (0 for blank glyphs)
    f32 advance = 0.0f;     // em units
};

class UiFont {
public:
    // Bakes `ttf`; false (and an empty font) if the data is not a usable TrueType font.
    bool Load(std::span<const u8> ttf);
    bool IsLoaded() const { return !m_atlas.empty(); }

    u32 AtlasSize() const { return m_atlasSize; }
    const std::vector<u8>& Atlas() const { return m_atlas; } // AtlasSize()^2 bytes, row-major
    // Atlas pixels per unit of the stored distance value (0..1).
    f32 DistanceRange() const { return m_distanceRange; }
    f32 Ascent() const { return m_ascent; }   // em units above the baseline
    f32 Descent() const { return m_descent; } // em units below the baseline (positive)

    const UiGlyph& Glyph(u32 codepoint) const;
    // Width of a UTF-8 line in em units.
    f32 Measure(std::string_view text) const;

    // Decodes one UTF-8 code point at text[index] and advances index (invalid bytes give U+FFFD).
    static u32 NextCodepoint(std::string_view text, usize& index);

private:
    u32 m_atlasSize = 0;
    std::vector<u8> m_atlas;
    std::unordered_map<u32, UiGlyph> m_glyphs;
    UiGlyph m_fallback;
    f32 m_distanceRange = 0.0f;
    f32 m_ascent = 0.0f;
    f32 m_descent = 0.0f;
};

} // namespace vt
