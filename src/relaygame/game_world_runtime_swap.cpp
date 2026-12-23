#include "relaygame/game_world_runtime.h"

#include <algorithm>
#include <glm/geometric.hpp>
#include <limits>

namespace RelayGame
{
    namespace
    {
        using namespace RelayCore::physics;
        constexpr float swap_range = 16.F;

        auto alive(const EnemyState& enemy) -> bool
        {
            return enemy.mode != EnemyMode::Dead && enemy.health > 0;
        }

        struct EnemyHit {
            const EnemyState* state = nullptr;
            float distance = std::numeric_limits<float>::max();
        };

        auto aimed_enemy(std::span<const RuntimeEnemy> enemies, glm::vec3 eye, glm::vec3 forward) -> EnemyHit
        {
            EnemyHit best;
            for (const auto& enemy : enemies)
            {
                if (!alive(enemy.state))
                    continue;
                const auto hit = ray_intersection_distance(eye, forward, enemy_bounds(enemy.state), best.distance);
                if (hit && (!best.state || *hit < best.distance || enemy.state.entity_index < best.state->entity_index))
                    best = {&enemy.state, *hit};
            }
            return best;
        }

        auto stable_support(WorldQuery world, glm::vec3 feet, const CollisionConfig& shape) -> bool
        {
            // Movement can catch a tread on one corner. A stationary landing must also support the feet centre.
            return probe_ground(world, feet, shape)
                   && world.raycast(
                       feet + glm::vec3{0, shape.epsilon, 0},
                       {0, -1, 0},
                       shape.ground_probe_distance + shape.epsilon
                   );
        }
    } // namespace

    auto GameWorldRuntime::try_swap(const SwapTargetId id) -> bool
    {
        if (paused_ || swap_cooldown_ != 0.0)
            return false;

        const auto result = query_swap(id);
        if (!result.available())
            return false;

        // Validation guarantees the live entity is still present. Only non-failing writes follow.
        auto& enemy = *std::ranges::find_if(enemies_, [id](const RuntimeEnemy& candidate) {
            return candidate.state.entity_index == id.entity_index;
        });
        player_controller_.land_after_swap(result.destinations->player_feet);
        player_feedback_.reset();
        land_enemy_after_swap(enemy, result.destinations->enemy_feet);
        swap_cooldown_ = swap_recharge_seconds;
        relay_exchange_.begin(result.destinations->enemy_feet, result.destinations->player_feet);
        return true;
    }

    auto GameWorldRuntime::query_swap(const std::optional<SwapTargetId> expected) const -> SwapValidation
    {
        if (!combat_state_.player.alive || player_controller_.movement_mode() == MovementMode::Noclip)
            return {.failure = SwapFailure::PlayerUnavailable};

        const auto eye = player_controller_.eye_position_world();
        const auto forward = player_controller_.view_forward();
        const auto hit = aimed_enemy(enemies_, eye, forward);
        if (!hit.state || (expected && expected->entity_index != hit.state->entity_index))
            return {.failure = expected ? SwapFailure::TargetLost : SwapFailure::NoTarget};

        const auto& enemy = *hit.state;
        const auto player_feet = player_controller_.position();
        if (glm::distance(player_feet, enemy.position) > swap_range)
            return {.failure = SwapFailure::OutOfRange};

        std::vector<WorldCollider> fixed_doors;
        std::vector<WorldCollider> blockers;
        blockers.reserve(doors_.size() + combat_state_.turrets.size() + enemies_.size() + 1);
        // Every leaf obstructs the ray and landing. Only a stationary, solid leaf can support a body.
        for (std::size_t i = 0; i < doors_.size(); ++i)
        {
            const auto& door = doors_[i];
            const bool fixed = door.state == RelayCore::gameplay::DoorState::Closed && is_door_blocking(door);
            (fixed ? fixed_doors : blockers)
                .push_back({
                    .bounds = current_door_bounds(door),
                    .object = {WorldObjectKind::Door, i, door.authored_entity_index},
                });
        }
        const auto world =
            physics_fixture_ ? WorldQuery{*physics_fixture_, fixed_doors} : WorldQuery{world_colliders_, fixed_doors};
        for (std::size_t i = 0; i < combat_state_.turrets.size(); ++i)
        {
            const auto& turret = combat_state_.turrets[i];
            blockers.push_back(
                {.bounds = turret.bounds, .object = {WorldObjectKind::PropCollider, i, turret.authored_entity_index}}
            );
        }
        if (containment_)
            blockers.push_back(containment_->collider());
        if (world.with_actors(blockers).raycast(eye, forward, hit.distance, WorldQueryMask::All))
            return {.failure = SwapFailure::Occluded};
        if (enemy.mode == EnemyMode::Lunging)
            return {.failure = SwapFailure::Lunging};

        const SwapTargetId id{enemy.entity_index};
        const auto player = player_controller_.build_collision_config();
        if (!player_controller_.grounded() || !probe_ground(world, player_feet, player))
            return {.failure = SwapFailure::PlayerAirborne, .target = id};
        if (enemy.vertical_speed != 0 || !probe_ground(world, enemy.position, enemy_collision))
            return {.failure = SwapFailure::EnemyAirborne, .target = id};

        const auto player_box = make_player_aabb(enemy.position, player.radius, player.height);
        const auto enemy_box = make_player_aabb(player_feet, enemy_collision.radius, enemy_collision.height);
        if (overlaps(player_box, enemy_box, std::min(player.epsilon, enemy_collision.epsilon)))
            return {.failure = SwapFailure::ParticipantsOverlap, .target = id};

        // The controller is absent from static collision. Only the selected enemy vacates its own box.
        for (std::size_t i = 0; i < enemies_.size(); ++i)
        {
            const auto& other = enemies_[i].state;
            if (&other != &enemy && alive(other))
                blockers.push_back(
                    {.bounds = enemy_bounds(other), .object = {WorldObjectKind::Enemy, i, other.entity_index}}
                );
        }
        const auto occupied = world.with_actors(blockers);
        if (occupied.overlaps_box(player_box, player.epsilon))
            return {.failure = SwapFailure::PlayerBlocked, .target = id};
        if (occupied.overlaps_box(enemy_box, enemy_collision.epsilon))
            return {.failure = SwapFailure::EnemyBlocked, .target = id};
        if (!stable_support(world, enemy.position, player))
            return {.failure = SwapFailure::PlayerUnsupported, .target = id};
        if (!stable_support(world, player_feet, enemy_collision))
            return {.failure = SwapFailure::EnemyUnsupported, .target = id};
        return {
            .failure = SwapFailure::None,
            .target = id,
            .destinations = SwapDestinations{enemy.position, player_feet},
        };
    }
} // namespace RelayGame
