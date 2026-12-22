#include "relaycore/physics/player_motion.h"

#include "relaycore/core/profiling.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec2.hpp>

namespace RelayCore::physics
{
    namespace
    {
        constexpr float kPrecisionWalkMultiplier = 0.4F;

        [[nodiscard]] auto make_forward_flat(const float yaw_radians) -> glm::vec3
        {
            RELAYCORE_PROFILE_FUNCTION();
            return glm::normalize(glm::vec3{std::cos(yaw_radians), 0.0F, std::sin(yaw_radians)});
        }

        [[nodiscard]] auto make_right_flat(const float yaw_radians) -> glm::vec3
        {
            RELAYCORE_PROFILE_FUNCTION();
            const glm::vec3 forward = make_forward_flat(yaw_radians);
            return glm::normalize(glm::cross(forward, glm::vec3{0.0F, 1.0F, 0.0F}));
        }

        [[nodiscard]] auto make_forward_free(const float yaw_radians, const float pitch_radians) -> glm::vec3
        {
            RELAYCORE_PROFILE_FUNCTION();
            const float cos_pitch = std::cos(pitch_radians);
            return glm::normalize(glm::vec3{
                std::cos(yaw_radians) * cos_pitch,
                std::sin(pitch_radians),
                std::sin(yaw_radians) * cos_pitch,
            });
        }

        [[nodiscard]] auto make_right_free(const float yaw_radians) -> glm::vec3
        {
            RELAYCORE_PROFILE_FUNCTION();
            return make_right_flat(yaw_radians);
        }

        [[nodiscard]] auto planar_speed(const glm::vec3& velocity) -> float
        {
            RELAYCORE_PROFILE_FUNCTION();
            return std::sqrt((velocity.x * velocity.x) + (velocity.z * velocity.z));
        }

        void apply_friction(glm::vec3& velocity, const PlayerMotionConfig& config, const float dt)
        {
            RELAYCORE_PROFILE_FUNCTION();
            const float speed = planar_speed(velocity);
            if (speed <= 0.0F)
            {
                return;
            }

            const float control = std::max(speed, config.stop_speed);
            const float drop = control * config.ground_friction * dt;
            const float new_speed = std::max(speed - drop, 0.0F);
            if (new_speed == speed)
            {
                return;
            }

            const float scale = new_speed / speed;
            velocity.x *= scale;
            velocity.z *= scale;
        }

