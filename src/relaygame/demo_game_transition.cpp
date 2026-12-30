#include "relaycore/audio/audio_system.h"
#include "relaycore/core/log.h"
#include "relaycore/core/profiling.h"
#include "relaycore/render/renderer.h"
#include "relaygame/demo_game.h"
#include "relaygame/level_transition_diagnostics.h"

#include <algorithm>
#include <string>

namespace RelayGame
{
    void DemoGame::transition_to(LevelExit exit, RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_ZONE_N("DemoGame::transition_to");
        if (screen_ != Screen::Playing || !runtime_.player_combat_state().alive)
            return;
        detail::LevelTransitionDiagnostics transition{
            services,
            runtime_,
            exit.requires_completion ? "completion_exit" : "level_exit",
            exit.destination.string(),
            exit.entry
        };
        const std::string source_level_path = runtime_.level_path();
        std::vector<SavedGame> history;
        SavedGame arrival;
        const auto completion_cue = runtime_.take_pending_mission_completion_cue();
        const auto play_completion_cue = [&] {
            if (completion_cue.empty())
                return;
            try
            {
                services.audio_system().play_one_shot(completion_cue);
            } catch (const std::exception& error)
            {
                RelayCore::log::warn("[audio] Mission completion cue could not be played: {}", error.what());
            }
        };
        try
        {
            auto previous = runtime_.capture_saved_game(played_seconds_, flashlight_on_);
            const auto destination_path = exit.destination.lexically_normal();
            const auto source_path = std::filesystem::path(previous.world.level_path).lexically_normal();
            history = visited_levels_;
            const auto stored = std::ranges::find_if(history, [&](const auto& save) {
                return std::filesystem::path(save.world.level_path).lexically_normal() == destination_path;
            });
            const auto* returning = source_path == destination_path ? &previous
                                    : stored != history.end()       ? &*stored
                                                                    : nullptr;
            // Runtime identities include the authored source path used at the previous visit.
            const auto map = returning ? std::filesystem::path(returning->world.level_path) : exit.destination;
            auto level = LevelSessionBuilder{services.config().gameplay}.build_at_entry(map, exit.entry);
            auto prepared = detail::prepare_level_session(
                services.config(),
                std::move(level),
                services.renderer().authoring_config(),
                services.renderer().color_pipeline_mode(),
                services.renderer().static_models()
            );
            arrival = prepared.runtime.capture_saved_game(played_seconds_, flashlight_on_);
            if (returning)
            {
                const auto entry_position = arrival.player;
                prepared.runtime.restore_saved_game(*returning);
                arrival = prepared.runtime.capture_saved_game(played_seconds_, flashlight_on_);
                arrival.player = entry_position;
            }
            arrival.world.inventory_item_ids = previous.world.inventory_item_ids;
            arrival.world.selected_weapon = previous.world.selected_weapon;
            arrival.world.player_combat = previous.world.player_combat;
            arrival.world.player_combat.weapon_cooldown_remaining_seconds = 0;
            arrival.world.player_combat.hurt_flash_remaining_seconds = 0;
            prepared.runtime.restore_saved_game(arrival);
            for (const auto& door : prepared.runtime.doors())
                if (RelayCore::gameplay::is_door_blocking(door)
                    && RelayCore::physics::overlaps(
                        RelayCore::physics::make_player_aabb(arrival.player.position, .3F, 1.8F),
                        RelayCore::gameplay::current_door_bounds(door),
                        .001F
                    ))
                    throw std::runtime_error("Destination entry is blocked by door: " + door.name);
            std::erase_if(history, [&](const auto& save) {
                const auto path = std::filesystem::path(save.world.level_path).lexically_normal();
                return path == destination_path || path == source_path;
            });
            if (source_path != destination_path)
                history.push_back(std::move(previous));
            arrival.visited_levels = history;
            prepared.runtime.inherit_mouse_capture_request(runtime_);
            const bool allow_capture = window_focus_.active() && runtime_.allows_gameplay_mouse_capture();
            prepared.fade_outgoing_ambient = true;
            install_level_session(std::move(prepared), services, allow_capture);
            transition.succeeded();
        } catch (const std::exception& error)
        {
            play_completion_cue();
            runtime_.defer_level_exit_until_left(exit);
            progress_message_.clear();
            set_pause(true, services);
            const auto save_error = std::move(progress_message_);
            progress_message_ = "Переход из '" + source_level_path + "' в '" + exit.destination.string() + "', вход '"
                                + exit.entry + "' не выполнен: " + error.what();
            if (!save_error.empty())
                progress_message_ += "\n" + save_error;
            transition.failed(error.what());
            RelayCore::log::error("[gameplay] {}", progress_message_);
            return;
        }

        play_completion_cue();

        visited_levels_ = std::move(history);
        saved_step_ = runtime_.mission_status().current_step;
        autosave_elapsed_ = 0;
        progress_message_.clear();
        if (progress_enabled_ && !editor_return_)
        {
            try
            {
                write_saved_game(progress_path_, arrival);
                disk_save_ = std::move(arrival);
                save_file_exists_ = true;
            } catch (const std::exception& error)
            {
                schedule_progress_retry(std::string{"Уровень загружен, но прогресс не сохранён: "} + error.what());
            }
        }
        try
        {
            runtime_.publish_diagnostics(services.renderer());
        } catch (const std::exception& error)
        {
            RelayCore::log::error("[gameplay] Level loaded, but diagnostics publication failed: {}", error.what());
        }
    }
} // namespace RelayGame
