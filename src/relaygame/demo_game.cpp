#include "relaygame/demo_game.h"

#include "relaycore/app/engine_services.h"
#include "relaycore/audio/audio_system.h"
#include "relaycore/core/log.h"
#include "relaycore/core/paths.h"
#include "relaycore/core/profiling.h"
#include "relaycore/platform/window.h"
#include "relaycore/render/renderer.h"
#include "relaygame/demo_game_runtime_ops.h"
#include "relaygame/game_version.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/level_transition_diagnostics.h"

namespace RelayGame
{
    void DemoGame::start_level_session(RelayCore::EngineServices& services)
    {
        detail::LevelTransitionDiagnostics transition{
            services,
            runtime_,
            "startup",
            development_sandbox_ ? "levels/development_sandbox.toml" : services.config().gameplay.level_path
        };
        if (development_sandbox_)
        {
            install_level_session(
                detail::prepare_level_session(
                    services.config(),
                    LevelSessionBuilder{services.config().gameplay}.build(
                        RelayCore::core::asset_path("levels/development_sandbox.toml")
                    ),
                    services.renderer().authoring_config(),
                    services.renderer().color_pipeline_mode(),
                    services.renderer().static_models()
                ),
                services,
                window_focus_.active()
            );
            transition.succeeded();
            return;
        }
        detail::start_level_session(
            detail::DemoGameRuntimeState{
                .runtime = runtime_,
                .world_scene = world_scene_,
                .iteration_diagnostics = iteration_diagnostics_,
                .saved_runtime_snapshot = saved_runtime_snapshot_,
                .played_seconds = played_seconds_,
                .scene_time = scene_time_,
                .flashlight = flashlight_on_,
            },
            services
        );
        transition.succeeded();
    }

    void DemoGame::reload_live_content(RelayCore::EngineServices& services)
    {
        detail::reload_live_content(
            detail::DemoGameRuntimeState{
                .runtime = runtime_,
                .world_scene = world_scene_,
                .iteration_diagnostics = iteration_diagnostics_,
                .saved_runtime_snapshot = saved_runtime_snapshot_,
                .played_seconds = played_seconds_,
                .scene_time = scene_time_,
                .flashlight = flashlight_on_,
            },
            services
        );
    }

    auto DemoGame::handle_debug_iteration_tools(RelayCore::EngineServices& services) -> bool
    {
        const auto result = detail::handle_debug_iteration_tools(
            detail::DemoGameRuntimeState{
                .runtime = runtime_,
                .world_scene = world_scene_,
                .iteration_diagnostics = iteration_diagnostics_,
                .saved_runtime_snapshot = saved_runtime_snapshot_,
                .played_seconds = played_seconds_,
                .scene_time = scene_time_,
                .flashlight = flashlight_on_,
            },
            services
        );
        if (result == detail::IterationToolResult::Reloaded)
        {
            played_seconds_ = 0;
            scene_time_ = 0;
            flashlight_on_ = false;
            autosave_elapsed_ = 0;
            saved_step_ = runtime_.mission_status().current_step;
            change_screen(Screen::Playing, services);
        }
        if (result == detail::IterationToolResult::Snapshot && iteration_diagnostics_.last_snapshot_succeeded)
        {
            autosave_elapsed_ = 0;
            saved_step_ = runtime_.mission_status().current_step;
        }
        return result != detail::IterationToolResult::None;
    }

    void DemoGame::publish_iteration_diagnostics(RelayCore::EngineServices& services)
    {
        detail::publish_iteration_diagnostics(
            detail::DemoGameRuntimeState{
                .runtime = runtime_,
                .world_scene = world_scene_,
                .iteration_diagnostics = iteration_diagnostics_,
                .saved_runtime_snapshot = saved_runtime_snapshot_,
                .played_seconds = played_seconds_,
                .scene_time = scene_time_,
                .flashlight = flashlight_on_,
            },
            services
        );
    }

    void DemoGame::on_startup(RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_ZONE_N("DemoGame::on_startup");
        logged_settings_.reset();
        practice_attempt_ = false;
        practice_bests_.clear();
        campaign_completion_logged_ = false;
        RelayCore::log::info(
            "[gameplay] Session build: version={} compiled={} {} configuration={} "
            "timing_clock=steady_since_engine_services",
            RELAYCORE_GAME_VERSION,
            __DATE__,
            __TIME__,
            RELAYCORE_BUILD_CONFIGURATION
        );
        initialize_player_settings(services);
        log_effective_settings(services);
        initialize_progress();
        try
        {
            start_level_session(services);
        } catch (const std::exception& error)
        {
            if (!services.renderer().ui_available())
                throw;
            progress_message_ = error.what();
            RelayCore::log::error("[gameplay] Startup level failed: {}", error.what());
        }
        change_screen(services.renderer().ui_available() ? Screen::MainMenu : Screen::Playing, services);
        services.renderer().set_diagnostics_visible(false);
    }

