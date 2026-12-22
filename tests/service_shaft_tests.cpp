#include "relaycore/core/paths.h"
#include "relaycore/physics/player_motion.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/save_game.h"
#include "relaygame/usable_interaction.h"

#include <algorithm>
#include <cmath>
#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <numbers>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

TEST_CASE("Service Shaft ladder supports both landings and automatic grip after a mid-climb save")
{
    using namespace RelayCore;
    test::ScopedTempDirectory temp;
    test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto session = RelayGame::LevelSessionBuilder{{}}.build(core::asset_path("levels/service_shaft.toml"));
    REQUIRE(session.ladder_volumes.size() == 1);
    const physics::WorldQuery world{session.world_colliders};
    const physics::PlayerMotionConfig config;
    physics::PlayerMotionState player{.position = {1.5F, .02F, 1.4F}};
    const auto step = [&](float forward, float lateral = 0) {
        physics::update_grounded(
            player,
            {.forward_axis = forward, .right_axis = lateral},
            std::numbers::pi_v<float> / 2,
            1.F / 120,
            world,
            config,
            nullptr,
            session.ladder_volumes
        );
    };
    for (int i = 0; i < 30; ++i)
        step(0);
    REQUIRE(player.grounded);
    for (int i = 0; i < 160 && player.position.y < 1.49F; ++i)
        step(1);
    REQUIRE(player.position.y == doctest::Approx(1.5F).epsilon(.01));
    REQUIRE_FALSE(player.grounded);

    RelayGame::SavedGame save;
    save.world.level_path = session.level_path.string();
    save.world.registry_signature = session.runtime_registry.signature();
    save.level_fingerprint = RelayGame::fingerprint_level(session.level);
    save.player = {player.position, player.velocity, {}, player.grounded};
    const auto path = temp.path() / "ladder.toml";
    RelayGame::write_saved_game(path, save);
    const auto loaded = RelayGame::load_saved_game(path).player;
    REQUIRE(loaded.position == player.position);
    REQUIRE_FALSE(loaded.grounded);
    player = {loaded.position, loaded.velocity, loaded.grounded};
    SUBCASE("idle holds position without a grip key")
    {
        step(0);
        CHECK(player.velocity.y == 0);
        CHECK(player.position.y == loaded.position.y);
    }
    SUBCASE("stepping sideways off the ladder restores gravity")
    {
        const auto& ladder = session.ladder_volumes.front();
        const auto inside = [&] {
            return player.position.x >= ladder.mins.x && player.position.x <= ladder.maxs.x;
        };
        for (int i = 0; i < 60 && inside(); ++i)
            step(0, 1);
        REQUIRE_FALSE(inside());
        step(0);
        CHECK(player.velocity.y < 0);
        CHECK(player.position.y < loaded.position.y);
    }
    SUBCASE("resume climbing, step onto the deck and back down")
    {
        for (int i = 0; i < 200 && player.position.z < 3.5F; ++i)
            step(1);
        REQUIRE(player.position.z >= 3.5F);
        REQUIRE(player.position.y == doctest::Approx(3.F).epsilon(.002));
        REQUIRE(player.grounded);
        // Clear the raised marking at Z=2.2 with the entire player footprint.
        for (int i = 0; i < 360 && player.position.z > 1.7F; ++i)
            step(-1);
        CHECK(player.position.z <= 1.7F);
        CHECK(player.position.y == doctest::Approx(0.F).epsilon(.005));
        CHECK(player.grounded);
    }
}

