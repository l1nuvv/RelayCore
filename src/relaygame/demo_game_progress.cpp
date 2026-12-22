#include "relaycore/app/engine_services.h"
#include "relaycore/audio/audio_system.h"
#include "relaycore/core/log.h"
#include "relaycore/core/paths.h"
#include "relaycore/render/renderer.h"
#include "relaygame/demo_game.h"
#include "relaygame/level_transition_diagnostics.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

namespace RelayGame
{
    void DemoGame::initialize_progress()
    {
        progress_path_ = user_data_directory_ / "progress.toml";
        refresh_progress();
    }

    void DemoGame::refresh_progress()
    {
        disk_save_.reset();
        progress_message_.clear();
        menu_bindings_dirty_ = true;
        try
        {
            save_file_exists_ = std::filesystem::exists(progress_path_);
            if (save_file_exists_)
            {
                auto save = load_saved_game(progress_path_);
                disk_save_ = std::move(save);
            }
        } catch (const std::exception& error)
        {
            // A read or status failure is not proof that there is no progress to replace.
            save_file_exists_ = true;
            progress_message_ = std::string{"Не удалось прочитать сохранение: "} + error.what();
        }
    }

    auto DemoGame::save_progress(bool completing) noexcept -> bool
    {
        if (!progress_enabled_ || editor_return_)
            return true;
        autosave_elapsed_ = 0;
        saved_step_ = runtime_.mission_status().current_step;
        try
        {
            std::optional<SavedGame> current;
            // Retry the pre-finale state; the cinematic can move authored doors afterwards.
            auto& save = (completing || pending_completion_save_) ? pending_completion_save_ : current;
            if (!save)
            {
                auto snapshot = runtime_.capture_saved_game(played_seconds_, flashlight_on_);
                snapshot.visited_levels = visited_levels_;
                save.emplace(std::move(snapshot));
            }
            write_saved_game(progress_path_, *save);
            save_file_exists_ = true;
            disk_save_ = std::move(*save);
            pending_completion_save_.reset();
            progress_message_.clear();
            return true;
        } catch (const std::exception& error)
        {
            schedule_progress_retry(std::string{"Прогресс не сохранён: "} + error.what());
            return false;
        }
    }

    void DemoGame::schedule_progress_retry(std::string message)
    {
        // Retry after two seconds of play, without attempting the same checkpoint every frame.
        constexpr float retry_delay_seconds = 2;
        autosave_elapsed_ = autosave_interval_seconds - retry_delay_seconds;
        if (progress_message_ != message)
        {
            progress_message_ = std::move(message);
            RelayCore::log::error("[gameplay] {}", progress_message_);
        }
    }

    void DemoGame::begin_episode(bool continuing, RelayCore::EngineServices& services)
    {
        request_episode(continuing ? EpisodeRequest::Continue : EpisodeRequest::ConfirmedNew, services);
    }

