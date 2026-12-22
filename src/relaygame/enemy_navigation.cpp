#include "relaygame/enemy_navigation.h"

#include "relaycore/core/profiling.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <glm/geometric.hpp>
#include <limits>

namespace RelayGame
{
    namespace
    {
        constexpr float route_arrival_distance = .12F;
        constexpr float route_reach_tolerance = .03F;

        [[nodiscard]] auto same_waypoint(const glm::vec3& a, const glm::vec3& b) -> bool
        {
            const auto same_component = [](float left, float right) {
                return std::bit_cast<std::uint32_t>(left) == std::bit_cast<std::uint32_t>(right);
            };
            return same_component(a.x, b.x) && same_component(a.y, b.y) && same_component(a.z, b.z);
        }

        auto segment_bounds(glm::vec3 from, glm::vec3 to) -> RelayCore::physics::Aabb
        {
            // Include every accepted position, step raise and downward ground/step probe.
            constexpr float margin = route_reach_tolerance + enemy_collision.epsilon;
            constexpr float radius = enemy_collision.radius + margin;
            constexpr glm::vec3 below{
                radius,
                enemy_collision.step_height + enemy_collision.ground_probe_distance + margin,
                radius
            };
            constexpr glm::vec3 above{radius, enemy_collision.height + enemy_collision.step_height + margin, radius};
            return {glm::min(from, to) - below, glm::max(from, to) + above};
        }

        struct SegmentReachability {
            bool clear = false;
            bool reusable = true;
        };

        auto clear_segment(
            RelayCore::physics::WorldQuery world,
            glm::vec3 from,
            glm::vec3 to,
            std::vector<RelayCore::physics::WorldCollider>* candidates,
            bool allow_stairs
        ) -> SegmentReachability
        {
            const bool stairs = std::abs(from.y - to.y) > .08F;
            if ((stairs && !allow_stairs) || glm::distance(from, to) > 32)
                return {};
            SegmentReachability result;
            const auto local_world =
                candidates ? world.local_static(segment_bounds(from, to), *candidates, &result.reusable) : world;
            auto position = from;
            if (stairs)
            {
                // Follow the treads horizontally. Interpolating height would permit climbing through ledges.
                const auto count = static_cast<int>(std::ceil(glm::distance(from, to) / .15F));
                auto step = (to - from) / static_cast<float>(count);
                step.y = 0;
                for (int i = 0; i < count; ++i)
                {
                    const auto move =
                        RelayCore::physics::move_and_collide(local_world, position, step, 1, stair_collision, true);
                    if (move.hit_x || move.hit_z)
                        return result;
                    position = RelayCore::physics::snap_to_ground(local_world, move.position, stair_collision);
                    if (!RelayCore::physics::probe_ground(local_world, position, stair_collision))
                        return result;
                }
                result.clear = glm::distance(position, to) < route_reach_tolerance;
                return result;
            }
            const auto count = std::max(1, static_cast<int>(std::ceil(glm::distance(from, to) / .35F)));
            for (int i = 1; i <= count; ++i)
            {
                const auto desired = glm::mix(from, to, static_cast<float>(i) / static_cast<float>(count));
                const auto move = RelayCore::physics::move_and_collide(
                    local_world,
                    position,
                    desired - position,
                    1,
                    enemy_collision,
                    true
                );
                if (glm::distance(move.position, desired) > route_reach_tolerance
                    || !RelayCore::physics::probe_ground(local_world, move.position, enemy_collision))
                    return result;
                position = move.position;
            }
            result.clear = true;
            return result;
        }

