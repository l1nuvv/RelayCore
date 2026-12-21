#pragma once

#include "relaycore/physics/collision.h"

#include <algorithm>
#include <cmath>

namespace RelayCore::physics::detail
{
    struct RaySlabAxis {
        float reciprocal = 0.0F;
        float entering_normal = 0.0F; // Zero denotes an axis parallel to the ray.
    };

    [[nodiscard]] inline auto make_ray_slab_axis(const float direction) -> RaySlabAxis
    {
        constexpr float kDirectionEpsilon = 0.0001F;
        if (std::abs(direction) <= kDirectionEpsilon)
            return {};
        return {1.0F / direction, direction > 0.0F ? -1.0F : 1.0F};
    }

    template<typename Axis>
    [[nodiscard]] auto intersect_aabb_ray(
        const glm::vec3& origin,
        const Aabb& bounds,
        const float max_distance,
        const Axis& slab_axis
    ) -> std::optional<RayIntersection>
    {
        float t_min = 0.0F;
        glm::vec3 normal{};
        float t_max = std::max(max_distance, 0.0F);
        for (int axis = 0; axis < 3; ++axis)
        {
            const auto [reciprocal, entering_normal] = slab_axis(axis);
            const float axis_origin = origin[axis];
            const float axis_min = bounds.mins[axis];
            const float axis_max = bounds.maxs[axis];
            if (entering_normal == 0.0F)
            {
                if (axis_origin < axis_min || axis_origin > axis_max)
                    return std::nullopt;
                continue;
            }

            float axis_t0 = (axis_min - axis_origin) * reciprocal;
            float axis_t1 = (axis_max - axis_origin) * reciprocal;
            if (axis_t0 > axis_t1)
                std::swap(axis_t0, axis_t1);

            if (axis_t0 > t_min)
            {
                normal = {};
                normal[axis] = entering_normal;
            }
            t_min = std::max(t_min, axis_t0);
            t_max = std::min(t_max, axis_t1);
            if (t_min > t_max)
                return std::nullopt;
        }
        return t_min <= max_distance ? std::optional<RayIntersection>{{t_min, normal}} : std::nullopt;
    }
} // namespace RelayCore::physics::detail
