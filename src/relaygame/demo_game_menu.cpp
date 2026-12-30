#include "relaycore/app/engine_services.h"
#include "relaycore/audio/audio_system.h"
#include "relaycore/core/log.h"
#include "relaycore/platform/window.h"
#include "relaycore/render/renderer.h"
#include "relaygame/demo_game.h"
#include "relaygame/game_version.h"

#include <SDL3/SDL_filesystem.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <glm/trigonometric.hpp>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace RelayGame
{
    namespace
    {
        // Applying player tuning for a new level must not undo the in-game V hotkey.
        [[nodiscard]] auto apply_window_vsync(RelayCore::Window& window, bool requested) -> bool
        {
            if (window.vsync_enabled() != requested)
                static_cast<void>(window.toggle_vsync());
            return window.vsync_enabled();
        }

        [[nodiscard]] auto practice_time(float seconds) -> std::string
        {
            const auto centiseconds = std::llround(static_cast<double>(seconds) * 100);
            return std::format("{}:{:02},{:02}", centiseconds / 6000, centiseconds / 100 % 60, centiseconds % 100);
        }

        [[nodiscard]] auto level_label(std::string_view path) -> std::string_view
        {
            const auto separator = path.find_last_of("/\\");
            const auto filename = separator == std::string_view::npos ? path : path.substr(separator + 1);
            constexpr std::pair<std::string_view, std::string_view> chapters[]{
                {"power_restoration.toml", "Восстановление питания"},
                {"foundation_intake.toml", "Мастерская сектора 01"},
                {"foundation_pump.toml", "Насосная сектора 02"},
                {"foundation_settling.toml", "Грязный колодец"},
                {"bench_relay.toml", "Реле мастерской"},
                {"pressure_transfer.toml", "Перепуск давления"},
                {"cooling_loop.toml", "Контур охлаждения"},
                {"occult_lab_b17.toml", "Лаборатория B-17"},
                {"containment_loop.toml", "Контур сдерживания"},
                {"countercurrent.toml", "Встречный ток"},
                {"signal_exchange.toml", "Узел связи"},
                {"sluice_gallery.toml", "Шлюзовая галерея"},
                {"service_shaft.toml", "Сервисная шахта"},
            };
            for (const auto& [name, title] : chapters)
                if (filename == name)
                    return title;
            constexpr std::string_view extension = ".toml";
            return filename.ends_with(extension) ? filename.substr(0, filename.size() - extension.size()) : filename;
        }
    } // namespace

    void DemoGame::initialize_player_settings(RelayCore::EngineServices& services)
    {
        update_notification_ = SDL_getenv("RELAYCORE_UPDATE_READY_EVENT") != nullptr;
        if (development_sandbox_)
            new_game_level_ = "levels/development_sandbox.toml";
        settings_.volume = services.config().audio.master_volume;
        settings_.sensitivity = services.config().input.mouse_sensitivity_radians;
        settings_.fov = glm::degrees(services.config().renderer.camera.vertical_fov_radians);
        settings_.vsync = services.window().vsync_enabled();
        settings_.hdr_enabled = services.renderer().config().hdr_enabled;
        settings_.bloom_enabled = services.renderer().config().bloom_enabled;
        settings_.ssao_enabled = services.renderer().config().ssao_enabled;
        settings_.ssr_enabled = services.renderer().config().ssr_enabled;
        settings_.volumetrics_enabled = services.renderer().config().volumetrics_enabled;
        settings_.ssgi_quality = services.renderer().config().ssgi_quality;
        settings_.reflection_quality = services.renderer().config().reflection_quality;
        settings_.dof_quality = services.renderer().config().dof_quality;
        settings_.motion_blur_quality = services.renderer().config().motion_blur_quality;
        settings_.taa_enabled = services.renderer().config().taa_enabled;
        settings_.render_scale = services.renderer().config().render_scale;
        settings_.dynamic_resolution_enabled = services.renderer().config().dynamic_resolution_enabled;
        sdr_color_pipeline_ = services.renderer().color_pipeline_mode();
        if (user_data_directory_.empty())
        {
            if (const char* directory = SDL_getenv_unsafe("RELAYCORE_USER_DATA_ROOT"); directory != nullptr)
            {
                const std::filesystem::path path{directory};
                if (!path.is_absolute())
                    throw std::runtime_error("RELAYCORE_USER_DATA_ROOT must be an absolute path");
                user_data_directory_ = path;
            }
        }
        if (user_data_directory_.empty())
        {
            const std::unique_ptr<char, decltype(&SDL_free)> directory{
                SDL_GetPrefPath("RelayCore", development_sandbox_ ? "Sandbox" : "RelayCore"),
                SDL_free
            };
            if (!directory)
                throw std::runtime_error("Cannot resolve player settings directory");
            user_data_directory_ = directory.get();
        }
        settings_path_ = user_data_directory_ / "player_settings.toml";
        try
        {
            settings_ = load_player_settings(settings_path_, settings_);
        } catch (const std::exception& error)
        {
            settings_message_ = error.what();
            RelayCore::log::warn("[gameplay] Player settings: {}", error.what());
        }
        try
        {
            apply_player_settings(services);
            settings_.vsync = apply_window_vsync(services.window(), settings_.vsync);
        } catch (const std::exception& error)
        {
            settings_.hdr_enabled = services.renderer().config().hdr_enabled;
            settings_.bloom_enabled = services.renderer().config().bloom_enabled;
            settings_.ssao_enabled = services.renderer().config().ssao_enabled;
            settings_.ssr_enabled = services.renderer().config().ssr_enabled;
            settings_.volumetrics_enabled = services.renderer().config().volumetrics_enabled;
            settings_.ssgi_quality = services.renderer().config().ssgi_quality;
            settings_.reflection_quality = services.renderer().config().reflection_quality;
            settings_.dof_quality = services.renderer().config().dof_quality;
            settings_.motion_blur_quality = services.renderer().config().motion_blur_quality;
            settings_.taa_enabled = services.renderer().config().taa_enabled;
            settings_.render_scale = services.renderer().config().render_scale;
            settings_.dynamic_resolution_enabled = services.renderer().config().dynamic_resolution_enabled;
            settings_message_ = error.what();
            RelayCore::log::warn("[gameplay] Player settings: {}", error.what());
        }
        settings_baseline_ = settings_;
        settings_dirty_ = false;
    }

    void DemoGame::persist_player_settings()
    {
        save_player_settings(settings_path_, settings_);
        settings_baseline_ = settings_;
        settings_dirty_ = false;
    }

    void DemoGame::apply_player_settings(RelayCore::EngineServices& services)
    {
        auto& renderer = services.renderer();
        if (settings_.hdr_enabled != renderer.config().hdr_enabled
            || settings_.bloom_enabled != renderer.config().bloom_enabled
            || settings_.ssao_enabled != renderer.config().ssao_enabled
            || settings_.ssr_enabled != renderer.config().ssr_enabled
            || settings_.volumetrics_enabled != renderer.config().volumetrics_enabled
            || settings_.ssgi_quality != renderer.config().ssgi_quality
            || settings_.reflection_quality != renderer.config().reflection_quality
            || settings_.dof_quality != renderer.config().dof_quality
            || settings_.motion_blur_quality != renderer.config().motion_blur_quality
            || settings_.taa_enabled != renderer.config().taa_enabled
            || settings_.render_scale != renderer.config().render_scale
            || settings_.dynamic_resolution_enabled != renderer.config().dynamic_resolution_enabled)
        {
            services.frame_diagnostics().mark_loading();
            auto config = services.config();
            config.renderer = renderer.config();
            config.renderer.hdr_enabled = settings_.hdr_enabled;
            config.renderer.bloom_enabled = settings_.bloom_enabled;
            config.renderer.ssao_enabled = settings_.ssao_enabled;
            config.renderer.ssr_enabled = settings_.ssr_enabled;
            config.renderer.volumetrics_enabled = settings_.volumetrics_enabled;
            config.renderer.ssgi_quality = settings_.ssgi_quality;
            config.renderer.reflection_quality = settings_.reflection_quality;
            config.renderer.dof_quality = settings_.dof_quality;
            config.renderer.motion_blur_quality = settings_.motion_blur_quality;
            config.renderer.taa_enabled = settings_.taa_enabled;
            config.renderer.render_scale = settings_.render_scale;
            config.renderer.dynamic_resolution_enabled = settings_.dynamic_resolution_enabled;
            const auto pipeline =
                settings_.hdr_enabled ? RelayCore::render::ColorPipelineMode::hardware_srgb : sdr_color_pipeline_;
            auto backend = renderer.prepare_live_content_reload(config.renderer, renderer.authoring_config(), pipeline);
            std::optional<WorldSceneRenderer> world, editor_scene, return_scene;
            if (pipeline != renderer.color_pipeline_mode())
            {
                const auto prepare_scene = [&](const GameWorldRuntime& runtime) {
                    WorldSceneRenderer scene;
                    scene.initialize(
                        build_prepared_world_scene_data(runtime.level(), renderer.authoring_config(), pipeline),
                        renderer.static_models()
                    );
                    return scene;
                };
                if (!runtime_.level_path().empty())
                    world.emplace(prepare_scene(runtime_));
                if (editor_.active())
                    editor_scene.emplace(editor_.prepare_color_pipeline(pipeline, services));
                if (editor_return_)
                    return_scene.emplace(prepare_scene(editor_return_->session.runtime));
            }
            if (!runtime_.level_path().empty())
                backend.prepare_resources(world ? world->resource_items() : world_scene_.resource_items());
            if (editor_.active())
                backend.prepare_resources(editor_scene ? editor_scene->resource_items() : editor_.resource_items());
            if (editor_return_)
                backend.prepare_resources(
                    return_scene ? return_scene->resource_items() : editor_return_->session.world_scene.resource_items()
                );
            renderer.commit_live_content_reload(std::move(backend));
            if (world)
                world_scene_ = std::move(*world);
            if (editor_scene)
                editor_.commit_color_pipeline(std::move(*editor_scene));
            if (return_scene)
                editor_return_->session.world_scene = std::move(*return_scene);
            services.commit_live_reload_config(std::move(config));
        }
        runtime_.apply_player_settings(settings_.sensitivity, settings_.invert_mouse_y, settings_.camera_motion);
        services.audio_system().set_master_volume(settings_.volume);
        services.renderer().set_field_of_view(settings_.fov);
    }

    void DemoGame::set_pause(bool paused, RelayCore::EngineServices& services)
    {
        if (!paused && settings_dirty_)
        {
            try
            {
                persist_player_settings();
                settings_message_.clear();
            } catch (const std::exception& error)
            {
                settings_message_ = error.what();
                return;
            }
        }
        if (paused)
        {
            paused_screen_ = screen_;
            static_cast<void>(save_progress());
            editor_.suspend_camera();
            settings_.vsync = services.window().vsync_enabled();
        }
        change_screen(paused ? Screen::Paused : paused_screen_, services);
        if (!paused && screen_ != Screen::Paused)
            show_settings_ = false;
    }

    void DemoGame::apply_ui_actions(RelayCore::EngineServices& services)
    {
        const auto actions = services.renderer().player_ui().consume_actions();
        for (std::size_t i = 0; i < actions.size(); ++i)
        {
            const auto& action = actions[i];
            const auto& name = action.name;
            // A drag can queue several positions before the next frame. Only rebuild for the last
            // consecutive one; a different action (including Save) must observe its preceding value.
            if (name == "render-scale" && i + 1 < actions.size() && actions[i + 1].name == name)
                continue;
            menu_bindings_dirty_ = true;
            const auto source_screen = screen_;
            if (name == "continue" && screen_ == Screen::MainMenu)
                request_episode(EpisodeRequest::Continue, services);
            else if (name == "campaign-start" && screen_ == Screen::MainMenu && !development_sandbox_)
            {
                new_game_level_ = "levels/power_restoration.toml";
                show_routes_ = false;
                request_episode(EpisodeRequest::New, services);
            } else if (name == "route-picker-toggle" && screen_ == Screen::MainMenu && !development_sandbox_)
            {
                show_routes_ = !show_routes_;
                if (!show_routes_)
                {
                    new_game_level_.clear();
                    confirm_new_game_ = false;
                }
            } else if (name == "new" && screen_ == Screen::MainMenu)
                request_episode(EpisodeRequest::New, services);
            else if (name == "practice-route" && screen_ == Screen::MainMenu)
                request_episode(EpisodeRequest::PracticeRoute, services);
            else if (name == "practice-replay" && practice_results_visible())
                request_episode(EpisodeRequest::PracticeRoute, services);
            else if (name == "practice-restart" && practice_restart_available())
                confirm_practice_restart_ = true;
            else if (name == "practice-restart-cancel")
                confirm_practice_restart_ = false;
            else if (name == "practice-restart-confirm" && practice_restart_available() && confirm_practice_restart_)
                request_episode(EpisodeRequest::PracticeRoute, services);
            else if (name == "confirm" && screen_ == Screen::MainMenu && confirm_new_game_)
                request_episode(EpisodeRequest::ConfirmedNew, services);
            else if (name == "cancel")
                confirm_new_game_ = false;
            else if ((name == "scenario" || name == "standalone" || name == "testing") && screen_ == Screen::MainMenu
                     && !development_sandbox_ && new_game_level_ != action.value)
            {
                new_game_level_ = action.value;
                confirm_new_game_ = false;
            } else if (name == "notice")
                update_notification_ = false;
            else if (name == "resume" && screen_ == Screen::Paused)
                set_pause(false, services);
            else if (name == "menu")
                return_to_menu(services);
            else if (name == "editor" && services.renderer().developer_ui_available())
                enter_editor(services);
            else if (name == "return-game" && editor_return_)
                return_from_editor(services);
            else if (name == "mission-history" && mission_history_available())
                show_mission_history_ = !show_mission_history_;
            else if (name == "settings")
            {
                show_settings_ = !show_settings_;
                show_mission_history_ = false;
                confirm_practice_restart_ = false;
            } else if (name == "save-settings")
            {
                try
                {
                    persist_player_settings();
                    settings_message_ = "Сохранено";
                } catch (const std::exception& error)
                {
                    settings_message_ = error.what();
                }
            } else if (name == "revert-settings" && show_settings_ && settings_dirty_)
            {
                const auto edited = settings_;
                try
                {
                    // Startup defaults may not have come from a validated profile on disk.
                    validate_player_settings(settings_baseline_);
                    settings_ = settings_baseline_;
                    apply_player_settings(services);
                    settings_.vsync = apply_window_vsync(services.window(), settings_.vsync);
                    settings_dirty_ = settings_ != settings_baseline_;
                    settings_message_.clear();
                } catch (const std::exception& error)
                {
                    // A failed renderer preparation leaves the live configuration in place.
                    settings_ = edited;
                    settings_message_ = error.what();
                }
            } else if (name == "volume" || name == "sensitivity" || name == "invert-mouse-y" || name == "fov"
                       || name == "camera-motion" || name == "vsync" || name == "hdr" || name == "bloom"
                       || name == "ssao" || name == "ssr" || name == "volumetrics" || name == "taa"
                       || name == "render-scale" || name == "dynamic-resolution" || name == "ssgi-quality"
                       || name == "reflection-quality" || name == "dof-quality" || name == "motion-blur-quality"
                       || name == "graphics-preset")
            {
                const auto previous = settings_;
                if (name == "graphics-preset")
                    apply_graphics_preset(settings_, static_cast<GraphicsPreset>(std::stoi(action.value)));
                if (name == "volume")
                    settings_.volume = std::stof(action.value);
                if (name == "sensitivity")
                    settings_.sensitivity = std::stof(action.value) / 1000.0F;
                if (name == "invert-mouse-y")
                    settings_.invert_mouse_y = action.value == "1";
                if (name == "fov")
                    settings_.fov = std::stof(action.value);
                if (name == "camera-motion")
                    settings_.camera_motion = std::stof(action.value);
                if (name == "vsync")
                    settings_.vsync = action.value == "1";
                if (name == "hdr")
                {
                    settings_.hdr_enabled = action.value == "1";
                    if (!settings_.hdr_enabled)
                    {
                        settings_.bloom_enabled = settings_.ssr_enabled = settings_.taa_enabled = false;
                        settings_.ssgi_quality = 0;
                        settings_.reflection_quality = 0;
                        settings_.dof_quality = 0;
                        settings_.motion_blur_quality = 0;
                        settings_.render_scale = 1;
                        settings_.dynamic_resolution_enabled = false;
                    }
                }
                if (name == "bloom")
                    settings_.bloom_enabled = action.value == "1";
                if (name == "ssao")
                    settings_.ssao_enabled = action.value == "1";
                if (name == "ssr")
                    settings_.ssr_enabled = action.value == "1";
                if (name == "volumetrics")
                    settings_.volumetrics_enabled = action.value == "1";
                if (name == "ssgi-quality")
                    settings_.ssgi_quality = std::stoi(action.value);
                if (name == "reflection-quality")
                    settings_.reflection_quality = std::stoi(action.value);
                if (name == "dof-quality")
                    settings_.dof_quality = std::stoi(action.value);
                if (name == "motion-blur-quality")
                    settings_.motion_blur_quality = std::stoi(action.value);
                if (!settings_.ssr_enabled && name == "ssr")
                    settings_.reflection_quality = 0;
                if (settings_.reflection_quality)
                    settings_.ssr_enabled = true;
                if (name == "taa")
                    settings_.taa_enabled = action.value == "1";
                if (name == "render-scale")
                    settings_.render_scale = std::stof(action.value);
                if (name == "dynamic-resolution")
                    settings_.dynamic_resolution_enabled = action.value == "1";
                if (settings_.bloom_enabled || settings_.ssr_enabled || settings_.taa_enabled
                    || settings_.render_scale != 1 || settings_.dynamic_resolution_enabled || settings_.ssgi_quality
                    || settings_.dof_quality || settings_.motion_blur_quality)
                    settings_.hdr_enabled = true;
                try
                {
                    apply_player_settings(services);
                    if (name == "vsync")
                        settings_.vsync = apply_window_vsync(services.window(), settings_.vsync);
                    settings_message_.clear();
                } catch (const std::exception& error)
                {
                    settings_.hdr_enabled = services.renderer().config().hdr_enabled;
                    settings_.bloom_enabled = services.renderer().config().bloom_enabled;
                    settings_.ssao_enabled = services.renderer().config().ssao_enabled;
                    settings_.ssr_enabled = services.renderer().config().ssr_enabled;
                    settings_.volumetrics_enabled = services.renderer().config().volumetrics_enabled;
                    settings_.ssgi_quality = services.renderer().config().ssgi_quality;
                    settings_.reflection_quality = services.renderer().config().reflection_quality;
                    settings_.dof_quality = services.renderer().config().dof_quality;
                    settings_.motion_blur_quality = services.renderer().config().motion_blur_quality;
                    settings_.taa_enabled = services.renderer().config().taa_enabled;
                    settings_.render_scale = services.renderer().config().render_scale;
                    settings_.dynamic_resolution_enabled = services.renderer().config().dynamic_resolution_enabled;
                    settings_message_ = error.what();
                }
                if (settings_ != previous)
                    settings_dirty_ = settings_ != settings_baseline_;
            } else if (name == "check-update" && !update_check_.valid() && can_update_game())
            {
                update_release_.reset();
                update_message_.clear();
                update_check_ = std::async(std::launch::async, check_game_update);
            } else if (name == "install-update" && update_release_ && update_release_->available)
            {
                try
                {
                    if (settings_dirty_)
                    {
                        persist_player_settings();
                    }
                    install_game_update(update_release_->version);
                    services.request_quit();
                } catch (const std::exception& error)
                {
                    update_message_ = error.what();
                }
            } else if (name == "quit")
            {
                if (settings_dirty_)
                {
                    try
                    {
                        persist_player_settings();
                    } catch (const std::exception& error)
                    {
                        settings_message_ = error.what();
                        show_settings_ = true;
                    }
                }
                if (!settings_dirty_
                    && (screen_ == Screen::MainMenu || (screen_ == Screen::Complete && !pending_completion_save_)
                        || save_progress()))
                    services.request_quit();
            }
            if (screen_ != source_screen)
                break;
        }
        if (update_check_.valid() && update_check_.wait_for(std::chrono::seconds{0}) == std::future_status::ready)
        {
            menu_bindings_dirty_ = true;
            try
            {
                update_release_ = update_check_.get();
                update_message_ = update_release_->available ? "Доступна версия " + update_release_->version
                                                             : "Доступных обновлений нет.";
            } catch (const std::exception& error)
            {
                update_message_ = error.what();
            }
        }
    }
    auto DemoGame::practice_clock_text() const -> std::string
    {
        const auto tenths = [](float seconds) {
            const auto time = std::llround(static_cast<double>(seconds) * 10);
            return std::format("{}:{:02},{}", time / 600, time / 10 % 60, time % 10);
        };
        auto clock = "Попытка " + tenths(played_seconds_);
        if (const auto best = practice_bests_.find(new_game_level_); best != practice_bests_.end())
        {
            // A finish time is not a split: show time remaining to beat it, not a fictional pace.
            const float remaining = best->second - played_seconds_;
            clock += remaining >= 0 ? "\nДо рекорда " + tenths(remaining) : "\nСверх рекорда +" + tenths(-remaining);
        }
        return clock;
    }

    auto DemoGame::mission_history_available() const noexcept -> bool
    {
        // The journal is readable as soon as the player enters a route, not
        // only after the first coarse mission step has been completed.
        return !show_settings_ && !editor_return_
               && ((screen_ == Screen::Paused && paused_screen_ == Screen::Playing) || screen_ == Screen::Complete);
    }

    void DemoGame::draw_pause_menu(RelayCore::EngineServices& services)
    {
        if (!menu_bindings_dirty_)
            return;
        menu_bindings_dirty_ = false;
        auto& ui = services.renderer().player_ui();
        const bool main = screen_ == Screen::MainMenu, complete = screen_ == Screen::Complete;
        const auto& level = main ? new_game_level_ : runtime_.level_path();
        const bool pressure = level.ends_with("pressure_transfer.toml"), cooling = level.ends_with("cooling_loop.toml"),
                   bench = level.ends_with("bench_relay.toml"), occult = level.ends_with("occult_lab_b17.toml"),
                   containment = level.ends_with("containment_loop.toml"),
                   countercurrent = level.ends_with("countercurrent.toml");
        ui.set_text("version", RELAYCORE_GAME_VERSION);
        const bool standalone_puzzle = main && practice_only_route_selected();
        const bool gallery = main && level == "levels/sluice_gallery.toml";
        const bool shaft = main && level == "levels/service_shaft.toml";
        const bool paused_game = screen_ == Screen::Paused && paused_screen_ == Screen::Playing && !editor_return_;
        const bool paused_practice = paused_game && !progress_enabled_;
        const auto pause_title = paused_game ? level_label(level) : std::string_view{};
        ui.set_text(
            "menu-title",
            development_sandbox_                     ? "ИСПЫТАТЕЛЬНЫЙ ПОЛИГОН"
            : !pause_title.empty()                   ? std::string{pause_title}
            : main && show_routes_ && !level.empty() ? std::string{level_label(level)}
                                                     : "Кампания"
        );
        ui.set_visible("main-actions", main);
        ui.set_visible("pause-actions", !main && !complete);
        ui.set_visible("practice-restart", practice_restart_available());
        ui.set_visible("practice-restart-prompt", practice_restart_available() && confirm_practice_restart_);
        const auto pause_mission = paused_game && !show_settings_ ? runtime_.mission_status() : MissionStatus{};
        ui.set_visible("pause-objective", pause_mission.active);
        if (pause_mission.active)
        {
            const auto prefix =
                pause_mission.completed
                    ? "Выполнено: "
                    : std::format("Задача {}/{}: ", pause_mission.current_step, pause_mission.total_steps);
            ui.set_text("pause-objective-title", prefix + pause_mission.title);
            ui.set_text("pause-objective-detail", pause_mission.detail);
        }
        const bool has_history = mission_history_available();
        ui.set_visible("mission-history-button", has_history);
        ui.set_visible("mission-history-list", has_history && show_mission_history_);
        if (has_history)
        {
            const auto steps = runtime_.completed_mission_steps();
            const auto total = complete ? runtime_.mission_status().total_steps : pause_mission.total_steps;
            ui.set_text(
                "mission-history-button",
                std::format(
                    "{} · {}/{}",
                    show_mission_history_ ? "Скрыть журнал" : "Журнал",
                    steps.size(),
                    total
                )
            );
            if (show_mission_history_)
            {
                std::string entries;
                if (!steps.empty())
                {
                    entries = "ВЫПОЛНЕННЫЕ ЗАДАЧИ";
                    for (std::size_t i = 0; i < steps.size(); ++i)
                        entries += std::format("\n{}. {}", i + 1, steps[i].title);
                }
                // The active chapter and visited snapshots hold only discovered
                // instructions. A practice route has its own in-memory history.
                std::vector<std::string_view> seen_ids;
                const auto append = [&](std::string_view chapter, std::span<const InstructionEntry> instructions) {
                    bool heading = false;
                    for (const auto& instruction : instructions)
                    {
                        if (std::ranges::find(seen_ids, std::string_view{instruction.id}) != seen_ids.end())
                            continue;
                        seen_ids.emplace_back(instruction.id);
                        if (!heading)
                        {
                            if (!entries.empty()) entries += "\n\n";
                            entries += "ПОДСКАЗКИ · " + std::string{level_label(chapter)};
                            heading = true;
                        }
                        entries += "\n";
                        if (!instruction.label.empty()) entries += instruction.label + ": ";
                        entries += instruction.text;
                    }
                };
                append(runtime_.level_path(), runtime_.instruction_journal());
                for (auto previous = visited_levels_.rbegin(); previous != visited_levels_.rend(); ++previous)
                    append(previous->world.level_path, previous->instructions);
                if (entries.empty())
                    entries = "Пока нет записей. Здесь появятся инструкции, которые вы уже получили.";
                ui.set_text("mission-history-list", entries);
            }
        }
        ui.set_visible("complete-actions", complete);
        ui.set_visible("description", !complete);
        ui.set_text(
            "description",
            paused_practice ? "Попытка на паузе: " + practice_time(played_seconds_) + ". Прогресс кампании не меняется."
            : !main         ? (editor_.active() ? "Редактор приостановлен" : "Игра приостановлена")
            : development_sandbox_
                ? "Движение, устройства, стрельбище и арена. F7 — сброс карты; F9/F10 — повтор встречи."
            : !show_routes_ || new_game_level_.empty()
                ? "Девять глав от восстановления питания до сдерживания Хранителя."
            : shaft ? "Заберите карту осмотра наверху и считайте её в нижней приёмной. Прогресс кампании не изменится."
            : gallery           ? "Пройдите отдельный маршрут через шлюзовую галерею. Прогресс кампании не изменится."
            : standalone_puzzle ? "Восстановите связь с диспетчерской и получите подтверждение. "
                                  "Отдельная головоломка без записи прогресса."
            : countercurrent    ? "Доберитесь до верхней двери."
            : level == "levels/power_restoration.toml" ? "Верните питание и откройте путь в сервисную мастерскую."
            : level == "levels/foundation_pump.toml"   ? "Подготовьте насосы и откройте путь в отстойник."
            : level == "levels/foundation_settling.toml"
                ? "Выберите чашу для перелива, осушите колодец и поднимите решётку."
            : pressure ? "Перепускной сектор. Два оружия, служебный зал и длинная галерея. Запустите перепуск и "
                         "откройте выход."
            : bench    ? "Ремонтный зал, два оружия и охрана среди рабочих столов. Включите реле и откройте выход."
            : cooling  ? "Утечка в охлаждающем секторе. Изолируйте аварийную линию, запустите оборудование и откройте "
                         "служебный выход."
            : occult   ? "Наблюдательный пост и резонансная лаборатория. Осмотрите оборудование и проверьте изолятор."
            : containment ? "Архивно-исследовательский корпус. Найдите кассету, восстановите захват, "
                            "заведите Хранителя в ловушку и запустите сдерживание."
                          : "Сервисная мастерская и насосная галерея. Найдите ключ и откройте путь через оба сектора."
        );
        ui.set_disabled("continue", !save_file_exists_);
        std::string save_summary;
        if (disk_save_)
        {
            const auto& save = *disk_save_;
            save_summary = "Сохранено: ";
            if (development_sandbox_)
                save_summary += "полигон";
            else
            {
                save_summary += save.world.mission.completed
                                    ? "задачи уровня выполнены"
                                    : "этап " + std::to_string(save.world.mission.current_step + 1);
                if (const auto saved_level = level_label(save.world.level_path); !saved_level.empty())
                    save_summary.append(" · ").append(saved_level);
            }
            const auto seconds = static_cast<int>(save.played_seconds);
            save_summary += std::format(" · {}:{:02}", seconds / 60, seconds % 60);
        }
        ui.set_text("save-summary", save_summary);
        ui.set_visible("continue", save_file_exists_ || development_sandbox_);
        ui.set_visible("campaign-start", !development_sandbox_);
        ui.set_visible("route-picker-toggle", !development_sandbox_);
        ui.set_text("route-picker-toggle", show_routes_ ? "Свернуть выбор уровня" : "Выбор уровня");
        ui.set_visible("route-picker", show_routes_ && !development_sandbox_);
        ui.set_visible(
            "new-game",
            development_sandbox_ || (show_routes_ && !standalone_puzzle && !new_game_level_.empty())
        );
        ui.set_visible("practice-route", main && show_routes_ && !development_sandbox_ && !new_game_level_.empty());
        if (!development_sandbox_)
        {
            ui.set_value("scenario", standalone_puzzle || countercurrent ? "" : new_game_level_);
            ui.set_value("standalone", standalone_puzzle ? new_game_level_ : "");
            ui.set_value("testing", countercurrent ? new_game_level_ : "");
        }
        ui.set_text("new-game", development_sandbox_ || countercurrent ? "Начать испытания" : "Начать с этой главы");
        ui.set_visible("confirmation", confirm_new_game_);
        ui.set_text(
            "confirmation-text",
            development_sandbox_ ? "Сбросить полигон? Предыдущее состояние испытаний будет заменено."
                                 : "Начать заново? Предыдущее сохранение будет заменено."
        );
        ui.set_visible("editor-button", services.renderer().developer_ui_available());
        ui.set_text("to-menu", paused_practice || editor_.active() ? "В главное меню" : "Сохранить и в меню");
        ui.set_visible("return-game", editor_return_.has_value());
        ui.set_visible(
            "return-editor",
            editor_return_ && !editor_.active() && services.renderer().developer_ui_available()
        );
        ui.set_visible("complete-editor", editor_return_.has_value() && services.renderer().developer_ui_available());
        const bool practice_result = practice_results_visible();
        ui.set_visible("practice-replay", practice_result);
        ui.set_visible("practice-best", practice_result);
        if (complete)
        {
            const auto mission = runtime_.mission_status();
            ui.set_text("complete-title", mission.title);
            ui.set_text("complete-detail", mission.detail);
            ui.set_text(
                "played-time",
                practice_result
                    ? "Время попытки: " + practice_time(played_seconds_)
                    : std::format("Время прохождения: {}:{:02}", int(played_seconds_) / 60, int(played_seconds_) % 60)
            );
            if (practice_result)
                ui.set_text(
                    "practice-best",
                    "Лучшее за этот запуск: " + practice_time(practice_bests_.at(new_game_level_))
                );
        }
        ui.set_text("progress-error", progress_message_);
        ui.set_visible("progress-error", !progress_message_.empty());
        ui.set_text("settings-navigation-error", settings_message_);
        ui.set_visible("settings-navigation-error", !show_settings_ && settings_dirty_ && !settings_message_.empty());
        ui.set_text("settings-button", show_settings_ ? "Скрыть настройки" : "Настройки");
        ui.set_visible("settings", show_settings_);
        ui.set_text("volume-label", std::format("{:.0f} %", settings_.volume * 100));
        ui.set_text("sensitivity-label", std::format("{:.1f}", settings_.sensitivity * 1000));
        ui.set_text("fov-label", std::format("{:.0f}°", settings_.fov));
        ui.set_text("camera-motion-label", std::format("{:.0f} %", settings_.camera_motion * 100));
        ui.set_value("volume", std::to_string(settings_.volume));
        ui.set_value("sensitivity", std::to_string(settings_.sensitivity * 1000));
        ui.set_value("invert-mouse-y", settings_.invert_mouse_y ? "1" : "0");
        ui.set_value("fov", std::to_string(settings_.fov));
        ui.set_value("camera-motion", std::to_string(settings_.camera_motion));
        ui.set_value("vsync", settings_.vsync ? "1" : "0");
        ui.set_value("graphics-preset", std::to_string(static_cast<int>(graphics_preset(settings_))));
        ui.set_value("hdr", settings_.hdr_enabled ? "1" : "0");
        ui.set_value("bloom", settings_.bloom_enabled ? "1" : "0");
        ui.set_value("ssao", settings_.ssao_enabled ? "1" : "0");
        ui.set_value("ssr", settings_.ssr_enabled ? "1" : "0");
        ui.set_value("volumetrics", settings_.volumetrics_enabled ? "1" : "0");
        ui.set_value("ssgi-quality", std::to_string(settings_.ssgi_quality));
        ui.set_value("reflection-quality", std::to_string(settings_.reflection_quality));
        ui.set_value("dof-quality", std::to_string(settings_.dof_quality));
        ui.set_value("motion-blur-quality", std::to_string(settings_.motion_blur_quality));
        ui.set_value("taa", settings_.taa_enabled ? "1" : "0");
        ui.set_value("dynamic-resolution", settings_.dynamic_resolution_enabled ? "1" : "0");
        ui.set_value("render-scale", std::to_string(settings_.render_scale));
        ui.set_text(
            "render-scale-label",
            std::to_string(static_cast<int>(std::lround(settings_.render_scale * 100))) + "%"
        );
        ui.set_disabled("revert-settings", !settings_dirty_);
        ui.set_text("settings-message", settings_message_);
        ui.set_visible("controls", !complete);
        ui.set_visible("update-notice", main && update_notification_);
        ui.set_text("update-notice-text", std::string{"Игра обновлена до версии "} + RELAYCORE_GAME_VERSION);
        ui.set_visible("update-section", main && !development_sandbox_);
        ui.set_disabled("check-update", update_check_.valid() || !can_update_game());
        ui.set_text("check-update", update_check_.valid() ? "Проверяем обновления…" : "Проверить обновления");
        ui.set_text(
            "update-message",
            !can_update_game() && update_message_.empty() ? "Обновления доступны в упакованной сборке."
                                                          : update_message_
        );
        ui.set_visible("update-available", update_release_ && update_release_->available);
        if (update_release_)
        {
            ui.set_text(
                "update-size",
                "Загрузка: " + std::to_string(double(update_release_->bytes) / 1048576.0) + " МБ"
            );
            ui.set_text("update-notes", update_release_->notes);
        }
    }
} // namespace RelayGame
