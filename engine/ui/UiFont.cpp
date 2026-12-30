#include "ui/UiFont.h"

#include <algorithm>
#include <cmath>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>

namespace vt {
namespace {

constexpr f32 kBakePixels = 40.0f; // em size of the baked glyphs
constexpr int kPadding = 6;        // SDF spread around each glyph, atlas pixels
constexpr u8 kOnEdge = 128;
constexpr f32 kPixelDistanceScale = static_cast<f32>(kOnEdge) / static_cast<f32>(kPadding);

struct Range {
    u32 first;
    u32 last;
};
constexpr Range kRanges[] = {{0x20, 0x7E}, {0xA0, 0xFF}, {0x100, 0x17F}};

struct Baked {
    u32 codepoint;
    int width;
    int height;
    int xoff;
    int yoff;
    f32 advance;
    unsigned char* pixels; // stb allocation (null for blank glyphs)
};

} // namespace

bool UiFont::Load(std::span<const u8> ttf) {
    m_atlas.clear();
    m_glyphs.clear();
    stbtt_fontinfo info;
    if (ttf.empty() || stbtt_GetNumberOfFonts(ttf.data()) < 1 ||
        stbtt_InitFont(&info, ttf.data(), stbtt_GetFontOffsetForIndex(ttf.data(), 0)) == 0) {
        return false;
    }
    const f32 scale = stbtt_ScaleForMappingEmToPixels(&info, kBakePixels);
    int ascent = 0;
    int descent = 0;
    int gap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &gap);
    m_ascent = static_cast<f32>(ascent) * scale / kBakePixels;
    m_descent = static_cast<f32>(-descent) * scale / kBakePixels;

    std::vector<Baked> baked;
    for (const Range& range : kRanges) {
        for (u32 cp = range.first; cp <= range.last; ++cp) {
            const int glyph = stbtt_FindGlyphIndex(&info, static_cast<int>(cp));
            if (glyph == 0 && cp != ' ') {
                continue; // not in the font
            }
            int advance = 0;
            int bearing = 0;
            stbtt_GetGlyphHMetrics(&info, glyph, &advance, &bearing);
            Baked item{cp, 0, 0, 0, 0, static_cast<f32>(advance) * scale / kBakePixels, nullptr};
            item.pixels = stbtt_GetGlyphSDF(&info, scale, glyph, kPadding, kOnEdge, kPixelDistanceScale, &item.width,
                                            &item.height, &item.xoff, &item.yoff);
            baked.push_back(item);
        }
    }
    // Shelf packing, tallest first; the atlas doubles until everything fits.
    std::vector<usize> order(baked.size());
    for (usize i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::sort(order.begin(), order.end(), [&](usize a, usize b) { return baked[a].height > baked[b].height; });
    struct Place {
        int x = 0;
        int y = 0;
    };
    std::vector<Place> places(baked.size());
    u32 size = 256;
    for (;; size *= 2) {
        int x = 1;
        int y = 1;
        int shelf = 0;
        bool fits = true;
        for (const usize i : order) {
            const Baked& g = baked[i];
            if (g.pixels == nullptr) {
                continue;
            }
            if (x + g.width + 1 > static_cast<int>(size)) {
                x = 1;
                y += shelf + 1;
                shelf = 0;
            }
            if (y + g.height + 1 > static_cast<int>(size)) {
                fits = false;
                break;
            }
            places[i] = {x, y};
            x += g.width + 1;
            shelf = std::max(shelf, g.height);
        }
        if (fits || size >= 4096) {
            break;
        }
    }
    m_atlasSize = size;
    m_atlas.assign(static_cast<usize>(size) * size, 0);
    const f32 inv = 1.0f / static_cast<f32>(size);
    for (usize i = 0; i < baked.size(); ++i) {
        const Baked& g = baked[i];
        UiGlyph glyph;
        glyph.advance = g.advance;
        if (g.pixels != nullptr) {
            for (int row = 0; row < g.height; ++row) {
                std::copy_n(g.pixels + static_cast<ptrdiff_t>(row) * g.width, g.width,
                            m_atlas.begin() + static_cast<ptrdiff_t>((places[i].y + row) * static_cast<int>(size) + places[i].x));
            }
            glyph.uvMin = glm::vec2(static_cast<f32>(places[i].x), static_cast<f32>(places[i].y)) * inv;
            glyph.uvMax = glm::vec2(static_cast<f32>(places[i].x + g.width), static_cast<f32>(places[i].y + g.height)) * inv;
            glyph.offset = glm::vec2(static_cast<f32>(g.xoff), static_cast<f32>(g.yoff)) / kBakePixels;
            glyph.size = glm::vec2(static_cast<f32>(g.width), static_cast<f32>(g.height)) / kBakePixels;
            stbtt_FreeSDF(g.pixels, nullptr);
        }
        m_glyphs.emplace(g.codepoint, glyph);
    }
    m_distanceRange = 255.0f / kPixelDistanceScale;
    const auto question = m_glyphs.find('?');
    m_fallback = question != m_glyphs.end() ? question->second : UiGlyph{};
    return true;
}

const UiGlyph& UiFont::Glyph(u32 codepoint) const {
    const auto it = m_glyphs.find(codepoint);
    return it != m_glyphs.end() ? it->second : m_fallback;
}

f32 UiFont::Measure(std::string_view text) const {
    f32 width = 0.0f;
    for (usize i = 0; i < text.size();) {
        width += Glyph(NextCodepoint(text, i)).advance;
    }
    return width;
}

u32 UiFont::NextCodepoint(std::string_view text, usize& index) {
    const auto byte = [&](usize at) { return static_cast<u8>(text[at]); };
    const u8 lead = byte(index);
    u32 length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 : (lead >> 3) == 0x1E ? 4 : 0;
    if (length == 0 || index + length > text.size()) {
        ++index;
        return 0xFFFD;
    }
    u32 cp = length == 1 ? lead : lead & (0x7F >> length);
    for (u32 k = 1; k < length; ++k) {
        const u8 next = byte(index + k);
        if ((next & 0xC0) != 0x80) {
            ++index;
            return 0xFFFD;
        }
        cp = (cp << 6) | (next & 0x3F);
    }
    index += length;
    return cp;
}

} // namespace vt
