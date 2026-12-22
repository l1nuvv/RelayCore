#include "relaycore/physics/world_query.h"

#include "relaycore/core/profiling.h"
#include "relaycore/physics/aabb_ray.h"
#include "relaycore/physics/physics_world.h"

#include <algorithm>
#include <cmath>
#include <glm/vector_relational.hpp>

namespace RelayCore::physics
{
    WorldQuery::WorldQuery(
        const std::span<const WorldCollider> static_colliders,
        const std::span<const WorldCollider> doors,
        const std::span<const WorldCollider> actors
    ) noexcept : colliders_{static_colliders, doors, actors}
    {}

    WorldQuery::WorldQuery(
        const PhysicsWorld& physics,
        const std::span<const WorldCollider> doors,
        const std::span<const WorldCollider> actors
    ) noexcept : colliders_{{physics.box_colliders(), doors, actors}}, physics_(&physics)
    {}

    auto WorldQuery::with_actors(const std::span<const WorldCollider> actors) const noexcept -> WorldQuery
    {
        auto result = *this;
        result.colliders_[2] = actors;
        return result;
    }

    auto WorldQuery::static_only() const noexcept -> WorldQuery
    {
        auto result = *this;
        result.colliders_[1] = {};
        result.colliders_[2] = {};
        return result;
    }

    auto WorldQuery::overlaps_volume(const Aabb& bounds) const -> bool
    {
        if (dynamic_overlap(bounds))
            return true;
        if (physics_)
            return physics_->overlap_box((bounds.maxs + bounds.mins) * 0.5F, (bounds.maxs - bounds.mins) * 0.5F)
                .has_value();
        return std::ranges::any_of(colliders_[0], [&](const auto& collider) {
            return overlaps(bounds, collider.bounds, 0);
        });
    }

    auto WorldQuery::dynamic_overlap(const Aabb& bounds) const -> bool
    {
        RELAYCORE_PROFILE_FUNCTION();
        for (const auto colliders : {colliders_[1], colliders_[2]})
            for (const auto& collider : colliders)
                if (overlaps(bounds, collider.bounds, 0))
                    return true;
        return false;
    }