    void DemoGame::request_episode(EpisodeRequest request, RelayCore::EngineServices& services)
    {
        const bool explicit_practice = request == EpisodeRequest::PracticeRoute;
        const bool restart = explicit_practice && practice_restart_available() && confirm_practice_restart_;
        if (screen_ != Screen::MainMenu && !restart && !(explicit_practice && practice_results_visible()))
            return;
        const bool practice_only = practice_only_route_selected();
        if (practice_only && (request == EpisodeRequest::New || request == EpisodeRequest::ConfirmedNew))
            return;
        if (explicit_practice && (new_game_level_.empty() || development_sandbox_))
            return;
        if (!explicit_practice && request != EpisodeRequest::ConfirmedNew)
            refresh_progress();
        if (save_file_exists_ && request == EpisodeRequest::New)
        {
            confirm_new_game_ = true;
            return;
        }
        // Enter retries an existing slot even when progress could not be read.
        const bool continuing =
            request == EpisodeRequest::Continue || (request == EpisodeRequest::Default && save_file_exists_);
        // Default Enter still resumes an existing campaign; with an empty slot this route is a trial.
        const bool practice = explicit_practice || (practice_only && request == EpisodeRequest::Default && !continuing);
        if (continuing && !disk_save_)
            return;
        const auto destination = continuing                ? disk_save_->world.level_path
                                 : new_game_level_.empty() ? services.config().gameplay.level_path
                                                           : RelayCore::core::asset_path(new_game_level_).string();
        detail::LevelTransitionDiagnostics transition{
            services,
            runtime_,
            continuing ? "continue" : practice ? "practice_route" : "new_game",
            destination,
            continuing ? disk_save_->level_entry : std::string{}
        };
        std::vector<SavedGame> initial_history;
        try
        {
            if (settings_dirty_)
            {
                persist_player_settings();
            }
            if (continuing)
                initial_history = disk_save_->visited_levels;
            const LevelSessionBuilder builder{services.config().gameplay};
            auto level = continuing                ? builder.build_for_continue(*disk_save_)
                         : new_game_level_.empty() ? builder.build()
                                                   : builder.build(RelayCore::core::asset_path(new_game_level_));
            const auto remapped =
                continuing ? remap_pre_g023_containment_save(level, *disk_save_) : std::nullopt;
            auto prepared = detail::prepare_level_session(
                services.config(),
                std::move(level),
                services.renderer().authoring_config(),
                services.renderer().color_pipeline_mode(),
                services.renderer().static_models(),
                remapped ? &*remapped : continuing ? &*disk_save_ : nullptr
            );
            install_level_session(std::move(prepared), services, window_focus_.active());
            transition.succeeded();
        } catch (const std::exception& error)
        {
            progress_message_ = error.what();
            transition.failed(error.what());
            RelayCore::log::error("[gameplay] Begin episode: {}", error.what());
            return;
        }

        campaign_completion_logged_ = false;
        visited_levels_ = std::move(initial_history);
        played_seconds_ = continuing ? disk_save_->played_seconds : 0;
        flashlight_on_ = continuing && disk_save_->flashlight;
        scene_time_ = played_seconds_;
        autosave_elapsed_ = 0;
        saved_step_ = runtime_.mission_status().current_step;
        confirm_practice_restart_ = false;
        practice_attempt_ = practice;
        progress_enabled_ = !practice;
        progress_message_.clear();
        show_settings_ = false;
        confirm_new_game_ = false;
        saved_runtime_snapshot_.reset();
        change_screen(Screen::Playing, services);
        try
        {
            runtime_.publish_diagnostics(services.renderer());
            if (runtime_.mission_status().completed && !runtime_.has_completion_exit())
                begin_finale(services, continuing);
            else if (!continuing && progress_enabled_)
                static_cast<void>(save_progress());
        } catch (const std::exception& error)
        {
            RelayCore::log::error("[gameplay] Episode started, but presentation update failed: {}", error.what());
        }
    }

    void DemoGame::return_to_menu(RelayCore::EngineServices& services)
    {
        if ((screen_ != Screen::Complete || pending_completion_save_) && !save_progress())
            return;
        if (settings_dirty_)
        {
            try
            {
                persist_player_settings();
                settings_message_.clear();
            } catch (const std::exception& error)
            {
                settings_message_ = std::string{"Не удалось сохранить настройки: "} + error.what();
                return;
            }
        }
        // The trial never owned the slot. Show the real campaign (including a read error) again.
        if (!progress_enabled_ && !editor_return_ && !editor_.active())
            refresh_progress();
        if (editor_.active())
            editor_.leave(services);
        runtime_.shutdown(services);
        world_scene_.shutdown();
        editor_return_.reset();
        saved_runtime_snapshot_.reset();
        iteration_diagnostics_ = {};
        services.renderer().set_iteration_diagnostics({});
        services.renderer().set_world_diagnostics({});
        runtime_.publish_diagnostics(services.renderer());
        practice_attempt_ = false;
        progress_enabled_ = false;
        played_seconds_ = 0;
        scene_time_ = 0;
        flashlight_on_ = false;
        change_screen(Screen::MainMenu, services);
        show_settings_ = false;
    }

