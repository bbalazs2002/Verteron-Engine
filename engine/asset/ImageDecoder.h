#pragma once

// Image decoding for texture and height map assets (PNG, JPEG, TGA, BMP through stb_image). Works on
// bytes, so the source can be the workspace, a server blob or an embedded file (IFileReader).

#include <string>
#include <string_view>
#include <vector>

#include "core/Base.h"

namespace vt {

// 8-bit image, rows top to bottom.
struct Image {
    u32 width = 0;
    u32 height = 0;
    u32 channels = 0; // as stored in `pixels` (1..4)
    std::vector<u8> pixels;
};

// Scalar field in 0..1, row-major, rows top to bottom (v = 0 at the top, like texture coordinates).
struct HeightField {
    u32 width = 0;
    u32 height = 0;
    std::vector<f32> values;

    f32 At(u32 x, u32 y) const { return values[static_cast<usize>(y) * width + x]; }
};

struct ImageDecodeResult {
    bool ok = false;
    std::string error;
    Image image;
};

struct HeightFieldDecodeResult {
    bool ok = false;
    std::string error;
    HeightField field;
};

// `channels` = 0 keeps the source's channel count; 1..4 converts.
ImageDecodeResult DecodeImage(std::string_view bytes, u32 channels = 0);

// Height maps: grey value (luminance for colour images); 16-bit PNGs keep their full precision.
HeightFieldDecodeResult DecodeHeightField(std::string_view bytes);

// Bilinear resampling to `width` x `height`. With `wrap` the source tiles (sampling across the edges
// blends with the opposite side), otherwise edges are clamped.
HeightField ResampleHeightField(const HeightField& source, u32 width, u32 height, bool wrap);

} // namespace vt
