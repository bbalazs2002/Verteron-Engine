#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "ecs/ComponentRegistry.h"
#include "ecs/Entity.h"
#include "serialization/FieldSerializer.h"

namespace serialization_test {

struct Everything {
    bool flag = true;
    vt::i32 count = -3;
    vt::u32 mask = 0xFFFFFFFFu;
    float speed = 1.5f;
    double precise = 0.1;
    glm::vec2 uv{0.25f, 0.5f};
    glm::vec3 position{1.0f, 2.0f, 3.0f};
    glm::vec4 color{0.1f, 0.2f, 0.3f, 1.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::mat4 transform{1.0f};
    vt::Entity target{};
};

} // namespace serialization_test

VT_COMPONENT(serialization_test::Everything, 2, VT_FIELD(flag), VT_FIELD(count), VT_FIELD(mask), VT_FIELD(speed),
             VT_FIELD(precise), VT_FIELD(uv), VT_FIELD(position), VT_FIELD(color), VT_FIELD(rotation),
             VT_FIELD(transform), VT_FIELD(target));

namespace vt {
namespace {

using serialization_test::Everything;

TEST(FieldSerializer, RoundTripsEveryFieldType) {
    ComponentRegistry registry;
    const ComponentId id = registry.Register<Everything>();
    const ComponentInfo& info = registry.Info(id);

    Everything source;
    source.flag = false;
    source.count = 123456;
    source.speed = -0.75f;
    source.precise = 1.0 / 3.0;
    source.position = {4.0f, 5.0f, 6.0f};
    source.rotation = glm::quat(0.5f, 0.5f, 0.5f, 0.5f);
    source.transform[3] = glm::vec4(7.0f, 8.0f, 9.0f, 1.0f);
    source.target = Entity{17, 3};

    const JsonValue json = SerializeComponent(info, &source);
    const std::string text = WriteJson(json);
    JsonValue parsed;
    std::string error;
    ASSERT_TRUE(ParseJson(text, parsed, error)) << error;

    Everything restored;
    restored.count = 0;
    std::vector<std::string> warnings;
    ASSERT_TRUE(DeserializeComponent(info, parsed, &restored, &warnings));
    EXPECT_TRUE(warnings.empty()) << warnings.front();
    EXPECT_EQ(restored.flag, source.flag);
    EXPECT_EQ(restored.count, source.count);
    EXPECT_EQ(restored.mask, source.mask);
    EXPECT_EQ(restored.speed, source.speed);
    EXPECT_EQ(restored.precise, source.precise);
    EXPECT_EQ(restored.uv, source.uv);
    EXPECT_EQ(restored.position, source.position);
    EXPECT_EQ(restored.color, source.color);
    EXPECT_EQ(restored.rotation, source.rotation);
    EXPECT_EQ(restored.transform, source.transform);
    EXPECT_EQ(restored.target, source.target);
}

TEST(FieldSerializer, ToleratesMissingUnknownAndMistypedFields) {
    ComponentRegistry registry;
    const ComponentInfo& info = registry.Info(registry.Register<Everything>());

    JsonValue json;
    std::string error;
    ASSERT_TRUE(ParseJson(R"({"type": "serialization_test::Everything", "version": 1,
                              "fields": {"speed": 9, "removedField": 1, "count": "many", "mask": -1}})",
                          json, error))
        << error;
    Everything restored;
    std::vector<std::string> warnings;
    ASSERT_TRUE(DeserializeComponent(info, json, &restored, &warnings));
    EXPECT_EQ(restored.speed, 9.0f);         // present: read
    EXPECT_EQ(restored.count, -3);           // mistyped: default kept
    EXPECT_EQ(restored.mask, 0xFFFFFFFFu);   // out of range for u32: default kept
    EXPECT_EQ(restored.position.y, 2.0f);    // missing: default kept
    EXPECT_EQ(warnings.size(), 4u);          // version, unknown, two mistyped
}

TEST(FieldSerializer, RejectsAnotherComponentType) {
    ComponentRegistry registry;
    const ComponentInfo& info = registry.Info(registry.Register<Everything>());
    JsonValue json = JsonValue::MakeObject();
    json.Set("type", "Other");
    Everything restored;
    EXPECT_FALSE(DeserializeComponent(info, json, &restored));
}

} // namespace
} // namespace vt
