#include <gtest/gtest.h>

#include <string>

#include "core/memory/Handle.h"

namespace vt {
namespace {

TEST(HandlePool, DetectsStaleHandles) {
    HandlePool<std::string> pool;
    const auto a = pool.Create("alpha");
    ASSERT_TRUE(pool.IsValid(a));
    EXPECT_EQ(*pool.Get(a), "alpha");
    pool.Destroy(a);
    EXPECT_FALSE(pool.IsValid(a));
    EXPECT_EQ(pool.Get(a), nullptr);

    const auto b = pool.Create("beta"); // reuses the slot with a new generation
    EXPECT_EQ(b.index, a.index);
    EXPECT_NE(b.generation, a.generation);
    EXPECT_FALSE(pool.IsValid(a));
    EXPECT_TRUE(pool.IsValid(b));
}

TEST(HandlePool, PointersStayValidWhileGrowing) {
    HandlePool<std::string> pool;
    const auto first = pool.Create("first");
    const std::string* address = pool.Get(first);
    for (int i = 0; i < 2000; ++i) {
        (void)pool.Create(std::to_string(i));
    }
    EXPECT_EQ(pool.Get(first), address);
    EXPECT_EQ(pool.Size(), 2001u);
}

TEST(HandlePool, NullHandleIsInvalid) {
    HandlePool<int> pool;
    EXPECT_FALSE(pool.IsValid(Handle<int>{}));
    EXPECT_TRUE(Handle<int>{}.IsNull());
}

} // namespace
} // namespace vt
