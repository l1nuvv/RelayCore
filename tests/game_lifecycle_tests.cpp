#include "relaycore/app/engine_services.h"
#include "relaycore/app/run_application.h"
#include "relaycore/audio/audio_system.h"
#include "relaycore/core/log.h"
#include "relaycore/core/paths.h"
#include "relaycore/debug/inspector_source_reference.h"
#include "relaycore/platform/window.h"
#include "relaycore/render/renderer.h"
#include "relaygame/demo_game.h"
#include "relaygame/demo_game_debug_commands_internal.h"
#include "relaygame/fixed_simulation_loop.h"
#include "relaygame/player_controller_config.h"
#include "relaygame/usable_interaction.h"

#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <imgui_internal.h>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#endif

#include "native_collision_fixture.h"
#include "scoped_temp_directory.h"

namespace
{
    auto read_rgb(RelayCore::Renderer& renderer) -> std::vector<unsigned char>
    {
        const auto image = renderer.capture_frame();
        std::vector<unsigned char> rgb(size_t(image.width) * image.height * 3);
        for (size_t i = 0; i < rgb.size() / 3; ++i)
            std::copy_n(image.pixels.data() + i * 4, 3, rgb.data() + i * 3);
        return rgb;
    }

    void require(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void test_intake_shadowgraph(RelayCore::EngineServices& services)
    {
        auto config = services.config();
        config.gameplay.level_path = "levels/foundation_intake.toml";
        auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
        session.spawn_position = {-5.75F, .02F, -11.42F};
        session.spawn_view_angles = glm::vec2{-1.570796F, 0};
        RelayGame::GameWorldRuntime runtime;
        runtime.load_level_session(config, std::move(session));
        runtime.prepare_level_session_activation(services);
        runtime.activate_level_session(services);
        runtime.set_paused(false, services);
        const auto part = std::ranges::find(
            runtime.environment(),
            RelayGame::ProjectionFixture::Shadowgraph,
            &RelayGame::EnvironmentEffect::projection_fixture
        );
        require(part != runtime.environment().end(), "Missing intake workpiece");
        const auto send = [&](const SDL_Event& event) {
            runtime.on_event(event, services);
            runtime.update({.delta_seconds = 1.0 / 60}, services);
        };
        SDL_Event use{};
        use.type = SDL_EVENT_KEY_DOWN;
        use.key.scancode = SDL_SCANCODE_E;
        SDL_Event check{};
        check.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        check.button.button = SDL_BUTTON_LEFT;
        send(use);
        require(part->shadowgraph_gripped, "Cannot grip the visible plate from the aisle");
        send(check);
        require(part->shadowgraph_gripped, "Rejected alignment dropped the plate");
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.xrel = -193;
        motion.motion.yrel = -105;
        send(motion);
        using namespace RelayGame::Shadowgraph;
        require(fit(part->shadowgraph, part->shadowgraph_pose) >= acceptance, "Mouse did not align both axes");
        send(check);
        const auto& controls = runtime.usables();
        const auto control =
            std::ranges::find(controls, "intake_front_turn", &RelayCore::gameplay::RuntimeUsable::name);
        require(
            control != controls.end() && control->consumed && !part->shadowgraph_gripped,
            "Calibration not accepted"
        );
    }

    void test_swap_input(RelayCore::EngineServices& services, bool block_return)
    {
        RelayGame::LevelSession session;
        session.level_path = "countercurrent.toml";
        session.spawn_position = {};
        session.spawn_view_angles = glm::vec2{0, -.18F};
        session.world_colliders.push_back({.bounds = {{-2, -1, -2}, {15, 0, 2}}});
        for (int i = 1; i <= 2; ++i)
            session.enemies.push_back({
                .state = {.entity_index = i, .position = {6.F * i, 0, 0}},
                .detection_range = 0,
                .move_speed = block_return ? 1.6F : 1.F,
            });

        RelayGame::GameWorldRuntime runtime;
        auto config = services.config();
        config.gameplay.controls.primary_attack = "Mouse2";
        runtime.load_level_session(config, std::move(session));
        const bool capture = services.window().relative_mouse_mode();
        services.window().set_relative_mouse_mode(true);
        const RelayCore::FrameInfo frame{.delta_seconds = 1.0 / 60};
        for (int tick = 0; tick < 12; ++tick)
        {
            runtime.update({.delta_seconds = 1.0 / 120}, services);
            require(runtime.query_swap().available(), "Stationary swap target lost floor support");
        }
        SDL_Event button{};
        button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        button.button.button = SDL_BUTTON_RIGHT;
        runtime.on_event(button, services);
        runtime.update({}, services);
        runtime.update(frame, services);
        require(runtime.debug_player_position().x == 6, "Swap press lost before fixed step");
        require(runtime.player_combat_state().weapon_cooldown_remaining_seconds == 0, "Swap fired the weapon");
        require(runtime.query_swap().available(), "Second target must remain under the crosshair");
        using RelayCore::render::RelayState;
        require(runtime.build_hud_presentation().relay == RelayState::Charging, "Missing recharge");
        require(runtime.relay_exchange().active(), "Successful exchange missing presentation");
        require(!runtime.relay_exchange().sound_pending, "Successful exchange sound not consumed");
        const auto exchange_age = runtime.relay_exchange().age;
        const auto tracking = runtime.discharge();
        require(
            tracking.phase == RelayGame::Discharge::Phase::Tracking && tracking.center.x == 6,
            "Discharge did not follow the early swap"
        );
        runtime.set_paused(true, services);
        require(runtime.build_hud_presentation().relay == RelayState::Hidden, "Relay visible on pause");
        for (int i = 0; i < 250; ++i)
            runtime.update(frame, services);
        require(runtime.discharge().age == tracking.age, "Pause advanced the discharge");
        require(runtime.relay_exchange().age == exchange_age, "Pause advanced the relay presentation");
        runtime.set_paused(false, services);
        require(!runtime.try_swap({2}), "Pause restored relay charge");
        button.type = SDL_EVENT_MOUSE_BUTTON_UP;
        runtime.on_event(button, services);
        button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        runtime.on_event(button, services);
        for (int i = 0; i < 250; ++i)
            runtime.update({.delta_seconds = (i % 2 ? 3.0 : 1.0) / 120}, services);
        require(runtime.player_combat_state().health == 68, "Expected exactly one discharge after resume");
        require(runtime.debug_player_position().x == 6, "Held button repeated the swap");
        button.type = SDL_EVENT_MOUSE_BUTTON_UP;
        runtime.on_event(button, services);
        button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        runtime.on_event(button, services);
        runtime.update(frame, services);
        // The first enemy can reach the second landing volume during recharge.
        if (block_return)
        {
            require(runtime.debug_player_position().x == 6, "Swap ignored a returning enemy");
            require(runtime.query_swap().failure == RelayGame::SwapFailure::EnemyBlocked, "Expected occupied landing");
            require(runtime.build_hud_presentation().relay == RelayState::Blocked, "Missing denial");
            require(runtime.build_hud_presentation().relay_charge == 1, "Denial spent charge");
            require(!runtime.enemies()[1].displaced, "Rejected swap changed the second enemy");
            require(
                !runtime.relay_exchange().active() && !runtime.relay_exchange().sound_pending,
                "Rejected swap started success feedback"
            );
        } else
            require(runtime.debug_player_position().x == 12, "Fresh press failed after recharge");
        services.window().set_relative_mouse_mode(capture);
    }

    void test_short_jump_input(RelayCore::EngineServices& services)
    {
        SDL_ResetKeyboard();
        const RelayCore::physics::WorldCollider floor[]{
            {.bounds = {.mins = {-5.0F, -1.0F, -5.0F}, .maxs = {5.0F, 0.0F, 5.0F}}}
        };
        RelayGame::GroundedPlayerController player;
        player.set_static_collision_world(floor);
        const auto reset_player = [&] {
            player.restore_state({.grounded = true});
        };
        const auto key = [&](Uint32 type, SDL_Scancode scancode) {
            SDL_Event event{};
            event.type = type;
            event.key.scancode = scancode;
            player.on_event(event, services.window(), services);
        };
        const auto tap_jump = [&] {
            key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_SPACE);
            key(SDL_EVENT_KEY_UP, SDL_SCANCODE_SPACE);
        };
        constexpr double step = 1.0 / 120.0;
        RelayGame::FixedSimulationLoop simulation{step, 8};
        const auto advance = [&](double dt) {
            return simulation.advance({.delta_seconds = dt}, [&](const auto& frame) {
                player.update(frame);
            });
        };

        // SDL has delivered both edges when the next fixed simulation step reads the keyboard.
        reset_player();
        tap_jump();
        require(!SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_SPACE], "Jump regression requires a released key");
        require(advance(step / 4) == 0 && player.grounded(), "Jump ran without a simulation step");
        require(advance(step * .75) == 1, "Jump regression did not reach the simulation step");
        require(!player.grounded() && player.velocity().y > 0.0F, "Quick Space tap was lost before the fixed step");
        for (int i = 0; i < 180; ++i)
        {
            const bool rising = player.velocity().y > 0.0F;
            advance(step);
            require(rising || player.velocity().y <= 0.0F, "A single tap kept jumping after landing");
        }

        for (const bool focus_loss : {false, true})
        {
            reset_player();
            tap_jump();
            if (focus_loss)
            {
                SDL_Event event{};
                event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
                player.on_event(event, services.window(), services);
            } else
            {
                player.set_input_ownership({.keyboard_blocked = true});
                player.set_input_ownership({});
            }
            advance(step);
            require(player.velocity().y <= 0.0F, "Jump survived focus loss or keyboard capture");
        }

