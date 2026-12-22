#include "relaycore/core/profiling.h"
#include "relaycore/gameplay/interaction_runtime.h"
#include "relaycore/gameplay/interaction_runtime_detail.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <limits>

namespace RelayCore::gameplay
{
    namespace
    {
        template<typename IndexProvider>
        auto find_focused_usable_impl(
            const glm::vec3& eye_position,
            const glm::vec3& view_forward,
            const std::vector<RuntimeUsable>& usables,
            const std::size_t candidate_count,
            IndexProvider&& index_provider,
            const float max_distance,
            const float min_facing_dot,
            const physics::WorldQuery blockers
        ) -> InteractionQueryResult
        {
            RELAYCORE_PROFILE_FUNCTION();
            InteractionQueryResult result{};
            bool best_direct_hit = false;
            float best_rank_distance = std::numeric_limits<float>::max();

            const float forward_len_sq = glm::dot(view_forward, view_forward);
            const glm::vec3 forward =
                forward_len_sq > 0.0F ? glm::normalize(view_forward) : glm::vec3{0.0F, 0.0F, -1.0F};

            for (std::size_t candidate = 0; candidate < candidate_count; ++candidate)
            {
                const std::size_t raw_index = static_cast<std::size_t>(index_provider(candidate));
                if (raw_index >= usables.size())
                {
                    continue;
                }
                const RuntimeUsable& usable = usables[raw_index];
                if (!usable.enabled)
                {
                    continue;
                }

                const glm::vec3 focus_origin =
                    usable.has_focus_bounds ? detail::aabb_center(usable.focus_bounds) : usable.origin;
                const glm::vec3 to_focus = focus_origin - eye_position;
                const float forward_distance = glm::dot(to_focus, forward);
                if (forward_distance <= 0.0F)
                {
                    continue;
                }

                const glm::vec3 probe_point = eye_position + forward * forward_distance;
                const glm::vec3 target_point = usable.has_focus_bounds
                                                   ? detail::closest_point_on_aabb(usable.focus_bounds, probe_point)
                                                   : usable.origin;
                const glm::vec3 eye_target = usable.has_focus_bounds
                                                 ? detail::closest_point_on_aabb(usable.focus_bounds, eye_position)
                                                 : usable.origin;
                const float distance = glm::length(eye_target - eye_position);
                const float reach = std::min(max_distance, usable.use_radius);
                if (distance <= 0.0001F || distance > reach)
                {
                    continue;
                }

                const glm::vec3 to_target = target_point - eye_position;
                const float to_target_length = glm::length(to_target);
                const glm::vec3 direction = to_target_length > 0.0001F ? (to_target / to_target_length) : forward;
                const float facing_dot = glm::dot(forward, direction);
                if (facing_dot < min_facing_dot)
                {
                    continue;
                }

                const float lateral_distance = glm::length(target_point - probe_point);
                float focus_radius = glm::clamp(usable.use_radius * 0.45F, 0.35F, 0.90F);
                if (usable.has_focus_bounds)
                {
                    const glm::vec3 focus_size = usable.focus_bounds.maxs - usable.focus_bounds.mins;
                    const float panel_radius = std::max({focus_size.x, focus_size.y, focus_size.z}) * 0.75F;
                    focus_radius = std::max(0.24F, panel_radius);
                }
                if (lateral_distance > focus_radius)
                {
                    continue;
                }

                // A directly pointed-at switch wins over a nearby switch in the aim tolerance.
                const auto hit = usable.has_focus_bounds
                                     ? physics::ray_intersection_distance(eye_position, forward, usable.focus_bounds, reach)
                                     : std::nullopt;
                const float rank_distance = hit.value_or(distance);
                const auto sight_direction = hit ? forward : (eye_target - eye_position) / distance;
                if (blockers.raycast(eye_position, sight_direction, std::max(0.0F, rank_distance - 0.025F)))
                    continue;

                if ((hit.has_value() && !best_direct_hit)
                    || (hit.has_value() == best_direct_hit && rank_distance < best_rank_distance))
                {
                    best_direct_hit = hit.has_value();
                    best_rank_distance = rank_distance;
                    result.usable_index = static_cast<int>(raw_index);
                    result.distance = distance;
                }
            }

            return result;
        }