    void DemoGame::begin_finale(RelayCore::EngineServices& services, bool restored)
    {
        if (screen_ == Screen::Finale || screen_ == Screen::Complete)
            return;
        if (progress_enabled_ && !editor_return_ && !development_sandbox_ && !campaign_completion_logged_
            && std::filesystem::path(runtime_.level_path()).lexically_normal()
                   == RelayCore::core::asset_path("levels/containment_loop.toml").lexically_normal())
        {
            RelayCore::log::info(
                "[gameplay] Campaign {}: map='{}' played_seconds={:.3f}",
                restored ? "completion restored" : "completed",
                runtime_.level_path(),
                played_seconds_
            );
            campaign_completion_logged_ = true;
        }
        if (practice_attempt_ && !editor_return_)
        {
            auto [best, inserted] = practice_bests_.try_emplace(new_game_level_, played_seconds_);
            if (!inserted)
                best->second = std::min(best->second, played_seconds_);
        }
        change_screen(runtime_.ending() ? Screen::Finale : Screen::Complete, services);
        finale_time_ = 0;
        finale_start_position_ = services.camera().position();
        finale_start_angles_ = {services.camera().yaw_radians(), services.camera().pitch_radians()};
        runtime_.begin_ending();
    }

    void DemoGame::update_finale(float dt, RelayCore::EngineServices& services)
    {
        finale_time_ += dt;
        scene_time_ += dt;
        const float t = std::clamp(finale_time_ / 6.0F, 0.0F, 1.0F);
        const float blend = t * t * (3 - 2 * t);
        const auto& ending = *runtime_.ending();
        services.camera().set_position(glm::mix(finale_start_position_, ending.camera_position, blend));
        const float yaw_delta = std::remainder(ending.view_angles.x - finale_start_angles_.x, glm::two_pi<float>());
        services.camera().set_orientation(
            finale_start_angles_.x + yaw_delta * blend,
            glm::mix(finale_start_angles_.y, ending.view_angles.y, blend)
        );
        runtime_.update_ending(dt, services);
        if (t >= 1)
        {
            // Finish the closing movement even when the cinematic was skipped.
            runtime_.update_ending(4, services);
            change_screen(Screen::Complete, services);
        }
    }

    void DemoGame::draw_finale(RelayCore::EngineServices& services)
    {
        const bool pressure_transfer = runtime_.level_path().ends_with("pressure_transfer.toml");
        const bool bench_relay = runtime_.level_path().ends_with("bench_relay.toml");
        const bool cooling_loop = runtime_.level_path().ends_with("cooling_loop.toml");
        const char* text = pressure_transfer  ? (finale_time_ < 2   ? "Перепуск работает. Давление выровнено."
                                                 : finale_time_ < 4 ? "Выход в технический сектор открыт."
                                                                    : "Следующий маршрут: технический сектор.")
                           : bench_relay      ? (finale_time_ < 2   ? "Реле мастерской восстановлено."
                                                 : finale_time_ < 4 ? "Служебный выход открыт."
                                                                    : "Ремонтный зал пройден.")
                           : cooling_loop     ? (finale_time_ < 2   ? "Утечка изолирована. Контур охлаждения работает."
                                                 : finale_time_ < 4 ? "Вентиляция восстановлена. Выход открыт."
                                                                    : "Охлаждающий сектор пройден.")
                           : finale_time_ < 2 ? "Питание и охлаждение в норме."
                           : finale_time_ < 4 ? "Изоляция сектора завершена. Допуск подтверждён."
                                              : "Следующий маршрут: исследовательский блок.";
        services.renderer().player_ui().set_text("finale-text", text);
    }
} // namespace RelayGame
