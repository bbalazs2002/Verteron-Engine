#include <gtest/gtest.h>

#include <string>

#include "core/serialization/Json.h"

namespace vt {
namespace {

TEST(Json, RoundTripsADocumentKeepingKeyOrder) {
    JsonValue doc = JsonValue::MakeObject();
    doc.Set("name", "Verteron \"engine\"\n");
    doc.Set("version", 3);
    doc.Set("ratio", 0.1);
    doc.Set("enabled", true);
    doc.Set("nothing", nullptr);
    JsonValue& list = doc.Set("list", JsonValue::MakeArray());
    list.Append(1);
    list.Append(-2.5);
    list.Append(JsonValue::MakeObject()).Set("nested", "yes");
    doc.Set("zeta", "last");

    for (bool pretty : {true, false}) {
        const std::string text = WriteJson(doc, {pretty});
        JsonValue parsed;
        std::string error;
        ASSERT_TRUE(ParseJson(text, parsed, error)) << error << "\n" << text;
        EXPECT_EQ(parsed, doc);
        EXPECT_EQ(parsed.AsObject().front().first, "name");
        EXPECT_EQ(parsed.AsObject().back().first, "zeta");
    }
}

TEST(Json, NumbersRoundTripExactly) {
    for (double value : {0.1, 1.0 / 3.0, 3.4028234663852886e38, -7.0, 4294967295.0, 1e-300}) {
        JsonValue parsed;
        std::string error;
        ASSERT_TRUE(ParseJson(WriteJson(JsonValue(value), {false}), parsed, error)) << error;
        EXPECT_EQ(parsed.AsNumber(), value);
    }
    EXPECT_EQ(WriteJson(JsonValue(3), {false}), "3");
}

TEST(Json, ParsesEscapesAndUnicode) {
    JsonValue value;
    std::string error;
    ASSERT_TRUE(ParseJson(R"("a\u00e9\ud83d\ude00\t\/")", value, error)) << error;
    EXPECT_EQ(value.AsString(), "a\xC3\xA9\xF0\x9F\x98\x80\t/");
}

TEST(Json, RejectsInvalidInputWithPosition) {
    const char* invalid[] = {"",          "{",          "[1,]",     "{\"a\" 1}", "01",       "1.",
                             "\"\\x\"",   "tru",        "[1] [2]",  "{\"a\":1,\"a\":2}", "\"\x01\"", "1e999",
                             "\"\\ud800\""};
    for (const char* text : invalid) {
        JsonValue value;
        std::string error;
        EXPECT_FALSE(ParseJson(text, value, error)) << text;
        EXPECT_NE(error.find("line"), std::string::npos) << text;
    }
}

TEST(Json, LimitsNestingDepth) {
    const std::string deep = std::string(1000, '[') + std::string(1000, ']');
    JsonValue value;
    std::string error;
    EXPECT_FALSE(ParseJson(deep, value, error));
    EXPECT_NE(error.find("deep"), std::string::npos);
    EXPECT_TRUE(ParseJson(std::string(50, '[') + std::string(50, ']'), value, error));
}

TEST(Json, AccessorsAreSafeOnWrongKinds) {
    const JsonValue number(5);
    EXPECT_EQ(number.AsString(), "");
    EXPECT_TRUE(number.AsArray().empty());
    EXPECT_EQ(number.Find("x"), nullptr);
    EXPECT_EQ(number.AsBool(true), true);
}

} // namespace
} // namespace vt
