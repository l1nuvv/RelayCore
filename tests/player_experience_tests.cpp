#include "relaycore/core/paths.h"
#include "relaycore/gameplay/interaction_runtime.h"
#include "relaycore/physics/physics_world.h"
#include "relaycore/physics/player_motion.h"
#include "relaycore/world/blockout_loader.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/player_feedback.h"
#include "relaygame/player_settings.h"

#include <doctest/doctest.h>
#include <fstream>
#include <limits>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"
#include "world_query_fixture.h"

TEST_CASE("footsteps follow traveled ground distance, not airborne or blocked movement")
{
    RelayGame::PlayerFeedback feedback;
    int steps = 0;
    for (int i = 0; i < 120; ++i)
        steps += feedback.update(1.0F / 120, {3.5F / 120, 0, 0}, 0, true, true, false).step;
    CHECK(steps == 2);
    CHECK(feedback.stride() > 0.99F);
    CHECK(feedback.eye_offset(0) == 0);
    for (int i = 0; i < 120; ++i)
        CHECK_FALSE(feedback.update(1.0F / 120, {}, 0, true, true, false).step);
    CHECK(feedback.stride() < 0.001F);
    for (int i = 0; i < 60; ++i)
        CHECK_FALSE(feedback.update(1.0F / 120, {0.05F, -0.04F, 0}, -5, false, false, false).step);
    const auto landing = feedback.update(1.0F / 120, {}, -5, false, true, false);
    CHECK(landing.landed > 0);
    CHECK_FALSE(landing.step);
    CHECK(feedback.eye_offset(1) < 0);
    CHECK(feedback.update(1.0F / 120, {}, 0, true, true, false).landed == 0);
    CHECK_FALSE(feedback.update(1.0F / 120, {8, 0, 0}, 0, true, true, false).step);
    CHECK(feedback.stride() == 0);
    CHECK_FALSE(feedback.update(1.0F / 120, {0.1F, 0, 0}, 0, true, true, true).step);

    feedback.reset();
    steps = 0;
    for (int i = 0; i < 120; ++i)
        steps += feedback.update(1.0F / 120, {10.5F / 120, 0, 0}, 0, true, true, false).step;
    CHECK(steps == 3);
}

TEST_CASE("stock sprint and stop-start walking keep a grounded footfall cadence")
{
    constexpr float dt = 1.0F / 120.0F;
    RelayGame::PlayerFeedback feedback;
    const auto move = [&](int ticks, float speed) {
        int steps = 0;
        for (int i = 0; i < ticks; ++i)
            steps += feedback.update(dt, {speed * dt, 0, 0}, 0, true, true, false).step;
        return steps;
    };
    CHECK(move(120, 3.5F * 1.5F) == 3); // Shift with the shipped movement settings.
    feedback.reset();
    int steps = 0;
    for (int burst = 0; burst < 8; ++burst)
    {
        steps += move(15, 3.5F);
        CHECK(move(60, 0) == 0);
    }
    CHECK(steps == 2); // Same 3.5 metres as one uninterrupted second of walking.
    feedback.reset();
    CHECK(move(54, 3.5F) == 0);
    feedback.reset(); // Fresh session/respawn must not inherit the partial step.
    CHECK(move(8, 3.5F) == 0);
}