        reset_player();
        tap_jump();
        key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F3);
        advance(step);
        require(player.position().y == 0.0F, "An old jump tap moved the noclip camera");
        key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F3);
        advance(step);
        require(player.velocity().y <= 0.0F, "An old jump tap survived toggling noclip");
    }

    void test_locked_mission_panel_feedback(RelayCore::EngineServices& services)
    {
        const auto& config = services.config();
        auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build(
            RelayCore::core::asset_path("levels/foundation_pump.toml")
        );
        const auto panel = std::ranges::find(session.usables, "pump_button", &RelayCore::gameplay::RuntimeUsable::name);
        require(panel != session.usables.end() && !panel->locked_message.empty(), "Authored exit panel not found");
        const auto expected_detail = panel->locked_message;
        session.spawn_position = {-1.45F, session.spawn_position.y, 4.9F};
        const auto eye_height = RelayGame::build_player_controller_config(config).eye_height;
        const auto delta = panel->origin - session.spawn_position - glm::vec3{0, eye_height, 0};
        session.spawn_view_angles =
            glm::vec2{std::atan2(delta.z, delta.x), std::atan2(delta.y, std::hypot(delta.x, delta.z))};

        RelayGame::GameWorldRuntime runtime;
        runtime.load_level_session(config, std::move(session));
        const RelayCore::FrameInfo frame{.delta_seconds = 1.0 / 60.0};
        runtime.update(frame, services);
        const auto before = runtime.build_hud_presentation();
        require(
            !before.prompt.empty() && before.prompt_detail == expected_detail && before.event.empty(),
            "The locked exit panel should explain its prerequisite before use"
        );
        SDL_Event use{};
        use.type = SDL_EVENT_KEY_DOWN;
        use.key.scancode = SDL_SCANCODE_E;
        runtime.on_event(use, services);
        runtime.update(frame, services);
        const auto denied = runtime.build_hud_presentation();
        require(
            denied.event == expected_detail && denied.event_tone == RelayCore::render::HudEventTone::Warning
                && denied.event_strength > .001F && denied.prompt == before.prompt && !denied.interaction_ready,
            "The refused use must keep the warning and leave the panel locked"
        );
        require(
            !before.objective_title.empty() && denied.objective_title == before.objective_title
                && denied.objective_header == before.objective_header && runtime.mission_status().current_step == 1,
            "Refused use must leave the active pump objective unchanged"
        );
        require(denied.prompt_detail.empty(), "The HUD displayed the same locked-panel explanation twice");

        for (int i = 0; i < 90; ++i)
            runtime.update(frame, services);
        const auto expired = runtime.build_hud_presentation();
        require(
            expired.event.empty() && expired.prompt_detail == expected_detail,
            "The lock detail should return after the warning expires"
        );
    }

    void test_dead_inputs_do_not_fire_after_checkpoint(RelayCore::EngineServices& services)
    {
        const auto& config = services.config();
        auto session =
            RelayGame::LevelSessionBuilder{config.gameplay}.build(RelayCore::core::asset_path("levels/cooling_loop.toml"
            ));
        require(session.retry_spawns.size() == 1, "Cooling checkpoint fixture not found");
        const auto retry_position = session.retry_spawns.front().position;
        const auto isolator =
            std::ranges::find(session.usables, "cooling_isolator", &RelayCore::gameplay::RuntimeUsable::name);
        require(isolator != session.usables.end(), "Authored isolation control not found");
        session.spawn_position = {-5.3F, session.spawn_position.y, 18.5F};
        const auto eye_height = RelayGame::build_player_controller_config(config).eye_height;
        const auto delta = isolator->origin - session.spawn_position - glm::vec3{0, eye_height, 0};
        session.spawn_view_angles =
            glm::vec2{std::atan2(delta.z, delta.x), std::atan2(delta.y, std::hypot(delta.x, delta.z))};

        RelayGame::GameWorldRuntime runtime;
        runtime.load_level_session(config, std::move(session));
        const auto send_use = [&] {
            SDL_Event use{};
            use.type = SDL_EVENT_KEY_DOWN;
            use.key.scancode = SDL_SCANCODE_E;
            runtime.on_event(use, services);
        };
        const auto send_fire = [&] {
            SDL_Event fire{};
            fire.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            fire.button.button = SDL_BUTTON_LEFT;
            runtime.on_event(fire, services);
        };
        const RelayCore::FrameInfo tick{.delta_seconds = 1.0 / 120.0};
        send_use();
        runtime.update(tick, services);
        require(
            runtime.mission_status().current_step == 2,
            "The player must activate the cooling checkpoint through Use"
        );

        // Enter the turret's firing lane without altering threats or player health.
        runtime.debug_set_player_position({5.4F, retry_position.y, 17.0F});
        for (int i = 0; i < 3600 && runtime.player_combat_state().alive; ++i)
            runtime.update(tick, services);
        require(!runtime.player_combat_state().alive, "Cooling encounter did not kill the player");
        SDL_Event focus{};
        focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        runtime.on_event(focus, services);
        const bool previous_capture = services.window().relative_mouse_mode();
        services.window().set_relative_mouse_mode(true);
        require(services.window().relative_mouse_mode(), "The combat input test requires relative mouse mode");

        send_use();
        send_fire();
        runtime.update(tick, services);
        require(!runtime.player_combat_state().alive, "The test input must arrive during the death wait");

        for (int i = 0; i < 900 && !runtime.player_combat_state().alive; ++i)
            runtime.update(tick, services);
        require(
            runtime.player_combat_state().alive && runtime.debug_player_position() == retry_position
                && runtime.mission_status().current_step == 2,
            "Respawn must return to the authored checkpoint and retain the objective"
        );
        runtime.update(tick, services);
        runtime.publish_diagnostics(services.renderer());
        require(
            !services.renderer().player_diagnostics().fire_pressed
                && !services.renderer().interaction_diagnostics().use_pressed
                && runtime.player_combat_state().weapon_cooldown_remaining_seconds == 0,
            "Use or fire pressed while dead leaked into the first live tick"
        );

        send_use();
        send_fire();
        runtime.update(tick, services);
        runtime.publish_diagnostics(services.renderer());
        require(
            services.renderer().player_diagnostics().fire_pressed
                && services.renderer().interaction_diagnostics().use_pressed
                && runtime.player_combat_state().weapon_cooldown_remaining_seconds > 0,
            "Fresh use and fire after respawn must still work"
        );
        services.window().set_relative_mouse_mode(previous_capture);
    }

    auto read_file(const std::filesystem::path& path) -> std::string
    {
        std::ifstream input{path, std::ios::binary};
        require(input.is_open(), "Cannot read test evidence");
        return {std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
    }

    void capture_frame(RelayCore::Renderer& renderer, const char* filename)
    {
        auto pixels = read_rgb(renderer);
        SDL_Surface* surface = SDL_CreateSurfaceFrom(640, 480, SDL_PIXELFORMAT_RGB24, pixels.data(), 640 * 3);
        require(surface != nullptr, "Capture surface failed");
        const bool written = SDL_SaveBMP(surface, filename);
        SDL_DestroySurface(surface);
        require(written, "Capture save failed");
    }

    class DiagnosticsSmoke final : public RelayCore::AppDelegate {
    public:
        explicit DiagnosticsSmoke(std::filesystem::path player) : game_(std::move(player)) {}
        void on_startup(RelayCore::EngineServices& services) override
        {
            game_.on_startup(services);
            deadline_ = Clock::now() + std::chrono::milliseconds(250);
        }
        void on_event(const SDL_Event& event, RelayCore::EngineServices& services) override
        {
            game_.on_event(event, services);
        }
        void on_update(const RelayCore::FrameInfo& frame, RelayCore::EngineServices& services) override
        {
            game_.on_update(frame, services);
            if (Clock::now() < deadline_)
                return;
            SDL_Event escape{};
            escape.type = SDL_EVENT_KEY_DOWN;
            escape.key.scancode = SDL_SCANCODE_ESCAPE;
            switch (phase_++)
            {
                case 0:
                    game_.begin_episode(false, services);
                    break;
                case 1:
                    game_.transition_to(
                        {{}, RelayCore::core::asset_path("levels/missing-diagnostics.toml"), "arrival", false},
                        services
                    );
                    break;
                case 2:
                    game_.on_event(escape, services);
                    game_.transition_to(
                        {{}, RelayCore::core::asset_path("levels/foundation_pump.toml"), "arrival", false},
                        services
                    );
                    break;
                case 3:
                    require(SDL_SetWindowSize(services.window().handle(), 800, 600), "Smoke resize failed");
                    game_.return_to_menu(services);
                    break;
                default:
                    services.request_quit();
                    break;
            }
            deadline_ = Clock::now() + (phase_ == 1 ? std::chrono::milliseconds(1100) : std::chrono::milliseconds(250));
        }
        void on_render(const RelayCore::FrameInfo& frame, RelayCore::EngineServices& services) override
        {
            game_.on_render(frame, services);
        }
        void on_ui(RelayCore::EngineServices& services) override
        {
            game_.on_ui(services);
        }
        auto has_custom_ui() const noexcept -> bool override
        {
            return game_.has_custom_ui();
        }
        void on_shutdown(RelayCore::EngineServices& services) noexcept override
        {
            game_.on_shutdown(services);
        }

    private:
        using Clock = std::chrono::steady_clock;
        RelayGame::DemoGame game_;
        Clock::time_point deadline_{};
        int phase_ = 0;
    };

    auto test_diagnostics_smoke(char* executable) -> int
    {
        RelayCore::test::ScopedTempDirectory directory;
        const auto config_path = directory.path() / "engine.toml";
        std::ofstream(config_path) << "[window]\nwidth=640\nheight=480\nvsync=false\n"
                                      "[audio]\nenabled=false\n[game]\nlevel_path=\"levels/foundation_intake.toml\"\n";
        const auto player = directory.path() / "player";
        RelayGame::PlayerSettings settings;
        settings.vsync = true;
        RelayGame::save_player_settings(player / "player_settings.toml", settings);
        RelayCore::log::init({.logs_directory = (directory.path() / "logs").string(), .level = spdlog::level::info});
        const auto log_path = RelayCore::log::latest_log_path();
        std::string argument = "--config", path = config_path.string();
        char* arguments[]{executable, argument.data(), path.data()};
        const int result = RelayCore::run_application(std::make_unique<DiagnosticsSmoke>(player), 3, arguments);
        if (result != 0)
            return result;
        try
        {
            const auto log = read_file(log_path);
            for (const auto needle :
                 {"Session executable:",
                  "asset_root:",
                  "Session build: version=",
                  "Effective settings session:",
                  "vsync_requested=true",
                  "Effective settings changed: pixels=800x600",
                  "present_mode=fifo",
                  "Frame summary: mode=menu",
                  "Frame summary: mode=game",
                  "Frame summary: mode=pause",
                  "Frame summary: mode=loading",
                  "Level transition success:",
                  "Level transition failed:",
                  "DemoGame shutdown"})
                require(log.find(needle) != std::string::npos, needle);
            const auto loaded_config = log.find("[config] Loaded engine config:");
            require(
                loaded_config != std::string::npos
                    && log.find(
                           "Loaded engine config:",
                           loaded_config + std::string_view{"[config] Loaded engine config:"}.size()
                       ) == std::string::npos,
                "Startup config load was logged more than once"
            );
            for (const auto needle :
                 {"[renderer] Backend preparation begin: operation=initialize reason=startup",
                  "[renderer] Backend prepared:",
                  "[renderer] Presentation preparation begin: operation=recreate",
                  "reason=pixel_extent",
                  "[gameplay] Level transition",
                  "duration_ms="})
                require(log.find(needle) != std::string::npos, needle);
            require(
                log.find("Vulkan enabled device extension:") == std::string::npos,
                "Info log contains debug extension details"
            );
            require(
                log.find("Vulkan scene materials:") == std::string::npos,
                "Info log contains debug material details"
            );
            require(log.find("FPS:") == std::string::npos, "Legacy single-frame FPS stream remains");
            require(log.find("Campaign completed:") == std::string::npos, "Normal shutdown completed the campaign");
            std::size_t count = 0;
            for (const auto& entry : std::filesystem::directory_iterator(directory.path() / "logs"))
                if (entry.is_regular_file())
                    ++count;
            require(count == 1, "Smoke session created extra log files");
            std::cout << "diagnostics_smoke=passed (real application loop, menu/game/pause/loading, effective player "
                         "settings, one log)\n";
        } catch (const std::exception& error)
        {
            std::cerr << error.what() << '\n';
            return 1;
        }
        return 0;
    }

    auto test_hdr_settings() -> int
    {
        if (!SDL_Init(SDL_INIT_VIDEO))
            return 77;
        int result = 0;
        RelayCore::test::ScopedTempDirectory directory;
        RelayCore::log::init({.logs_directory = (directory.path() / "logs").string(), .enable_timestamped_log = false});
        try
        {
            auto config = RelayCore::core::load_default_engine_config();
            config.window.width = 800;
            config.window.height = 900;
            config.window.vsync = false;
            config.renderer.imgui.enabled = true;
            config.audio.enabled = false;
            config.gameplay.level_path = "levels/power_restoration.toml";
            RelayCore::Window window{config.window};
            SDL_HideWindow(window.handle());
            RelayCore::Renderer renderer{config.renderer};
            renderer.initialize(window);
            renderer.on_resize(800, 900);
            RelayCore::AudioSystem audio{config.audio};
            bool running = true;
            RelayCore::EngineServices services{config, window, renderer, audio, running};
            const auto player_path = directory.path() / "player";
            RelayGame::DemoGame game{player_path};
            const RelayCore::FrameInfo frame{.delta_seconds = 1.0 / 60.0};
            SDL_Event held_key{};
            held_key.type = SDL_EVENT_KEY_DOWN;
            held_key.key.scancode = SDL_SCANCODE_W;
            held_key.key.key = SDLK_W;
            held_key.key.windowID = SDL_GetWindowID(window.handle());
            renderer.process_event(held_key);
            renderer.begin_frame();
            require(renderer.begin_ui(frame, audio, true), "Developer input frame unavailable");
            require(ImGui::IsKeyDown(ImGuiKey_W), "Developer key press did not reach ImGui");
            renderer.end_ui();
            renderer.player_ui().set_screen(RelayCore::render::PlayerUiScreen::Menu);
            held_key.type = SDL_EVENT_KEY_UP;
            renderer.process_event(held_key);
            renderer.begin_frame();
            require(renderer.begin_ui(frame, audio, true), "Modal input frame unavailable");
            require(!ImGui::IsKeyDown(ImGuiKey_W), "RmlUi menu swallowed the developer key release");
            renderer.end_ui();
            renderer.player_ui().set_screen(RelayCore::render::PlayerUiScreen::Hidden);
            game.on_startup(services);
            const auto draw = [&] {
                renderer.begin_frame();
                game.on_render(frame, services);
                require(renderer.begin_ui(frame, audio, true), "HDR settings UI was unavailable");
                game.on_ui(services);
                renderer.end_ui();
                return renderer.capture_frame();
            };
            const auto activate_menu = [&](const char* label) {
                auto* context = Rml::GetContext("player");
                require(context != nullptr, "RmlUi player context was unavailable");
                const auto id = std::string_view{label} == "Настройки" ? "settings-button" : "save-settings";
                auto* control = context->GetDocument("menu")->GetElementById(id);
                require(control != nullptr, "RmlUi settings control was unavailable");
                control->DispatchEvent("click", {});
                game.on_update({}, services);
                (void) draw();
            };
            const auto choose_range = [&](const char* label) {
                auto* control = dynamic_cast<Rml::ElementFormControl*>(
                    Rml::GetContext("player")->GetDocument("menu")->GetElementById("hdr")
                );
                require(control != nullptr, "RmlUi HDR/SDR selector was unavailable");
                control->SetValue(std::string_view{label} == "HDR" ? "1" : "0");
                control->DispatchEvent("change", {});
                game.on_update({}, services);
                (void) draw();
            };
            const auto choose_preset = [&](const char* value) {
                auto* control = dynamic_cast<Rml::ElementFormControl*>(
                    Rml::GetContext("player")->GetDocument("menu")->GetElementById("graphics-preset")
                );
                require(control != nullptr, "RmlUi graphics preset selector was unavailable");
                control->SetValue(value);
                control->DispatchEvent("change", {});
                game.on_update({}, services);
                (void) draw();
            };
            const auto key = [&](SDL_Scancode code) {
                SDL_Event event{};
                event.type = SDL_EVENT_KEY_DOWN;
                event.key.scancode = code;
                game.on_event(event, services);
            };
            activate_menu("Настройки");
            const auto startup_volume = audio.config().master_volume;
            const auto set_volume = [&](float value) {
                auto* control = dynamic_cast<Rml::ElementFormControl*>(
                    Rml::GetContext("player")->GetDocument("menu")->GetElementById("volume")
                );
                require(control != nullptr, "RmlUi volume control was unavailable");
                control->SetValue(std::to_string(value));
                control->DispatchEvent("change", {});
                game.on_update({}, services);
                (void) draw();
                require(audio.config().master_volume == value, "Volume change did not apply live");
            };
            set_volume(startup_volume == .42F ? .66F : .42F);
            set_volume(startup_volume);
            key(SDL_SCANCODE_ESCAPE);
            game.on_shutdown(services);
            require(
                !std::filesystem::exists(player_path / "player_settings.toml"),
                "Undoing the volume change still wrote player settings"
            );
            game.on_startup(services);
            game.begin_episode(false, services);
            key(SDL_SCANCODE_ESCAPE);
            const auto scene_image = [&] {
                renderer.begin_frame();
                game.on_render(frame, services);
                return renderer.capture_frame();
            };
            const auto paused = scene_image();
            require(draw().pixels != paused.pixels, "Pause menu did not overlay the scene");
            renderer.begin_frame();
            require(renderer.begin_paused_scene(), "Pause did not retain the scene across UI composition");
            require(
                renderer.capture_frame().pixels == paused.pixels,
                "Pause cache changed pixels or included the menu"
            );
            renderer.reset_render_history();
            renderer.begin_frame();
            require(!renderer.begin_paused_scene(), "History reset retained a stale paused scene");
            const auto shadow_contrast = [&](const char* name) {
                auto shadowed = scene_image();
                auto unshadowed_config = renderer.config();
                unshadowed_config.shadow_enabled = false;
                renderer.commit_live_content_reload(
                    renderer.prepare_live_content_reload(unshadowed_config, renderer.authoring_config())
                );
                const auto unshadowed = scene_image();
                auto restored = unshadowed_config;
                restored.shadow_enabled = true;
                renderer.commit_live_content_reload(
                    renderer.prepare_live_content_reload(restored, renderer.authoring_config())
                );
                int pixels = 0, maximum = 0;
                long long total = 0;
                for (size_t i = 0; i < shadowed.pixels.size(); i += 4)
                {
                    int difference = 0;
                    for (int c = 0; c < 3; ++c)
                        difference = std::max(difference, int(unshadowed.pixels[i + c]) - int(shadowed.pixels[i + c]));
                    pixels += difference > 2;
                    maximum = std::max(maximum, difference);
                    total += difference;
                }
                auto* surface = SDL_CreateSurfaceFrom(
                    shadowed.width,
                    shadowed.height,
                    SDL_PIXELFORMAT_RGBA32,
                    shadowed.pixels.data(),
                    shadowed.width * 4
                );
                require(surface != nullptr, "Shadow comparison capture surface failed");
                const auto filename = std::string{"hdr-settings-shadow-"} + name + ".bmp";
                const bool captured = SDL_SaveBMP(surface, filename.c_str());
                SDL_DestroySurface(surface);
                require(captured, "Shadow comparison capture failed");
                std::cout << name << " shadows: pixels=" << pixels << "; max=" << maximum << "; total=" << total
                          << '\n';
                require(pixels > 100 && maximum > 10, "Shadow comparison did not render a shadowed scene");
                return total;
            };

            (void) draw();
            (void) shadow_contrast("SDR");
            const auto original_sdr = scene_image();
            RelayCore::log::flush();
            const auto initial_settings_log = read_file(RelayCore::log::latest_log_path());
            require(
                initial_settings_log.find("Session build: version=") != std::string::npos
                    && initial_settings_log.find("Effective settings session: pixels=800x900") != std::string::npos
                    && initial_settings_log.find("validation=") != std::string::npos,
                "Session header lacks build or effective graphics context"
            );
            activate_menu("Настройки");
            const auto before = draw();
            const auto camera = renderer.camera().position();
            const auto tone_shader = RelayCore::core::asset_path("shaders/vulkan/tone_mapping.frag.spv");
            auto backup = tone_shader;
            backup += ".settings-test";
            std::filesystem::rename(tone_shader, backup);
            const auto compute_shader = RelayCore::core::asset_path("shaders/vulkan/tone_mapping.comp.spv");
            auto compute_backup = compute_shader;
            compute_backup += ".settings-test";
            bool compute_moved = false;
            try
            {
                std::filesystem::rename(compute_shader, compute_backup);
                compute_moved = true;
                const auto settings_log_before_failure = read_file(RelayCore::log::latest_log_path());
                choose_range("HDR");
                choose_preset("3");
                const auto settings_log_after_failure = read_file(RelayCore::log::latest_log_path());
                require(
                    settings_log_after_failure.find("Effective settings changed:", settings_log_before_failure.size())
                        == std::string::npos,
                    "Failed graphics reconfiguration was logged as applied settings"
                );
                require(
                    !renderer.config().hdr_enabled && !config.renderer.hdr_enabled,
                    "Failed HDR switch changed the active configuration"
                );
                require(
                    renderer.color_pipeline_mode() == RelayCore::render::ColorPipelineMode::legacy_gamma,
                    "Failed HDR switch changed the color pipeline"
                );
                require(
                    !renderer.config().bloom_enabled && !renderer.config().taa_enabled
                        && renderer.config().ssgi_quality == 0 && renderer.config().reflection_quality == 0,
                    "Failed High preset changed the active effects"
                );
            } catch (...)
            {
                if (compute_moved)
                    std::filesystem::rename(compute_backup, compute_shader);
                std::filesystem::rename(backup, tone_shader);
                throw;
            }
            std::filesystem::rename(backup, tone_shader);
            std::filesystem::rename(compute_backup, compute_shader);
            choose_range("HDR");
            require(
                renderer.config().hdr_enabled && config.renderer.hdr_enabled,
                "Settings did not enable HDR without CLI arguments"
            );
            require(
                renderer.color_pipeline_mode() == RelayCore::render::ColorPipelineMode::hardware_srgb,
                "HDR settings did not select the linear color pipeline"
            );
            require(renderer.camera().position() == camera, "HDR switch moved the player camera");
            const auto hdr_shadows = shadow_contrast("HDR");
            const auto hdr_camera = renderer.camera();
            const auto capture_material = [&](const char* path, glm::vec3 eye, glm::vec3 target) {
                renderer.camera().set_position(eye);
                renderer.camera().set_target(target);
                auto image = scene_image();
                auto* surface = SDL_CreateSurfaceFrom(
                    image.width,
                    image.height,
                    SDL_PIXELFORMAT_RGBA32,
                    image.pixels.data(),
                    image.width * 4
                );
                require(surface != nullptr, "HDR material capture failed");
                const bool saved = SDL_SaveBMP(surface, path);
                SDL_DestroySurface(surface);
                require(saved, "HDR material capture save failed");
            };
            capture_material("hdr-settings-door.bmp", {0, 1.65F, .5F}, {0, 1.5F, 5});
            capture_material("hdr-settings-fan.bmp", {-2, 1.8F, 2.8F}, {-4.77F, 2.5F, 2.8F});
            capture_material("hdr-settings-ceiling.bmp", {0, 1.65F, 12}, {0, 3.2F, 16});
            renderer.camera() = hdr_camera;
            auto hdr_menu = draw();
            require(hdr_menu.pixels != before.pixels, "HDR switch did not change the rendered image");
            auto* surface = SDL_CreateSurfaceFrom(
                hdr_menu.width,
                hdr_menu.height,
                SDL_PIXELFORMAT_RGBA32,
                hdr_menu.pixels.data(),
                hdr_menu.width * 4
            );
            require(surface != nullptr, "HDR settings capture surface failed");
            const bool captured = SDL_SaveBMP(surface, "hdr-settings-menu.bmp");
            SDL_DestroySurface(surface);
            require(captured, "HDR settings menu capture failed");
            activate_menu("Сохранить настройки");
            require(
                RelayGame::load_player_settings(player_path / "player_settings.toml", {}).hdr_enabled,
                "HDR choice was not persisted"
            );
            choose_range("SDR");
            require(!renderer.config().hdr_enabled, "SDR settings did not disable tone mapping");
            require(
                renderer.color_pipeline_mode() == RelayCore::render::ColorPipelineMode::legacy_gamma,
                "Returning to SDR did not restore the startup color pipeline"
            );
            require(
                scene_image().pixels == original_sdr.pixels,
                "SDR -> HDR -> SDR changed the original scene colors or shadows"
            );
            RelayCore::log::flush();
            const auto changed_settings_log = read_file(RelayCore::log::latest_log_path());
            require(
                changed_settings_log.find("Effective settings changed:") != std::string::npos
                    && changed_settings_log.find("hdr_scene=true") != std::string::npos,
                "Applied HDR settings changes were not logged"
            );
            game.begin_episode(false, services);
            key(SDL_SCANCODE_ESCAPE);
            (void) draw();
            activate_menu("Настройки");
            choose_range("HDR");
            require(game.has_custom_ui() && !window.relative_mouse_mode(), "HDR switch disturbed pause");
            key(SDL_SCANCODE_ESCAPE);
            key(SDL_SCANCODE_ESCAPE);
            require(!game.has_custom_ui(), "Game could not resume after HDR switch");
            game.return_to_menu(services);
            (void) draw();
            activate_menu("Настройки");
            choose_range("SDR");
            const auto settings_path = player_path / "player_settings.toml";
            require(
                RelayGame::load_player_settings(settings_path, {}).hdr_enabled,
                "The pending SDR choice was saved before the window closed"
            );
            game.on_shutdown(services);
            require(
                !RelayGame::load_player_settings(settings_path, {}).hdr_enabled,
                "Closing the window lost the applied SDR choice"
            );

            renderer.commit_live_content_reload(renderer.prepare_live_content_reload(
                config.renderer,
                renderer.authoring_config(),
                RelayCore::render::ColorPipelineMode::legacy_gamma
            ));
            game.on_startup(services);
            require(!renderer.config().hdr_enabled, "Restart did not restore the SDR choice");
            game.begin_episode(false, services);
            game.enter_editor(services);
            key(SDL_SCANCODE_ESCAPE);
            (void) draw();
            activate_menu("Настройки");
            choose_range("HDR");
            choose_range("SDR");
            require(
                renderer.color_pipeline_mode() == RelayCore::render::ColorPipelineMode::legacy_gamma,
                "Editor did not restore the SDR color pipeline"
            );
            choose_preset("3");
            require(
                renderer.config().ssgi_quality == 2 && renderer.config().reflection_quality == 2
                    && renderer.config().taa_enabled,
                "High preset did not apply while the editor was suspended"
            );
            key(SDL_SCANCODE_ESCAPE);
            key(SDL_SCANCODE_ESCAPE);
            (void) draw();
            game.begin_editor_preview(services);
            require(!game.has_custom_ui(), "HDR switch prevented editor preview");
            (void) draw();
            game.return_from_editor(services);
            require(
                !game.has_custom_ui() && renderer.config().hdr_enabled,
                "HDR switch prevented restoring the suspended game"
            );
            key(SDL_SCANCODE_ESCAPE);
            (void) draw();
            activate_menu("Настройки");
            choose_preset("1");
            require(
                !renderer.config().hdr_enabled && !renderer.config().taa_enabled && renderer.config().ssgi_quality == 0
                    && renderer.config().reflection_quality == 0,
                "Low preset retained advanced effects after the editor return"
            );
            choose_range("HDR");
            game.return_to_menu(services);
            game.on_shutdown(services);

            config.renderer.hdr_enabled = false;
            renderer.commit_live_content_reload(renderer.prepare_live_content_reload(
                config.renderer,
                renderer.authoring_config(),
                RelayCore::render::ColorPipelineMode::legacy_gamma
            ));
            game.on_startup(services);
            require(
                renderer.config().hdr_enabled && config.renderer.hdr_enabled,
                "Restart did not restore HDR from player settings"
            );
            game.begin_episode(false, services);
            key(SDL_SCANCODE_F7);
            game.on_update(frame, services);
            require(
                renderer.iteration_diagnostics().last_reload_succeeded && renderer.config().hdr_enabled,
                "F7 discarded the player's HDR choice"
            );
            game.return_to_menu(services);
            (void) draw();
            activate_menu("Настройки");
            choose_range("SDR");
            activate_menu("Сохранить настройки");
            game.on_shutdown(services);
            game.on_startup(services);
            require(!renderer.config().hdr_enabled, "Restart did not restore SDR from player settings");
            game.return_to_menu(services);
            game.on_shutdown(services);

            renderer.commit_live_content_reload(renderer.prepare_live_content_reload(
                config.renderer,
                renderer.authoring_config(),
                RelayCore::render::ColorPipelineMode::hardware_srgb
            ));
            game.on_startup(services);
            game.begin_episode(false, services);
            key(SDL_SCANCODE_ESCAPE);
            (void) draw();
            const auto hardware_sdr = scene_image();
            require(
                hdr_shadows * 2 >= shadow_contrast("hardware-SDR"),
                "HDR washed out shadows relative to the same linear lighting in SDR"
            );
            activate_menu("Настройки");
            choose_range("HDR");
            choose_range("SDR");
            require(
                renderer.color_pipeline_mode() == RelayCore::render::ColorPipelineMode::hardware_srgb,
                "SDR switch discarded the explicitly selected startup color pipeline"
            );
            require(
                scene_image().pixels == hardware_sdr.pixels,
                "Hardware-sRGB SDR -> HDR -> SDR changed the original scene"
            );
            game.on_shutdown(services);
            std::cout << "HDR/SDR settings: UI, rollback, pause, editor, persistence and F7 passed\n";
        } catch (const std::exception& error)
        {
            std::cerr << error.what() << '\n';
            result = 1;
        }
        RelayCore::log::shutdown();
        SDL_Quit();
        return result;
    }
#ifdef _WIN32
    auto test_update_readiness(const std::string_view mode) -> int
    {
        if (!SDL_Init(SDL_INIT_VIDEO))
            return 77;
        int result = 0;
        RelayCore::test::ScopedTempDirectory directory;
        RelayCore::log::init({.logs_directory = (directory.path() / "logs").string(), .enable_timestamped_log = false});
        try
        {
            const bool failed = mode == "failed-ui" || mode == "failed-no-ui";
            const bool ui_enabled = mode == "ui" || mode == "failed-ui";
            require(failed || mode == "ui" || mode == "no-ui", "Unknown readiness test mode");
            const std::string event_name = "Local\\RelayCore-update-test-" + std::to_string(GetCurrentProcessId());
            const std::unique_ptr<void, decltype(&CloseHandle)> ready{
                CreateEventA(nullptr, TRUE, FALSE, event_name.c_str()),
                CloseHandle
            };
            require(ready != nullptr, "Cannot create readiness event");
            require(
                SDL_SetEnvironmentVariable(
                    SDL_GetEnvironment(),
                    "RELAYCORE_UPDATE_READY_EVENT",
                    event_name.c_str(),
                    true
                ),
                "Cannot set readiness event name"
            );
            auto config = RelayCore::core::load_default_engine_config();
            config.window.width = 640;
            config.window.height = 480;
            config.window.vsync = false;
            config.renderer.imgui.enabled = ui_enabled;
            config.audio.enabled = false;
            config.gameplay.level_path = failed ? "levels/missing-update-test.toml" : "levels/test_room.toml";
            RelayCore::Window window{config.window};
            SDL_HideWindow(window.handle());
            RelayCore::Renderer renderer{config.renderer};
            renderer.initialize(window);
            renderer.on_resize(640, 480);
            require(renderer.ui_available(), "Readiness requires an independent player UI");
            require(
                renderer.developer_ui_available() == ui_enabled,
                "Readiness test developer UI availability differs from its mode"
            );
            RelayCore::AudioSystem audio{config.audio};
            bool running = true;
            RelayCore::EngineServices services{config, window, renderer, audio, running};
            RelayGame::DemoGame game{directory.path() / "player"};
            bool startup_threw = false;
            try
            {
                game.on_startup(services);
            } catch (const std::exception&)
            {
                startup_threw = true;
            }
            require(!startup_threw, "Player UI must present startup errors independently of developer UI");
            require(WaitForSingleObject(ready.get(), 0) == WAIT_TIMEOUT, "Readiness sent before a runtime frame");
            if (!startup_threw)
            {
                renderer.begin_frame();
                game.on_render({.delta_seconds = 1.0 / 60.0}, services);
            }
            const DWORD expected = failed ? WAIT_TIMEOUT : WAIT_OBJECT_0;
            require(
                WaitForSingleObject(ready.get(), 0) == expected,
                "Runtime readiness does not match startup success"
            );
            game.on_shutdown(services);
            std::cout << "Update readiness " << mode << " passed without on_ui\n";
        } catch (const std::exception& error)
        {
            std::cerr << error.what() << '\n';
            result = 1;
        }
        RelayCore::log::shutdown();
        SDL_Quit();
        return result;
    }
#endif
} // namespace