        void accelerate(
            glm::vec3& velocity,
            const glm::vec3& wishdir,
            const float wishspeed,
            const float accel,
            const float dt
        )
        {
            RELAYCORE_PROFILE_FUNCTION();
            if (wishspeed <= 0.0F)
            {
                return;
            }

            const glm::vec2 planar_velocity{velocity.x, velocity.z};
            const glm::vec2 planar_wishdir{wishdir.x, wishdir.z};
            const float current_speed = glm::dot(planar_velocity, planar_wishdir);
            const float add_speed = wishspeed - current_speed;
            if (add_speed <= 0.0F)
            {
                return;
            }

            const float accel_speed = std::min(accel * dt * wishspeed, add_speed);
            velocity.x += wishdir.x * accel_speed;
            velocity.z += wishdir.z * accel_speed;
        }
        // The feet (not the whole body) must be inside an authored grip volume.
        [[nodiscard]] auto step_ladder(
            PlayerMotionState& state,
            const MoveInput& input,
            const float yaw,
            const float dt,
            WorldQuery world,
            const CollisionConfig& config,
            std::span<const Aabb> volumes,
            GroundedMoveDiagnostics& diagnostics
        ) -> bool
        {
            const auto feet = state.position;
            const auto ladder = std::ranges::find_if(volumes, [&](const auto& bounds) {
                return feet.x >= bounds.mins.x && feet.x <= bounds.maxs.x && feet.z >= bounds.mins.z
                       && feet.z <= bounds.maxs.z && feet.y >= bounds.mins.y - 2 * config.epsilon
                       && feet.y <= bounds.maxs.y + 2 * config.epsilon;
            });
            if (ladder == volumes.end())
                return false;

            constexpr float speed = 1.8F;
            const float climb = glm::clamp(input.forward_axis, -1.0F, 1.0F);
            // Keep ordinary ground movement when crossing the foot of the ladder.
            if (feet.y <= ladder->mins.y + 2 * config.epsilon && climb <= 0)
                return false;
            const float target_y = glm::clamp(feet.y + climb * speed * dt, ladder->mins.y, ladder->maxs.y);
            // Swept by the same world queries as walking, including dynamic blockers and native meshes.
            const auto lifted = move_and_collide(world, feet, {0, (target_y - feet.y) / dt, 0}, dt, config, false);
            const bool at_top = lifted.position.y >= ladder->maxs.y - 2 * config.epsilon;
            const bool at_bottom = lifted.position.y <= ladder->mins.y + 2 * config.epsilon
                                   || (lifted.hit_y && lifted.position.y <= ladder->mins.y + config.step_height);
            // Keep holding forward to step onto the landing. Backing off a supported upper lip
            // moves horizontally until the full footprint clears it, then starts the descent.
            const bool exit_forward = climb > 0 && at_top;
            const bool exit_back = climb < 0 && (at_bottom || (at_top && lifted.hit_y));
            const auto lateral = make_right_flat(yaw) * glm::clamp(input.right_axis, -1.0F, 1.0F);
            const auto flat = lateral + ((exit_forward || exit_back) ? make_forward_flat(yaw) * climb : glm::vec3{0});
            const auto moved = move_and_collide(
                world,
                lifted.position,
                flat * (speed / std::max(1.0F, glm::length(flat))),
                dt,
                config,
                (exit_forward || exit_back) && lifted.grounded
            );
            state.position = moved.position;
            // Leaving the volume sideways restores gravity without a launch impulse.
            state.velocity = {};
            state.grounded = moved.grounded;
            diagnostics.ended_grounded = state.grounded;
            diagnostics.ground_probe_hit = moved.probed_ground;
            diagnostics.hit_x = moved.hit_x;
            diagnostics.hit_y = lifted.hit_y;
            diagnostics.hit_z = moved.hit_z;
            return true;
        }
    } // namespace

    auto make_local_grounded_query(
        WorldQuery world,
        const glm::vec3& position,
        const CollisionConfig& config,
        std::vector<WorldCollider>& static_candidates
    ) -> WorldQuery
    {
        if (!(config.epsilon >= 0.0F))
            return world;

        // This is a candidate window, not a movement limit. WorldQuery uses the full set outside it.
        constexpr glm::vec3 padding{0.75F};
        const auto actor = make_player_aabb(position, config.radius, config.height);
        return world.local_static({actor.mins - padding, actor.maxs + padding}, static_candidates);
    }