TEST_CASE("walking off the reactor cover sounds lighter than jumping off the corridor block")
{
    namespace physics = RelayCore::physics;
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto level = RelayCore::load_blockout_level(RelayCore::core::asset_path("levels/stress_room_01.toml"));
    const auto colliders = RelayCore::build_static_world_colliders(level);
    const physics::PhysicsWorld world{colliders};
    physics::PlayerMotionConfig config;
    config.max_speed = 3.5F;
    const auto land = [&](glm::vec3 start, int jump_tick) {
        physics::PlayerMotionState player{.position = start, .grounded = true};
        RelayGame::PlayerFeedback feedback;
        constexpr float dt = 1.0F / 120.0F;
        for (int tick = 0; tick < 240; ++tick)
        {
            const auto previous = player;
            const physics::MoveInput movement{.forward_axis = 1, .jump_pressed = tick == jump_tick};
            physics::update_grounded(player, movement, 0, dt, world, config);
            const auto event = feedback.update(
                dt, player.position - previous.position, previous.velocity.y, previous.grounded, player.grounded, false
            );
            if (event.landed > 0)
            {
                CHECK(RelayGame::footstep_surface(level, player.position) == RelayGame::FootstepSurface::Tile);
                return event.contact_volume();
            }
        }
        FAIL("Did not reach the tiled floor");
        return 0.0F;
    };
    const float soft = land({5.1F, .801F, 0}, -1);
    const float hard = land({-7.2F, 2.001F, 18}, 14);
    CHECK(soft > 0);
    CHECK(soft < hard);
    CHECK(hard == 1.0F);
    CHECK(RelayGame::LocomotionFeedback{.step = true}.contact_volume() == 1.0F);
}

TEST_CASE("body travel direction follows ground displacement and survives stopping")
{
    RelayGame::PlayerFeedback feedback;
    (void) feedback.update(.1F, {-.3F, 0, -.4F}, 0, true, true, false);
    CHECK(feedback.travel_direction().x == doctest::Approx(-.6F));
    CHECK(feedback.travel_direction().z == doctest::Approx(-.8F));
    (void) feedback.update(.1F, {}, 0, true, true, false);
    CHECK(feedback.travel_direction().x == doctest::Approx(-.6F));
    (void) feedback.update(.1F, {.3F, .2F, 0}, 2, false, false, false);
    CHECK(feedback.travel_direction().z == doctest::Approx(-.8F));
    feedback.reset();
    CHECK(feedback.stride() == 0);
    CHECK(feedback.travel_direction() == glm::vec3{0, 0, 1});
}

TEST_CASE("footstep material comes from the support directly below the feet")
{
    RelayCore::BlockoutLevel level;
    level.solids.push_back({{-5, -1, -5}, {5, 0, 5}, RelayCore::SurfaceMaterial::Concrete});
    level.solids.push_back({{0, 0, 0}, {2, 0.1F, 2}, RelayCore::SurfaceMaterial::Metal});
    level.solids.push_back({{-2, 0, -2}, {0, 0.1F, 0}, RelayCore::SurfaceMaterial::Tile});
    CHECK(RelayGame::footstep_surface(level, {1, 0.1F, 1}) == RelayGame::FootstepSurface::Metal);
    CHECK(RelayGame::footstep_surface(level, {-1, 0.1F, -1}) == RelayGame::FootstepSurface::Tile);
    CHECK(RelayGame::footstep_surface(level, {3, 0, 3}) == RelayGame::FootstepSurface::Concrete);
}

TEST_CASE("pressure transfer footsteps distinguish service grating from the maintenance floor")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto level = RelayCore::load_blockout_level(RelayCore::core::asset_path("levels/pressure_transfer.toml"));
    CHECK(RelayGame::footstep_surface(level, {4, .02F, 2}) == RelayGame::FootstepSurface::Metal);
    CHECK(RelayGame::footstep_surface(level, {18, .001F, 22}) == RelayGame::FootstepSurface::Concrete);
    CHECK(RelayGame::footstep_surface(level, {28, .001F, 49}) == RelayGame::FootstepSurface::Metal);
}

TEST_CASE("native bench footsteps follow current support, including a supported edge")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::GameplayConfig config;
    const auto session =
        RelayGame::LevelSessionBuilder{config}.build(RelayCore::core::asset_path("levels/bench_relay.toml"));
    REQUIRE(session.physics_fixture);
    const auto surface = [&](glm::vec3 feet) {
        return RelayGame::native_footstep_surface(
            *session.physics_fixture, RelayCore::physics::make_player_aabb(feet, 0.3F, 1.8F)
        );
    };
    CHECK(surface({-2.5F, .921F, -1}) == RelayGame::FootstepSurface::Tile);
    CHECK(surface({-1.17F, .921F, -1}) == RelayGame::FootstepSurface::Tile);
    CHECK_FALSE(surface({-.95F, .921F, -1}).has_value());
    CHECK_FALSE(surface({-2.5F, 1.03F, -1}).has_value());
    CHECK_FALSE(surface({.35F, .001F, -2.75F}).has_value());
}