namespace
{
    void test_resume_after_failed_level_exit(RelayCore::EngineServices& services, const std::filesystem::path& profile)
    {
        const auto shipped_pump = RelayCore::core::asset_path("levels/foundation_pump.toml");
        const auto shipped_intake = RelayCore::core::asset_path("levels/foundation_intake.toml");
        const auto map = profile / shipped_pump.filename();
        const auto missing = profile / shipped_intake.filename();
        auto text = read_file(shipped_pump);
        constexpr std::string_view link = "levels/foundation_intake.toml";
        const auto offset = text.find(link);
        require(offset != std::string::npos, "The authored pump return exit was not found");
        text.replace(offset, link.size(), "./foundation_intake.toml");
        std::filesystem::create_directories(profile);
        std::ofstream{map} << text;

        const auto& config = services.config();
        auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build(map);
        const auto back = std::ranges::find(session.exits, "return", &RelayGame::LevelExit::entry);
        require(
            back != session.exits.end() && back->destination == missing,
            "The isolated exit points to the wrong map"
        );
        auto feet = (back->bounds.mins + back->bounds.maxs) * .5F;
        feet.y = back->bounds.mins.y + .01F;
        RelayGame::GameWorldRuntime seed;
        seed.load_level_session(config, std::move(session));
        seed.debug_set_player_position(feet);
        auto save = seed.capture_saved_game(17, true);
        save.world.inventory_item_ids = {"service_key"};
        save.world.player_combat.health = 73;
        const auto progress = profile / "progress.toml";
        RelayGame::write_saved_game(progress, save);

        RelayGame::DemoGame game{profile};
        game.on_startup(services);
        game.begin_episode(true, services);
        require(!game.has_custom_ui(), "The pump should resume before probing its exit");
        const RelayCore::FrameInfo no_tick{.delta_seconds = 0};
        game.on_update(no_tick, services);
        require(game.has_custom_ui(), "An unavailable exit must report its error in pause");
        SDL_Event escape{};
        escape.type = SDL_EVENT_KEY_DOWN;
        escape.key.scancode = SDL_SCANCODE_ESCAPE;
        escape.key.key = SDLK_ESCAPE;
        services.renderer().process_event(escape);
        game.on_event(escape, services);
        game.on_update(no_tick, services);
        require(!game.has_custom_ui(), "Resuming inside the failed exit immediately paused a second time");

        std::filesystem::copy_file(shipped_intake, missing);
        game.on_update(no_tick, services);
        game.on_shutdown(services);
        const auto retained = RelayGame::load_saved_game(progress);
        require(
            retained.world.level_path == map.string() && retained.player.position == feet
                && retained.world.inventory_item_ids == save.world.inventory_item_ids
                && retained.world.player_combat.health == 73 && retained.flashlight && retained.visited_levels.empty(),
            "Repairing the target while still inside the exit replaced the active pump state"
        );
    }

    void test_countercurrent_completion_save(RelayCore::EngineServices& services, const std::filesystem::path& profile)
    {
        const auto& config = services.config();
        const auto path = RelayCore::core::asset_path("levels/countercurrent.toml");
        auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build(path);
        require(session.mission_definition.steps.size() == 1, "Countercurrent must have one objective");
        const auto& bounds = session.mission_definition.steps.front().bounds;
        auto threshold = (bounds.mins + bounds.maxs) * .5F;
        threshold.y = bounds.mins.y + .01F;
        RelayGame::GameWorldRuntime seed;
        seed.load_level_session(config, std::move(session));
        const auto authored_start = seed.capture_saved_game(0, false);
        const RelayCore::FrameInfo frame{.delta_seconds = 1.0 / 60.0};
        auto& renderer = services.renderer();
        const auto draw_menu = [&](RelayGame::DemoGame& game) {
            renderer.begin_frame();
            game.on_render(frame, services);
            require(
                renderer.begin_ui(frame, services.audio_system(), game.has_custom_ui()),
                "Countercurrent menu unavailable"
            );
            game.on_ui(services);
            renderer.end_ui();
            return Rml::GetContext("player")->GetDocument("menu");
        };
        for (const char* attempt : {"first-attempt", "second-attempt"})
        {
            const auto attempt_profile = profile / attempt;
            RelayGame::DemoGame fresh{attempt_profile};
            fresh.on_startup(services);
            draw_menu(fresh)->GetElementById("route-picker-toggle")->Click();
            fresh.on_update({}, services);
            auto* scenario = dynamic_cast<Rml::ElementFormControl*>(draw_menu(fresh)->GetElementById("testing"));
            require(scenario != nullptr, "Countercurrent scenario selector unavailable");
            scenario->SetValue("levels/countercurrent.toml");
            scenario->DispatchEvent("change", {});
            fresh.on_update({}, services);
            auto* start_menu = draw_menu(fresh);
            require(
                start_menu->GetElementById("description")->GetInnerRML() == "Доберитесь до верхней двери.",
                "Countercurrent opening brief changed"
            );
            start_menu->GetElementById("new-game")->Click();
            fresh.on_update({}, services);
            require(!fresh.has_custom_ui(), "Countercurrent did not start through the main menu");
            const auto actual = RelayGame::load_saved_game(attempt_profile / "progress.toml");
            require(
                actual.level_fingerprint == authored_start.level_fingerprint
                    && actual.player.position == authored_start.player.position
                    && actual.player.view_angles == authored_start.player.view_angles,
                "Countercurrent fresh attempt changed the authored start"
            );
            require(
                actual.world.player_combat.health == 100 && actual.world.player_combat.shots_fired == 0
                    && actual.world.selected_weapon == authored_start.world.selected_weapon
                    && actual.world.inventory_item_ids == authored_start.world.inventory_item_ids
                    && actual.played_seconds == 0 && !actual.world.mission.completed,
                "Countercurrent fresh attempt retained player progress"
            );
            require(
                actual.enemies.size() == authored_start.enemies.size(),
                "Countercurrent starting enemy count differs"
            );
            for (size_t i = 0; i < actual.enemies.size(); ++i)
            {
                const auto& before = authored_start.enemies[i];
                const auto& after = actual.enemies[i];
                require(
                    before.entity_index == after.entity_index && before.position == after.position
                        && before.health == after.health && before.mode == after.mode,
                    "Countercurrent fresh attempt retained enemy progress"
                );
            }
            renderer.begin_frame();
            fresh.on_render(frame, services);
            require(
                renderer.begin_ui(frame, services.audio_system(), false),
                "Countercurrent starting HUD unavailable"
            );
            fresh.on_ui(services);
            renderer.end_ui();
            auto* hud = Rml::GetContext("player")->GetDocument("hud");
            require(
                hud->GetElementById("health")->GetInnerRML().find("100") != Rml::String::npos,
                "Countercurrent starting HUD does not show full health"
            );
            const auto* relay = hud->GetElementById("relay");
            require(
                relay->IsVisible() && !relay->IsClassSet("charging"),
                "Countercurrent starts without a ready relay"
            );
            fresh.on_shutdown(services);
        }
        seed.debug_set_player_position(threshold);
        const auto progress = profile / "progress.toml";
        const auto start = seed.capture_saved_game(23, false);
        RelayGame::write_saved_game(progress, start);

        RelayGame::DemoGame game{profile};
        game.on_startup(services);
        const auto menu = [&] {
            return draw_menu(game);
        };
        require(
            menu()->GetElementById("save-summary")->GetInnerRML().starts_with("Сохранено: этап 1"),
            "The unfinished Countercurrent save should show stage 1"
        );
        game.begin_episode(true, services);
        require(!game.has_custom_ui(), "Continue prematurely completed Countercurrent");
        game.on_update(frame, services);
        require(
            game.has_custom_ui() && RelayGame::load_saved_game(progress).world.mission.completed,
            "Reaching the upper threshold must persist the ordinary mission completion"
        );
        const auto keypad_enter = [&](bool repeat = false) {
            SDL_Event key{};
            key.type = SDL_EVENT_KEY_DOWN;
            key.key.scancode = SDL_SCANCODE_KP_ENTER;
            key.key.key = SDLK_KP_ENTER;
            key.key.repeat = repeat;
            renderer.process_event(key);
            game.on_event(key, services);
            game.on_update(frame, services);
        };
        const auto completed_save = read_file(progress);
        require(menu()->Focus(), "Countercurrent completion document did not receive focus");
        keypad_enter(true);
        require(menu()->GetElementById("complete-actions")->IsVisible(), "Repeated keypad Enter left completion");
        keypad_enter();
        require(menu()->GetElementById("main-actions")->IsVisible(), "Keypad Enter did not return to the main menu");
        require(
            menu()->GetElementById("save-summary")->GetInnerRML().starts_with("Сохранено: задачи уровня выполнены"),
            "The completed Countercurrent save must not invent a second stage"
        );
        game.begin_episode(true, services);
        require(
            game.has_custom_ui()
                && menu()->GetElementById("complete-title")->GetInnerRML() == "Верхняя дверь достигнута",
            "Continue must return to the real Countercurrent completion screen"
        );
        require(
            menu()->GetElementById("complete-menu")->Focus(),
            "Countercurrent completion button did not receive focus"
        );
        keypad_enter(true);
        require(
            menu()->GetElementById("complete-actions")->IsVisible(),
            "Repeated keypad Enter clicked the focused button"
        );
        keypad_enter();
        require(menu()->GetElementById("main-actions")->IsVisible(), "Keypad Enter did not click the focused button");
        game.on_shutdown(services);
        require(read_file(progress) == completed_save, "Menu or Continue rewrote the completed progress");

        RelayGame::write_saved_game(progress, start);
        game.on_startup(services);
        game.begin_episode(true, services);
        const auto blocker = profile / "progress.toml.tmp";
        std::filesystem::create_directory(blocker);
        game.on_update(frame, services);
        auto* completion = menu();
        require(completion->GetElementById("complete-actions")->IsVisible(), "Completion menu unavailable");
        auto* quit = completion->GetElementById("quit");
        require(quit && quit->IsVisible(), "Quit action unavailable at completion");
        quit->Click();
        game.on_update(frame, services);
        require(
            services.is_running() && !RelayGame::load_saved_game(progress).world.mission.completed,
            "Quit discarded an unsaved completion instead of retaining the prior checkpoint"
        );
        std::filesystem::remove(blocker);
        quit->Click();
        game.on_update(frame, services);
        require(
            !services.is_running() && RelayGame::load_saved_game(progress).world.mission.completed,
            "Quit must save the pending completion before stopping the game"
        );
        game.on_shutdown(services);
    }