    void update_grounded(
        PlayerMotionState& state,
        const MoveInput& input,
        const float yaw_radians,
        const float dt,
        const WorldQuery world,
        const PlayerMotionConfig& config,
        GroundedMoveDiagnostics* diagnostics,
        std::span<const Aabb> ladder_volumes
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        GroundedMoveDiagnostics local_diagnostics{};
        local_diagnostics.started_grounded = state.grounded;

        if (dt > 0 && !ladder_volumes.empty()
            && step_ladder(state, input, yaw_radians, dt, world, config.collision, ladder_volumes, local_diagnostics))
        {
            if (diagnostics)
                *diagnostics = local_diagnostics;
            return;
        }

        if (!state.grounded && state.velocity.y <= 0.0F && probe_ground(world, state.position, config.collision))
        {
            local_diagnostics.ground_probe_hit = true;
            const glm::vec3 snapped_position = snap_to_ground(world, state.position, config.collision);
            local_diagnostics.ground_snap_applied =
                std::abs(snapped_position.y - state.position.y) > config.collision.epsilon;
            state.grounded = true;
            state.position = snapped_position;
            if (state.velocity.y < 0.0F)
            {
                state.velocity.y = 0.0F;
            }
        }

        const glm::vec3 forward = make_forward_flat(yaw_radians);
        const glm::vec3 right = make_right_flat(yaw_radians);

        glm::vec3 wishvel = (forward * input.forward_axis) + (right * input.right_axis);
        float wishspeed = glm::length(wishvel);
        glm::vec3 wishdir{0.0F};

        if (wishspeed > 0.0F)
        {
            wishdir = wishvel / wishspeed;
            wishspeed = config.max_speed * std::min(wishspeed, 1.0F);
            if (state.grounded && input.slow)
            {
                wishspeed *= kPrecisionWalkMultiplier;
            } else if (input.sprint)
            {
                wishspeed *= config.sprint_multiplier;
            }
        }

        if (state.grounded)
        {
            apply_friction(state.velocity, config, dt);
            accelerate(state.velocity, wishdir, wishspeed, config.ground_accelerate, dt);
        } else
        {
            const float capped_wishspeed = std::min(wishspeed, config.air_wishspeed_cap);
            accelerate(state.velocity, wishdir, capped_wishspeed, config.air_accelerate, dt);
        }

        if (state.grounded && input.jump_pressed)
        {
            state.velocity.y = config.jump_speed;
            state.grounded = false;
            local_diagnostics.jumped = true;
        }

        state.velocity.y -= config.gravity * dt * 0.5F;

        MoveResult move = move_and_collide(world, state.position, state.velocity, dt, config.collision, state.grounded);
        if (state.grounded && !move.grounded && state.velocity.y <= 0.0F
            && (move.position.x != state.position.x || move.position.z != state.position.z))
        {
            // A walking player can step down the same height they can step up. Measure
            // from the previous tread, not the gravity-shifted feet, so larger drops stay airborne.
            const glm::vec3 tread{move.position.x, state.position.y, move.position.z};
            const auto support = world.move_axis(tread, config.collision, 1, -config.collision.step_height);
            if (support.hit && support.position_axis <= move.position.y)
            {
                move.position.y = support.position_axis;
                move.grounded = true;
                local_diagnostics.ground_snap_applied = true;
            }
        }

        local_diagnostics.attempted_step_move = move.attempted_step;
        local_diagnostics.used_step_move = move.used_step;
        local_diagnostics.hit_x = move.hit_x;
        local_diagnostics.hit_y = move.hit_y;
        local_diagnostics.hit_z = move.hit_z;
        local_diagnostics.ground_probe_hit = local_diagnostics.ground_probe_hit || move.probed_ground;

        state.position = move.position;
        if (move.hit_x)
        {
            state.velocity.x = 0.0F;
        }
        if (move.hit_z)
        {
            state.velocity.z = 0.0F;
        }
        if (move.hit_y)
        {
            state.velocity.y = 0.0F;
        }

        state.velocity.y -= config.gravity * dt * 0.5F;

        state.grounded = move.grounded;
        if (state.grounded && state.velocity.y <= 0.0F)
        {
            const glm::vec3 snapped_position = snap_to_ground(world, state.position, config.collision);
            local_diagnostics.ground_snap_applied =
                local_diagnostics.ground_snap_applied
                || std::abs(snapped_position.y - state.position.y) > config.collision.epsilon;
            state.position = snapped_position;
            if (state.velocity.y < 0.0F)
            {
                state.velocity.y = 0.0F;
            }
        }

        local_diagnostics.ended_grounded = state.grounded;
        if (diagnostics != nullptr)
        {
            *diagnostics = local_diagnostics;
        }
    }

    void update_noclip(
        PlayerMotionState& state,
        const MoveInput& input,
        const float yaw_radians,
        const float pitch_radians,
        const float dt,
        const PlayerMotionConfig& config,
        GroundedMoveDiagnostics* diagnostics
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        const glm::vec3 forward = make_forward_free(yaw_radians, pitch_radians);
        const glm::vec3 right = make_right_free(yaw_radians);
        const glm::vec3 up{0.0F, 1.0F, 0.0F};

        glm::vec3 move = (forward * input.forward_axis) + (right * input.right_axis) + (up * input.up_axis);
        if (const float length = glm::length(move); length > 0.0F)
        {
            move /= length;
        }

        float speed = config.noclip_speed;
        if (input.sprint)
        {
            speed *= config.noclip_fast_multiplier;
        }
        if (input.slow)
        {
            speed *= config.noclip_slow_multiplier;
        }

        state.position += move * speed * dt;
        state.velocity = glm::vec3{0.0F};
        state.grounded = false;

        if (diagnostics != nullptr)
        {
            *diagnostics = GroundedMoveDiagnostics{
                .started_grounded = false,
                .ended_grounded = false,
            };
        }
    }
} // namespace RelayCore::physics
