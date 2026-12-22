#include "relaycore/core/paths.h"
#include "relaycore/physics/player_motion.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/usable_interaction.h"

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

#include <algorithm>
#include <cmath>
#include <doctest/doctest.h>
#include <glm/geometric.hpp>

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
        const auto bounds = physics::make_player_aabb(player.position, config.collision.radius, config.collision.height);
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
        return gameplay::find_focused_usable(eye, glm::normalize(item.origin - eye), session.usables, 2.25F, .75F,
                                             world).usable_index;
    };
    const auto use = [&](std::string_view name) {
        CAPTURE(name);
        const auto it = find(name);
        REQUIRE(focus(*it) == it - session.usables.begin());
        const auto event = RelayGame::apply_usable_interaction(*it, session.doors, session.usables, items, activated,
                                                               signaled);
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
