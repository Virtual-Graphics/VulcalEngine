#include "render/camera.h"
#include "render/culling.h"

#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace {

using namespace vulchovy::render;

TEST(CullingTest, AABBTransformHandlesTranslationScaleAndRotation) {
    const AABB unit{ { -1.0f, -2.0f, -3.0f }, { 1.0f, 2.0f, 3.0f } };

    // Translation + non-uniform scale (including negative mirror scale).
    glm::mat4 m = glm::translate(glm::mat4{ 1.0f }, { 10.0f, -5.0f, 2.0f });
    m           = glm::scale(m, { -2.0f, 0.5f, 3.0f });
    const AABB scaled = unit.transformed(m);
    EXPECT_TRUE(scaled.valid());
    EXPECT_NEAR(scaled.min.x, 8.0f, 1e-5f);
    EXPECT_NEAR(scaled.max.x, 12.0f, 1e-5f);
    EXPECT_NEAR(scaled.min.y, -6.0f, 1e-5f);
    EXPECT_NEAR(scaled.max.y, -4.0f, 1e-5f);
    EXPECT_NEAR(scaled.min.z, -7.0f, 1e-5f);
    EXPECT_NEAR(scaled.max.z, 11.0f, 1e-5f);

    // 45-degree rotation around Z expands XY extents of a unit cube to sqrt(2).
    const AABB cube{ { -1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f } };
    const glm::mat4 rot45 = glm::rotate(glm::mat4{ 1.0f }, glm::quarter_pi<float>(), glm::vec3{ 0.0f, 0.0f, 1.0f });
    const AABB rotated    = cube.transformed(rot45);
    const float expected  = std::sqrt(2.0f);
    EXPECT_NEAR(rotated.min.x, -expected, 1e-5f);
    EXPECT_NEAR(rotated.max.x, expected, 1e-5f);
    EXPECT_NEAR(rotated.min.y, -expected, 1e-5f);
    EXPECT_NEAR(rotated.max.y, expected, 1e-5f);
    EXPECT_NEAR(rotated.min.z, -1.0f, 1e-5f);
    EXPECT_NEAR(rotated.max.z, 1.0f, 1e-5f);
}

TEST(CullingTest, PerspectiveFrustumCullsAgainstAllSixPlanes) {
    // Camera at origin looking down -Z, 90 deg vertical FOV, aspect 1.0, near 1.0, far 10.0.
    // At z = -5, visible half-width and half-height are both 5.0.
    const glm::mat4 view = glm::lookAt(glm::vec3{ 0.0f, 0.0f, 0.0f }, glm::vec3{ 0.0f, 0.0f, -1.0f }, glm::vec3{ 0.0f, 1.0f, 0.0f });
    const glm::mat4 proj = glm::perspective(glm::half_pi<float>(), 1.0f, 1.0f, 10.0f);
    const Frustum frustum = Frustum::from_view_projection(proj * view);

    // Inside frustum.
    EXPECT_TRUE(frustum.intersects(AABB{ { -0.5f, -0.5f, -5.5f }, { 0.5f, 0.5f, -4.5f } }));

    // Outside each of the 6 planes.
    EXPECT_FALSE(frustum.intersects(AABB{ { -7.0f, -0.5f, -5.5f }, { -6.0f, 0.5f, -4.5f } })); // Left
    EXPECT_FALSE(frustum.intersects(AABB{ { 6.0f, -0.5f, -5.5f }, { 7.0f, 0.5f, -4.5f } }));   // Right
    EXPECT_FALSE(frustum.intersects(AABB{ { -0.5f, -7.0f, -5.5f }, { 0.5f, -6.0f, -4.5f } })); // Bottom
    EXPECT_FALSE(frustum.intersects(AABB{ { -0.5f, 6.0f, -5.5f }, { 0.5f, 7.0f, -4.5f } }));   // Top
    EXPECT_FALSE(frustum.intersects(AABB{ { -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f } }));   // Near (behind/too close)
    EXPECT_FALSE(frustum.intersects(AABB{ { -0.5f, -0.5f, -12.0f }, { 0.5f, 0.5f, -11.0f } }));// Far

    // Straddling right plane at z = -5 (center at x = 6 is outside, but box reaches x = 4.5 inside).
    EXPECT_TRUE(frustum.intersects(AABB{ { 4.5f, -0.5f, -5.5f }, { 7.5f, 0.5f, -4.5f } }));

    // Huge AABB enclosing the entire frustum.
    EXPECT_TRUE(frustum.intersects(AABB{ { -100.0f, -100.0f, -100.0f }, { 100.0f, 100.0f, 100.0f } }));
}

TEST(CullingTest, OrthographicFrustumMatchesBoxBounds) {
    const glm::mat4 view  = glm::lookAt(glm::vec3{ 0.0f, 0.0f, 5.0f }, glm::vec3{ 0.0f }, glm::vec3{ 0.0f, 1.0f, 0.0f });
    const glm::mat4 proj  = glm::ortho(-2.0f, 2.0f, -3.0f, 3.0f, 1.0f, 10.0f); // z in [-5, +4]
    const Frustum frustum = Frustum::from_view_projection(proj * view);

    EXPECT_TRUE(frustum.intersects(AABB{ { -1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f } }));
    EXPECT_FALSE(frustum.intersects(AABB{ { 2.5f, -1.0f, -1.0f }, { 3.5f, 1.0f, 1.0f } }));
    EXPECT_FALSE(frustum.intersects(AABB{ { -1.0f, 3.5f, -1.0f }, { 1.0f, 4.5f, 1.0f } }));
    EXPECT_FALSE(frustum.intersects(AABB{ { -1.0f, -1.0f, 4.5f }, { 1.0f, 1.0f, 5.5f } }));
    EXPECT_FALSE(frustum.intersects(AABB{ { -1.0f, -1.0f, -6.5f }, { 1.0f, 1.0f, -5.5f } }));
}

TEST(CullingTest, DegenerateMatrixNeverFalselyCulls) {
    const Frustum frustum = Frustum::from_view_projection(glm::mat4{ 0.0f });
    EXPECT_TRUE(frustum.intersects(AABB{ { -1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f } }));
}

} // namespace
