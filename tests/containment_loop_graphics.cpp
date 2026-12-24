#include "relaycore/app/engine_services.h"
#include "relaycore/audio/audio_system.h"
#include "relaycore/core/engine_config.h"
#include "relaycore/core/log.h"
#include "relaycore/core/paths.h"
#include "relaycore/platform/window.h"
#include "relaycore/render/renderer.h"
#include "relaygame/game_world_runtime.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/player_settings.h"
#include "relaygame/world_scene_renderer.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>

#include "scoped_temp_directory.h"

int main(int argc, char** argv)
{
    auto phase_started = std::chrono::steady_clock::now();
    const auto phase = [&](const char* name) {
        const auto now = std::chrono::steady_clock::now();
        std::cout << "test_phase=" << name
                  << "; wall_ms=" << std::chrono::duration<double, std::milli>(now - phase_started).count() << '\n';
        phase_started = now;
    };
    if (!SDL_Init(SDL_INIT_VIDEO))
        return 77;
    int result = 0;
    const auto directory = std::filesystem::current_path() / "containment-captures";
    std::filesystem::create_directories(directory);
    RelayCore::log::init({.logs_directory = (directory / "logs").string(), .enable_timestamped_log = false});
    try
    {
        auto config = RelayCore::core::load_default_engine_config();
        config.window.width = 1280;
        config.window.height = 720;
        const bool sequence = argc == 3 && std::string_view{argv[1]} == "--sequence";
        const bool timing = sequence && std::string_view{argv[2]} == "timing";
        if (sequence)
        {
            config.window.width = 1920;
            config.window.height = 1080;
            RelayGame::PlayerSettings settings;
            const std::string_view quality = argv[2];
            if (!timing && quality != "low" && quality != "balanced" && quality != "high")
                throw std::runtime_error("Expected low, balanced, high or timing");
            RelayGame::apply_graphics_preset(
                settings,
                quality == "low"    ? RelayGame::GraphicsPreset::Low
                : quality == "high" ? RelayGame::GraphicsPreset::High
                                    : RelayGame::GraphicsPreset::Balanced
            );
            config.renderer.hdr_enabled = settings.hdr_enabled;
            config.renderer.bloom_enabled = settings.bloom_enabled;
            config.renderer.ssao_enabled = settings.ssao_enabled;
            config.renderer.ssr_enabled = settings.ssr_enabled;
            config.renderer.volumetrics_enabled = settings.volumetrics_enabled;
            config.renderer.ssgi_quality = settings.ssgi_quality;
            config.renderer.reflection_quality = settings.reflection_quality;
            config.renderer.dof_quality = settings.dof_quality;
            config.renderer.motion_blur_quality = settings.motion_blur_quality;
            config.renderer.taa_enabled = settings.taa_enabled;
            config.renderer.render_scale = settings.render_scale;
            config.renderer.dynamic_resolution_enabled = settings.dynamic_resolution_enabled;
        }
        config.window.vsync = false;
        config.renderer.imgui.enabled = false;
        config.audio.enabled = sequence && std::string_view{argv[2]} == "balanced";
        if (!sequence)
            config.renderer.hdr_enabled = argc > 1 && std::string_view{argv[1]} == "--hdr";
        const bool color_audit = argc == 2 && std::string_view{argv[1]} == "--color-audit";
        RelayCore::Window window{config.window};
        if (!timing)
            SDL_HideWindow(window.handle());
        RelayCore::Renderer renderer{config.renderer, RelayCore::render::ColorPipelineMode::hardware_srgb};
        renderer.initialize(window);
        // Keep the original timing workload at 720p inside a 1080p window.
        if (sequence)
            renderer.on_resize(timing ? 1280 : 1920, timing ? 720 : 1080);
        phase("startup_renderer");
        auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build(
            RelayCore::core::asset_path("levels/containment_loop.toml")
        );
        phase("level_session");
        RelayGame::WorldSceneRenderer scene;
        const auto standby_usables = session.usables;
        const auto scene_data = RelayGame::build_prepared_world_scene_data(
            session.level,
            renderer.authoring_config(),
            renderer.color_pipeline_mode()
        );
        phase("world_cpu");
        scene.initialize(scene_data, renderer.static_models());
        phase("scene_assets");
        renderer.prepare_resources(scene.resource_items());
        phase("gpu_resources");
        double capture_ms = 0, bmp_ms = 0;
        size_t capture_count = 0;
        const auto save_capture = [&](const std::string& name) {
            const auto started = std::chrono::steady_clock::now();
            auto pixels = renderer.capture_frame();
            if (sequence && (pixels.width != (timing ? 1280 : 1920) || pixels.height != (timing ? 720 : 1080)))
                throw std::runtime_error("Unexpected sequence resolution");
            const auto captured = std::chrono::steady_clock::now();
            capture_ms += std::chrono::duration<double, std::milli>(captured - started).count();
            auto* surface = SDL_CreateSurfaceFrom(
                pixels.width,
                pixels.height,
                SDL_PIXELFORMAT_RGBA32,
                pixels.pixels.data(),
                pixels.width * 4
            );
            if (!surface)
                throw std::runtime_error(SDL_GetError());
            const auto path = directory / (name + (config.renderer.hdr_enabled && !sequence ? "-hdr.bmp" : "-sdr.bmp"));
            const bool written = SDL_SaveBMP(surface, path.string().c_str());
            SDL_DestroySurface(surface);
            if (!written)
                throw std::runtime_error(SDL_GetError());
            bmp_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - captured).count();
            ++capture_count;
            return pixels;
        };
        struct View {
            const char* name;
            glm::vec3 eye, target;
        };
        const std::array views{
            View{"observation", {0, 1.65F, 9}, {0, 2, 34}},
            View{"observation-workplace", {0, 1.65F, 9}, {-4.5F, 1.1F, 8}},
            View{"observation-desk", {-4.3F, 1.65F, 7.4F}, {-4.3F, 1.25F, 10.1F}},
            View{"service", {-16, 1.65F, 14}, {-20, 1.5F, 24}},
            View{"workshop-pickup", {-24, 1.65F, 16.5F}, {-24, 1.3F, 19}},
            View{"archive", {-26, 1.65F, 42}, {-16, 1.4F, 49}},
            View{"archive-north", {-8, 1.65F, 50}, {-23, 1.4F, 50}},
            View{"archive-cassette", {-24, 1.65F, 48.5F}, {-24, 1.1F, 51}},
            View{"archive-workplace", {-24.5F, 1.65F, 49}, {-27.05F, 1.25F, 49}},
            View{"laboratory", {16, 1.65F, 43}, {23, 1.6F, 50}},
            View{"laboratory-bench", {20, 1.65F, 43.8F}, {20, 1.5F, 46}},
            View{"west-stairs", {-24, 1.65F, 29}, {-24, 4.4F, 40.5F}},
            View{"upper-return", {-10, 5.65F, 40.5F}, {0, 2, 28}},
            View{"mechanical-deck", {21.5F, 5.65F, 37}, {24, 4.8F, 32}},
            View{"mechanical-deck-front", {21.5F, 5.65F, 29}, {24, 4.9F, 32}},
            View{"east-stairs", {18, 1.65F, 13.5F}, {18, 4.2F, 25}},
            View{"frame", {-7, 1.65F, 24}, {0, 3, 33}},
            View{"hall-return", {0, 1.65F, 38}, {0, 2, 24}},
            View{"exit", {0, 1.65F, 39}, {0, 1.65F, 49}},
            View{"guardian-front", {0, 1.85F, 30}, {0, 1.85F, 34}},
            View{"guardian-back", {0, 1.85F, 38}, {0, 1.85F, 34}},
            View{"guardian-side", {4, 1.85F, 34}, {0, 1.85F, 34}},
        };
        const auto draw_view = [&](const View& view) {
            renderer.camera().set_position(view.eye);
            renderer.camera().set_target(view.target);
            renderer.begin_frame();
            scene.render(
                renderer,
                renderer.camera(),
                0,
                session.doors,
                {},
                session.usables,
                -1,
                {},
                false,
                {},
                {},
                {},
                session.enemies,
                nullptr,
                {},
                &*session.containment
            );
        };
        const auto set_display = [&](bool hdr, float exposure) {
            config.renderer.hdr_enabled = hdr;
            config.renderer.exposure_ev = exposure;
            auto prepared = renderer.prepare_live_content_reload(config.renderer, renderer.authoring_config());
            prepared.prepare_resources(scene.resource_items());
            renderer.commit_live_content_reload(std::move(prepared));
        };
        for (const auto& view : views)
        {
            if (sequence && std::string_view{view.name} != "observation" && std::string_view{view.name} != "frame"
                && std::string_view{view.name} != "guardian-front")
                continue;
            draw_view(view);
            const auto sdr = save_capture(view.name);
            if (!color_audit
                || (std::string_view{view.name} != "observation" && std::string_view{view.name} != "laboratory-bench"
                    && std::string_view{view.name} != "frame"))
                continue;
            std::array<RelayCore::render::CpuRgbaTextureData, 3> exposed;
            for (int ev = -1; ev <= 1; ++ev)
            {
                set_display(true, float(ev));
                draw_view(view);
                exposed[ev + 1] = save_capture("color-" + std::string{view.name} + "-ev" + std::to_string(ev));
            }
            std::uint64_t difference = 0, outliers = 0;
            std::array<std::uint64_t, 3> brightness{};
            for (size_t i = 0; i < sdr.pixels.size(); ++i)
            {
                if (i % 4 == 3)
                    continue;
                const int delta = std::abs(int(sdr.pixels[i]) - int(exposed[1].pixels[i]));
                difference += delta;
                outliers += delta > 2;
                for (size_t ev = 0; ev < exposed.size(); ++ev)
                    brightness[ev] += exposed[ev].pixels[i];
                if (exposed[0].pixels[i] > exposed[1].pixels[i] + 2 || exposed[1].pixels[i] > exposed[2].pixels[i] + 2)
                    throw std::runtime_error("Exposure reversed scene brightness in " + std::string{view.name});
            }
            const double channels = double(sdr.width) * sdr.height * 3;
            std::cout << "color_view=" << view.name << " mean_abs_byte=" << difference / channels
                      << " outlier_fraction=" << outliers / channels << " exposure_mean=" << brightness[0] / channels
                      << ',' << brightness[1] / channels << ',' << brightness[2] / channels << '\n';
            // Permit attachment quantization and sparse transparency/MSAA edge differences.
            if (difference / channels > .5 || outliers / channels > .01)
                throw std::runtime_error("SDR/HDR zero-exposure scene mismatch in " + std::string{view.name});
            if (!(brightness[0] < brightness[1] && brightness[1] < brightness[2]))
                throw std::runtime_error("Exposure did not change scene brightness in " + std::string{view.name});
            set_display(false, 0);
        }

        RelayCore::AudioSystem audio{config.audio};
        audio.initialize();
        bool running = true;
        RelayCore::EngineServices services{config, window, renderer, audio, running};
        RelayGame::GameWorldRuntime runtime;
        runtime.load_level_session(config, std::move(session));
        if (config.audio.enabled)
        {
            runtime.prepare_level_session_activation(services, false);
            runtime.activate_level_session(services);
        }
        phase("environment_views");
        RelayCore::test::ScopedTempDirectory isolated;
        for (int i = 1; i < argc; ++i)
        {
            constexpr std::string_view prefix = "--previous-level=";
            const std::string_view argument{argv[i]};
            if (!argument.starts_with(prefix))
                continue;
            RelayGame::GameWorldRuntime previous;
            previous.load_level_session(
                config,
                RelayGame::LevelSessionBuilder{config.gameplay}.build(std::filesystem::path{argument.substr(prefix.size(
                ))})
            );
            const auto before = runtime.capture_saved_game(0, false);
            const auto path = isolated.path() / "previous-progress.toml";
            RelayGame::write_saved_game(path, previous.capture_saved_game(0, false));
            bool rejected = false;
            try
            {
                runtime.restore_saved_game(RelayGame::load_saved_game(path));
            } catch (const std::runtime_error& error)
            {
                rejected = std::string_view{error.what()} == "Карта изменилась после сохранения. Начните новый эпизод.";
            }
            const auto after = runtime.capture_saved_game(0, false);
            if (!rejected || after.player.position != before.player.position
                || after.world.simulation_tick != before.world.simulation_tick)
                throw std::runtime_error("Previous-map Continue was not safely rejected");
            std::cout << "Previous-map disk Continue rejected with the authored-map diagnostic; state preserved\n";
        }
        const auto use = [&](std::string_view name) {
            const auto found = std::ranges::find(runtime.usables(), name, &RelayCore::gameplay::RuntimeUsable::name);
            if (found == runtime.usables().end())
                throw std::runtime_error("Missing apparatus control");
            return runtime.debug_apply_usable_interaction(static_cast<std::size_t>(found - runtime.usables().begin()))
                .kind;
        };
        int missed = 0;
        const auto capture =
            [&](const std::string& name, glm::vec3 eye = {-7, 1.65F, 24}, glm::vec3 target = {0, 2.5F, 29}) {
                renderer.camera().set_position(eye);
                renderer.camera().set_target(target);
                renderer.begin_frame();
                scene.render(
                    renderer,
                    renderer.camera(),
                    0,
                    runtime.doors(),
                    {},
                    runtime.usables(),
                    -1,
                    {},
                    false,
                    runtime.activated_target_ids(),
                    {},
                    {},
                    runtime.enemies(),
                    &runtime.player_combat_state(),
                    {},
                    &*runtime.containment()
                );
                if (sequence)
                {
                    if (name.empty())
                    {
                        renderer.finish_scene();
                        SDL_PumpEvents();
                        if (!renderer.present() && ++missed > 3)
                            throw std::runtime_error("Presentation failed");
                    } else
                        save_capture("apparatus-" + name);
                    return;
                }
                renderer.player_ui().set_screen(RelayCore::render::PlayerUiScreen::Hud);
                renderer.player_ui().set_hud(runtime.build_hud_presentation(&renderer.camera()));
                renderer.finish_scene();
                if (!renderer.begin_ui({}, audio))
                    throw std::runtime_error("Containment HUD unavailable");
                renderer.end_ui();
                save_capture("apparatus-" + name);
            };
        runtime.debug_update_mission(RelayCore::physics::make_player_aabb({0, .01F, 9}, .3F, 1.8F));
        const auto before_combat = runtime.capture_saved_game(0, false);
        const auto rover = runtime.enemies().front().state.position + glm::vec3{0, .6F, 0};
        const auto firing_point = rover - glm::vec3{3, 0, 0};
        capture("enemy-health", firing_point + glm::vec3{0, 1.05F, 0}, rover);
        if (!runtime.debug_apply_player_fire(firing_point, {1, 0, 0}).actor_contact)
            throw std::runtime_error("Workshop shot missed the rover");
        capture("enemy-damage", firing_point + glm::vec3{0, 1.05F, 0}, rover);
        runtime.restore_saved_game(before_combat);
        capture("standby");
        (void) runtime.debug_apply_player_fire({0, 1.65F, 20}, {0, 0, 1});
        capture("armored-hit", {0, 1.65F, 28}, {0, 1.85F, 34});
        (void) use("limiter_cassette");
        (void) use("limiter_socket");
        (void) use("grip_service");
        if (sequence && !timing)
        {
            for (int i = 0; i < 180; ++i)
            {
                runtime.update({.delta_seconds = 1. / 120}, services);
                if (i == 40 || i == 90)
                    capture("drive-" + std::to_string(i));
            }
            capture("pump", {21.5F, 5.65F, 32}, {23, 5.3F, 32});
        } else
            runtime.debug_update_containment(1.5F);
        capture("drive-moving");
        runtime.set_paused(true, services);
        const auto paused = runtime.capture_runtime_snapshot();
        runtime.update({.delta_seconds = .1}, services);
        if (runtime.simulation_tick() != paused.simulation_tick
            || runtime.containment()->state.grip_fraction != paused.containment->grip_fraction)
            throw std::runtime_error("Paused apparatus advanced");
        runtime.set_paused(false, services);
        runtime.update({.delta_seconds = .1}, services);
        if (runtime.containment()->state.grip_fraction <= paused.containment->grip_fraction)
            throw std::runtime_error("Apparatus failed to resume");
        if (sequence && !timing)
        {
            for (int i = 0; i < 240; ++i)
                runtime.update({.delta_seconds = 1. / 120}, services);
            capture("pump-ready", {21.5F, 5.65F, 32}, {23, 5.3F, 32});
        } else
            runtime.debug_update_containment(2);
        capture("ready");
        const auto grip_model = renderer.static_models().load(
            RelayCore::core::asset_path("models/containment_grip.rcmodel"),
            RelayCore::render::TextureEncoding::srgb
        );
        for (const bool powered : {false, true})
            for (const bool flashlight : {false, true})
            {
                const auto targets = powered ? runtime.activated_target_ids() : std::span<const std::string>{};
                renderer.camera().set_position({-7, 1.65F, 24});
                renderer.camera().set_target({0, 3, 33});
                renderer.set_spot_light(
                    {.position = renderer.camera().position(),
                     .direction = glm::normalize(glm::vec3{0, 3, 33} - renderer.camera().position()),
                     .enabled = flashlight}
                );
                renderer.begin_frame();
                scene.render(
                    renderer,
                    renderer.camera(),
                    0,
                    runtime.doors(),
                    {},
                    powered ? runtime.usables() : std::span<const RelayCore::gameplay::RuntimeUsable>{standby_usables},
                    -1,
                    {},
                    false,
                    targets,
                    {},
                    {},
                    runtime.enemies(),
                    nullptr,
                    {},
                    &*runtime.containment()
                );
                const bool emitting = std::ranges::any_of(scene.render_items(), [&](const auto& item) {
                    return item.emissive_texture && item.emissive_factor != glm::vec3{0}
                           && std::ranges::any_of(grip_model->meshes, [&](const auto& mesh) {
                                  return item.mesh == &mesh;
                              });
                });
                if (emitting != powered)
                    throw std::runtime_error("Containment plate emission disagrees with apparatus power");
                save_capture(
                    std::string{"light-"} + (powered ? "powered" : "standby")
                    + (flashlight ? "-flashlight" : "-ambient")
                );
                if (!flashlight)
                {
                    renderer.camera().set_position({-3.8F, 4.8F, 26});
                    renderer.camera().set_target({0, 5.1F, 27.3F});
                    renderer.begin_frame();
                    scene.render(
                        renderer,
                        renderer.camera(),
                        0,
                        runtime.doors(),
                        {},
                        powered ? runtime.usables()
                                : std::span<const RelayCore::gameplay::RuntimeUsable>{standby_usables},
                        -1,
                        {},
                        false,
                        targets,
                        {},
                        {},
                        runtime.enemies(),
                        nullptr,
                        {},
                        &*runtime.containment()
                    );
                    save_capture(powered ? "crosshead-powered" : "crosshead-standby");
                }
            }
        renderer.set_spot_light({});
        if (std::ranges::any_of(std::span{argv + 1, static_cast<std::size_t>(argc - 1)}, [](const char* arg) {
                return std::string_view{arg} == "--motion";
            }))
            for (int frame = 0; frame < 48; ++frame)
            {
                const float angle = -.3F + frame * .6F / 47;
                renderer.camera().set_position({4 * std::sin(angle), 1.85F, 34 - 4 * std::cos(angle)});
                renderer.camera().set_target({0, 2.8F, 34});
                renderer.begin_frame();
                scene.render(
                    renderer,
                    renderer.camera(),
                    0,
                    runtime.doors(),
                    {},
                    runtime.usables(),
                    -1,
                    {},
                    false,
                    runtime.activated_target_ids(),
                    {},
                    {},
                    runtime.enemies(),
                    nullptr,
                    {},
                    &*runtime.containment()
                );
                save_capture("motion-" + std::to_string(frame));
            }
        if (!timing)
        {
            const auto original = runtime.capture_saved_game(0, false);
            auto attack = original;
            attack.player.position = {0, .241F, 24.5F};
            attack.world.containment->position = {0, .241F, 27};
            for (auto& enemy : attack.enemies)
            {
                enemy.mode = RelayGame::EnemyMode::Dead;
                enemy.health = 0;
            }
            runtime.restore_saved_game(attack);
            renderer.set_diagnostics_visible(true);
            const auto count = [&] {
                runtime.publish_diagnostics(renderer);
                return renderer.audio_diagnostics().one_shot_count;
            };
            const auto step = [&] {
                runtime.update({.delta_seconds = 1. / 120}, services);
                if (config.audio.enabled)
                    SDL_Delay(8);
            };
            const auto check = [&](auto expected, const char* cue) {
                if (count() != expected
                    || renderer.audio_diagnostics().last_one_shot_path != RelayCore::core::asset_path(cue).string())
                    throw std::runtime_error(
                        std::string{"Unexpected cue count or path: "} + cue + " got "
                        + renderer.audio_diagnostics().last_one_shot_path
                    );
            };
            const auto initial = count();
            step();
            check(initial + 1, "audio/combat/guardian_lift.wav");
            const auto warning = runtime.capture_saved_game(0, false);
            runtime.restore_saved_game(warning);
            runtime.debug_set_player_position({-3, .241F, 25});
            for (int i = 0; i < 115; ++i)
                step();
            check(initial + 2, "audio/combat/guardian_slam.wav");
            runtime.restore_saved_game(runtime.capture_saved_game(0, false));
            for (int i = 0; i < 38; ++i)
                step();
            check(initial + 3, "audio/combat/pressure_release.wav");
            runtime.restore_saved_game(original);
            renderer.set_diagnostics_visible(false);
        }
        runtime.debug_set_player_position({0, .241F, 24.5F});
        for (int i = 0; i < 1800 && runtime.containment()->state.mode != RelayGame::GuardianMode::Windup; ++i)
            runtime.debug_update_containment(1.0F / 120);
        if (runtime.containment()->state.mode != RelayGame::GuardianMode::Windup)
            throw std::runtime_error("Guardian failed to pursue");
        capture("windup");
        runtime.debug_set_player_position({-7, .01F, 26});
        if (timing)
        {
            const auto start = runtime.capture_saved_game(0, false);
            std::array<double, 480> samples{};
            for (int pass = 0; pass < 4; ++pass)
            {
                runtime.restore_saved_game(start);
                for (int tick = 0; tick < 480; ++tick)
                {
                    const auto begin = std::chrono::steady_clock::now();
                    if (tick == 216)
                        (void) use("containment_fire");
                    runtime.debug_update_containment(1.F / 120);
                    capture("");
                    samples[tick] =
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
                }
                if (runtime.containment()->state.mode != RelayGame::GuardianMode::Contained)
                    throw std::runtime_error("Timing route failed");
                for (size_t i = 0; i < samples.size(); ++i)
                    std::cout << "sample " << pass << " " << i << " " << samples[i] << '\n';
            }
            return 0;
        }
        if (sequence)
        {
            capture("return", {-7.3F, 1.65F, 24.7F}, {-5.6F, 1.45F, 26});
            for (int i = 1; i <= 9; ++i)
            {
                runtime.debug_update_containment(.08F);
                capture("lift-" + std::to_string(i), {4, 1.65F, 24}, {0, 2.1F, 27});
            }
        } else
            runtime.debug_update_containment(.72F);
        capture("windup-raised");
        for (int i = 0; i < 23; ++i)
        {
            runtime.debug_update_containment(1.0F / 120);
            if (sequence && i % 4 == 2)
                capture("strike-" + std::to_string(i), {4, 1.65F, 24}, {0, 2.1F, 27});
        }
        capture("recovery");
        if (sequence)
        {
            for (int i = 1; i <= 6; ++i)
            {
                runtime.debug_update_containment(.45F);
                capture("recover-" + std::to_string(i), {4, 1.65F, 24}, {0, 2.1F, 27});
            }
            capture("start", {-7.3F, 1.65F, 24.7F}, {-5.6F, 1.45F, 26});
        }
        if (use("containment_fire") != RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget)
            throw std::runtime_error("Trap recovery did not enable activation");
        if (sequence)
        {
            for (int i = 1; i <= 8; ++i)
            {
                runtime.debug_update_containment(.125F);
                capture("lower-" + std::to_string(i));
            }
        } else
            runtime.debug_update_containment(1);
        capture("capturing");
        RelayGame::write_saved_game(isolated.path() / "progress.toml", runtime.capture_saved_game(0, false));
        const auto suspended = RelayGame::load_saved_game(isolated.path() / "progress.toml");
        runtime.debug_update_containment(1);
        runtime.restore_saved_game(suspended);
        if (sequence)
            capture("continue");
        if (runtime.containment()->state.capture_fraction != .5F)
            throw std::runtime_error("Disk restore lost the moving grip state");
        runtime.update({.delta_seconds = .1}, services);
        for (int i = 0; i < 121; ++i)
        {
            runtime.update({.delta_seconds = 1.0 / 120}, services);
            if (sequence && i % 15 == 0)
                capture("lock-" + std::to_string(i));
        }
        if (runtime.containment()->state.mode != RelayGame::GuardianMode::Contained)
            throw std::runtime_error("Runtime failed to finish restored containment");
        capture("contained");
        for (int i = 0; i < 250; ++i)
            runtime.update({.delta_seconds = 1.0 / 120}, services);
        runtime.debug_set_player_position({0, .01F, 49});
        runtime.debug_update_mission(RelayCore::physics::make_player_aabb({0, .01F, 49}, .3F, 1.8F));
        if (runtime.active_level_exit() || runtime.has_completion_exit() || !runtime.mission_status().completed)
            throw std::runtime_error("Contained final chapter did not finish the campaign");

        RelayGame::GameWorldRuntime combat;
        combat.load_level_session(
            config,
            RelayGame::LevelSessionBuilder{config.gameplay}.build(
                RelayCore::core::asset_path("levels/containment_loop.toml")
            )
        );
        combat.debug_set_player_position({-26, .01F, 51});
        auto combat_save = combat.capture_saved_game(0, false);
        for (auto& enemy : combat_save.enemies)
        {
            enemy.mode = RelayGame::EnemyMode::Dead;
            enemy.health = 0;
        }
        auto& shooter = combat_save.enemies[2];
        shooter.position = {-22, .01F, 51.5F};
        shooter.last_seen = {-26, .01F, 51};
        shooter.health = 84;
        shooter.yaw = -97;
        shooter.mode = RelayGame::EnemyMode::Chasing;
        shooter.timer = 0;
        combat.restore_saved_game(combat_save);
        renderer.set_diagnostics_visible(true);
        const auto cue_count = [&] {
            combat.publish_diagnostics(renderer);
            return renderer.audio_diagnostics().one_shot_count;
        };
        const auto before_warning = cue_count();
        combat.update({.delta_seconds = 1.0 / 120}, services);
        if (combat.enemies()[2].state.mode != RelayGame::EnemyMode::Windup || cue_count() != before_warning + 1
            || renderer.audio_diagnostics().last_one_shot_path
                   != RelayCore::core::asset_path(config.gameplay.audio.threat_windup).string())
            throw std::runtime_error("Shooter must signal its attack exactly once");
        shooter.mode = RelayGame::EnemyMode::Windup;
        shooter.timer = .35F;
        combat.restore_saved_game(combat_save);
        const auto restored_count = cue_count();
        combat.update({.delta_seconds = 1.0 / 120}, services);
        if (cue_count() != restored_count)
            throw std::runtime_error("Continue replayed the shooter warning");
        renderer.set_diagnostics_visible(false);
        combat.restore_saved_game(combat_save);
        const auto combat_capture = [&](const char* name) {
            renderer.camera().set_position({-26, 1.66F, 53});
            renderer.camera().set_target({-22, .75F, 51.5F});
            renderer.begin_frame();
            scene.render(
                renderer,
                renderer.camera(),
                0,
                combat.doors(),
                {},
                combat.usables(),
                -1,
                {},
                false,
                combat.activated_target_ids(),
                {},
                {},
                combat.enemies(),
                &combat.player_combat_state(),
                {},
                &*combat.containment()
            );
            save_capture(name);
        };
        combat_capture("shooter-warning");
        combat.set_paused(true, services);
        combat.update({.delta_seconds = .1}, services);
        if (combat.enemies()[2].state.timer != .35F)
            throw std::runtime_error("Paused shooter advanced its warning");
        combat.set_paused(false, services);
        shooter.timer = .006F;
        combat.restore_saved_game(combat_save);
        combat.update({.delta_seconds = 1.0 / 120}, services);
        if (combat.enemies()[2].state.mode != RelayGame::EnemyMode::Recovery
            || combat.player_combat_state().health != 88)
            throw std::runtime_error("Runtime shooter failed its single warned shot");
        combat_capture("shooter-shot");
        RelayGame::write_saved_game(isolated.path() / "combat.toml", combat.capture_saved_game(0, false));
        combat.restore_saved_game(RelayGame::load_saved_game(isolated.path() / "combat.toml"));
        combat_capture("shooter-recovery");
        combat_save = combat.capture_saved_game(0, false);
        combat_save.world.player_combat.health = 0;
        combat_save.world.player_combat.alive = false;
        combat_save.world.player_combat.respawn_remaining_seconds = 2;
        combat.restore_saved_game(combat_save);
        const auto dead_timer = combat.enemies()[2].state.timer;
        combat.update({.delta_seconds = .1}, services);
        if (combat.enemies()[2].state.timer != dead_timer)
            throw std::runtime_error("Shooter advanced during player death");
        combat_save.world.player_combat.health = 100;
        combat_save.world.player_combat.alive = true;
        combat_save.world.player_combat.respawn_remaining_seconds = 0;
        combat_save.enemies[2].mode = RelayGame::EnemyMode::Dead;
        combat_save.enemies[2].health = 0;
        combat_save.enemies[2].timer = 0;
        combat.restore_saved_game(combat_save);
        combat_capture("shooter-destroyed");

        if (config.audio.enabled)
        {
            // Load each room from disk with the previous loop still active.
            combat.prepare_level_session_activation(services, false);
            combat.activate_level_session(services);
            const auto check_loop = [&](glm::vec3 position, const char* path) {
                combat_save.player.position = position;
                const auto slot = isolated.path() / "room.toml";
                RelayGame::write_saved_game(slot, combat_save);
                combat.restore_saved_game(RelayGame::load_saved_game(slot));
                for (int i = 0; i < 60; ++i)
                    combat.update({.delta_seconds = 1.0 / 120}, services);
                if (!audio.has_active_loop() || audio.current_loop_path() != RelayCore::core::asset_path(path))
                    throw std::runtime_error(std::string{"Incorrect ambience after Continue: "} + path);
            };
            check_loop({-24, .01F, 17}, "audio/environment/drive.wav");
            check_loop({-24, .01F, 49}, "audio/environment/ventilation.wav");
            check_loop({19, .01F, 48}, "audio/environment/steam.wav");
            check_loop({0, .01F, 49}, "audio/environment/electrical.wav");
        }

        phase("gameplay_views_and_checks");
        std::cout << "test_captures=" << capture_count << "; render_or_readback_ms=" << capture_ms
                  << "; bmp_ms=" << bmp_ms << '\n';
        scene.shutdown();
        std::cout << "containment gameplay/environment/state views, shooter warning/shot/recovery/death, "
                     "pause/resume, disk continuation and exit "
                     "lifecycle verified\n";
    } catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    RelayCore::log::shutdown();
    SDL_Quit();
    return result;
}
