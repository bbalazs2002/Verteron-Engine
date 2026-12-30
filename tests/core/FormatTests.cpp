#include <gtest/gtest.h>

#include "core/Format.h"

namespace vt {
namespace {

TEST(Format, ReplacesPlaceholdersInOrder) {
    EXPECT_EQ(Format("{} + {} = {}", 1, 2, "three"), "1 + 2 = three");
    EXPECT_EQ(Format("no placeholders"), "no placeholders");
    EXPECT_EQ(Format("{} left over {}", 7), "7 left over {}");
}

TEST(Format, FixedDecimals) {
    EXPECT_EQ(Format("{:.4f}", 0.0714175), "0.0714");
    EXPECT_EQ(Format("{:.4f}{}", 1.0, "  "), "1.0000  ");
    EXPECT_EQ(Format("deviation {:.2f} at {}", 0.126, 3), "deviation 0.13 at 3");
    EXPECT_EQ(Format("{:.0f}", 2.6), "3");
    // The stream's state does not leak into the next value.
    EXPECT_EQ(Format("{:.1f} {}", 1.25, 0.333333), "1.2 0.333333");
}

TEST(Format, OtherBracesAndSpecsAreText) {
    EXPECT_EQ(Format("{\"a\": {}}", 5), "{\"a\": 5}");
    EXPECT_EQ(Format("{x} {}", 1), "{x} 1");
    EXPECT_EQ(Format("{:>8}", 42), "42"); // unsupported spec: printed as "{}"
}

} // namespace
} // namespace vt
