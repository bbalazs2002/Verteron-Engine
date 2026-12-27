#include <gtest/gtest.h>

#include <glm/gtc/matrix_transform.hpp>

#include "geometry/Frustum.h"
#include "render/DrawBatches.h"

namespace vt {
namespace {

TEST(DrawBatches, GroupsRenderablesByPrimitive) {
    std::vector<GpuNodeRender> renders(6, GpuNodeRender{kNoMesh, 0, 0, 0, 0});
    renders[0].mesh = 2;
    renders[1].mesh = 0;
    renders[2].mesh = 2;
    renders[4].mesh = 9; // outside the primitive table
    renders[5].mesh = 2;
    DrawBatches batches;
    batches.Build({0, 1, 2, 4, 5}, renders, 3);
    ASSERT_EQ(batches.Batches().size(), 2u);
    EXPECT_EQ(batches.Batches()[0].primitive, 2u);
    EXPECT_EQ(batches.Batches()[0].maxInstances, 3u);
    EXPECT_EQ(batches.Batches()[0].instanceBase, 0u);
    EXPECT_EQ(batches.Batches()[1].primitive, 0u);
    EXPECT_EQ(batches.Batches()[1].instanceBase, 3u);
    EXPECT_EQ(batches.InstanceCapacity(), 4u);
    EXPECT_EQ(batches.SkippedRenderables(), 1u);
    EXPECT_EQ(batches.PrimitiveBatch(), (std::vector<u32>{1, DrawBatches::kNoBatch, 0}));
}

TEST(Frustum, ClassifiesSpheres) {
    const glm::mat4 view = glm::lookAt(glm::vec3(0, 0, 10), glm::vec3(0), glm::vec3(0, 1, 0));
    const glm::mat4 projection = glm::perspective(glm::radians(60.0f), 1.0f, 0.5f, 50.0f);
    const Frustum frustum = Frustum::FromViewProjection(projection * view);
    EXPECT_TRUE(frustum.IntersectsSphere({0, 0, 0}, 1));
    EXPECT_FALSE(frustum.IntersectsSphere({0, 0, 11}, 0.4f));  // behind the camera
    EXPECT_TRUE(frustum.IntersectsSphere({0, 0, 9.8f}, 0.4f)); // touches the near plane
    EXPECT_FALSE(frustum.IntersectsSphere({0, 0, -45}, 1));    // beyond the far plane (z = -40 + margin)
    EXPECT_TRUE(frustum.IntersectsSphere({0, 0, -39}, 1));
    // tan(30 deg) * 10 = 5.77 at the origin's depth.
    EXPECT_TRUE(frustum.IntersectsSphere({6.5f, 0, 0}, 1));
    EXPECT_FALSE(frustum.IntersectsSphere({7.5f, 0, 0}, 1));
    EXPECT_FALSE(frustum.IntersectsSphere({0, -7.5f, 0}, 1));
}

} // namespace
} // namespace vt

#include "render/FrameUniforms.h"

namespace vt {
namespace {

TEST(FrameUniforms, RecoversProjectionParameters) {
    const glm::mat4 view = glm::lookAt(glm::vec3(1, 2, 3), glm::vec3(0), glm::vec3(0, 1, 0));
    const glm::mat4 projection = glm::perspective(glm::radians(60.0f), 2.0f, 0.25f, 300.0f);
    const FrameUniforms f = FrameUniforms::Make(view, projection, {800, 400}, 0, 0, 0);
    EXPECT_NEAR(f.projection.y, std::tan(glm::radians(30.0f)), 1e-5f);
    EXPECT_NEAR(f.projection.x, 2.0f * std::tan(glm::radians(30.0f)), 1e-5f);
    EXPECT_NEAR(f.projection.z, 0.25f, 1e-4f);
    EXPECT_NEAR(f.projection.w, 300.0f, 0.05f);
    EXPECT_NEAR(f.cameraPosition.z, 3.0f, 1e-5f);
}

} // namespace
} // namespace vt
