#include "asset/ImageDecoder.h"

#include <algorithm>
#include <cmath>
#include <limits>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO // decode from memory only
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#include <stb_image.h>

namespace vt {

namespace {

bool CheckSize(std::string_view bytes, std::string& error) {
    if (bytes.empty()) {
        error = "empty image data";
        return false;
    }
    if (bytes.size() > static_cast<usize>(std::numeric_limits<int>::max())) {
        error = "image data too large";
        return false;
    }
    return true;
}

const stbi_uc* Data(std::string_view bytes) {
    return reinterpret_cast<const stbi_uc*>(bytes.data());
}

} // namespace

ImageDecodeResult DecodeImage(std::string_view bytes, u32 channels) {
    ImageDecodeResult result;
    if (!CheckSize(bytes, result.error)) {
        return result;
    }
    if (channels > 4) {
        result.error = "channels must be 0..4";
        return result;
    }
    int width = 0;
    int height = 0;
    int sourceChannels = 0;
    stbi_uc* pixels = stbi_load_from_memory(Data(bytes), static_cast<int>(bytes.size()), &width, &height,
                                            &sourceChannels, static_cast<int>(channels));
    if (pixels == nullptr) {
        result.error = std::string("cannot decode image: ") + stbi_failure_reason();
        return result;
    }
    result.image.width = static_cast<u32>(width);
    result.image.height = static_cast<u32>(height);
    result.image.channels = channels != 0 ? channels : static_cast<u32>(sourceChannels);
    const usize size = static_cast<usize>(width) * static_cast<usize>(height) * result.image.channels;
    result.image.pixels.assign(pixels, pixels + size);
    stbi_image_free(pixels);
    result.ok = true;
    return result;
}

HeightFieldDecodeResult DecodeHeightField(std::string_view bytes) {
    HeightFieldDecodeResult result;
    if (!CheckSize(bytes, result.error)) {
        return result;
    }
    int width = 0;
    int height = 0;
    int sourceChannels = 0;
    const int size = static_cast<int>(bytes.size());
    // stb converts to one channel with the luminance formula (only RGB weighting, alpha ignored).
    if (stbi_is_16_bit_from_memory(Data(bytes), size) != 0) {
        stbi_us* pixels = stbi_load_16_from_memory(Data(bytes), size, &width, &height, &sourceChannels, 1);
        if (pixels == nullptr) {
            result.error = std::string("cannot decode height map: ") + stbi_failure_reason();
            return result;
        }
        result.field.values.resize(static_cast<usize>(width) * static_cast<usize>(height));
        for (usize i = 0; i < result.field.values.size(); ++i) {
            result.field.values[i] = static_cast<f32>(pixels[i]) / 65535.0f;
        }
        stbi_image_free(pixels);
    } else {
        stbi_uc* pixels = stbi_load_from_memory(Data(bytes), size, &width, &height, &sourceChannels, 1);
        if (pixels == nullptr) {
            result.error = std::string("cannot decode height map: ") + stbi_failure_reason();
            return result;
        }
        result.field.values.resize(static_cast<usize>(width) * static_cast<usize>(height));
        for (usize i = 0; i < result.field.values.size(); ++i) {
            result.field.values[i] = static_cast<f32>(pixels[i]) / 255.0f;
        }
        stbi_image_free(pixels);
    }
    result.field.width = static_cast<u32>(width);
    result.field.height = static_cast<u32>(height);
    result.ok = true;
    return result;
}

HeightField ResampleHeightField(const HeightField& source, u32 width, u32 height, bool wrap) {
    HeightField out;
    out.width = width;
    out.height = height;
    out.values.resize(static_cast<usize>(width) * height);
    if (source.width == 0 || source.height == 0 || width == 0 || height == 0) {
        std::fill(out.values.begin(), out.values.end(), 0.0f);
        return out;
    }
    const i32 sw = static_cast<i32>(source.width);
    const i32 sh = static_cast<i32>(source.height);
    auto sample = [&](i32 x, i32 y) {
        if (wrap) {
            x = (x % sw + sw) % sw;
            y = (y % sh + sh) % sh;
        } else {
            x = std::clamp(x, 0, sw - 1);
            y = std::clamp(y, 0, sh - 1);
        }
        return source.At(static_cast<u32>(x), static_cast<u32>(y));
    };
    for (u32 y = 0; y < height; ++y) {
        // Texel centres map onto texel centres (texture convention).
        const f32 fy = (static_cast<f32>(y) + 0.5f) * static_cast<f32>(sh) / static_cast<f32>(height) - 0.5f;
        const i32 y0 = static_cast<i32>(std::floor(fy));
        const f32 ty = fy - static_cast<f32>(y0);
        for (u32 x = 0; x < width; ++x) {
            const f32 fx = (static_cast<f32>(x) + 0.5f) * static_cast<f32>(sw) / static_cast<f32>(width) - 0.5f;
            const i32 x0 = static_cast<i32>(std::floor(fx));
            const f32 tx = fx - static_cast<f32>(x0);
            const f32 top = sample(x0, y0) * (1.0f - tx) + sample(x0 + 1, y0) * tx;
            const f32 bottom = sample(x0, y0 + 1) * (1.0f - tx) + sample(x0 + 1, y0 + 1) * tx;
            out.values[static_cast<usize>(y) * width + x] = top * (1.0f - ty) + bottom * ty;
        }
    }
    return out;
}

} // namespace vt