    void test_retry_unreadable_save(
        RelayCore::EngineServices& services,
        const std::filesystem::path& profile,
        const RelayGame::SavedGame& backup
    )
    {
        std::filesystem::create_directories(profile);
        const auto progress = profile / "progress.toml";
        constexpr std::string_view malformed = "format_version = [";
        std::ofstream{progress} << malformed;
        RelayGame::DemoGame game{profile};
        game.on_startup(services);
        auto* context = Rml::GetContext("player");
        auto* menu = context->GetDocument("menu");
        auto* confirmation = menu->GetElementById("confirmation");
        const auto draw = [&] {
            game.on_ui(services);
            context->Update();
        };
        const auto click = [&](const char* id) {
            menu->GetElementById(id)->DispatchEvent("click", {});
            game.on_update({}, services);
            draw();
        };
        const auto key = [&](SDL_Scancode scancode, SDL_Keycode keycode) {
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.scancode = scancode;
            event.key.key = keycode;
            services.renderer().process_event(event);
            game.on_event(event, services);
            draw();
        };

        draw();
        require(!menu->GetElementById("continue")->HasAttribute("disabled"), "Unreadable slot must allow retry");
        click("continue");
        require(menu->GetElementById("progress-error")->IsVisible(), "Retry must retain the save read error");
        require(menu->Focus(), "Could not focus the menu for its default shortcut");
        key(SDL_SCANCODE_RETURN, SDLK_RETURN);
        require(
            game.has_custom_ui() && !confirmation->IsVisible() && menu->GetElementById("progress-error")->IsVisible()
                && read_file(progress) == malformed,
            "Enter did not retry the unreadable save safely"
        );

        click("campaign-start");
        require(
            confirmation->IsVisible() && read_file(progress) == malformed,
            "New must confirm replacing unreadable progress"
        );
        key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
        require(!confirmation->IsVisible(), "Escape did not cancel replacing unreadable progress");
        RelayGame::write_saved_game(progress, backup);
        const auto restored = read_file(progress);
        require(menu->Focus(), "Could not refocus the menu after restoring the save");
        key(SDL_SCANCODE_KP_ENTER, SDLK_KP_ENTER);
        require(!game.has_custom_ui() && read_file(progress) == restored, "Enter could not resume the restored save");
        game.on_shutdown(services);
    }

    auto test_intake_audio() -> int
    {
        if (!SDL_Init(SDL_INIT_VIDEO))
            return 77;
        RelayCore::test::ScopedTempDirectory temp;
        RelayCore::log::init({.logs_directory = temp.path().string(), .enable_timestamped_log = false});
        int result = 0;
        try
        {
            auto config = RelayCore::core::load_default_engine_config();
            config.window.width = 640;
            config.window.height = 480;
            config.window.vsync = false;
            config.renderer.imgui.enabled = true;
            config.audio.enabled = true;
            config.gameplay.level_path = "levels/power_restoration.toml";
            RelayCore::Window window{config.window};
            SDL_HideWindow(window.handle());
            RelayCore::Renderer renderer{config.renderer};
            renderer.initialize(window);
            renderer.set_advanced_diagnostics_visible(true);
            RelayCore::AudioSystem audio{config.audio};
            audio.initialize();
            if (!audio.is_initialized())
            {
                std::cerr << "intake_audio=skipped: audio device unavailable\n";
                result = 77;
            } else
            {
                bool running = true;
                RelayCore::EngineServices services{config, window, renderer, audio, running};
                RelayGame::GameWorldRuntime runtime;
                runtime.load_level_session(config, RelayGame::LevelSessionBuilder{config.gameplay}.build());
                runtime.prepare_level_session_activation(services);
                runtime.activate_level_session(services);
                const auto tick = [&] {
                    runtime.update({.delta_seconds = 1.0 / 60}, services);
                    runtime.publish_diagnostics(renderer);
                };
                const auto let_audio_play = [&](int frames) {
                    for (int i = 0; i < frames; ++i)
                    {
                        SDL_Delay(16);
                        tick();
                    }
                };
                const auto use = [&](std::string_view name) {
                    const auto usables = runtime.usables();
                    const auto found = std::ranges::find(usables, name, &RelayCore::gameplay::RuntimeUsable::name);
                    require(found != usables.end(), "Missing Power Restoration control");
                    return runtime.debug_apply_usable_interaction(static_cast<std::size_t>(found - usables.begin()));
                };
                tick();
                require(
                    audio.has_active_loop() && audio.current_loop_path().filename() == "intake_drips.wav",
                    "Intake drips did not start"
                );
                std::cout << "intake_audio=drips\n" << std::flush;
                let_audio_play(145);

                for (const auto* name : {"spare_fuse", "maintenance_isolator", "bus_relay", "power_breaker"})
                    require(use(name).primary_applied, "Could not power the intake");
                tick();
                require(
                    audio.has_active_loop() && audio.current_loop_path().filename() == "ambient_airlock_hum.wav",
                    "Power did not switch the intake to hum"
                );
                std::cout << "intake_audio=hum\n" << std::flush;
                let_audio_play(115);

                for (const auto* name :
                     {"switchroom_load_exhaust",
                      "exhaust_damper",
                      "filter_load_pump",
                      "filter_purge",
                      "cooling_bypass",
                      "cooling_control"})
                    require(use(name).primary_applied, "Could not start cooling");
                runtime.debug_set_player_position({7, .05F, 8});
                tick();
                require(
                    runtime.mission_status().title == "Вернуться к входному залу",
                    "Return step did not become active"
                );
                const auto before_return = renderer.audio_diagnostics().one_shot_count;
                runtime.debug_set_player_position({3.5F, .05F, 7});
                tick();
                const auto count = renderer.audio_diagnostics().one_shot_count;
                require(
                    count == before_return + 1
                        && std::filesystem::path{renderer.audio_diagnostics().last_one_shot_path}.filename()
                               == "pipe_knocks.wav",
                    "Return did not play the pipe cue"
                );
                require(runtime.mission_status().title == "Открыть выход", "Return step did not complete");
                std::cout << "intake_audio=pipe_knocks\n" << std::flush;
                let_audio_play(115);
                runtime.debug_set_player_position({7, .05F, 8});
                tick();
                runtime.debug_set_player_position({3.5F, .05F, 7});
                tick();
                require(renderer.audio_diagnostics().one_shot_count == count, "Return cue replayed on re-entry");
                std::cout << "intake_audio=passed\n";
            }
        } catch (const std::exception& error)
        {
            std::cerr << "intake_audio=failed: " << error.what() << '\n';
            result = 1;
        }
        RelayCore::log::shutdown();
        SDL_Quit();
        return result;
    }

    auto test_campaign_route() -> int
    {
        if (!SDL_Init(SDL_INIT_VIDEO))
            return 77;
        int result = 0;
        RelayCore::test::ScopedTempDirectory directory;
        RelayCore::log::init({.logs_directory = (directory.path() / "logs").string(), .enable_timestamped_log = false});
        try
        {
            auto config = RelayCore::core::load_default_engine_config();
            config.window.width = 640;
            config.window.height = 480;
            config.window.vsync = false;
            config.renderer.imgui.enabled = true;
            config.audio.enabled = false;
            config.gameplay.level_path = "levels/power_restoration.toml";
            RelayCore::Window window{config.window};
            SDL_HideWindow(window.handle());
            RelayCore::Renderer renderer{config.renderer};
            renderer.initialize(window);
            renderer.on_resize(640, 480);
            RelayCore::AudioSystem audio{config.audio};
            bool running = true;
            RelayCore::EngineServices services{config, window, renderer, audio, running};
            const auto player_dir = directory.path() / "player";
            const auto progress = player_dir / "progress.toml";
            const RelayGame::LevelSessionBuilder builder{config.gameplay};
            RelayGame::GameWorldRuntime seed;
            seed.load_level_session(config, builder.build());
            auto initial = seed.capture_saved_game(42, true);
            initial.world.player_combat.health = 73;
            initial.world.inventory_item_ids = {"power_fuse", "service_key", "weapon_shotgun"};
            initial.world.selected_weapon = RelayGame::PlayerWeapon::Shotgun;
            RelayGame::write_saved_game(progress, initial);
            const std::array maps{
                "power_restoration",
                "foundation_intake",
                "foundation_pump",
                "foundation_settling",
                "bench_relay",
                "pressure_transfer",
                "cooling_loop",
                "occult_lab_b17",
                "containment_loop"
            };
            const RelayCore::FrameInfo frame{.delta_seconds = 1.0 / 60.0};
            RelayGame::DemoGame game{player_dir};
            game.on_startup(services);
            game.begin_episode(true, services);
            for (std::size_t i = 0; i < maps.size(); ++i)
            {
                const auto current = RelayGame::load_saved_game(progress);
                require(std::filesystem::path(current.world.level_path).stem() == maps[i], "Wrong campaign chapter");
                require(current.visited_levels.size() == i, "Campaign history lost a chapter");
                require(current.world.player_combat.health == 73, "Chapter transition lost health");
                require(
                    current.world.inventory_item_ids == initial.world.inventory_item_ids,
                    "Chapter transition lost inventory"
                );
                require(
                    current.world.selected_weapon == RelayGame::PlayerWeapon::Shotgun,
                    "Chapter transition lost weapon"
                );
                require(current.flashlight && current.played_seconds >= 42, "Chapter transition lost player state");
                require(!game.has_custom_ui(), "Intermediate chapter unexpectedly finished the campaign");
                renderer.begin_frame();
                game.on_render(frame, services);
                const auto image = std::string{"campaign-"} + maps[i] + ".bmp";
                capture_frame(renderer, image.c_str());
                const auto session = builder.build(current.world.level_path);
                if (i + 1 < maps.size())
                {
                    const auto next = std::ranges::find_if(session.exits, [](const auto& exit) {
                        return exit.requires_completion;
                    });
                    require(next != session.exits.end(), "Campaign chapter has no forward exit");
                    auto eye = (next->bounds.mins + next->bounds.maxs) * .5F;
                    eye.y = 1.65F;
                    const auto destination = next->destination.stem();
                    const bool west = destination == "foundation_intake" || destination == "containment_loop";
                    const glm::vec3 forward = west ? glm::vec3{-1, 0, 0} : glm::vec3{0, 0, 1};
                    eye -= forward * 2.8F;
                    services.camera().set_position(eye);
                    services.camera().set_target(eye + forward + glm::vec3{0, .04F, 0});
                    renderer.begin_frame();
                    game.on_render(frame, services);
                    const auto exit_image = std::string{"campaign-exit-"} + maps[i] + ".bmp";
                    capture_frame(renderer, exit_image.c_str());
                    auto exit = *next;
                    if (destination == "foundation_intake")
                        exit.destination = exit.destination.parent_path() / "." / exit.destination.filename();
                    game.transition_to(exit, services);
                    game.on_update(frame, services);
                    require(
                        std::filesystem::path(RelayGame::load_saved_game(progress).world.level_path).stem()
                            == maps[i + 1],
                        "Arrival immediately bounced into a different chapter"
                    );
                    if (destination == "foundation_pump")
                    {
                        const auto pump = builder.build(exit.destination);
                        const auto back = std::ranges::find_if(pump.exits, [](const auto& candidate) {
                            return candidate.destination.stem() == "foundation_intake";
                        });
                        require(back != pump.exits.end(), "Pump workshop return exit was not found");
                        game.transition_to(*back, services);
                        const auto returned = RelayGame::load_saved_game(progress);
                        require(
                            returned.level_entry == "return" && returned.world.level_path == current.world.level_path,
                            "Pump return lost the visited workshop source path"
                        );
                        game.transition_to(exit, services);
                    }
                    if (destination == "foundation_settling")
                    {
                        const auto settling = builder.build(exit.destination);
                        const auto back = std::ranges::find_if(settling.exits, [](const auto& candidate) {
                            return candidate.destination.stem() == "foundation_pump";
                        });
                        require(back != settling.exits.end(), "Settling return exit was not found");
                        game.transition_to(*back, services);
                        const auto returned = RelayGame::load_saved_game(progress);
                        require(
                            returned.level_entry == "settling_return"
                                && returned.world.level_path == current.world.level_path,
                            "Settling return lost the visited pump source path"
                        );
                        game.transition_to(exit, services);
                    }
                    game.return_to_menu(services);
                    game.on_shutdown(services);
                    game.on_startup(services);
                    game.begin_episode(true, services);
                    require(!game.has_custom_ui(), "Continue failed after a campaign transition");
                }
            }
            game.return_to_menu(services);
            game.on_shutdown(services);
            RelayCore::log::flush();
            require(
                read_file(RelayCore::log::latest_log_path()).find("Campaign completed:") == std::string::npos,
                "Normal map visits or shutdown incorrectly completed the campaign"
            );
            auto final_save = RelayGame::load_saved_game(progress);
            const auto final_session = builder.build(final_save.world.level_path);
            final_save.world
                .mission = {true, false, static_cast<std::uint32_t>(final_session.mission_definition.steps.size() - 1)};
            const auto& final_step = final_session.mission_definition.steps.back();
            final_save.player.position = (final_step.bounds.mins + final_step.bounds.maxs) * .5F;
            final_save.player.position.y = .01F;
            RelayGame::write_saved_game(progress, final_save);
            game.on_startup(services);
            game.begin_episode(true, services);
            require(!game.has_custom_ui(), "Campaign completed before the final zone was reached");
            const auto terminal_save_blocker = progress.string() + ".tmp";
            std::filesystem::create_directory(terminal_save_blocker);
            game.on_update(frame, services);
            game.on_update(frame, services);
            require(game.has_custom_ui(), "The final Guardian chapter did not finish the campaign");
            require(
                !RelayGame::load_saved_game(progress).world.mission.completed,
                "Failed completion save replaced the preceding checkpoint"
            );
            std::filesystem::remove(terminal_save_blocker);
            RelayCore::log::flush();
            const auto completion_log = read_file(RelayCore::log::latest_log_path());
            const auto event = completion_log.find("Campaign completed:");
            require(
                event != std::string::npos
                    && completion_log.find("Campaign completed:", event + 1) == std::string::npos,
                "Runtime campaign completion was missing or repeated"
            );
            renderer.begin_frame();
            game.on_render(frame, services);
            require(renderer.begin_ui(frame, audio, game.has_custom_ui()), "Completion UI unavailable");
            game.on_ui(services);
            renderer.end_ui();
            auto* completion = Rml::GetContext("player")->GetDocument("menu");
            require(
                completion->GetElementById("complete-actions")->IsVisible()
                    && !completion->GetElementById("complete-title")->GetInnerRML().empty(),
                "Campaign completion lost its player presentation"
            );
            capture_frame(renderer, "campaign-complete.bmp");
            completion->GetElementById("complete-menu")->Click();
            game.on_update(frame, services);
            require(
                RelayGame::load_saved_game(progress).world.mission.completed,
                "Returning to the menu did not retry saving completed progress"
            );
            renderer.begin_frame();
            require(renderer.begin_ui(frame, audio, game.has_custom_ui()), "Return menu unavailable");
            game.on_ui(services);
            renderer.end_ui();
            require(
                renderer.player_ui().captures_input() && completion->GetElementById("main-actions")->IsVisible()
                    && !completion->GetElementById("complete-actions")->IsVisible(),
                "Completion action did not return to main menu"
            );
            game.on_shutdown(services);
            game.on_startup(services);
            game.begin_episode(true, services);
            game.on_shutdown(services);
            RelayCore::log::flush();
            const auto restored_log = read_file(RelayCore::log::latest_log_path());
            require(
                restored_log.find("Campaign completion restored:") != std::string::npos,
                "Continue did not distinguish restored completion from current-session achievement"
            );
            require(
                restored_log.find("Campaign completed:", event + 1) == std::string::npos,
                "Continue or shutdown emitted a false runtime completion"
            );
            test_resume_after_failed_level_exit(services, directory.path() / "failed_exit");
            test_retry_unreadable_save(services, directory.path() / "unreadable_progress", initial);
            test_countercurrent_completion_save(services, directory.path() / "countercurrent");
            std::cout << "campaign_route=passed (" << maps.size() << " chapters, " << maps.size() - 1
                      << " transitions, disk continue, carried player state, "
                         "final completion)\n";
        } catch (const std::exception& error)
        {
            std::cerr << error.what() << '\n';
            result = 1;
        }
        RelayCore::log::shutdown();
        SDL_Quit();
        return result;
    }
} // namespace

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view{argv[1]} == "--diagnostics-smoke")
        return test_diagnostics_smoke(argv[0]);
    if (argc == 2 && std::string_view{argv[1]} == "--intake-audio")
        return test_intake_audio();
    if (argc == 2 && std::string_view{argv[1]} == "--campaign-route")
        return test_campaign_route();
    if (argc == 2 && std::string_view{argv[1]} == "--hdr-settings")
        return test_hdr_settings();