        template<typename IndexProvider>
        auto update_trigger_overlaps_impl(
            const physics::Aabb& player_bounds,
            const std::size_t candidate_count,
            IndexProvider&& index_provider,
            std::vector<RuntimeTrigger>& triggers,
            std::vector<RuntimeDoor>& doors,
            std::vector<RuntimeUsable>& usables,
            std::vector<std::string>& activated_target_ids,
            std::vector<std::string>& signaled_target_ids,
            InteractionEvent& last_event
        ) -> std::uint32_t
        {
            RELAYCORE_PROFILE_FUNCTION();
            std::uint32_t fired_count = 0;

            for (RuntimeTrigger& trigger : triggers)
            {
                trigger.was_overlapping = trigger.overlapping;
                trigger.overlapping = false;
            }

            for (std::size_t candidate = 0; candidate < candidate_count; ++candidate)
            {
                const std::size_t index = static_cast<std::size_t>(index_provider(candidate));
                if (index >= triggers.size())
                {
                    continue;
                }

                RuntimeTrigger& trigger = triggers[index];
                if (!detail::aabb_overlaps(player_bounds, trigger.bounds))
                {
                    continue;
                }
                if (trigger.overlapping)
                {
                    continue;
                }

                trigger.overlapping = true;
                if (trigger.was_overlapping || (trigger.once && trigger.fired))
                {
                    continue;
                }

                bool action_applied = false;
                if (trigger.action_kind == TriggerActionKind::SignalTarget)
                {
                    action_applied = !trigger.target.empty() && signal_target(trigger.target, doors, usables);
                    if (action_applied)
                    {
                        detail::append_unique_string(signaled_target_ids, trigger.target);
                    }
                } else if (!trigger.target.empty())
                {
                    (void) activate_target(trigger.target, doors);
                    detail::append_unique_string(activated_target_ids, trigger.target);
                    action_applied = true;
                }

                if (action_applied)
                {
                    last_event = InteractionEvent{
                        .kind = trigger.action_kind == TriggerActionKind::SignalTarget
                                    ? UseInteractionOutcome::SignaledTarget
                                    : UseInteractionOutcome::ActivatedTarget,
                        .source_kind = InteractionEventSourceKind::Trigger,
                        .source_name = trigger.name,
                        .target = trigger.target,
                        .primary_applied = true,
                    };
                }

                trigger.fired = true;
                ++fired_count;
            }

            return fired_count;
        }
    } // namespace

    void update_runtime_usables(const std::vector<RuntimeDoor>& doors, std::vector<RuntimeUsable>& usables)
    {
        RELAYCORE_PROFILE_FUNCTION();
        for (RuntimeUsable& usable : usables)
        {
            usable.enabled = !usable.consumed;
            if (!usable.tracks_target_door)
            {
                continue;
            }

            const RuntimeDoor* door = detail::find_target_door(doors, usable.target);
            if (door == nullptr)
            {
                usable.enabled = false;
                continue;
            }

            const physics::Aabb bounds = current_door_bounds(*door);
            usable.origin = detail::aabb_center(bounds) + usable.tracked_offset;
            usable.focus_bounds = bounds;
            usable.has_focus_bounds = true;
        }
    }

    void rebuild_trigger_spatial_index(const std::vector<RuntimeTrigger>& triggers, InteractionSpatialIndex& index)
    {
        RELAYCORE_PROFILE_FUNCTION();
        index.reset(triggers.size());
        for (std::size_t i = 0; i < triggers.size(); ++i)
        {
            index.insert(triggers[i].bounds, static_cast<std::uint32_t>(i));
        }
    }

    void UsableSpatialIndex::rebuild(const std::vector<RuntimeUsable>& usables)
    {
        RELAYCORE_PROFILE_FUNCTION();
        bool changed = entries_.size() != usables.size();
        for (std::size_t i = 0; !changed && i < usables.size(); ++i)
        {
            const auto& usable = usables[i];
            const auto& previous = entries_[i];
            changed = previous.enabled != usable.enabled;
            if (usable.enabled)
            {
                const auto bounds = detail::usable_spatial_bounds(usable);
                changed = changed || previous.bounds.mins != bounds.mins || previous.bounds.maxs != bounds.maxs;
            }
        }
        if (!changed)
            return;

        // Leave no accepted snapshot if validation or allocation fails during reconstruction.
        entries_.clear();
        cells_.reset(usables.size());
        entries_.reserve(usables.size());
        for (std::size_t i = 0; i < usables.size(); ++i)
        {
            const auto& usable = usables[i];
            const auto bounds = usable.enabled ? detail::usable_spatial_bounds(usable) : physics::Aabb{};
            if (usable.enabled)
                cells_.insert(bounds, static_cast<std::uint32_t>(i));
            entries_.push_back({bounds, usable.enabled});
        }
    }

