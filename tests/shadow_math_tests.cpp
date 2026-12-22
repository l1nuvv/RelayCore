#include "relaycore/render/render_queue.h"
#include "relaycore/render/shadow_math.h"

#include <cmath>
#include <doctest/doctest.h>
#include <glm/geometric.hpp>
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

TEST_CASE("point shadow range keeps tangent casters in order and resets for the next light")
{
    using namespace RelayCore::render;
    const std::array<RenderItem, 5> items{};
    const LocalLight light{{2, 1, -3}, {1, 1, 1}, 4};
    const std::array bounds{
        ShadowCasterBounds{&items[0], {8, 1, -3, 2}},
        ShadowCasterBounds{&items[1], {std::nextafter(8.F, 9.F), 1, -3, 2}},
        ShadowCasterBounds{&items[2], {-2, 1, -3, 0}},
        ShadowCasterBounds{&items[3], {2, 1, -3, .125F}},
        ShadowCasterBounds{&items[4], {2, 4, 0, .5F}}
    };
    std::vector<ShadowCasterBounds> candidates;
    select_point_shadow_candidates(bounds, light, candidates);
    REQUIRE(candidates.size() == 4);
    CHECK(candidates[0].item == &items[0]);
    CHECK(candidates[1].item == &items[2]);
    CHECK(candidates[2].item == &items[3]);
    CHECK(candidates[3].item == &items[4]);
    for (int face = 0; face < 6; ++face)
    {
        const auto planes = shadow_frustum_planes(point_shadow_view_projection(light, face));
        std::vector<const RenderItem*> expected, actual;
        for (const auto& caster : bounds)
        {
            const auto center = glm::vec3(caster.sphere);
            if (!sphere_intersects_shadow_frustum(planes, center, caster.sphere.w))
                continue;
            const auto delta = center - light.position;
            const float range = light.radius + caster.sphere.w;
            if (glm::dot(delta, delta) <= range * range)
                expected.push_back(caster.item);
        }
        for (const auto& caster : candidates)
            if (sphere_intersects_shadow_frustum(planes, glm::vec3(caster.sphere), caster.sphere.w))
                actual.push_back(caster.item);
        CHECK(actual == expected);
    }
    select_point_shadow_candidates(bounds, LocalLight{{100, 1, -3}, {1, 1, 1}, 1}, candidates);
    CHECK(candidates.empty());
}
