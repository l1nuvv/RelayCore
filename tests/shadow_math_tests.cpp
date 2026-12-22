#include "relaycore/render/shadow_math.h"

#include <cmath>
#include <doctest/doctest.h>
#include <limits>

TEST_CASE("shadow frustum includes tangent spheres on all six differently scaled planes")
{
    using namespace RelayCore::render;
    glm::mat4 projection{1};
    projection[0][0] = 2;
    projection[1][1] = 4;
    projection[2][2] = 8;
    const auto planes = shadow_frustum_planes(projection);
    CHECK(sphere_intersects_shadow_frustum(planes, glm::vec3{0}, 0));
    for (int axis = 0; axis < 3; ++axis)
        for (const float sign : {-1.0F, 1.0F})
        {
            constexpr float radius = .25F;
            glm::vec3 center{0};
            center[axis] = sign * (1.0F / projection[axis][axis] + radius);
            CHECK(sphere_intersects_shadow_frustum(planes, center, radius));
            center[axis] = std::nextafter(center[axis], sign * std::numeric_limits<float>::infinity());
            CHECK_FALSE(sphere_intersects_shadow_frustum(planes, center, radius));
        }
}
