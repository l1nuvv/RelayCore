#include "relaycore/core/profiling.h"
#include "relaygame/player_controller.h"

#include <algorithm>

namespace RelayGame
{
    void GroundedPlayerController::set_static_collision_world(
        std::span<const RelayCore::physics::WorldCollider> colliders,
        const RelayCore::physics::PhysicsWorld* physics
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        physics_ = physics;
        static_collision_world_.assign(colliders.begin(), colliders.end());
        static_collision_index_.set_cell_size(kStaticCollisionCellSize);
        static_collision_index_.reset(static_collision_world_.size());

        for (std::size_t index = 0; index < static_collision_world_.size(); ++index)
        {
            static_collision_index_.insert(static_collision_world_[index].bounds, static_cast<std::uint32_t>(index));
        }

        collision_world_ = static_collision_world_;
        collision_query_diagnostics_.static_world_solids = static_cast<std::uint32_t>(static_collision_world_.size());
        collision_query_diagnostics_.collision_world_solids = static_cast<std::uint32_t>(collision_world_.size());
        collision_query_diagnostics_.static_candidate_count =
            static_cast<std::uint32_t>(static_collision_world_.size());
        collision_query_diagnostics_.dynamic_blocker_count = 0;
    }

    void GroundedPlayerController::toggle_noclip() noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (movement_mode_ == MovementMode::Noclip)
        {
            movement_mode_ = MovementMode::Air;
            grounded_ = false;
        } else
        {
            movement_mode_ = MovementMode::Noclip;
            grounded_ = false;
        }