TEST_CASE("player settings persist edits atomically and reject invalid authored values")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "settings.toml";
    RelayGame::PlayerSettings settings;
    CHECK(RelayGame::load_player_settings(path, settings).fov == settings.fov);
    settings.fov = 85;
    settings.camera_motion = 0;
    settings.volume = 0.25F;
    settings.invert_mouse_y = true;
    settings.vsync = false;
    settings.hdr_enabled = true;
    settings.ssgi_quality = settings.reflection_quality = settings.dof_quality = settings.motion_blur_quality = 2;
    settings.taa_enabled = true;
    settings.dynamic_resolution_enabled = true;
    settings.render_scale = .67F;
    settings.bloom_enabled = settings.ssao_enabled = settings.ssr_enabled = settings.volumetrics_enabled = true;
    RelayGame::save_player_settings(path, settings);
    auto loaded = RelayGame::load_player_settings(path, {});
    CHECK(loaded.fov == 85);
    CHECK(loaded.camera_motion == 0);
    CHECK(loaded.invert_mouse_y);
    CHECK(loaded.volume == 0.25F);
    CHECK_FALSE(loaded.vsync);
    CHECK(loaded.hdr_enabled);
    CHECK(loaded.bloom_enabled);
    CHECK(loaded.ssao_enabled);
    CHECK(loaded.ssr_enabled);
    CHECK(loaded.volumetrics_enabled);
    CHECK(loaded.ssgi_quality == 2);
    CHECK(loaded.reflection_quality == 2);
    CHECK(loaded.dof_quality == 2);
    CHECK(loaded.motion_blur_quality == 2);
    CHECK(loaded.taa_enabled);
    CHECK(loaded.dynamic_resolution_enabled);
    CHECK(loaded.render_scale == doctest::Approx(.67F));
    settings.fov = 63;
    settings.hdr_enabled = false;
    CHECK_THROWS(RelayGame::save_player_settings(path, settings));
    settings.bloom_enabled = settings.ssr_enabled = false;
    settings.ssgi_quality = settings.reflection_quality = settings.dof_quality = settings.motion_blur_quality = 0;
    settings.taa_enabled = false;
    settings.dynamic_resolution_enabled = false;
    settings.render_scale = 1;
    RelayGame::save_player_settings(path, settings);
    CHECK(RelayGame::load_player_settings(path, {}).fov == 63);
    CHECK_FALSE(RelayGame::load_player_settings(path, {}).hdr_enabled);
    settings.volume = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS(RelayGame::save_player_settings(path, settings));
    CHECK(RelayGame::load_player_settings(path, {}).fov == 63);
    {
        std::ofstream output{path};
        output << "fov = 300\n";
    }
    CHECK_THROWS(static_cast<void>(RelayGame::load_player_settings(path, {})));
    {
        std::ofstream output{path};
        output << "vsync = 'yes'\n";
    }
    CHECK_THROWS(static_cast<void>(RelayGame::load_player_settings(path, {})));
    {
        std::ofstream output{path};
        output << "hdr_enabled = 'HDR'\n";
    }
    CHECK_THROWS_WITH(
        static_cast<void>(RelayGame::load_player_settings(path, {})),
        "player_settings.hdr_enabled must be a boolean"
    );
    {
        std::ofstream output{path};
        output << "invert_mouse_y = 1\n";
    }
    CHECK_THROWS_WITH(
        static_cast<void>(RelayGame::load_player_settings(path, {})),
        "player_settings.invert_mouse_y must be a boolean"
    );
    {
        std::ofstream output{path};
        output << "vsync = true\n";
    }
    CHECK_FALSE(RelayGame::load_player_settings(path, {}).invert_mouse_y); // Profile saved before the option existed.
    settings.hdr_enabled = true;
    settings.volume = 0.25F;
    CHECK(RelayGame::load_player_settings(path, settings).hdr_enabled);
    CHECK_FALSE(RelayGame::load_player_settings(path, {}).hdr_enabled);
}

