#include "relaycore/app/engine_services.h"
#include "relaycore/audio/audio_system.h"
#include "relaycore/core/log.h"
#include "relaycore/core/profiling.h"
#include "relaycore/physics/collision.h"
#include "relaycore/render/camera.h"
#include "relaygame/game_world_runtime.h"

#include <algorithm>
#include <cmath>

namespace RelayGame
{
    void GameWorldRuntime::update(const RelayCore::FrameInfo& frame, RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_ZONE_N("GameWorldRuntime::update");
        if (paused_)
            return;

        const float delta_seconds = static_cast<float>(frame.delta_seconds);
        sync_imgui_capture(services);
        begin_frame_update(delta_seconds);

        runtime_state_.fixed_steps_last_frame =
            simulation_loop_.advance(frame, [this, &services](const RelayCore::FrameInfo& sim_frame) {
                simulate_fixed_step(sim_frame, frame_actions_, services);
            });

        if (audio_state_.mission_completion_pending)
        {
            if (!combat_state_.player.alive)
                audio_state_.mission_completion_pending = false;
            else if (active_level_exit() == nullptr)
            {
                // Otherwise let the exit play it after the outgoing one-shots are stopped.
                audio_state_.mission_completion_pending = false;
                play_gameplay_audio(services, audio_cues_.mission_complete);
            }
        }

        refresh_runtime_usables_and_focus();
        handle_inspector_pin_input();
        update_trigger_overlap_count();
        refresh_active_door_count();
        finalize_frame_update(services, delta_seconds);
    }

    void GameWorldRuntime::begin_frame_update(const float delta_seconds)
    {
        RELAYCORE_PROFILE_FUNCTION();
        interaction_state_.use_pressed = false;
        interaction_state_.fired_triggers = 0;
        combat_state_.fire_pressed = false;
        combat_state_.active_hazard_contacts = 0;
        combat_state_.turret_shots_last_frame = 0;
        player_controller_.flush_pending_look();
        const FrameGameplayActions captured_actions = capture_frame_gameplay_actions();
        swap_denial_remaining_ = std::max(0.F, swap_denial_remaining_ - delta_seconds);
        if (player_controller_.consume_swap_pressed() && swap_cooldown_ == 0.0)
        {
            const auto selection = query_swap();
            if (selection.available())
                frame_actions_.swap_target = selection.target;
            else
                swap_denial_remaining_ = 0.2F;
        }
        // Latch discrete sim actions until a fixed step consumes them.
        frame_actions_.use_pressed = frame_actions_.use_pressed || captured_actions.use_pressed;
        frame_actions_.fire_pressed = frame_actions_.fire_pressed || captured_actions.fire_pressed;
        if (captured_actions.weapon_selection)
            frame_actions_.weapon_selection = captured_actions.weapon_selection;
        frame_actions_.inspector_pin_pressed = captured_actions.inspector_pin_pressed;
        frame_iteration_commands_ = capture_frame_iteration_commands();
        for (auto& number : damage_numbers_)
            number.remaining_seconds -= std::max(0.0F, delta_seconds);
        std::erase_if(damage_numbers_, [](const auto& number) {
            return number.remaining_seconds <= 0;
        });
        tick_transient_hud_event(delta_seconds);
        tick_usable_feedback(delta_seconds);
    }

    auto GameWorldRuntime::capture_frame_gameplay_actions() noexcept -> FrameGameplayActions
    {
        RELAYCORE_PROFILE_FUNCTION();
        FrameGameplayActions actions{};
        actions.use_pressed = player_controller_.consume_use_pressed();
        actions.fire_pressed = player_controller_.consume_fire_pressed();
        actions.weapon_selection = player_controller_.consume_weapon_selection();
        actions.inspector_pin_pressed = player_controller_.consume_inspector_pin_pressed();
        return actions;
    }

    auto GameWorldRuntime::capture_frame_iteration_commands() noexcept -> IterationCommandRequests
    {
        RELAYCORE_PROFILE_FUNCTION();
        IterationCommandRequests commands{};
        commands.reload_level = player_controller_.consume_reload_level_pressed();
        commands.open_inspector_source = player_controller_.consume_open_inspector_source_pressed();
        commands.save_runtime_snapshot = player_controller_.consume_save_runtime_snapshot_pressed();
        commands.restore_runtime_snapshot = player_controller_.consume_restore_runtime_snapshot_pressed();
        return commands;
    }

    void GameWorldRuntime::handle_inspector_pin_input()
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (!frame_actions_.inspector_pin_pressed)
        {
            return;
        }

        if (inspector_state_.pinned)
        {
            inspector_state_ = {};
            RelayCore::log::info("Inspector pin cleared");
            return;
        }

        const RelayCore::render::InspectorDiagnostics live_inspector = build_live_inspector_diagnostics();
        if (!live_inspector.has_pick)
        {
            RelayCore::log::info("Inspector pin ignored: no object under crosshair");
            return;
        }