        crouched_ = false;
        jump_input_.clear_pending();
        velocity_ = glm::vec3{0.0F};
        motion_state_.velocity = glm::vec3{0.0F};
        motion_state_.grounded = false;
    }

    void GroundedPlayerController::update(
        const RelayCore::FrameInfo& frame,
        std::span<const RelayCore::physics::WorldCollider> dynamic_blockers
    )
    {
        RELAYCORE_PROFILE_ZONE_N("GroundedPlayerController::update");

        if (movement_mode_ == MovementMode::Noclip)
        {
            update_noclip(frame);
            return;
        }

        update_grounded(frame, dynamic_blockers);
    }

    void GroundedPlayerController::update_grounded(
        const RelayCore::FrameInfo& frame,
        std::span<const RelayCore::physics::WorldCollider> dynamic_blockers
    )
    {
        RELAYCORE_PROFILE_ZONE_N("physics::update_grounded");

        refresh_collision_world(dynamic_blockers);
        auto input = poll_move_input();
        input.jump_pressed = jump_input_.consume(input.jump_pressed);
        motion_state_.position = position_;
        motion_state_.velocity = velocity_;
        motion_state_.grounded = grounded_;

        auto world = physics_ ? RelayCore::physics::WorldQuery{*physics_, dynamic_blockers}
                              : RelayCore::physics::WorldQuery{collision_world_};
        if (input.crouch)
        {
            crouched_ = true;
        } else if (crouched_)
        {
            // Only the added headroom must be clear. Floor and side-wall grazing contacts are not ceilings.
            auto headroom = player_bounds();
            headroom.mins.y = headroom.maxs.y;
            headroom.maxs.y = position_.y + config_.collider_height;
            headroom.mins += glm::vec3{config_.collision_epsilon};
            headroom.maxs -= glm::vec3{config_.collision_epsilon};
            crouched_ = world.overlaps_volume(headroom);
        }
        if (crouched_)
        {
            input.slow = true;
            input.sprint = false;
        }
        const auto config = build_motion_config();
        constexpr std::size_t kLocalQueryMinimumStaticBoxes = 32;
        if (physics_ && static_collision_world_.size() >= kLocalQueryMinimumStaticBoxes)
        {
            // In the native path collision_world_ is unused by the index and can hold this tick's candidates.
            world = RelayCore::physics::make_local_grounded_query(
                world, motion_state_.position, config.collision, collision_world_
            );
        }

        RelayCore::physics::update_grounded(
            motion_state_,
            input,
            yaw_radians_,
            static_cast<float>(frame.delta_seconds),
            world,
            config,
            &movement_diagnostics_,
            ladder_volumes_
        );

        position_ = motion_state_.position;
        velocity_ = motion_state_.velocity;

        grounded_ = motion_state_.grounded;
        movement_mode_ = grounded_ ? MovementMode::Grounded : MovementMode::Air;
        collision_query_diagnostics_.ground_probe_hit = movement_diagnostics_.ground_probe_hit;
        collision_query_diagnostics_.ground_snap_applied = movement_diagnostics_.ground_snap_applied;
        collision_query_diagnostics_.attempted_step_move = movement_diagnostics_.attempted_step_move;
        collision_query_diagnostics_.used_step_move = movement_diagnostics_.used_step_move;
        collision_query_diagnostics_.hit_x = movement_diagnostics_.hit_x;
        collision_query_diagnostics_.hit_y = movement_diagnostics_.hit_y;
        collision_query_diagnostics_.hit_z = movement_diagnostics_.hit_z;
    }

    void GroundedPlayerController::update_noclip(const RelayCore::FrameInfo& frame)
    {
        RELAYCORE_PROFILE_FUNCTION();
        const auto input = poll_move_input();
        const auto config = build_motion_config();

        motion_state_.position = position_;
        motion_state_.velocity = glm::vec3{0.0F};
        motion_state_.grounded = false;

        RelayCore::physics::update_noclip(
            motion_state_,
            input,
            yaw_radians_,
            pitch_radians_,
            static_cast<float>(frame.delta_seconds),
            config,
            &movement_diagnostics_
        );

        position_ = motion_state_.position;
        velocity_ = glm::vec3{0.0F};
        grounded_ = false;
        movement_mode_ = MovementMode::Noclip;
        collision_query_diagnostics_.static_world_solids = static_cast<std::uint32_t>(static_collision_world_.size());
        collision_query_diagnostics_.static_candidate_count = 0;
        collision_query_diagnostics_.dynamic_blocker_count = 0;
        collision_query_diagnostics_.collision_world_solids = 0;
        collision_query_diagnostics_.ground_probe_hit = false;
        collision_query_diagnostics_.ground_snap_applied = false;
        collision_query_diagnostics_.attempted_step_move = false;
        collision_query_diagnostics_.used_step_move = false;
        collision_query_diagnostics_.hit_x = false;
        collision_query_diagnostics_.hit_y = false;
        collision_query_diagnostics_.hit_z = false;
    }

    void GroundedPlayerController::refresh_collision_world(
        std::span<const RelayCore::physics::WorldCollider> dynamic_blockers
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        collision_query_diagnostics_.static_world_solids = static_cast<std::uint32_t>(static_collision_world_.size());
        collision_query_diagnostics_.dynamic_blocker_count = static_cast<std::uint32_t>(dynamic_blockers.size());

        if (physics_)
        {
            collision_query_diagnostics_.static_candidate_count =
                static_cast<std::uint32_t>(static_collision_world_.size());
            collision_query_diagnostics_.collision_world_solids =
                static_cast<std::uint32_t>(static_collision_world_.size() + dynamic_blockers.size());
            return;
        }

        if (static_collision_index_.empty())
        {
            collision_world_.resize(static_collision_world_.size());
            std::copy(static_collision_world_.begin(), static_collision_world_.end(), collision_world_.begin());
            collision_world_.insert(collision_world_.end(), dynamic_blockers.begin(), dynamic_blockers.end());
            collision_query_diagnostics_.static_candidate_count =
                static_cast<std::uint32_t>(static_collision_world_.size());
            collision_query_diagnostics_.collision_world_solids = static_cast<std::uint32_t>(collision_world_.size());
            return;
        }

        const float query_padding = std::max(config_.move_speed * config_.sprint_multiplier, 2.0F)
                                    + config_.collider_radius + config_.step_height;
        const RelayCore::physics::Aabb query_bounds{
            .mins = {position_.x - query_padding, position_.y - config_.collider_height, position_.z - query_padding},
            .maxs = {position_.x + query_padding, position_.y + config_.collider_height, position_.z + query_padding},
        };
        static_collision_index_.query(query_bounds, static_collision_candidates_);
        collision_query_diagnostics_.static_candidate_count =
            static_cast<std::uint32_t>(static_collision_candidates_.size());

        collision_world_.clear();
        collision_world_.reserve(static_collision_world_.size() / 4 + dynamic_blockers.size() + 8);

        for (const std::uint32_t index : static_collision_candidates_)
        {
            if (index >= static_collision_world_.size())
            {
                continue;
            }
            collision_world_.push_back(static_collision_world_[index]);
        }

        collision_world_.insert(collision_world_.end(), dynamic_blockers.begin(), dynamic_blockers.end());
        collision_query_diagnostics_.collision_world_solids = static_cast<std::uint32_t>(collision_world_.size());
    }

    auto GroundedPlayerController::build_motion_config() const -> RelayCore::physics::PlayerMotionConfig
    {
        RELAYCORE_PROFILE_FUNCTION();
        RelayCore::physics::PlayerMotionConfig motion_config{};
        motion_config.max_speed = config_.move_speed;
        motion_config.sprint_multiplier = config_.sprint_multiplier;
        motion_config.ground_accelerate = config_.ground_acceleration;
        motion_config.air_accelerate = config_.air_acceleration;
        motion_config.ground_friction = config_.ground_friction;
        motion_config.stop_speed = config_.stop_speed;
        motion_config.gravity = config_.gravity;
        motion_config.jump_speed = config_.jump_speed;
        motion_config.air_wishspeed_cap = config_.move_speed * 0.30F;
        motion_config.collision = build_collision_config();
        motion_config.noclip_speed = noclip_speed_;
        motion_config.noclip_fast_multiplier = noclip_fast_multiplier_;
        motion_config.noclip_slow_multiplier = noclip_slow_multiplier_;
        return motion_config;
    }

    auto GroundedPlayerController::build_collision_config() const -> RelayCore::physics::CollisionConfig
    {
        RELAYCORE_PROFILE_FUNCTION();
        RelayCore::physics::CollisionConfig collision_config{};
        collision_config.radius = config_.collider_radius;
        collision_config.height = config_.collider_height * stance_scale();
        collision_config.epsilon = config_.collision_epsilon;
        collision_config.step_height = config_.step_height;
        collision_config.ground_probe_distance = config_.ground_probe_distance;
        collision_config.max_ground_snap_distance = config_.max_ground_snap_distance;
        return collision_config;
    }
} // namespace RelayGame