TEST_CASE("graphics presets preserve player preferences and persist without a preset label")
{
    using namespace RelayGame;
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "settings.toml";
    PlayerSettings settings{.volume = .35F, .sensitivity = .003F, .fov = 82, .camera_motion = 0, .vsync = false};
    for (const auto preset :
         {GraphicsPreset::High, GraphicsPreset::Low, GraphicsPreset::Balanced, GraphicsPreset::High})
    {
        settings.dof_quality = settings.motion_blur_quality = 2;
        settings.render_scale = .67F;
        settings.dynamic_resolution_enabled = true;
        apply_graphics_preset(settings, preset);
        save_player_settings(path, settings);
        settings = load_player_settings(path, {});
        CHECK(graphics_preset(settings) == preset);
        CHECK(settings.volume == doctest::Approx(.35F));
        CHECK(settings.sensitivity == doctest::Approx(.003F));
        CHECK(settings.fov == 82);
        CHECK(settings.camera_motion == 0);
        CHECK_FALSE(settings.vsync);
        CHECK(settings.render_scale == 1);
        CHECK_FALSE(settings.dynamic_resolution_enabled);
        CHECK(settings.dof_quality == 0);
        CHECK(settings.motion_blur_quality == 0);
        CHECK(settings.hdr_enabled == (preset != GraphicsPreset::Low));
        CHECK(settings.ssr_enabled == (preset == GraphicsPreset::High));
        CHECK(settings.reflection_quality == (preset == GraphicsPreset::High ? 2 : 0));
    }
    settings.ssao_enabled = false;
    CHECK(graphics_preset(settings) == GraphicsPreset::Custom);
    apply_graphics_preset(settings, GraphicsPreset::Custom);
    CHECK_FALSE(settings.ssao_enabled);
    CHECK_THROWS_WITH(apply_graphics_preset(settings, static_cast<GraphicsPreset>(42)), "Unknown graphics preset");
    CHECK_FALSE(settings.ssao_enabled);
    for (const auto preset : {GraphicsPreset::Low, GraphicsPreset::Balanced, GraphicsPreset::High})
    {
        apply_graphics_preset(settings, preset);
        settings.render_scale = .75F;
        CHECK(graphics_preset(settings) == GraphicsPreset::Custom);
    }
}

TEST_CASE("player settings reject malformed advanced quality and missing lighting prerequisites")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "settings.toml";
    for (const auto key : {"ssgi_quality", "reflection_quality", "dof_quality", "motion_blur_quality"})
        for (const auto value : {"true", "1.5", "-1", "3"})
        {
            {
                std::ofstream output{path};
                output << key << " = " << value << '\n';
            }
            CHECK_THROWS(static_cast<void>(RelayGame::load_player_settings(path, {})));
        }
    for (const auto key : {"ssgi_quality", "reflection_quality", "dof_quality", "motion_blur_quality"})
    {
        {
            std::ofstream output{path};
            output << key << " = 1\n";
        }
        CHECK_THROWS(static_cast<void>(RelayGame::load_player_settings(path, {})));
    }
}

TEST_CASE("interaction respects occlusion while allowing a panel on a wall face")
{
    using namespace RelayCore;
    std::vector<gameplay::RuntimeUsable> usables{{.origin = {0, 1, -2}, .use_radius = 3}};
    std::vector<physics::Aabb> blockers{{{-1, 0, -1.1F}, {1, 2, -1}}};
    const auto query = [&] {
        return gameplay::find_focused_usable(
            {0, 1, 0},
            {0, 0, -1},
            usables,
            3,
            0.75F,
            RelayCore::test::WorldQueryFixture{blockers}
        );
    };
    CHECK(query().usable_index == -1);
    blockers[0] = {{-1, 0, -2.2F}, {1, 2, -2}};
    CHECK(query().usable_index == 0);
    blockers.clear();
    CHECK(query().usable_index == 0);
}