        inspector_state_.pinned = true;
        inspector_state_.pinned_diagnostics = live_inspector;
        inspector_state_.pinned_diagnostics.pinned = true;
        RelayCore::log::info(
            "Inspector pinned {} {}",
            inspector_state_.pinned_diagnostics.object_kind.empty() ? std::string{"object"}
                                                                    : inspector_state_.pinned_diagnostics.object_kind,
            inspector_state_.pinned_diagnostics.name.empty() ? std::string{}
                                                             : ("'" + inspector_state_.pinned_diagnostics.name + "'")
        );
    }

    void GameWorldRuntime::update_trigger_overlap_count()
    {
        RELAYCORE_PROFILE_FUNCTION();
        runtime_state_.active_trigger_overlaps = 0;
        const RelayCore::physics::Aabb player_bounds = player_controller_.player_bounds();
        RelayCore::gameplay::query_trigger_candidates(trigger_spatial_index_, player_bounds, trigger_candidates_);
        for (const std::uint32_t candidate_index : trigger_candidates_)
        {
            if (candidate_index >= triggers_.size())
            {
                continue;
            }

            if (RelayCore::physics::overlaps(player_bounds, triggers_[candidate_index].bounds, 0.001F))
            {
                ++runtime_state_.active_trigger_overlaps;
            }
        }
    }

    void GameWorldRuntime::refresh_active_door_count() noexcept
    {
        interaction_state_.active_doors =
            static_cast<std::uint32_t>(std::count_if(doors_.begin(), doors_.end(), [](const auto& door) {
                return RelayCore::gameplay::is_door_active(door);
            }));
    }

    void GameWorldRuntime::update_door_runtime(const float sim_delta_seconds) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        interaction_state_.active_doors =
            update_hydraulic_doors(sim_delta_seconds, player_controller_.player_bounds(), environment_, doors_);
    }

    void GameWorldRuntime::finalize_frame_update(RelayCore::EngineServices& services, const float delta_seconds)
    {
        player_controller_.apply_camera(services.camera());
        if (relay_exchange_.consume_sound() && combat_state_.player.alive)
        {
            // The old source is now the remote endpoint; use the updated listener before starting it.
            services.audio_system().set_listener(services.camera().position(), services.camera().forward());
            play_gameplay_audio(services, audio_cues_.relay_contact);
            play_gameplay_audio(services, audio_cues_.relay_arrival, relay_exchange_.departure + glm::vec3{0, .65F, 0});
        }
        update_presentation(services, delta_seconds);
    }

    void GameWorldRuntime::update_presentation(RelayCore::EngineServices& services, const float delta_seconds)
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (spatial_audio_ready_)
        {
            update_ambient_audio(services);
            services.audio_system().update(delta_seconds);
            refresh_audio_runtime_state(services);
        }
        update_world_environment(environment_, activated_target_ids_, delta_seconds);
        if (!spatial_audio_ready_)
            return;
        if (containment_)
        {
            const auto& state = containment_->state;
            const float gain = containment_pose(state).load * (state.mode == GuardianMode::Windup ? .18F : .55F);
            services.audio_system().set_spatial_loop_volume(environment_.size(), gain);
            services.audio_system().set_spatial_loop_volume(environment_.size() + 1, gain);
        }
        auto motor = environment_.size() + (containment_ ? 2 : 0);
        for (const auto& enemy : enemies_)
        {
            if (enemy.ranged_attack)
                continue;
            const bool loading = enemy.state.mode == EnemyMode::Windup;
            const float drive = std::clamp(enemy.presentation.speed / 4.F, 0.F, 1.F);
            const float gain = !combat_state_.player.alive || enemy.state.mode == EnemyMode::Dead ? 0.F
                               : loading                                                          ? .16F
                                         : std::min(.34F, drive * .6F);
            services.audio_system().update_spatial_loop(
                motor++,
                enemy.state.position + glm::vec3{0, .35F, 0},
                gain,
                loading ? 1.32F : .77F + .85F * drive
            );
        }
        services.audio_system().set_listener(services.camera().position(), services.camera().forward());
        for (std::size_t index = 0; index < environment_.size(); ++index)
        {
            auto& effect = environment_[index];
            if (environment_sound(effect.kind)[0] == '\0')
                continue;
            const auto listener = services.camera().position();
            const auto sound_origin = environment_sound_origin(effect);
            const auto delta = sound_origin - listener;
            const float distance = glm::length(delta);
            bool blocked = false;
            if (distance > 0.1F)
            {
                const auto direction = delta / distance;
                const float range = distance - 0.06F;
                const auto occludes = [&](const RelayCore::physics::Aabb& box) {
                    return RelayCore::physics::ray_intersection_distance(listener, direction, box, range).has_value();
                };
                blocked = std::ranges::any_of(
                              level_.solids,
                              [&](const auto& solid) {
                                  return solid.material != RelayCore::SurfaceMaterial::Glass
                                         && occludes({solid.mins, solid.maxs});
                              }
                          )
                          || std::ranges::any_of(
                              level_.prop_colliders,
                              [&](const auto& solid) {
                                  return solid.material != RelayCore::SurfaceMaterial::Glass
                                         && occludes({solid.mins, solid.maxs});
                              }
                          )
                          || std::ranges::any_of(
                              doors_,
                              [&](const auto& door) {
                                  return RelayCore::gameplay::is_door_blocking(door)
                                         && occludes(RelayCore::gameplay::current_door_bounds(door));
                              }
                          )
                          || (physics_fixture_
                              && physics_fixture_->ray_hits_mesh_excluding(
                                  listener,
                                  direction * range,
                                  RelayCore::SurfaceMaterial::Glass
                              ));
            }
            const float target_gain = effect.strength * (blocked ? 0.08F : 0.32F);
            effect.audible_gain += (target_gain - effect.audible_gain) * (1.0F - std::exp(-delta_seconds * 8));
            if (effect.kind == EnvironmentKind::Fan)
                services.audio_system()
                    .update_spatial_loop(index, sound_origin, effect.audible_gain, fan_motor_pitch(effect));
            else
                services.audio_system().set_spatial_loop_volume(index, effect.audible_gain);
        }
    }
} // namespace RelayGame