    void DemoGame::on_event(const SDL_Event& event, RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (window_focus_.update(event.type))
        {
            const bool active = window_focus_.active();
            if (active && screen_ == Screen::MainMenu && !disk_save_)
                refresh_progress();
            if (screen_ == Screen::Finale)
                services.audio_system().set_paused(!active);
        }
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat
            && (event.key.scancode == SDL_SCANCODE_RETURN
                || (event.key.scancode == SDL_SCANCODE_KP_ENTER
                    && (screen_ == Screen::MainMenu || screen_ == Screen::Finale || screen_ == Screen::Complete))))
        {
            menu_bindings_dirty_ = true;
            if (screen_ == Screen::MainMenu && !show_settings_ && !confirm_new_game_
                && !services.renderer().player_ui().has_focused_control())
                request_episode(EpisodeRequest::Default, services);
            else if (screen_ == Screen::Finale)
                finale_time_ = 6;
            else if (screen_ == Screen::Complete && !services.renderer().player_ui().has_focused_control())
                return_to_menu(services);
            return;
        }
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE && !event.key.repeat)
        {
            if (services.renderer().ui_available())
            {
                if (services.renderer().player_ui().dismiss_open_select())
                    return;
                menu_bindings_dirty_ = true;
                if (screen_ == Screen::MainMenu && confirm_new_game_)
                    confirm_new_game_ = false;
                else if (confirm_practice_restart_)
                    confirm_practice_restart_ = false;
                else if (show_settings_)
                    show_settings_ = false;
                else if (show_mission_history_)
                    show_mission_history_ = false;
                else if (screen_ == Screen::Playing || screen_ == Screen::Editor || screen_ == Screen::Paused)
                    set_pause(screen_ != Screen::Paused, services);
                else if (screen_ == Screen::Finale)
                    finale_time_ = 6;
            } else
                services.request_quit();
            return;
        }
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_MINIMIZED)
        {
            runtime_.on_event(event, services);
            if (editor_.active())
                editor_.on_event(event, services);
            if (services.renderer().ui_available() && (screen_ == Screen::Playing || screen_ == Screen::Editor))
                set_pause(true, services);
            return;
        }
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_F11 && !event.key.repeat
            && services.renderer().developer_ui_available())
        {
            if (screen_ == Screen::Editor)
                editor_.request_play();
            else if (screen_ == Screen::Playing
                     || (editor_return_ && (screen_ == Screen::Finale || screen_ == Screen::Complete)))
                enter_editor(services);
            return;
        }
        if (screen_ != Screen::Playing && screen_ != Screen::Editor)
        {
            if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED || event.type == SDL_EVENT_WINDOW_RESTORED)
                runtime_.on_event(event, services);
            return;
        }
        if (editor_.active())
        {
            editor_.on_event(event, services);
            return;
        }
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_F && !event.key.repeat
            && services.window().relative_mouse_mode() && !services.renderer().wants_keyboard_capture()
            && runtime_.player_combat_state().health > 0)
        {
            flashlight_on_ = !flashlight_on_;
            services.audio_system().play_one_shot(RelayCore::core::asset_path("audio/player/flashlight_switch.wav"));
            return;
        }
        runtime_.on_event(event, services);
    }

    void DemoGame::on_update(const RelayCore::FrameInfo& frame, RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_ZONE_N("DemoGame::on_update");
        log_effective_settings(services);
        apply_ui_actions(services);
        log_effective_settings(services);
        if (screen_ == Screen::Finale)
        {
            if (window_focus_.active())
                update_finale(static_cast<float>(frame.delta_seconds), services);
            return;
        }
        if (screen_ == Screen::Editor)
        {
            editor_.update(frame, services);
            if (editor_.exit_requested())
                return_from_editor(services);
            else if (editor_.play_requested())
                begin_editor_preview(services);
            return;
        }
        if (screen_ != Screen::Playing)
            return;
        runtime_.update(frame, services);
        world_scene_.update_viewmodel_motion(
            static_cast<float>(frame.delta_seconds),
            runtime_.scientist_pose(),
            runtime_.selected_weapon() == PlayerWeapon::Shotgun
        );
        scene_time_ += static_cast<float>(frame.delta_seconds);
        played_seconds_ += static_cast<float>(frame.delta_seconds);
        autosave_elapsed_ += static_cast<float>(frame.delta_seconds);
        if (!editor_return_ && handle_debug_iteration_tools(services))
        {
            runtime_.publish_diagnostics(services.renderer());
            return;
        }
        if (const auto* exit = runtime_.active_level_exit())
        {
            transition_to(*exit, services);
            return;
        }
        if (runtime_.mission_status().completed && !runtime_.has_completion_exit())
        {
            static_cast<void>(save_progress(true));
            begin_finale(services);
        } else if (progress_enabled_
                   && (autosave_elapsed_ >= autosave_interval_seconds
                       || saved_step_ != runtime_.mission_status().current_step))
            static_cast<void>(save_progress());
        runtime_.publish_diagnostics(services.renderer());
        runtime_.apply_player_settings(settings_.sensitivity, settings_.invert_mouse_y, settings_.camera_motion);
        services.renderer().set_field_of_view(settings_.fov);
    }

    void DemoGame::on_render(const RelayCore::FrameInfo& frame, RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_ZONE_N("DemoGame::on_render");
        if (screen_ == Screen::Paused && services.renderer().begin_paused_scene())
            return;
        services.renderer().set_scene_time(scene_time_);
        services.renderer().set_spot_light(
            {.position = services.camera().position(),
             .direction = services.camera().forward(),
             .enabled = flashlight_on_ && !editor_.active() && screen_ != Screen::MainMenu
                        && runtime_.player_combat_state().health > 0}
        );
        if (editor_.active())
        {
            editor_.render(frame, services);
            return;
        }
        if (runtime_.level_path().empty())
            return;
        world_scene_.render(
            services.renderer(),
            services.camera(),
            scene_time_,
            runtime_.doors(),
            runtime_.turrets(),
            runtime_.usables(),
            runtime_.focused_usable_index(),
            services.renderer().inspector_diagnostics(),
            services.renderer().inspector_visualization_enabled(),
            runtime_.activated_target_ids(),
            screen_ == Screen::Playing || screen_ == Screen::Paused ? runtime_.scientist_pose() : ScientistPose{},
            runtime_.environment(),
            runtime_.enemies(),
            &runtime_.player_combat_state(),
            runtime_.player_pellet_traces(),
            runtime_.containment() ? &*runtime_.containment() : nullptr,
            runtime_.bullet_impact_marks(),
            runtime_.discharge(),
            runtime_.relay_exchange()
        );
        if ((screen_ == Screen::Playing || screen_ == Screen::Paused) && runtime_.player_combat_state().alive)
        {
            if (runtime_.selected_weapon() == PlayerWeapon::Shotgun)
                world_scene_.render_shotgun_viewmodel(
                    services.renderer(),
                    services.camera(),
                    runtime_.shotgun_cycle_remaining_seconds()
                );
            else
                world_scene_.render_pistol_viewmodel(
                    services.renderer(),
                    services.camera(),
                    runtime_.pistol_cycle_remaining_seconds(),
                    runtime_.player_combat_state().weapon_refire_seconds
                );
        }
        services.renderer().set_world_diagnostics(world_scene_.diagnostics());
        services.renderer().finish_scene();
        signal_update_ready();
    }

    void DemoGame::on_ui(RelayCore::EngineServices& services)
    {
        if (screen_ == Screen::Finale)
            draw_finale(services);
        else if (screen_ == Screen::Editor)
            editor_.draw_ui(services);
        else if (screen_ != Screen::Playing)
            draw_pause_menu(services);
        else
        {
            auto hud = runtime_.build_hud_presentation(&services.camera());
            if (practice_attempt_ && !editor_return_)
                hud.practice_clock = practice_clock_text();
            services.renderer().player_ui().set_hud(hud);
        }
    }

    void DemoGame::on_shutdown(RelayCore::EngineServices& services) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        try
        {
            log_effective_settings(services);
        } catch (...)
        {}
        if (settings_dirty_)
        {
            // Closing the window bypasses the menu's quit button.
            try
            {
                persist_player_settings();
            } catch (const std::exception& error)
            {
                RelayCore::log::error("[gameplay] Player settings on shutdown: {}", error.what());
            }
        }
        if (screen_ == Screen::Playing || screen_ == Screen::Paused || pending_completion_save_)
            static_cast<void>(save_progress());
        pending_completion_save_.reset();
        runtime_.shutdown(services);
        editor_.shutdown();
        world_scene_.shutdown();
        editor_return_.reset();
        saved_runtime_snapshot_.reset();
        progress_enabled_ = false;
        screen_ = Screen::MainMenu;
        played_seconds_ = 0;
        scene_time_ = 0;
        flashlight_on_ = false;
        RelayCore::log::info("[gameplay] DemoGame shutdown");
    }

    auto make_demo_game() -> std::unique_ptr<RelayCore::AppDelegate>
    {
        RELAYCORE_PROFILE_FUNCTION();
        return std::make_unique<DemoGame>();
    }
} // namespace RelayGame
