#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "asset/ImageDecoder.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

namespace vt {
namespace {

std::string EncodePng(u32 width, u32 height, u32 channels, const std::vector<u8>& pixels) {
    std::string out;
    stbi_write_png_to_func(
        [](void* context, void* data, int size) {
            static_cast<std::string*>(context)->append(static_cast<const char*>(data), static_cast<usize>(size));
        },
        &out, static_cast<int>(width), static_cast<int>(height), static_cast<int>(channels), pixels.data(),
        static_cast<int>(width * channels));
    return out;
}

TEST(ImageDecoder, DecodesPngPixels) {
    const std::vector<u8> rgba = {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 255, 10, 20, 30, 40};
    const ImageDecodeResult result = DecodeImage(EncodePng(2, 2, 4, rgba));
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.image.width, 2u);
    EXPECT_EQ(result.image.height, 2u);
    EXPECT_EQ(result.image.channels, 4u);
    EXPECT_EQ(result.image.pixels, rgba);
    EXPECT_EQ(DecodeImage(EncodePng(2, 2, 4, rgba), 1).image.channels, 1u);
}

TEST(ImageDecoder, HeightFieldFromGreyAndColour) {
    const std::vector<u8> grey = {0, 51, 204, 255};
    const HeightFieldDecodeResult result = DecodeHeightField(EncodePng(2, 2, 1, grey));
    ASSERT_TRUE(result.ok) << result.error;
    ASSERT_EQ(result.field.values.size(), 4u);
    EXPECT_FLOAT_EQ(result.field.At(0, 0), 0.0f);
    EXPECT_FLOAT_EQ(result.field.At(1, 0), 0.2f);
    EXPECT_FLOAT_EQ(result.field.At(0, 1), 0.8f);
    EXPECT_FLOAT_EQ(result.field.At(1, 1), 1.0f);
    // Colour images use the luminance: white stays 1, black 0.
    const std::vector<u8> rgb = {255, 255, 255, 0, 0, 0};
    const HeightFieldDecodeResult colour = DecodeHeightField(EncodePng(2, 1, 3, rgb));
    ASSERT_TRUE(colour.ok);
    EXPECT_FLOAT_EQ(colour.field.At(0, 0), 1.0f);
    EXPECT_FLOAT_EQ(colour.field.At(1, 0), 0.0f);
}

TEST(ImageDecoder, RejectsGarbage) {
    EXPECT_FALSE(DecodeImage("not an image").ok);
    EXPECT_FALSE(DecodeHeightField("").ok);
}

TEST(ImageDecoder, ResampleKeepsConstantsAndWraps) {
    HeightField flat{4, 4, std::vector<f32>(16, 0.25f)};
    for (const f32 v : ResampleHeightField(flat, 7, 3, true).values) {
        EXPECT_FLOAT_EQ(v, 0.25f);
    }
    // A 2x1 field [0, 1] upsampled to 4x1: clamped edges keep the extremes, wrapping blends across the seam.
    HeightField ramp{2, 1, {0.0f, 1.0f}};
    const HeightField clamped = ResampleHeightField(ramp, 4, 1, false);
    EXPECT_FLOAT_EQ(clamped.values[0], 0.0f);
    EXPECT_FLOAT_EQ(clamped.values[3], 1.0f);
    const HeightField wrapped = ResampleHeightField(ramp, 4, 1, true);
    EXPECT_FLOAT_EQ(wrapped.values[0], 0.25f); // a quarter texel from the 1 on the other side
    EXPECT_FLOAT_EQ(wrapped.values[3], 0.75f);
    // Same size: identity.
    EXPECT_EQ(ResampleHeightField(ramp, 2, 1, true).values, ramp.values);
}

} // namespace
} // namespace vt
