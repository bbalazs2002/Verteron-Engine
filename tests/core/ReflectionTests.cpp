#include <gtest/gtest.h>

#include "core/reflection/Reflection.h"

struct ReflectedSample {
    float speed = 1.0f;
    glm::vec3 axis{0.0f, 1.0f, 0.0f};
    int hiddenCounter = 0;
};
VT_COMPONENT(ReflectedSample, 3, VT_FIELD(speed, vt::Range(0.0f, 10.0f)), VT_FIELD(axis),
             VT_FIELD(hiddenCounter, vt::Hidden{}, vt::ReadOnly{}));

struct EmptyTag {};
VT_COMPONENT(EmptyTag, 1);

namespace vt {
namespace {

TEST(Reflection, DescribesFields) {
    using Traits = ComponentTraits<ReflectedSample>;
    EXPECT_EQ(Traits::Name(), "ReflectedSample");
    EXPECT_EQ(Traits::Version(), 3u);
    const auto& fields = Traits::Fields();
    ASSERT_EQ(fields.size(), 3u);

    EXPECT_EQ(fields[0].name, "speed");
    EXPECT_EQ(fields[0].type, FieldType::F32);
    EXPECT_EQ(fields[0].offset, offsetof(ReflectedSample, speed));
    EXPECT_TRUE(fields[0].attributes.hasRange);
    EXPECT_FLOAT_EQ(fields[0].attributes.rangeMax, 10.0f);

    EXPECT_EQ(fields[1].type, FieldType::Vec3);
    EXPECT_EQ(fields[1].size, sizeof(glm::vec3));

    EXPECT_TRUE(fields[2].attributes.hidden);
    EXPECT_TRUE(fields[2].attributes.readOnly);
}

TEST(Reflection, ComponentWithoutFields) {
    EXPECT_TRUE(ComponentTraits<EmptyTag>::Fields().empty());
    EXPECT_TRUE(ReflectedComponent<EmptyTag>);
}

} // namespace
} // namespace vt