    void UsableSpatialIndex::query(const physics::Aabb& bounds, std::vector<std::uint32_t>& out_indices)
    {
        cells_.query(bounds, out_indices);
    }

    void rebuild_usable_spatial_index(const std::vector<RuntimeUsable>& usables, UsableSpatialIndex& index)
    {
        index.rebuild(usables);
    }

    void query_trigger_candidates(
        InteractionSpatialIndex& index,
        const physics::Aabb& bounds,
        std::vector<std::uint32_t>& out_indices
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        index.query(bounds, out_indices);
    }

    void query_usable_candidates(
        UsableSpatialIndex& index,
        const glm::vec3& eye_position,
        const float max_distance,
        std::vector<std::uint32_t>& out_indices
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        const glm::vec3 half_extents{max_distance, std::max(max_distance * 0.75F, 1.0F), max_distance};
        index.query({eye_position - half_extents, eye_position + half_extents}, out_indices);
    }

    auto find_focused_usable(
        const glm::vec3& eye_position,
        const glm::vec3& view_forward,
        const std::vector<RuntimeUsable>& usables,
        const std::span<const std::uint32_t> candidate_indices,
        const float max_distance,
        const float min_facing_dot,
        const physics::WorldQuery blockers
    ) -> InteractionQueryResult
    {
        RELAYCORE_PROFILE_FUNCTION();
        return find_focused_usable_impl(
            eye_position,
            view_forward,
            usables,
            candidate_indices.size(),
            [&candidate_indices](const std::size_t candidate) {
                return candidate_indices[candidate];
            },
            max_distance,
            min_facing_dot,
            blockers
        );
    }

    auto find_focused_usable(
        const glm::vec3& eye_position,
        const glm::vec3& view_forward,
        const std::vector<RuntimeUsable>& usables,
        const float max_distance,
        const float min_facing_dot,
        const physics::WorldQuery blockers
    ) -> InteractionQueryResult
    {
        RELAYCORE_PROFILE_FUNCTION();
        return find_focused_usable_impl(
            eye_position,
            view_forward,
            usables,
            usables.size(),
            [](const std::size_t candidate) {
                return candidate;
            },
            max_distance,
            min_facing_dot,
            blockers
        );
    }

    auto update_trigger_overlaps(
        const physics::Aabb& player_bounds,
        const std::span<const std::uint32_t> candidate_indices,
        std::vector<RuntimeTrigger>& triggers,
        std::vector<RuntimeDoor>& doors,
        std::vector<RuntimeUsable>& usables,
        std::vector<std::string>& activated_target_ids,
        std::vector<std::string>& signaled_target_ids,
        InteractionEvent& last_event
    ) -> std::uint32_t
    {
        RELAYCORE_PROFILE_FUNCTION();
        return update_trigger_overlaps_impl(
            player_bounds,
            candidate_indices.size(),
            [&candidate_indices](const std::size_t candidate) {
                return candidate_indices[candidate];
            },
            triggers,
            doors,
            usables,
            activated_target_ids,
            signaled_target_ids,
            last_event
        );
    }

    auto update_trigger_overlaps(
        const physics::Aabb& player_bounds,
        std::vector<RuntimeTrigger>& triggers,
        std::vector<RuntimeDoor>& doors,
        std::vector<RuntimeUsable>& usables,
        std::vector<std::string>& activated_target_ids,
        std::vector<std::string>& signaled_target_ids,
        InteractionEvent& last_event
    ) -> std::uint32_t
    {
        RELAYCORE_PROFILE_FUNCTION();
        return update_trigger_overlaps_impl(
            player_bounds,
            triggers.size(),
            [](const std::size_t candidate) {
                return candidate;
            },
            triggers,
            doors,
            usables,
            activated_target_ids,
            signaled_target_ids,
            last_event
        );
    }
} // namespace RelayCore::gameplay