#ifdef _WIN32
    if (argc == 3 && std::string_view{argv[1]} == "--update-readiness")
        return test_update_readiness(argv[2]);
#endif
    if (!SDL_Init(SDL_INIT_VIDEO))
        return 77;
    int result = 0;
    RelayCore::test::ScopedTempDirectory directory;
    RelayCore::log::init({.logs_directory = (directory.path() / "logs").string(), .enable_timestamped_log = false});
    try
    {
        auto config = RelayCore::core::load_default_engine_config();
        config.window.width = 640;
        config.window.height = 480;
        config.window.vsync = false;
        config.renderer.imgui.enabled = true;
        config.audio.enabled = false;
        config.gameplay.level_path = "levels/test_room.toml";
        RelayCore::Window window{config.window};
        SDL_HideWindow(window.handle());
        RelayCore::Renderer renderer{config.renderer};
        renderer.initialize(window);
        renderer.on_resize(640, 480);
        RelayCore::AudioSystem audio{config.audio};
        bool running = true;
        RelayCore::EngineServices services{config, window, renderer, audio, running};
        if (argc == 2 && std::string_view{argv[1]} == "--intake-shadowgraph")
        {
            test_intake_shadowgraph(services);
            return 0;
        }
        test_short_jump_input(services);
        test_swap_input(services, false);
        test_swap_input(services, true);
        test_locked_mission_panel_feedback(services);
        test_dead_inputs_do_not_fire_after_checkpoint(services);
        RelayGame::DemoGame game{directory.path() / "player"};
        const auto progress_path = directory.path() / "player/progress.toml";
        const RelayCore::FrameInfo frame{.delta_seconds = 1.0 / 60.0};
        {
            renderer.begin_frame();
            const auto before_reload = renderer.capture_frame();
            require(renderer.begin_ui(frame, audio, true), "Vulkan UI was not initialized");
            auto changed = config.renderer;
            changed.clear_r = 0.8F;
            renderer.commit_live_content_reload(
                renderer.prepare_live_content_reload(changed, renderer.authoring_config())
            );
            renderer.end_ui();
            require(
                renderer.capture_frame().pixels == before_reload.pixels,
                "UI reload replaced the GPU target still owned by the current frame"
            );
            require(
                SDL_ShowWindow(window.handle()) && SDL_SyncWindow(window.handle()),
                "Could not show Vulkan surface"
            );
            bool presented = false;
            for (int retry = 0; retry < 8 && !presented; ++retry)
            {
                SDL_PumpEvents();
                presented = renderer.present();
            }
            require(
                presented && renderer.capture_frame().pixels == before_reload.pixels,
                "Presentation lost the scene target retained across UI reload"
            );
            require(SDL_HideWindow(window.handle()), "Could not hide lifecycle window");
            renderer.begin_frame();
            require(
                renderer.capture_frame().pixels != before_reload.pixels,
                "Committed Vulkan reload did not take effect on the next frame"
            );
            renderer.commit_live_content_reload(
                renderer.prepare_live_content_reload(config.renderer, renderer.authoring_config())
            );
        }
        const bool previous_advanced_diagnostics = renderer.advanced_diagnostics_visible();
        renderer.set_advanced_diagnostics_visible(true);
        for (const auto material :
             {RelayCore::SurfaceMaterial::Concrete,
              RelayCore::SurfaceMaterial::Metal,
              RelayCore::SurfaceMaterial::Glass,
              RelayCore::SurfaceMaterial::Crate})
        {
            RelayCore::BlockoutLevel level;
            level.solids.push_back({{-5, -.2F, -5}, {5, 0, 5}, RelayCore::SurfaceMaterial::Concrete});
            level.solids.push_back({{4, 0, -5}, {4.2F, 3, 5}, material});
            RelayGame::GameWorldRuntime impacts;
            impacts.load_level_session(
                config,
                RelayGame::LevelSessionBuilder{config.gameplay}
                    .build(std::move(level), directory.path() / "impact.toml")
            );
            auto save = impacts.capture_saved_game(0, true);
            save.player.position = {0, .01F, 0};
            save.player.view_angles = {};
            impacts.restore_saved_game(save);
            impacts.prepare_level_session_activation(services);
            impacts.activate_level_session(services);
            impacts.publish_diagnostics(renderer);
            const auto before = renderer.audio_diagnostics().one_shot_count;
            ImGui::GetIO().WantCaptureMouse = false;
            SDL_Event fire{};
            fire.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            fire.button.button = RelayGame::build_player_controller_config(config).bindings.primary_attack_button;
            impacts.on_event(fire, services);
            impacts.update({.delta_seconds = 1.0 / 120}, services);
            impacts.publish_diagnostics(renderer);
            const auto expected = material == RelayCore::SurfaceMaterial::Glass   ? "impact_glass.wav"
                                  : material == RelayCore::SurfaceMaterial::Crate ? "impact_crate.wav"
                                  : material == RelayCore::SurfaceMaterial::Metal ? "impact_metal.wav"
                                                                                  : "impact_hard.wav";
            require(impacts.player_combat_state().shots_fired == 1, "Impact fixture did not fire from input");
            require(impacts.pistol_cycle_remaining_seconds() > 0, "Successful SDL shot did not animate the pistol");
            require(
                renderer.audio_diagnostics().one_shot_count == before + 2
                    && std::filesystem::path{renderer.audio_diagnostics().last_one_shot_path}.filename() == expected,
                "World impact did not dispatch the matching cue after the weapon report"
            );
            if (material == RelayCore::SurfaceMaterial::Metal)
            {
                save.world.inventory_item_ids.push_back("weapon_shotgun");
                impacts.restore_saved_game(save);
                require(impacts.select_weapon(RelayGame::PlayerWeapon::Shotgun), "Cannot select pump fixture");
                impacts.on_event(fire, services);
                const auto advance = [&](int frames) {
                    for (int i = 0; i < frames; ++i)
                        impacts.update({.delta_seconds = 1.0 / 120}, services);
                    impacts.publish_diagnostics(renderer);
                };
                advance(12);
                const auto count = renderer.audio_diagnostics().one_shot_count;
                require(impacts.shotgun_cycle_remaining_seconds() > .7F, "Shotgun failed to start");
                impacts.set_paused(true, services);
                advance(60);
                require(renderer.audio_diagnostics().one_shot_count == count, "Pump played during pause");
                impacts.set_paused(false, services);
                advance(18);
                require(
                    renderer.audio_diagnostics().one_shot_count == count + 1
                        && std::filesystem::path{renderer.audio_diagnostics().last_one_shot_path}.filename()
                               == "pump_back.wav",
                    "Pump extraction was missed or repeated"
                );
                advance(90);
                require(
                    renderer.audio_diagnostics().one_shot_count == count + 2
                        && std::filesystem::path{renderer.audio_diagnostics().last_one_shot_path}.filename()
                               == "pump_forward.wav",
                    "Chambering was missed or repeated"
                );
            }
            impacts.shutdown(services);
        }
        renderer.set_advanced_diagnostics_visible(previous_advanced_diagnostics);
        {
            RelayGame::GameWorldRuntime encounter;
            encounter.load_level_session(
                config,
                RelayGame::LevelSessionBuilder{config.gameplay}.build(
                    RelayCore::core::asset_path("levels/power_restoration.toml")
                )
            );
            require(encounter.enemies().size() == 1, "Power restoration needs its reserve-room rover");
            auto initial = encounter.capture_saved_game(12, true);
            initial.enemies[0].mode = RelayGame::EnemyMode::Windup;
            initial.enemies[0].timer = .3F;
            initial.enemies[0].health = 25;
            initial.enemies[0].last_seen = initial.enemies[0].position + glm::vec3{0, 0, 1};
            initial.player.position = initial.enemies[0].last_seen;
            initial.player.velocity = {.2F, 0, -.1F};
            initial.player.view_angles = {.5F, -.1F};
            initial.player.grounded = true;
            initial.world.simulation_tick = 42;
            encounter.restore_saved_game(initial);
            encounter.prepare_level_session_activation(services);
            encounter.activate_level_session(services);
            RelayGame::WorldSceneRenderer encounter_scene;
            RelayCore::render::IterationDiagnostics diagnostics;
            std::optional<RelayGame::EncounterSnapshot> snapshot;
            float played = 12, scene_time = 11;
            bool flashlight = true;
            RelayGame::detail::DemoGameRuntimeState
                state{encounter, encounter_scene, diagnostics, snapshot, played, scene_time, flashlight};
            RelayGame::detail::IterationCommandRequests save_request, restore_request;
            save_request.runtime.save_runtime_snapshot = true;
            restore_request.runtime.restore_runtime_snapshot = true;
            const auto command = [&](const auto& request) {
                require(
                    RelayGame::detail::handle_runtime_snapshot_commands(state, services, request),
                    "Snapshot command was not handled"
                );
            };
            command(restore_request);
            require(
                !diagnostics.last_snapshot_succeeded && !diagnostics.last_snapshot_error.empty(),
                "Missing encounter snapshot was not reported"
            );
            command(save_request);
            require(snapshot.has_value() && diagnostics.last_snapshot_succeeded, "Encounter capture failed");
            const auto expected_path = directory.path() / "encounter-expected.toml";
            const auto actual_path = directory.path() / "encounter-actual.toml";
            RelayGame::write_saved_game(expected_path, snapshot->game);
            const auto saved_camera = services.camera().position();
            const auto saved_forward = services.camera().forward();

            auto changed = initial;
            changed.player.position.x += 2;
            changed.player.velocity = {};
            changed.player.view_angles = {-1, .2F};
            changed.enemies[0].health = 0;
            changed.enemies[0].mode = RelayGame::EnemyMode::Dead;
            changed.enemies[0].timer = 0;
            changed.enemies[0].position.z += 1;
            changed.world.player_combat.shots_fired = 3;
            changed.world.player_combat.health = 60;
            changed.world.doors.front().open_fraction = .5F;
            changed.world.doors.front().state = RelayCore::gameplay::DoorState::Opening;
            changed.world.inventory_item_ids = {"power_fuse"};
            changed.world.mission.current_step = 1;
            encounter.restore_saved_game(changed);
            require(
                encounter.debug_apply_player_fire(initial.player.position + glm::vec3{0, 1.6F, 0}, {0, 0, 1}).fired,
                "Test shot did not fire"
            );
            require(
                encounter.player_combat_state().shot_trace.remaining_seconds > 0,
                "Test shot needs a visible trace"
            );
            played = scene_time = 25;
            flashlight = false;
            command(restore_request);
            require(diagnostics.last_snapshot_succeeded, "Full encounter restore failed");
            RelayGame::write_saved_game(actual_path, encounter.capture_saved_game(played, flashlight));
            require(
                read_file(actual_path) == read_file(expected_path),
                "Encounter restore lost player motion, combat, rover, doors, inventory or mission state"
            );
            require(
                scene_time == 11 && services.camera().position() == saved_camera
                    && services.camera().forward() == saved_forward,
                "Encounter restore lost presentation time or camera"
            );
            require(
                encounter.player_combat_state().shot_trace.remaining_seconds == 0,
                "Encounter restore retained a trace from the discarded attempt"
            );
            for (std::size_t i = 0; i < snapshot->environment.size(); ++i)
            {
                const auto& actual = encounter.environment()[i];
                const auto& expected = snapshot->environment[i];
                require(
                    actual.age == expected.age && actual.elapsed == expected.elapsed && actual.phase == expected.phase
                        && actual.strength == expected.strength && actual.active == expected.active,
                    "Encounter restore changed equipment presentation state"
                );
            }

            const RelayCore::FrameInfo attack_frame{.delta_seconds = .1};
            encounter.update(attack_frame, services);
            const auto attack_timer = encounter.enemies()[0].state.timer;
            require(attack_timer < initial.enemies[0].timer, "Rover windup did not advance");
            RelayGame::write_saved_game(expected_path, encounter.capture_saved_game(played, flashlight));
            command(restore_request);
            encounter.update(attack_frame, services);
            RelayGame::write_saved_game(actual_path, encounter.capture_saved_game(played, flashlight));
            require(read_file(actual_path) == read_file(expected_path), "Repeated windup diverged after restore");

            const auto camera_before_failure = services.camera().position();
            snapshot->game.level_fingerprint ^= 1;
            command(restore_request);
            require(
                !diagnostics.last_snapshot_succeeded && !diagnostics.last_snapshot_error.empty(),
                "Incompatible encounter snapshot was not reported"
            );
            RelayGame::write_saved_game(actual_path, encounter.capture_saved_game(played, flashlight));
            require(
                read_file(actual_path) == read_file(expected_path)
                    && services.camera().position() == camera_before_failure,
                "Failed encounter restore changed the active state"
            );
            snapshot->game.level_fingerprint ^= 1;
            snapshot->game.player.position = {1.0e8F, 1.0e8F, 1.0e8F};
            command(restore_request);
            require(
                !diagnostics.last_snapshot_succeeded && !diagnostics.last_snapshot_error.empty(),
                "Invalid encounter camera was not reported"
            );
            RelayGame::write_saved_game(actual_path, encounter.capture_saved_game(played, flashlight));
            require(
                read_file(actual_path) == read_file(expected_path)
                    && services.camera().position() == camera_before_failure,
                "Camera preparation failure partially restored the encounter"
            );
            encounter.shutdown(services);
            std::cout << "Local encounter: full state, repeated rover windup and incompatible snapshot passed\n";
        }
        {
            const auto mesh = RelayCore::core::asset_path("models/service_cylinder.obj");
            const auto texture = RelayCore::core::asset_path("models/service_cylinder.bmp");
            auto& models = renderer.static_models();
            const auto resource = models.load(mesh, texture, RelayCore::render::TextureEncoding::linear);
            for (const char* map : {"test_room", "power_restoration"})
            {
                const auto level = RelayGame::LevelSessionBuilder{config.gameplay}.build(
                    RelayCore::core::asset_path(std::string("levels/") + map + ".toml")
                );
                const auto data = RelayGame::build_prepared_world_scene_data(
                    level.level,
                    renderer.authoring_config(),
                    renderer.color_pipeline_mode()
                );
                // The shared intake workshop adds its own cylinder beyond the power-sector threshold.
                const int cylinders = std::string_view{map} == "power_restoration" ? 3 : 2;
                require(
                    std::ranges::count_if(
                        data.props,
                        [](const auto& prop) {
                            return prop.model.filename() == "service_cylinder.obj";
                        }
                    ) == cylinders,
                    "Incorrect number of service cylinders in the model acceptance map"
                );
                RelayGame::WorldSceneRenderer scene;
                scene.initialize(data, models);
                scene.initialize(data, models);
                require(
                    models.load(mesh, texture, RelayCore::render::TextureEncoding::linear) == resource,
                    "Scene reload duplicated unchanged model resource"
                );
                renderer.camera().set_position({-2.5F, 1.9F, -4.1F});
                renderer.camera().set_target({-4, .9F, -3.15F});
                renderer.begin_frame();
                scene.render(renderer, renderer.camera(), 0, {}, {}, {}, -1, {}, false);
                auto pixels = read_rgb(renderer);
                SDL_Surface* surface = SDL_CreateSurfaceFrom(640, 480, SDL_PIXELFORMAT_RGB24, pixels.data(), 640 * 3);
                require(surface != nullptr, "Cannot create model screenshot");
                const bool saved = SDL_SaveBMP(surface, (std::string("model_") + map + ".bmp").c_str());
                SDL_DestroySurface(surface);
                require(saved, "Cannot save model screenshot");
            }
            for (const char* map : {"foundation_intake", "foundation_pump"})
            {
                const auto level = RelayGame::LevelSessionBuilder{config.gameplay}.build(
                    RelayCore::core::asset_path(std::string("levels/") + map + ".toml")
                );
                require(level.enemies.size() == 1, "Foundation map needs one rover");
                RelayGame::WorldSceneRenderer scene;
                scene.initialize(
                    RelayGame::build_prepared_world_scene_data(
                        level.level,
                        renderer.authoring_config(),
                        renderer.color_pipeline_mode()
                    ),
                    models
                );
                const auto enemy = level.enemies.front().state.position;
                renderer.camera().set_position(enemy + glm::vec3{0, 1.2F, -2.8F});
                renderer.camera().set_target(enemy + glm::vec3{0, .5F, 0});
                renderer.begin_frame();
                scene.render(renderer, renderer.camera(), 0, {}, {}, {}, -1, {}, false, {}, {}, {}, level.enemies);
                capture_frame(renderer, (std::string("rover_") + map + ".bmp").c_str());
            }
            const auto copied = directory.path() / "reload.obj";
            std::filesystem::copy_file(mesh, copied);
            const auto before = models.load(copied, texture, RelayCore::render::TextureEncoding::linear);
            std::filesystem::last_write_time(
                copied,
                std::filesystem::last_write_time(copied) + std::chrono::seconds(1)
            );
            const auto after = models.load(copied, texture, RelayCore::render::TextureEncoding::linear);
            require(
                before != after && before->mesh.index_count() == after->mesh.index_count(),
                "Changed source must replace cache resource while old scenes retain theirs"
            );
            bool missing_rejected = false;
            try
            {
                static_cast<void>(
                    models.load(directory.path() / "missing.obj", texture, RelayCore::render::TextureEncoding::linear)
                );
            } catch (const std::exception& error)
            {
                missing_rejected = std::string(error.what()).find("missing.obj") != std::string::npos;
            }
            require(missing_rejected, "Missing model must identify its path");
            bool texture_rejected = false;
            try
            {
                static_cast<void>(
                    models.load(mesh, directory.path() / "missing.bmp", RelayCore::render::TextureEncoding::linear)
                );
            } catch (const std::exception& error)
            {
                texture_rejected = std::string(error.what()).find("missing.bmp") != std::string::npos;
            }
            require(texture_rejected, "Missing texture must identify its path");
            std::cout << "Static model: two maps, shared resource, reload and missing files passed\n";
        }
        const auto key = [&](SDL_Scancode code) {
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.scancode = code;
            game.on_event(event, services);
        };
        game.on_startup(services);
        renderer.set_diagnostics_visible(true);
        require(game.has_custom_ui() && !window.relative_mouse_mode(), "Startup must show menu and release mouse");

        const auto native_map = directory.path() / "native_collision.toml";
        RelayCore::test::write_native_collision_fixture(native_map);
        const auto native_map_name = native_map.string();
        for (const auto* map :
             {"levels/test_room.toml", "levels/rc022_reference.toml", native_map_name.c_str(), "levels/bench_relay.toml"
             })
        {
            config.gameplay.level_path = map;
            config.input.capture_mouse_on_start = std::string_view{map} == "levels/test_room.toml";
            game.begin_episode(false, services);
            require(!game.has_custom_ui() && window.relative_mouse_mode(), "New game failed to enter play");
            if (std::string_view{map} == "levels/test_room.toml")
            {
                key(SDL_SCANCODE_F1);
                require(!window.relative_mouse_mode(), "F1 failed to release the gameplay cursor");
                key(SDL_SCANCODE_ESCAPE);
                require(game.has_custom_ui() && !window.relative_mouse_mode(), "Pause mouse mode changed");
                key(SDL_SCANCODE_ESCAPE);
                require(!game.has_custom_ui() && !window.relative_mouse_mode(), "Resume recaptured a released cursor");
                key(SDL_SCANCODE_F1);
                require(window.relative_mouse_mode(), "F1 could not recapture after resume");

                auto distant_level = RelayGame::LevelSessionBuilder{config.gameplay}.build();
                distant_level.spawn_position = {1.0e8F, 1.0e8F, 1.0e8F};
                auto distant_session = RelayGame::detail::prepare_level_session(
                    config,
                    std::move(distant_level),
                    renderer.authoring_config(),
                    renderer.color_pipeline_mode(),
                    renderer.static_models()
                );
                const auto camera_before = services.camera().position();
                bool invalid_camera_rejected = false;
                try
                {
                    distant_session.runtime.prepare_level_session_activation(services);
                } catch (const std::invalid_argument&)
                {
                    invalid_camera_rejected = true;
                }
                require(
                    invalid_camera_rejected && services.camera().position() == camera_before
                        && window.relative_mouse_mode(),
                    "Unrepresentable session camera changed the active game"
                );
            }
            game.on_update(frame, services);
            if (std::string_view{map} == native_map_name)
            {
                auto moving = RelayGame::load_saved_game(progress_path);
                moving.player.position = {0, .001F, 2};
                moving.player.velocity = {0, 0, 8};
                game.return_to_menu(services);
                game.on_shutdown(services);
                RelayGame::write_saved_game(progress_path, moving);
                game.on_startup(services);
                renderer.set_diagnostics_visible(true);
                game.begin_episode(true, services);
                for (int i = 0; i < 60; ++i)
                    game.on_update(frame, services);
                require(
                    renderer.player_diagnostics().position.z > 3.5F,
                    "Native opening blocked standing player traversal"
                );
                renderer.begin_frame();
                game.on_render(frame, services);
                capture_frame(renderer, "native_collision_traversal.bmp");
            }
            if (std::string_view{map} == "levels/test_room.toml" || std::string_view{map} == native_map_name)
            {
                const auto camera_before_reload = services.camera().position();
                const auto config_path = config.source_path;
                config.source_path = directory.path() / "invalid-engine-config.toml";
                {
                    std::ofstream invalid_config{config.source_path};
                    invalid_config << "broken = [\n";
                }
                key(SDL_SCANCODE_F7);
                game.on_update({}, services);
                config.source_path = config_path;
                require(
                    !game.has_custom_ui() && window.relative_mouse_mode()
                        && services.camera().position() == camera_before_reload,
                    "Failed reload disturbed the active session or input capture"
                );
                require(
                    renderer.iteration_diagnostics().has_last_reload_result
                        && !renderer.iteration_diagnostics().last_reload_succeeded,
                    "Failed reload was not reported"
                );
            }
            if (std::string_view{map} == native_map_name)
            {
                const auto authored = read_file(native_map);
                auto broken = authored;
                const std::string reference = "collision/lab_bench.rccollision";
                broken.replace(broken.find(reference), reference.size(), "collision/missing.rccollision");
                std::ofstream{native_map, std::ios::binary} << broken;
                const auto source_path = config.source_path;
                config.source_path = directory.path() / "native-reload.toml";
                std::ofstream{config.source_path} << "[game]\nlevel_path = \"" << native_map.generic_string() << "\"\n";
                const auto before = services.camera().position();
                key(SDL_SCANCODE_F7);
                game.on_update({}, services);
                require(
                    !renderer.iteration_diagnostics().last_reload_succeeded
                        && renderer.iteration_diagnostics().last_reload_error.find("missing.rccollision")
                               != std::string::npos
                        && services.camera().position() == before && !game.has_custom_ui(),
                    "Missing collision product damaged the active native session"
                );
                std::ofstream{native_map, std::ios::binary} << authored;
                key(SDL_SCANCODE_F7);
                game.on_update({}, services);
                require(
                    renderer.iteration_diagnostics().last_reload_succeeded,
                    "Native session did not recover after restoring collision reference"
                );
                config.source_path = source_path;
            }
            const auto disk_before_snapshot = read_file(progress_path);
            key(SDL_SCANCODE_F9);
            game.on_update({}, services);
            require(renderer.iteration_diagnostics().has_saved_runtime_snapshot, "F9 did not capture encounter");
            const auto snapshot_camera = services.camera().position();
            const auto snapshot_forward = services.camera().forward();
            const auto snapshot_tick = renderer.runtime_diagnostics().simulation_tick;
            SDL_Event look{};
            look.type = SDL_EVENT_MOUSE_MOTION;
            look.motion.xrel = 50;
            game.on_event(look, services);
            game.on_update(frame, services);
            key(SDL_SCANCODE_F10);
            game.on_update({}, services);
            require(
                renderer.iteration_diagnostics().last_snapshot_succeeded
                    && services.camera().position() == snapshot_camera
                    && services.camera().forward() == snapshot_forward
                    && renderer.runtime_diagnostics().simulation_tick == snapshot_tick,
                "F10 did not restore the captured encounter"
            );
            game.on_update({}, services);
            require(read_file(progress_path) == disk_before_snapshot, "F9/F10 overwrote disk progress");
            key(SDL_SCANCODE_ESCAPE);
            const auto checkpoint = RelayGame::load_saved_game(progress_path);
            require(
                checkpoint.world.level_path == RelayCore::core::asset_path(map).string(),
                "New map retained old identity"
            );
            const auto paused_tick = renderer.runtime_diagnostics().simulation_tick;
            game.on_update(frame, services);
            require(game.has_custom_ui() && !window.relative_mouse_mode(), "Pause retained mouse capture");
            require(renderer.runtime_diagnostics().simulation_tick == paused_tick, "Pause advanced simulation");
            key(SDL_SCANCODE_ESCAPE);
            const auto campaign_camera = services.camera().position();
            const auto campaign_forward = services.camera().forward();
            const auto campaign_yaw = services.camera().yaw_radians();
            game.enter_editor(services);
            require(game.has_custom_ui() && !window.relative_mouse_mode(), "Editor retained gameplay input");
            const auto editor_checkpoint = RelayGame::load_saved_game(progress_path);
            for (int preview = 0; preview < 2; ++preview)
            {
                game.begin_editor_preview(services);
                require(!game.has_custom_ui(), "Editor preview did not start");
                game.on_update(frame, services);
                key(SDL_SCANCODE_F9);
                key(SDL_SCANCODE_F10);
                game.on_update({}, services);
                require(
                    !renderer.iteration_diagnostics().has_saved_runtime_snapshot,
                    "Editor preview leaked a campaign encounter snapshot"
                );
                game.enter_editor(services);
                require(game.has_custom_ui() && !window.relative_mouse_mode(), "Preview failed to return to editor");
            }
            const auto after_preview = RelayGame::load_saved_game(progress_path);
            require(
                after_preview.world.simulation_tick == editor_checkpoint.world.simulation_tick
                    && after_preview.player.position == editor_checkpoint.player.position
                    && after_preview.played_seconds == editor_checkpoint.played_seconds,
                "Editor preview overwrote campaign progress"
            );
            if (std::string_view{map} == "levels/test_room.toml")
            {
                services.camera().set_orientation(campaign_yaw + 1.5707963268F, 0.0F);
                auto incompatible_renderer = config.renderer;
                incompatible_renderer.camera.world_up = campaign_forward;
                renderer.commit_live_content_reload(
                    renderer.prepare_live_content_reload(incompatible_renderer, renderer.authoring_config())
                );
                game.return_from_editor(services);
                require(
                    game.has_custom_ui() && !window.relative_mouse_mode(),
                    "Failed editor return lost the editor or captured input"
                );
                RelayCore::log::flush();
                std::ifstream return_log{RelayCore::log::latest_log_path()};
                bool camera_error_reported = false;
                for (std::string line; std::getline(return_log, line);)
                    if (line.find("Return from editor: PerspectiveCamera forward and world_up") != std::string::npos)
                        camera_error_reported = true;
                require(camera_error_reported, "Failed editor return did not report the camera error");
                renderer.commit_live_content_reload(
                    renderer.prepare_live_content_reload(config.renderer, renderer.authoring_config())
                );
            }
            game.return_from_editor(services);
            require(
                !game.has_custom_ui() && services.camera().position() == campaign_camera,
                "Editor lost campaign camera"
            );
            require(
                renderer.runtime_diagnostics().simulation_tick == editor_checkpoint.world.simulation_tick,
                "Editor lost campaign simulation state"
            );
            if (std::string_view{map} == native_map_name)
            {
                game.transition_to({{}, native_map, "arrival", false}, services);
                require(
                    !game.has_custom_ui() && renderer.player_diagnostics().position.z < .05F,
                    "Native collision session transition did not activate its entry"
                );
            }
            game.return_to_menu(services);
            require(game.has_custom_ui() && !window.relative_mouse_mode(), "Menu retained gameplay input");
            require(renderer.runtime_diagnostics().level_name.empty(), "Menu retained old level diagnostics");
        }
        config.input.capture_mouse_on_start = true;

        const auto saved = RelayGame::load_saved_game(progress_path);
        config.gameplay.level_path = "levels/missing-06-test.toml";
        game.begin_episode(false, services);
        require(game.has_custom_ui() && !window.relative_mouse_mode(), "Failed load left menu or captured mouse");
        require(
            RelayGame::load_saved_game(progress_path).world.registry_signature == saved.world.registry_signature,
            "Failed level load damaged progress"
        );
        game.begin_episode(true, services);
        require(!game.has_custom_ui(), "Continue did not use saved map identity");
        auto incompatible = saved;
        ++incompatible.level_fingerprint;
        bool rejected = false;
        const auto before_failure = services.camera().position();
        try
        {
            static_cast<void>(RelayGame::detail::prepare_level_session(
                config,
                RelayGame::LevelSessionBuilder{config.gameplay}.build(saved.world.level_path),
                renderer.authoring_config(),
                renderer.color_pipeline_mode(),
                renderer.static_models(),
                &incompatible
            ));
        } catch (const std::exception&)
        {
            rejected = true;
        }
        require(
            rejected && !game.has_custom_ui() && services.camera().position() == before_failure,
            "Incompatible save damaged live session"
        );
        game.on_shutdown(services);
        require(!window.relative_mouse_mode(), "Shutdown retained mouse capture");
        game.on_startup(services);
        {
            const auto prior_save = read_file(progress_path);
            auto* context = Rml::GetContext("player");
            auto* menu = context->GetDocument("menu");
            auto* confirmation = menu->GetElementById("confirmation");
            game.on_ui(services);
            menu->GetElementById("campaign-start")->DispatchEvent("click", {});
            game.on_update({}, services);
            game.on_ui(services);
            context->Update();
            require(confirmation->IsVisible(), "New game did not ask before replacing the save");

            SDL_Event escape{};
            escape.type = SDL_EVENT_KEY_DOWN;
            escape.key.scancode = SDL_SCANCODE_ESCAPE;
            game.on_event(escape, services);
            game.on_ui(services);
            context->Update();
            require(!confirmation->IsVisible(), "Escape left the new-game confirmation open");

            // Reopen, queue a click, then cancel before the next game update handles that click.
            menu->GetElementById("campaign-start")->DispatchEvent("click", {});
            game.on_update({}, services);
            game.on_ui(services);
            context->Update();
            require(confirmation->IsVisible(), "Could not reopen the new-game confirmation");
            const auto prior_level_path = config.gameplay.level_path;
            config.gameplay.level_path = saved.world.level_path;
            auto* confirm = confirmation->GetChild(1);
            require(
                confirm && confirm->GetAttribute<Rml::String>("data-action", "") == "confirm",
                "Could not find the new-game confirmation button"
            );
            confirm->DispatchEvent("click", {});
            game.on_event(escape, services);
            game.on_update({}, services);
            config.gameplay.level_path = prior_level_path;
            require(game.has_custom_ui() && !window.relative_mouse_mode(), "Canceling a restart left the main menu");
            require(read_file(progress_path) == prior_save, "Canceling a restart modified the saved game");
        }
        game.begin_episode(true, services);
        require(!game.has_custom_ui(), "Restart failed to restore saved map");
        game.on_shutdown(services);

        std::ofstream(progress_path) << "format_version = 99\n";
        game.on_startup(services);
        game.begin_episode(true, services);
        require(game.has_custom_ui() && !window.relative_mouse_mode(), "Unsupported save started a session");
        game.on_shutdown(services);
        std::string saved_text;
        std::ifstream saved_file{progress_path};
        std::getline(saved_file, saved_text);
        require(saved_text == "format_version = 99", "Unsupported save was overwritten");
        {
            const auto prior_level_path = config.gameplay.level_path;
            config.gameplay.level_path = saved.world.level_path;
            auto backup = saved;
            backup.played_seconds = 42;
            for (const bool incompatible : {false, true})
            {
                const auto profile = directory.path() / (incompatible ? "retry-continue" : "restored-in-menu");
                const auto progress = profile / "progress.toml";
                if (incompatible)
                {
                    auto rejected_save = backup;
                    ++rejected_save.level_fingerprint;
                    RelayGame::write_saved_game(progress, rejected_save);
                }

                RelayGame::DemoGame recovering{profile};
                recovering.on_startup(services);
                auto* context = Rml::GetContext("player");
                auto* menu = context->GetDocument("menu");
                const auto draw_menu = [&] {
                    recovering.on_ui(services);
                    context->Update();
                };
                const auto click = [&](const char* id) {
                    menu->GetElementById(id)->DispatchEvent("click", {});
                    recovering.on_update({}, services);
                    draw_menu();
                };
                draw_menu();
                if (incompatible)
                {
                    const auto before_failure = read_file(progress);
                    click("continue");
                    require(
                        recovering.has_custom_ui() && read_file(progress) == before_failure,
                        "Failed Continue entered gameplay or rewrote the save"
                    );
                }

                RelayGame::write_saved_game(progress, backup);
                const auto restored_file = read_file(progress);
                if (!incompatible)
                {
                    click("campaign-start");
                    require(
                        recovering.has_custom_ui() && menu->GetElementById("confirmation")->IsVisible()
                            && read_file(progress) == restored_file,
                        "New game overwrote progress restored while the menu was open"
                    );
                    SDL_Event escape{};
                    escape.type = SDL_EVENT_KEY_DOWN;
                    escape.key.scancode = SDL_SCANCODE_ESCAPE;
                    recovering.on_event(escape, services);
                    draw_menu();
                }
                require(!menu->GetElementById("continue")->HasAttribute("disabled"), "Restored save cannot be retried");
                click("continue");
                require(
                    !recovering.has_custom_ui() && read_file(progress) == restored_file,
                    "Continue did not use the repaired save without rewriting it"
                );
                recovering.on_shutdown(services);
            }
            config.gameplay.level_path = prior_level_path;
        }
        std::cout << "game_lifecycle=passed (two maps, pause/menu, preview isolation, failed load, restart)\n";
        {
            const auto a = RelayCore::core::asset_path("levels/foundation_intake.toml");
            const auto b = RelayCore::core::asset_path("levels/foundation_pump.toml");
            const auto campaign_dir = directory.path() / "campaign";
            const auto campaign_path = campaign_dir / "progress.toml";
            RelayGame::GameWorldRuntime seed;
            seed.load_level_session(config, RelayGame::LevelSessionBuilder{config.gameplay}.build(a));
            auto start = seed.capture_saved_game(42, true);
            start.player.position = {0, .01F, 6.2F};
            start.world.inventory_item_ids = {"service_key"};
            start.world.player_combat.health = 73;
            start.world.doors[0].open_fraction = 1;
            start.world.doors[0].state = RelayCore::gameplay::DoorState::Open;
            start.world.usables[0].consumed = true;
            start.world.mission = {true, true, 3};
            start.instructions = {{"foundation_intake/intake_probe/success/open", "Щуп", "Каретка освобождена."}};
            RelayGame::write_saved_game(campaign_path, start);
            RelayGame::DemoGame campaign{campaign_dir};
            campaign.on_startup(services);
            campaign.begin_episode(true, services);
            require(window.relative_mouse_mode(), "Continuing from the main menu did not use fresh capture");
            SDL_Event release_capture{};
            release_capture.type = SDL_EVENT_KEY_DOWN;
            release_capture.key.scancode = SDL_SCANCODE_F1;
            campaign.on_event(release_capture, services);
            require(!window.relative_mouse_mode(), "F1 did not release the cursor before the level exit");
            campaign.on_update(frame, services);
            auto pump = RelayGame::load_saved_game(campaign_path);
            require(!window.relative_mouse_mode(), "The authored level exit recaptured the released cursor");
            renderer.begin_frame();
            campaign.on_render(frame, services);
            capture_frame(renderer, "campaign_pump.bmp");
            const auto require_service_key_in_hud = [&] {
                campaign.on_ui(services);
                auto* context = Rml::GetContext("player");
                context->Update();
                const auto* inventory = context->GetDocument("hud")->GetElementById("inventory");
                require(
                    inventory && inventory->IsVisible(true) && inventory->GetInnerRML() == "Сервисный ключ",
                    "Pump HUD did not show the carried service key"
                );
            };
            require_service_key_in_hud();
            auto pump_session = RelayGame::LevelSessionBuilder{config.gameplay}.build(b);
            auto carried_inventory = pump.world.inventory_item_ids;
            std::vector<std::string> activated, signaled;
            const auto control =
                std::ranges::find(pump_session.usables, "pump_control", &RelayCore::gameplay::RuntimeUsable::name);
            require(control != pump_session.usables.end(), "Pump startup control is missing");
            require(
                RelayGame::apply_usable_interaction(
                    pump_session.usables[0],
                    pump_session.doors,
                    pump_session.usables,
                    carried_inventory,
                    activated,
                    signaled
                )
                        .kind
                    == RelayCore::gameplay::UseInteractionOutcome::Locked,
                "Pump exit opened before equipment startup"
            );
            for (std::string_view name :
                 {"pump_i_intake",
                  "pump_i_bleed",
                  "pump_i_bleed",
                  "pump_i_start",
                  "pump_ii_bleed",
                  "pump_ii_bleed",
                  "pump_ii_start"})
            {
                const auto local =
                    std::ranges::find(pump_session.usables, name, &RelayCore::gameplay::RuntimeUsable::name);
                require(local != pump_session.usables.end(), "Pump line control is missing");
                require(
                    RelayGame::apply_usable_interaction(
                        *local,
                        pump_session.doors,
                        pump_session.usables,
                        carried_inventory,
                        activated,
                        signaled
                    )
                        .primary_applied,
                    "Pump line did not accept its preparation sequence"
                );
            }
            require(
                RelayGame::apply_usable_interaction(
                    *control,
                    pump_session.doors,
                    pump_session.usables,
                    carried_inventory,
                    activated,
                    signaled
                )
                    .primary_applied,
                "Key carried from intake did not start the pumps"
            );
            require(
                RelayGame::apply_usable_interaction(
                    pump_session.usables[0],
                    pump_session.doors,
                    pump_session.usables,
                    carried_inventory,
                    activated,
                    signaled
                )
                    .primary_applied,
                "Key carried from the first map did not operate the second map panel"
            );
            require(std::filesystem::path(pump.world.level_path) == b, "Exit did not change map");
            require(
                pump.world.player_combat.health == 73
                    && pump.world.inventory_item_ids == start.world.inventory_item_ids,
                "Transition lost health or inventory"
            );
            require(
                pump.flashlight && pump.played_seconds >= 42 && pump.visited_levels.size() == 1,
                "Transition lost campaign state"
            );
            campaign.enter_editor(services);
            campaign.begin_editor_preview(services);
            campaign.enter_editor(services);
            campaign.return_from_editor(services);
            campaign.return_to_menu(services);
            campaign.on_shutdown(services);
            campaign.on_startup(services);
            campaign.begin_episode(true, services);
            require(!campaign.has_custom_ui(), "Campaign continue failed");
            require_service_key_in_hud();
            SDL_Event escape{};
            escape.type = SDL_EVENT_KEY_DOWN;
            escape.key.scancode = SDL_SCANCODE_ESCAPE;
            campaign.on_event(escape, services);
            campaign.on_ui(services);
            auto* context = Rml::GetContext("player");
            context->Update();
            auto* menu = context->GetDocument("menu");
            require(
                menu->GetElementById("menu-title")->GetInnerRML() == "Насосная сектора 02"
                    && menu->GetElementById("mission-history-button")->IsVisible(true)
                    && !menu->GetElementById("mission-history-list")->IsVisible(true)
                    && menu->GetElementById("pause-objective")->IsVisible(true)
                    && menu->GetElementById("pause-objective-title")->GetInnerRML()
                           == "Задача 1/3: Откройте подачу воды насоса I"
                    && menu->GetElementById("pause-objective-detail")->GetInnerRML().find("нижней площадке")
                           != std::string::npos,
                "Pause did not identify the current campaign chapter and its live objective"
            );
            campaign.on_event(escape, services);
            require(!campaign.has_custom_ui(), "Checking the objective did not return to gameplay");
            const RelayGame::LevelExit back{{}, a, "return", false};
            campaign.transition_to(back, services);
            auto returned = RelayGame::load_saved_game(campaign_path);
            campaign.on_update(frame, services);
            renderer.begin_frame();
            campaign.on_render(frame, services);
            capture_frame(renderer, "campaign_intake.bmp");
            require(
                std::filesystem::path(RelayGame::load_saved_game(campaign_path).world.level_path) == a,
                "Return entry immediately bounced into another transition"
            );
            require(
                std::filesystem::path(returned.world.level_path) == a
                    && returned.world.doors[0].state == RelayCore::gameplay::DoorState::Open,
                "Returning to map lost its door state"
            );
            require(
                returned.world.usables[0].consumed && returned.world.mission.completed,
                "Returning restored pickup or forgot mission"
            );
            require(
                returned.player.position.z == 5.35F && returned.world.player_combat.health == 73,
                "Return entry or health is incorrect"
            );
            campaign.on_event(escape, services);
            campaign.on_ui(services);
            context->Update();
            auto* history_button = menu->GetElementById("mission-history-button");
            auto* history_list = menu->GetElementById("mission-history-list");
            require(
                history_button->IsVisible(true) && history_button->GetInnerRML().find("3/3") != std::string::npos
                    && !history_list->IsVisible(true),
                "Returning to Intake did not restore its completed journal"
            );
            const auto before_reading = read_file(campaign_path);
            const auto write_time = std::filesystem::last_write_time(campaign_path);
            history_button->Click();
            campaign.on_update({}, services);
            campaign.on_ui(services);
            context->Update();
            require(
                history_list->IsVisible(true)
                    && history_list->GetInnerRML().find("1. Получить ключ насосной") != std::string::npos
                    && history_list->GetInnerRML().find("3. Перейти к насосам") != std::string::npos
                    && history_list->GetInnerRML().find("Каретка освобождена.") != std::string::npos
                    && read_file(campaign_path) == before_reading
                    && std::filesystem::last_write_time(campaign_path) == write_time,
                "The journal omitted a completed step or changed the save while reading"
            );
            campaign.on_event(escape, services);
            campaign.on_ui(services);
            context->Update();
            require(
                !history_list->IsVisible(true) && campaign.has_custom_ui(),
                "Esc left Pause before closing journal"
            );
            campaign.on_event(escape, services);
            const auto camera_before_failed_transition = services.camera().position();
            campaign.transition_to({{}, directory.path() / "absent-map.toml", "arrival", true}, services);
            require(campaign.has_custom_ui(), "Failed transition must pause with its error");
            require(
                services.camera().position() == camera_before_failed_transition,
                "Failed transition changed the active camera"
            );
            require(
                RelayGame::load_saved_game(campaign_path).world.level_path == returned.world.level_path,
                "Failed transition changed saved map"
            );
            RelayCore::log::flush();
            std::ifstream transition_log{RelayCore::log::latest_log_path()};
            std::string transition_error;
            for (std::string line; std::getline(transition_log, line);)
                if (line.find("Переход из '") != std::string::npos)
                    transition_error = line;
            require(
                transition_error.find(returned.world.level_path) != std::string::npos
                    && transition_error.find((directory.path() / "absent-map.toml").string()) != std::string::npos
                    && transition_error.find("вход 'arrival'") != std::string::npos,
                "Failed transition lost its source, destination, or entry"
            );
            const auto transitions = read_file(RelayCore::log::latest_log_path());
            require(
                transitions.find("Level transition success: reason=level_exit") != std::string::npos,
                "Committed transition has no success event"
            );
            const auto failed_event = transitions.rfind("Level transition failed: reason=completion_exit");
            require(failed_event != std::string::npos, "Failed transition has no failure event");
            const auto failed_line =
                transitions.substr(failed_event, transitions.find('\n', failed_event) - failed_event);
            require(
                failed_line.find("active='" + returned.world.level_path + "'") != std::string::npos
                    && failed_line.find("duration_ms=") != std::string::npos
                    && failed_line.find("absent-map.toml") != std::string::npos,
                "Failed transition lost retained runtime, duration, or destination"
            );
            campaign.on_shutdown(services);

            const auto save_failure_dir = directory.path() / "save_failure";
            const auto save_failure_path = save_failure_dir / "progress.toml";
            RelayGame::write_saved_game(save_failure_path, start);
            RelayGame::DemoGame save_failure{save_failure_dir};
            save_failure.on_startup(services);
            save_failure.begin_episode(true, services);
            require(!save_failure.has_custom_ui(), "Save-failure scenario did not start the campaign");
            const auto blocked_temp_path = save_failure_path.string() + ".tmp";
            std::filesystem::create_directory(blocked_temp_path);
            save_failure.transition_to({{}, b, "arrival", false}, services);
            require(!save_failure.has_custom_ui(), "Failed progress write incorrectly cancelled the level transition");
            const auto write_failure_log = read_file(RelayCore::log::latest_log_path());
            const auto committed = write_failure_log.rfind("Level transition success: reason=level_exit");
            require(
                committed != std::string::npos
                    && write_failure_log.find("active='" + b.string() + "'", committed) != std::string::npos,
                "Save write failure hid the committed destination"
            );
            require(window.relative_mouse_mode(), "Failed progress write lost input capture on the new level");
            require(
                std::filesystem::path(RelayGame::load_saved_game(save_failure_path).world.level_path) == a,
                "Failed progress write replaced the previous disk save"
            );
            std::filesystem::remove(blocked_temp_path);
            const RelayCore::FrameInfo retry_frame{.delta_seconds = 1.0 / 60.0};
            for (int i = 0; i < 30; ++i)
                save_failure.on_update(retry_frame, services);
            require(
                std::filesystem::path(RelayGame::load_saved_game(save_failure_path).world.level_path) == a,
                "Failed arrival write was retried without a delay"
            );
            for (int i = 0; i < 120; ++i)
                save_failure.on_update(retry_frame, services);
            require(
                std::filesystem::path(RelayGame::load_saved_game(save_failure_path).world.level_path) == b,
                "Progress did not recover during play after a transient arrival write failure"
            );
            save_failure.return_to_menu(services);
            save_failure.on_shutdown(services);

            RelayGame::LevelEditor editor;
            editor.enter(RelayGame::LevelSessionBuilder{config.gameplay}.build(a).level, services);
            editor.new_map(services, true);
            const auto editor_maps = directory.path() / "editor_maps";
            std::filesystem::create_directories(editor_maps);
            editor.save_map(editor_maps / "room_a.toml", services);
            editor.new_map(services);
            const auto dirty_fingerprint = RelayGame::fingerprint_level(editor.document().level());
            bool protected_changes = false;
            try
            {
                editor.open_map(editor_maps / "room_a.toml", services);
            } catch (const std::exception&)
            {
                protected_changes = true;
            }
            require(protected_changes && editor.document().dirty(), "Map switch discarded unsaved document");
            editor.leave(services);
            editor.resume(services);
            require(
                RelayGame::fingerprint_level(editor.document().level()) == dirty_fingerprint
                    && editor.document().dirty(),
                "Preview return lost unsaved document"
            );
            editor.save_map(editor_maps / "room_b.toml", services);
            const auto relocated_editor_maps = directory.path() / "relocated_editor_maps";
            std::filesystem::rename(editor_maps, relocated_editor_maps);
            editor.open_map(relocated_editor_maps / "room_a.toml", services);
            require(
                editor.save_path() == relocated_editor_maps / "room_a.toml",
                "Editor did not adopt the moved map folder"
            );
            renderer.begin_frame();
            editor.render(frame, services);
            if (renderer.begin_ui(frame, audio, true))
            {
                editor.draw_ui(services);
                renderer.end_ui();
            }

            capture_frame(renderer, "editor_workshop.bmp");

            const auto sample = RelayCore::core::asset_path("levels/foundation_intake.toml");
            const auto user_copy = relocated_editor_maps / sample.filename();
            const auto original_sample = read_file(sample);
            auto existing_copy = original_sample;
            constexpr std::string_view original_label = "Открыть технический проход";
            const auto label = existing_copy.find(original_label);
            require(label != std::string::npos, "Intake sample is missing the authored panel label");
            existing_copy.replace(label, original_label.size(), "Пользовательская версия");
            std::ofstream{user_copy, std::ios::binary} << existing_copy;

            editor.open_map(sample, services);
            require(editor.save_path() == user_copy, "Sample did not target the expected user copy");
            editor.leave(services);
            editor.resume(services);
            bool overwrite_rejected = false;
            try
            {
                editor.save_map(editor.save_path(), services);
            } catch (const std::exception& error)
            {
                overwrite_rejected = std::string_view{error.what()}.find("Сохранить как") != std::string_view::npos;
            }
            require(overwrite_rejected && read_file(user_copy) == existing_copy, "Sample Save overwrote a user map");

            editor.open_map(user_copy, services);
            editor.save_map(editor.save_path(), services);
            require(
                read_file(user_copy).find("Пользовательская версия") != std::string::npos,
                "Saving the opened user map lost its authoring"
            );
            editor.open_map(sample, services);
            editor.save_map(editor.save_path(), services, true);
            require(
                read_file(user_copy).find("Пользовательская версия") == std::string::npos
                    && read_file(sample) == original_sample,
                "Explicitly replacing the user copy did not preserve the original sample"
            );

            editor.open_map(native_map, services, true);
            editor.set_collision_debug_visible(true);
            services.camera().set_position({0, 1.0F, -1});
            services.camera().set_orientation(1.5707963268F, 0);
            for (int i = 0; i < 2; ++i)
            {
                renderer.begin_frame();
                editor.render(frame, services);
                if (renderer.begin_ui(frame, audio, true))
                {
                    editor.draw_ui(services);
                    renderer.end_ui();
                }
            }
            capture_frame(renderer, "editor_collision_opening.bmp");
            services.camera().set_position({1.05F, 1.0F, -1});
            for (int i = 0; i < 2; ++i)
            {
                renderer.begin_frame();
                editor.render(frame, services);
                if (renderer.begin_ui(frame, audio, true))
                {
                    editor.draw_ui(services);
                    renderer.end_ui();
                }
            }
            capture_frame(renderer, "editor_collision_support.bmp");
            ImGui::GetIO().AddMousePosEvent(320, 240);
            for (int i = 0; i < 4; ++i)
            {
                if (i == 1)
                    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
                if (i == 2)
                    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
                renderer.begin_frame();
                editor.render(frame, services);
                if (renderer.begin_ui(frame, audio, true))
                {
                    editor.draw_ui(services);
                    renderer.end_ui();
                }
            }
            require(
                editor.document().selection() == RelayGame::EditorSelection{true, 2},
                "Editor collision picking lost mesh authored identity"
            );
            capture_frame(renderer, "editor_collision_selected.bmp");
            editor.save_map(directory.path() / "native_editor_saved.toml", services);
            require(
                RelayGame::LevelSessionBuilder{config.gameplay}.build(editor.save_path()).physics_fixture != nullptr,
                "Editor collision overlay/save lost native collision product"
            );
            editor.shutdown();
            std::cout << "0.8/0.9: editor map roundtrip and campaign A -> B -> restart -> A passed\n";
        }
        {
            const auto intake = RelayCore::core::asset_path("levels/foundation_intake.toml");
            const auto pump = RelayCore::core::asset_path("levels/foundation_pump.toml");
            auto reload_config = config;
            reload_config.source_path = directory.path() / "live-reload.toml";
            reload_config.gameplay.level_path = intake.string();
            RelayCore::EngineServices reload_services{reload_config, window, renderer, audio, running};
            RelayGame::DemoGame reload_game{directory.path() / "live_reload"};
            reload_game.on_startup(reload_services);
            renderer.set_diagnostics_visible(true);
            reload_game.begin_episode(false, reload_services);
            require(
                renderer.runtime_diagnostics().level_path == intake.string(),
                "Reload scenario did not start on intake"
            );

            {
                std::ofstream file{reload_config.source_path};
                file << "[window]\nwidth = 1920\n[audio]\nenabled = true\n"
                        "[input]\nmove_speed = 7.25\n[game]\nlevel_path = \"levels/foundation_pump.toml\"\n"
                        "[game.controls]\nuse = \"Q\"\n";
            }
            SDL_Event reload_key{};
            reload_key.type = SDL_EVENT_KEY_DOWN;
            reload_key.key.scancode = SDL_SCANCODE_F1;
            reload_game.on_event(reload_key, reload_services);
            require(!window.relative_mouse_mode(), "F1 did not release the cursor before F7");
            reload_key.key.scancode = SDL_SCANCODE_F7;
            reload_game.on_event(reload_key, reload_services);
            reload_game.on_update(frame, reload_services);
            require(
                renderer.runtime_diagnostics().level_path == intake.string()
                    && renderer.interaction_diagnostics().use_binding_label == "Q",
                "Reload changed the active map or ignored the new binding"
            );
            require(!window.relative_mouse_mode(), "F7 recaptured the released cursor");
            require(
                reload_services.config().input.move_speed == 7.25F
                    && reload_services.config().gameplay.level_path == "levels/foundation_pump.toml"
                    && reload_services.config().window.width == 640 && !reload_services.config().audio.enabled,
                "Reload did not retain effective settings or changed startup-only settings"
            );

            std::ofstream(reload_config.source_path) << "broken = [\n";
            reload_game.on_event(reload_key, reload_services);
            reload_game.on_update(frame, reload_services);
            require(
                !renderer.iteration_diagnostics().last_reload_succeeded
                    && reload_services.config().input.move_speed == 7.25F
                    && renderer.runtime_diagnostics().level_path == intake.string(),
                "Failed reload changed effective settings or the active map"
            );
            require(!window.relative_mouse_mode(), "Failed F7 recaptured the released cursor");

            reload_game.transition_to({{}, pump, "arrival", false}, reload_services);
            require(
                renderer.runtime_diagnostics().level_path == pump.string()
                    && renderer.interaction_diagnostics().use_binding_label == "Q",
                "Transition did not use the reloaded gameplay settings"
            );
            reload_game.enter_editor(reload_services);
            reload_game.begin_editor_preview(reload_services);
            require(
                renderer.interaction_diagnostics().use_binding_label == "Q",
                "Editor preview did not use the reloaded gameplay settings"
            );
            reload_game.return_to_menu(reload_services);
            require(!window.relative_mouse_mode(), "Returning to the menu captured the cursor");
            reload_game.begin_episode(false, reload_services);
            require(window.relative_mouse_mode(), "New game inherited the outgoing session's released cursor");
            require(
                renderer.runtime_diagnostics().level_path == pump.string()
                    && renderer.interaction_diagnostics().use_binding_label == "Q",
                "New Game did not use the reloaded start map and controls"
            );
            reload_game.on_shutdown(reload_services);
        }
        {
            const auto pump = RelayCore::core::asset_path("levels/foundation_pump.toml");
            const auto intake = RelayCore::core::asset_path("levels/foundation_intake.toml");
            const auto staged_intake = directory.path() / "named_reload_intake.toml";
            const auto authored = read_file(intake);
            std::ofstream{staged_intake, std::ios::binary} << authored;

            auto reload_config = config;
            reload_config.source_path = directory.path() / "named-reload.toml";
            reload_config.gameplay.level_path = pump.string();
            std::ofstream{reload_config.source_path} << "[game]\nlevel_path = \"levels/foundation_pump.toml\"\n";
            RelayCore::EngineServices reload_services{reload_config, window, renderer, audio, running};
            const auto profile = directory.path() / "named_reload";
            const auto progress_path = profile / "progress.toml";
            RelayGame::DemoGame reload_game{profile};
            reload_game.on_startup(reload_services);
            renderer.set_diagnostics_visible(true);
            reload_game.begin_episode(false, reload_services);
            const auto session = RelayGame::LevelSessionBuilder{reload_config.gameplay}.build(pump);
            const auto back = std::ranges::find(session.exits, "return", &RelayGame::LevelExit::entry);
            require(back != session.exits.end() && back->destination == intake, "Authored Pump return exit not found");
            auto exit = *back;
            exit.destination = staged_intake; // A copy lets the test remove the named marker without editing assets.
            reload_game.transition_to(std::move(exit), reload_services);

            const auto entry_position = reload_services.camera().position();
            const auto entry_forward = reload_services.camera().forward();
            require(
                entry_position.z == 5.35F && entry_forward.z < -.99F,
                "Authored Intake return entry did not spawn at the expected pose"
            );
            const auto send_key = [&](SDL_Scancode scancode) {
                SDL_Event key{};
                key.type = SDL_EVENT_KEY_DOWN;
                key.key.scancode = scancode;
                reload_game.on_event(key, reload_services);
            };
            const auto reload = [&] {
                send_key(SDL_SCANCODE_F7);
                reload_game.on_update({}, reload_services);
            };
            const auto disk_before = read_file(progress_path);
            reload();
            require(
                renderer.iteration_diagnostics().last_reload_succeeded
                    && reload_services.camera().position() == entry_position
                    && reload_services.camera().forward() == entry_forward,
                "F7 discarded the authored return entry or facing"
            );
            require(read_file(progress_path) == disk_before, "F7 wrote over the campaign checkpoint");
            send_key(SDL_SCANCODE_ESCAPE);
            const auto checkpoint = RelayGame::load_saved_game(progress_path);
            require(
                checkpoint.level_entry == "return" && checkpoint.visited_levels.size() == 1
                    && checkpoint.visited_levels.front().world.level_path == pump.string(),
                "F7 cleared the saved return entry or added a campaign transition"
            );
            send_key(SDL_SCANCODE_ESCAPE);

            auto renamed = authored;
            constexpr std::string_view return_property = "targetname = \"return\"";
            const auto marker = renamed.find(return_property);
            require(marker != std::string::npos, "Could not find the authored return entry property");
            renamed.replace(marker, return_property.size(), "targetname = \"renamed_return\"");
            std::ofstream{staged_intake, std::ios::binary} << renamed;
            const auto checkpoint_bytes = read_file(progress_path);
            reload();
            require(
                !renderer.iteration_diagnostics().last_reload_succeeded
                    && renderer.iteration_diagnostics().last_reload_error.find("missing level_entry 'return'")
                           != std::string::npos
                    && reload_services.camera().position() == entry_position && !reload_game.has_custom_ui(),
                "F7 with a missing return entry changed the live session or hid the error"
            );
            require(read_file(progress_path) == checkpoint_bytes, "Failed F7 rewrote the campaign checkpoint");
            std::ofstream{staged_intake, std::ios::binary} << authored;
            reload();
            require(
                renderer.iteration_diagnostics().last_reload_succeeded
                    && reload_services.camera().position() == entry_position,
                "Live reload did not recover after restoring the authored return entry"
            );
            reload_game.on_shutdown(reload_services);
        }
        {
            auto pin_config = config;
            pin_config.source_path = directory.path() / "inspector-reload.toml";
            std::ofstream{pin_config.source_path} << "[game]\nlevel_path = \"levels/foundation_intake.toml\"\n";
            RelayCore::EngineServices pin_services{pin_config, window, renderer, audio, running};
            const auto map = directory.path() / "inspector-intake.toml";
            const auto authored = read_file(RelayCore::core::asset_path("levels/foundation_intake.toml"));
            std::ofstream{map, std::ios::binary} << authored;
            auto level = RelayGame::LevelSessionBuilder{pin_config.gameplay}.build(map);
            level.spawn_position = {0, .01F, 1.7F};
            RelayGame::GameWorldRuntime runtime;
            RelayGame::WorldSceneRenderer scene;
            RelayCore::render::IterationDiagnostics iteration;
            std::optional<RelayGame::EncounterSnapshot> snapshot;
            float played = 0, scene_time = 0;
            bool flashlight = false;
            const RelayGame::detail::DemoGameRuntimeState
                state{runtime, scene, iteration, snapshot, played, scene_time, flashlight};
            auto prepared = RelayGame::detail::prepare_level_session(
                pin_config,
                std::move(level),
                renderer.authoring_config(),
                renderer.color_pipeline_mode(),
                renderer.static_models()
            );
            prepared.runtime.prepare_level_session_activation(pin_services, true);
            RelayGame::detail::replace_level_session(state, std::move(prepared), pin_services);
            const bool visualize = renderer.inspector_visualization_enabled();
            if (!visualize)
                renderer.toggle_inspector_visualization_enabled();
            const auto key = [&](SDL_Scancode scancode) {
                SDL_Event event{};
                event.type = SDL_EVENT_KEY_DOWN;
                event.key.scancode = scancode;
                runtime.on_event(event, pin_services);
                runtime.update({}, pin_services);
                runtime.publish_diagnostics(renderer);
                return runtime.consume_iteration_command_requests();
            };
            const auto reload = [&] {
                require(key(SDL_SCANCODE_F7).reload_level, "F7 did not request a live reload");
                return RelayGame::detail::reload_live_content(state, pin_services);
            };
            const auto source = [&] {
                return RelayCore::debug::build_primary_inspector_source_location(renderer.inspector_diagnostics());
            };
            static_cast<void>(key(SDL_SCANCODE_F5));
            require(
                renderer.inspector_diagnostics().pinned && renderer.inspector_diagnostics().name == "intake_door",
                "F5 did not pin the authored intake door"
            );
            const auto before = source();
            require(before.valid(), "Pinned door has no source location");
            require(
                reload() && renderer.inspector_diagnostics().pinned && source().line == before.line,
                "Unchanged F7 lost the original inspector pin"
            );
            std::ofstream{map, std::ios::binary} << "# Move source locations without moving the door.\n" << authored;
            require(
                reload() && renderer.inspector_diagnostics().pinned
                    && renderer.inspector_diagnostics().name == "intake_door" && source().file_path == before.file_path
                    && source().line == before.line + 1,
                "F7 did not update the source line for the still-pinned door"
            );
            std::ofstream{map, std::ios::binary} << "broken = [\n";
            require(
                !reload() && renderer.inspector_diagnostics().pinned && source().line == before.line + 1,
                "Failed F7 changed the active inspector pin"
            );
            if (!visualize)
                renderer.toggle_inspector_visualization_enabled();
            runtime.shutdown(pin_services);
            scene.shutdown();
        }
        for (const bool native_collision : {false, true})
        {
            auto death_config = config;
            death_config.gameplay.level_path =
                native_collision ? native_map_name
                                 : RelayCore::core::asset_path("levels/power_restoration.toml").string();
            RelayCore::EngineServices death_services{death_config, window, renderer, audio, running};
            const auto session = RelayGame::LevelSessionBuilder{death_config.gameplay}.build();
            RelayGame::GameWorldRuntime seed;
            seed.load_level_session(death_config, session);
            seed.debug_set_player_position(native_collision ? glm::vec3{2.5F, .03F, 0} : glm::vec3{6.8F, .01F, 18});
            auto save = seed.capture_saved_game(60, true);
            save.world.player_combat.health = 1;
            const auto user_path = directory.path() / (native_collision ? "native_death_continue" : "death_continue");
            std::filesystem::create_directories(user_path);
            RelayGame::write_saved_game(user_path / "progress.toml", save);
            RelayGame::DemoGame dying{user_path};
            dying.on_startup(death_services);
            dying.begin_episode(true, death_services);
            for (int i = 0; i < 20 && renderer.player_diagnostics().alive; ++i)
                dying.on_update(frame, death_services);
            require(!renderer.player_diagnostics().alive, "Hazard did not cause the test death");
            dying.return_to_menu(death_services);
            dying.on_shutdown(death_services);
            const auto dead = RelayGame::load_saved_game(user_path / "progress.toml");
            require(dead.world.player_combat.deaths == 1, "Quitting while dead discarded the latest world state");
            require(!dead.world.player_combat.alive, "Death continuation must retain its pending respawn");
            RelayGame::DemoGame continued{user_path};
            continued.on_startup(death_services);
            continued.begin_episode(true, death_services);
            for (int i = 0; i < 120; ++i)
                continued.on_update(frame, death_services);
            require(renderer.player_diagnostics().alive, "Continue from death did not respawn");
            continued.return_to_menu(death_services);
            const auto alive = RelayGame::load_saved_game(user_path / "progress.toml");
            require(
                alive.world.player_combat.deaths == 1 && alive.world.player_combat.health == 100,
                "Continue lost the death count or restored damaged health"
            );
            require(
                glm::distance(alive.player.position, session.spawn_position) < .05F,
                "Continue from death did not return to the entrance"
            );
            continued.on_shutdown(death_services);
        }
    } catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    RelayCore::log::shutdown();
    SDL_Quit();
    return result;
}