    auto WorldQuery::overlaps_box(const Aabb& bounds, const float epsilon) const -> bool
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (physics_)
        {
            const auto centre = (bounds.mins + bounds.maxs) * .5F;
            const auto half_extents = (bounds.maxs - bounds.mins) * .5F - glm::vec3{epsilon};
            if (physics_->overlap_box(centre, half_extents, WorldQueryMask::All))
                return true;
        }
        for (std::size_t group = physics_ ? 1 : 0; group < colliders_.size(); ++group)
            for (const auto& collider : colliders_[group])
                if (overlaps(bounds, collider.bounds, epsilon))
                    return true;
        return false;
    }

    auto
    WorldQuery::local_static(const Aabb& bounds, std::vector<WorldCollider>& candidates, bool* remained_in_bounds) const
        -> WorldQuery
    {
        RELAYCORE_PROFILE_FUNCTION();
        candidates.clear();
        candidates.reserve(colliders_[0].size());
        for (const auto& collider : colliders_[0])
            if (overlaps(bounds, collider.bounds, 0))
                candidates.push_back(collider);
        auto result = *this;
        result.local_static_colliders_ = candidates;
        result.local_static_bounds_ = bounds;
        result.remained_in_local_bounds_ = remained_in_bounds;
        if (remained_in_bounds)
            *remained_in_bounds = true;
        return result;
    }

    auto WorldQuery::raycast(
        const glm::vec3& origin,
        const glm::vec3& direction,
        const float max_distance,
        const WorldQueryMask mask
    ) const -> std::optional<WorldQueryHit>
    {
        RELAYCORE_PROFILE_FUNCTION();
        auto result =
            physics_ ? physics_->raycast(origin, direction, max_distance, mask) : std::optional<WorldQueryHit>{};
        const auto static_colliders = physics_ ? std::span<const WorldCollider>{} : colliders_[0];
        const auto count = static_colliders.size() + colliders_[1].size() + colliders_[2].size();
        if (count == 0)
            return result;

        float distance = result ? result->distance : max_distance;
        const auto included = [mask](const WorldCollider& collider) {
            return (static_cast<std::uint8_t>(mask) & static_cast<std::uint8_t>(query_layer(collider.object.kind)))
                   != 0;
        };
        const auto accept_hit = [&](const WorldCollider& collider, const RayIntersection& hit) {
            distance = hit.distance;
            result = WorldQueryHit{
                .distance = distance,
                .fraction = max_distance > 0 ? distance / max_distance : 0,
                .position = origin + direction * distance,
                .normal = hit.normal,
                .surface = collider.surface,
                .object = collider.object,
            };
        };

        // With only one candidate, calculate reciprocals only for the axes we actually reach.
        if (count == 1)
        {
            const auto group = !static_colliders.empty() ? static_colliders
                               : !colliders_[1].empty()  ? colliders_[1]
                                                         : colliders_[2];
            const auto& collider = group.front();
            if (included(collider))
                if (const auto hit = ray_intersection(origin, direction, collider.bounds, distance))
                    accept_hit(collider, *hit);
            return result;
        }

        const std::array slabs{
            detail::make_ray_slab_axis(direction.x),
            detail::make_ray_slab_axis(direction.y),
            detail::make_ray_slab_axis(direction.z),
        };
        const auto slab_axis = [&](int axis) {
            return slabs[axis];
        };
        for (const auto colliders : {static_colliders, colliders_[1], colliders_[2]})
        {
            for (const auto& collider : colliders)
            {
                if (included(collider))
                    if (const auto hit = detail::intersect_aabb_ray(origin, collider.bounds, distance, slab_axis))
                        accept_hit(collider, *hit);
            }
        }
        return result;
    }

    auto WorldQuery::move_axis(
        const glm::vec3& start_position,
        const CollisionConfig& config,
        const int axis,
        const float delta
    ) const -> AxisMoveResult
    {
        RELAYCORE_PROFILE_FUNCTION();
        glm::vec3 position = start_position;
        position[axis] += delta;
        const std::array<float, 3> min_offsets{-config.radius, 0, -config.radius};
        const std::array<float, 3> max_offsets{config.radius, config.height, config.radius};
        bool hit = false;
        if (physics_ && delta != 0)
        {
            glm::vec3 half_extents{config.radius, config.height * .5F, config.radius};
            // Match the AABB overlap tolerance on the two axes orthogonal to travel.
            for (int component = 0; component < 3; ++component)
                if (component != axis)
                    half_extents[component] -= config.epsilon;
            const auto centre = start_position + glm::vec3{0, config.height * .5F, 0};
            glm::vec3 displacement{};
            displacement[axis] = delta;
            auto contact = physics_->cast_box(centre, half_extents, displacement, WorldQueryMask::World, true);
            // Another axis may have left the player within its overlap tolerance. Only a shallow
            // initial contact that is separating can be retried; the full movement is swept again.
            if (contact && contact->fraction == 0 && axis != 1 && config.epsilon > 0
                && half_extents[axis] > config.epsilon
                && physics_->separating_from_shallow_mesh_contact(centre, half_extents, displacement, config.epsilon))
            {
                half_extents[axis] -= config.epsilon;
                contact = physics_->cast_box(centre, half_extents, displacement, WorldQueryMask::World, true);
            }
            if (contact)
            {
                const auto travel = std::max(0.0F, std::abs(delta) * contact->fraction - config.epsilon);
                position[axis] = start_position[axis] + std::copysign(travel, delta);
                hit = true;
            }
        }
        auto actor = make_player_aabb(position, config.radius, config.height);
        const auto inside_local_bounds = [&] {
            return glm::all(glm::greaterThanEqual(actor.mins, local_static_bounds_->mins))
                   && glm::all(glm::lessThanEqual(actor.maxs, local_static_bounds_->maxs));
        };
        const bool local = local_static_bounds_ && inside_local_bounds();
        if (local_static_bounds_ && !local && remained_in_local_bounds_)
            *remained_in_local_bounds_ = false;
        for (std::size_t group = 0; group < colliders_.size(); ++group)
        {
            const auto colliders = group == 0 && local ? local_static_colliders_ : colliders_[group];
            for (const auto& collider : colliders)
            {
                const auto& solid = collider.bounds;
                if (!overlaps(actor, solid, config.epsilon))
                    continue;
                hit = true;
                if (delta > 0)
                    position[axis] = std::min(position[axis], solid.mins[axis] - max_offsets[axis] - config.epsilon);
                else if (delta < 0)
                    position[axis] = std::max(position[axis], solid.maxs[axis] - min_offsets[axis] + config.epsilon);
                actor = make_player_aabb(position, config.radius, config.height);
                if (group == 0 && local && !inside_local_bounds())
                {
                    if (remained_in_local_bounds_)
                        *remained_in_local_bounds_ = false;
                    auto full = *this;
                    full.local_static_bounds_.reset();
                    return full.move_axis(start_position, config, axis, delta);
                }
            }
        }
        if (local_static_bounds_ && remained_in_local_bounds_ && !inside_local_bounds())
            *remained_in_local_bounds_ = false;
        return {.position_axis = position[axis], .hit = hit};
    }
} // namespace RelayCore::physics
