#pragma once

#include "relaycore/app/app_delegate.h"
#include "relaycore/render/render_diagnostics.h"
#include "relaygame/demo_game_runtime_ops.h"
#include "relaygame/game_updates.h"
#include "relaygame/game_world_runtime.h"
#include "relaygame/gameplay_input_ownership.h"
#include "relaygame/level_editor.h"
#include "relaygame/player_settings.h"
#include "relaygame/runtime_model.h"
#include "relaygame/world_scene_renderer.h"

#include <future>
#include <map>
#include <memory>
#include <optional>

namespace RelayGame
{
    class DemoGame final : public RelayCore::AppDelegate {
    public:
        explicit DemoGame(std::filesystem::path user_data_directory = {}, bool development_sandbox = false) :
            user_data_directory_(std::move(user_data_directory)), development_sandbox_(development_sandbox)
        {}
        void on_startup(RelayCore::EngineServices& services) override;

        void on_event(const SDL_Event& event, RelayCore::EngineServices& services) override;

        void on_update(const RelayCore::FrameInfo& frame, RelayCore::EngineServices& services) override;

        void on_render(const RelayCore::FrameInfo& frame, RelayCore::EngineServices& services) override;

        void on_shutdown(RelayCore::EngineServices& services) noexcept override;

        [[nodiscard]] auto frame_rate_limit() const noexcept -> unsigned override
        {
            return screen_ == Screen::Paused ? 60U : 0U;
        }

        [[nodiscard]] auto has_custom_ui() const noexcept -> bool override
        {
            return editor_.active() || screen_ != Screen::Playing;
        }
        void on_ui(RelayCore::EngineServices& services) override;

        void begin_episode(bool continuing, RelayCore::EngineServices& services);
        void return_to_menu(RelayCore::EngineServices& services);
        void enter_editor(RelayCore::EngineServices& services);
        void begin_editor_preview(RelayCore::EngineServices& services);
        void return_from_editor(RelayCore::EngineServices& services);
        void transition_to(LevelExit exit, RelayCore::EngineServices& services);

    private:
        enum class Screen {
            MainMenu,
            Playing,
            Editor,
            Paused,
            Finale,
            Complete
        };
        void change_screen(Screen screen, RelayCore::EngineServices& services);
        void install_level_session(
            detail::PreparedLevelSession&& prepared,
            RelayCore::EngineServices& services,
            bool allow_capture = true
        );
        struct EditorReturnState {
            detail::PreparedLevelSession session;
            float played_seconds = 0;
            float scene_time = 0;
            bool flashlight = false;
            bool progress_enabled = false;
            Screen return_screen = Screen::Playing;
            std::vector<SavedGame> visited_levels;
        };
        std::optional<EditorReturnState> editor_return_;
        glm::vec3 editor_camera_position_{};
        glm::vec2 editor_camera_angles_{};
        Screen paused_screen_ = Screen::Playing;
        void update_frame_context(RelayCore::EngineServices& services);
        void log_effective_settings(RelayCore::EngineServices& services);
        std::optional<PlayerSettings> logged_settings_;
        int logged_width_ = 0, logged_height_ = 0;
        RelayCore::render::ColorPipelineMode logged_pipeline_{};
        std::string_view logged_presentation_mode_;
        bool campaign_completion_logged_ = false;
        enum class EpisodeRequest {
            Default,
            Continue,
            New,
            ConfirmedNew,
            PracticeRoute
        };
        void request_episode(EpisodeRequest request, RelayCore::EngineServices& services);
        void initialize_progress();
        void refresh_progress();
        auto save_progress(bool completing = false) noexcept -> bool;
        void schedule_progress_retry(std::string message);
        void begin_finale(RelayCore::EngineServices& services, bool restored = false);
        void update_finale(float dt, RelayCore::EngineServices& services);
        void draw_finale(RelayCore::EngineServices& services);
        std::filesystem::path user_data_directory_;
        std::filesystem::path progress_path_;
        std::optional<SavedGame> disk_save_;
        std::optional<SavedGame> pending_completion_save_;
        std::string progress_message_;
        Screen screen_ = Screen::MainMenu;
        bool progress_enabled_ = false;
        // The route picker is immutable outside the main menu, including across chapter transitions.
        bool practice_attempt_ = false;
        bool confirm_practice_restart_ = false;
        std::map<std::string, float> practice_bests_;
        [[nodiscard]] auto practice_results_visible() const noexcept -> bool
        {
            return screen_ == Screen::Complete && practice_attempt_ && !editor_return_;
        }
        [[nodiscard]] auto practice_restart_available() const noexcept -> bool
        {
            return screen_ == Screen::Paused && paused_screen_ == Screen::Playing && practice_attempt_
                   && !editor_return_ && !show_settings_;
        }
        [[nodiscard]] auto practice_clock_text() const -> std::string;
        bool menu_bindings_dirty_ = true;
        bool show_settings_ = false;
        bool show_routes_ = false;
        bool show_mission_history_ = false;
        [[nodiscard]] auto mission_history_available() const noexcept -> bool;
        bool confirm_new_game_ = false;
        bool save_file_exists_ = false;
        GameplayWindowFocus window_focus_;
        float played_seconds_ = 0;
        static constexpr float autosave_interval_seconds = 25;
        float autosave_elapsed_ = 0;
        std::uint32_t saved_step_ = 0;
        float finale_time_ = 0;
        glm::vec3 finale_start_position_{};
        glm::vec2 finale_start_angles_{};
        void initialize_player_settings(RelayCore::EngineServices& services);
        void persist_player_settings();
        void apply_player_settings(RelayCore::EngineServices& services);
        void set_pause(bool paused, RelayCore::EngineServices& services);
        void draw_pause_menu(RelayCore::EngineServices& services);
        void apply_ui_actions(RelayCore::EngineServices& services);
        PlayerSettings settings_{};
        PlayerSettings settings_baseline_{};
        RelayCore::render::ColorPipelineMode sdr_color_pipeline_ = RelayCore::render::ColorPipelineMode::legacy_gamma;
        std::filesystem::path settings_path_;
        std::string settings_message_;
        bool settings_dirty_ = false;
        std::future<UpdateRelease> update_check_;
        std::optional<UpdateRelease> update_release_;
        std::string update_message_;
        bool update_notification_ = false;
        bool flashlight_on_ = false;
        float scene_time_ = 0.0F;
        void start_level_session(RelayCore::EngineServices& services);

        void reload_live_content(RelayCore::EngineServices& services);

        auto handle_debug_iteration_tools(RelayCore::EngineServices& services) -> bool;

        void publish_iteration_diagnostics(RelayCore::EngineServices& services);

        RelayGame::GameWorldRuntime runtime_{};
        RelayGame::WorldSceneRenderer world_scene_{};
        LevelEditor editor_{};
        std::vector<SavedGame> visited_levels_;
        std::string new_game_level_;
        [[nodiscard]] auto practice_only_route_selected() const noexcept -> bool
        {
            return new_game_level_ == "levels/signal_exchange.toml" || new_game_level_ == "levels/sluice_gallery.toml"
                   || new_game_level_ == "levels/service_shaft.toml";
        }
        bool development_sandbox_ = false;
        RelayCore::render::IterationDiagnostics iteration_diagnostics_{};
        std::optional<EncounterSnapshot> saved_runtime_snapshot_{};
    };

    [[nodiscard]] auto make_demo_game() -> std::unique_ptr<RelayCore::AppDelegate>;
} // namespace RelayGame