TEST_CASE("Service Shaft: walk to the upper inspection card and archive it on the floor below")
{
    using namespace RelayCore;
    using Result = gameplay::UseInteractionOutcome;
    test::ScopedTempDirectory temp;
    test::ScopedTestLogger logger{temp.path() / "logs"};
    auto session = RelayGame::LevelSessionBuilder{{}}.build(core::asset_path("levels/service_shaft.toml"));
    REQUIRE(session.exits.empty());
    REQUIRE(session.doors.empty());
    REQUIRE(session.enemies.empty());
    REQUIRE(session.combat.hazards.empty());
    REQUIRE(session.combat.turrets.empty());
    REQUIRE_FALSE(RelayGame::find_default_spawn_overlap(session, "player_spawn").has_value());

    // Exercise the long way with the shipping grounded movement: no jump, climb, or teleports.
    physics::PlayerMotionConfig config;
    physics::PlayerMotionState player{.position = session.spawn_position};
    const physics::WorldQuery world{session.world_colliders};
    RelayGame::MissionRuntime mission;
    mission.reset(session.mission_definition);
    std::vector<std::string> items, activated, signaled;
    const auto observe = [&] {
        const auto bounds =
            physics::make_player_aabb(player.position, config.collision.radius, config.collision.height);
        mission.update(bounds, session.doors, items, activated, signaled);
    };
    const auto walk = [&](glm::vec2 destination) {
        for (int tick = 0; tick < 720; ++tick)
        {
            const auto delta = destination - glm::vec2{player.position.x, player.position.z};
            const auto distance = glm::length(delta);
            if (distance < .07F && player.grounded)
                return true;
            const physics::MoveInput input{.forward_axis = std::min(distance / .75F, 1.F)};
            physics::update_grounded(player, input, std::atan2(delta.y, delta.x), 1.F / 120, world, config);
            observe();
        }
        return false;
    };
    const auto find = [&](std::string_view name) {
        const auto it = std::ranges::find(session.usables, name, &gameplay::RuntimeUsable::name);
        REQUIRE(it != session.usables.end());
        return it;
    };
    const auto focus = [&](const gameplay::RuntimeUsable& item) {
        const auto eye = player.position + glm::vec3{0, 1.65F, 0};
        return gameplay::find_focused_usable(
                   eye,
                   glm::normalize(item.origin - eye),
                   session.usables,
                   2.25F,
                   .75F,
                   world
        )
            .usable_index;
    };
    const auto use = [&](std::string_view name) {
        CAPTURE(name);
        const auto it = find(name);
        REQUIRE(focus(*it) == it - session.usables.begin());
        const auto event =
            RelayGame::apply_usable_interaction(*it, session.doors, session.usables, items, activated, signaled);
        observe();
        return event.kind;
    };

    // Neither the mission zone nor the card can be reached from directly below the gallery.
    REQUIRE(walk({3.82F, 1.7F}));
    REQUIRE(walk({3.82F, 5.85F}));
    CHECK(use("archive_reader") == Result::MissingRequiredItem);
    REQUIRE(walk({-1.25F, 5.95F}));
    CHECK(focus(*find("inspection_drawer")) == -1);
    CHECK(mission.completed_steps().empty());

    REQUIRE(walk({-1.25F, 1.55F}));
    REQUIRE(walk({-1.25F, -4.25F}));
    REQUIRE(walk({-4.02F, -4.25F}));
    REQUIRE(walk({-4.02F, 4.65F}));
    CHECK(player.position.y == doctest::Approx(3.F).epsilon(.002));
    CHECK(mission.completed_steps().size() == 1);
    REQUIRE(walk({-1.25F, 5.12F}));
    REQUIRE(use("inspection_drawer") == Result::PickedUpItem);
    REQUIRE(mission.completed_steps().size() == 2);
    CHECK_FALSE(mission.completed());

    REQUIRE(walk({-4.02F, 4.65F}));
    REQUIRE(walk({-4.02F, -4.25F}));
    CHECK(player.position.y == doctest::Approx(0.F).epsilon(.005));
    REQUIRE(walk({3.82F, -4.F}));
    REQUIRE(walk({3.82F, 5.85F}));
    REQUIRE(use("archive_reader") == Result::ActivatedTarget);
    CHECK(mission.completed());
    CHECK(mission.status().total_steps == 3);
}