        void plan_route(
            RelayCore::physics::WorldQuery world,
            RuntimeEnemy& enemy,
            const glm::vec3& goal,
            float target_eye_height
        )
        {
            RELAYCORE_PROFILE_ZONE_N("Enemy navigation route plan");
            enemy.route_count = enemy.route_cursor = 0;
            enemy.route_goal = goal;
            enemy.route_replan_seconds = .5F;
            std::array<glm::vec3, 18> points{};
            points[0] = enemy.state.position;
            const auto active = enemy.route_points.size() - (enemy.displaced ? 0 : enemy.swap_point_count);
            std::copy_n(enemy.route_points.begin(), active, points.begin() + 1);
            const auto end = active + 1;
            points[end] = goal;
            const auto count = end + 1;
            std::array<float, 18> distance;
            distance.fill(std::numeric_limits<float>::max());
            std::array<int, 18> previous;
            previous.fill(-1);
            std::array<bool, 18> visited{};
            distance[0] = 0;
            const bool find_firing_position = enemy.ranged_attack && !enemy.seeking_last_seen;
            const auto stop_at = find_firing_position ? count : end;
            for (std::size_t pass = 0; pass < count; ++pass)
            {
                std::size_t current = count;
                for (std::size_t i = 0; i < count; ++i)
                    if (!visited[i] && distance[i] < std::numeric_limits<float>::max()
                        && (current == count || distance[i] < distance[current]))
                        current = i;
                // Once the goal is selected, later relaxations cannot change its settled route.
                // A ranged enemy choosing a firing position still needs all reachable waypoints.
                if (current >= stop_at)
                    break;
                visited[current] = true;
                for (std::size_t next = 1; next < count; ++next)
                {
                    const auto cost = distance[current] + glm::distance(points[current], points[next]);
                    if (visited[next] || cost >= distance[next])
                        continue;
                    const bool cached = enemy.route_links_prepared && current > 0 && current < end && next < end
                                        && (enemy.static_route_known[current - 1] & (1U << (next - 1))) != 0
                                        && !world.dynamic_overlap(segment_bounds(points[current], points[next]));
                    const bool clear = cached ? (enemy.static_route_links[current - 1] & (1U << (next - 1))) != 0
                                              : clear_segment(
                                                    world,
                                                    points[current],
                                                    points[next],
                                                    enemy.route_links_prepared ? &enemy.route_colliders : nullptr,
                                                    enemy.displaced
                                                )
                                                    .clear;
                    if (clear)
                    {
                        distance[next] = cost;
                        previous[next] = static_cast<int>(current);
                    }
                }
            }
            auto destination = end;
            if (find_firing_position)
            {
                float best = std::numeric_limits<float>::max();
                const auto target = goal + glm::vec3{0, target_eye_height, 0};
                for (std::size_t i = 1; i < end; ++i)
                {
                    const auto eye = points[i] + glm::vec3{0, .75F, 0};
                    const auto delta = target - eye;
                    const auto range = glm::length(delta);
                    // Arrival can stop short of the point; keep that entire radius inside firing range.
                    if (range < 3 || range > mobile_shooter_range - route_arrival_distance
                        || distance[i] == std::numeric_limits<float>::max()
                        || world.raycast(eye, delta / range, range).has_value())
                        continue;
                    const auto score = distance[i] + std::abs(range - 7);
                    if (score < best)
                    {
                        best = score;
                        destination = i;
                    }
                }
            }
            if (previous[destination] < 0)
                return;
            while (destination != 0)
            {
                enemy.route[enemy.route_count++] = points[destination];
                destination = static_cast<std::size_t>(previous[destination]);
            }
            std::reverse(enemy.route.begin(), enemy.route.begin() + static_cast<std::ptrdiff_t>(enemy.route_count));
        }
    } // namespace

    void prepare_enemy_navigation(RelayCore::physics::WorldQuery world, std::span<RuntimeEnemy> enemies)
    {
        RELAYCORE_PROFILE_ZONE_N("Enemy navigation prepare links");
        const auto static_world = world.static_only();
        for (std::size_t i = 0; i < enemies.size(); ++i)
        {
            auto& enemy = enemies[i];
            if (enemy.route_points.size() > 1)
            {
                const auto preceding = enemies.first(i);
                const auto shared = std::ranges::find_if(preceding, [&](const auto& previous) {
                    return previous.swap_point_count == enemy.swap_point_count
                           && std::ranges::equal(previous.route_points, enemy.route_points, same_waypoint);
                });
                if (shared != preceding.end())
                {
                    // This call uses one static world and one segment policy for all enemies.
                    // Share only the directed masks; each enemy still plans against live blockers.
                    enemy.static_route_links = shared->static_route_links;
                    enemy.static_route_known = shared->static_route_known;
                    enemy.route_links_prepared = true;
                    continue;
                }
            }

            enemy.static_route_links.fill(0);
            enemy.static_route_known.fill(0);
            enemy.route_links_prepared = false;
            for (std::size_t from = 0; from < enemy.route_points.size(); ++from)
                for (std::size_t to = 0; to < enemy.route_points.size(); ++to)
                    if (from != to)
                    {
                        const auto segment = clear_segment(
                            static_world,
                            enemy.route_points[from],
                            enemy.route_points[to],
                            &enemy.route_colliders,
                            enemy.swap_point_count != 0
                        );
                        if (segment.reusable)
                        {
                            enemy.static_route_known[from] |= static_cast<std::uint16_t>(1U << to);
                            if (segment.clear)
                                enemy.static_route_links[from] |= static_cast<std::uint16_t>(1U << to);
                        }
                    }
            enemy.route_links_prepared = true;
        }
    }

    auto enemy_route_velocity(
        RelayCore::physics::WorldQuery world,
        RuntimeEnemy& enemy,
        const glm::vec3& goal,
        float target_eye_height,
        float dt
    ) -> glm::vec3
    {
        enemy.route_replan_seconds = std::max(0.0F, enemy.route_replan_seconds - dt);
        if (enemy.route_replan_seconds == 0 || glm::distance(goal, enemy.route_goal) > 1)
            plan_route(world, enemy, goal, target_eye_height);
        while (enemy.route_cursor < enemy.route_count
               && glm::distance(enemy.state.position, enemy.route[enemy.route_cursor]) < route_arrival_distance)
            ++enemy.route_cursor;
        if (enemy.route_cursor == enemy.route_count)
        {
            if (enemy.ranged_attack && enemy.route_count > 0 && !enemy.seeking_last_seen)
            {
                enemy.seeking_last_seen = true;
                enemy.route_replan_seconds = 0;
            }
            return {};
        }
        auto delta = enemy.route[enemy.route_cursor] - enemy.state.position;
        delta.y = 0;
        const auto distance = glm::length(delta);
        return distance > .001F ? delta / distance * std::min(enemy.move_speed, distance / dt) : glm::vec3{};
    }
} // namespace RelayGame
