#include "relaycore/core/paths.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/save_game.h"
#include "relaygame/usable_interaction.h"

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <stdexcept>

TEST_CASE("Sluice Gallery: inspect the instrument, reverse the lock and walk back to reception")
{
    using namespace RelayCore;
    using Result = gameplay::UseInteractionOutcome;
    test::ScopedTempDirectory temp;
    test::ScopedTestLogger logger{temp.path() / "logs"};
    auto session = RelayGame::LevelSessionBuilder{{}}.build(core::asset_path("levels/sluice_gallery.toml"));
    auto previous_level = session.level;
    for (auto& entity : previous_level.entities)
        entity.properties.erase("vent_on_cycle");
    CHECK(RelayGame::fingerprint_level(previous_level) == RelayGame::fingerprint_level(session.level));
    REQUIRE(session.exits.empty());
    REQUIRE(session.enemies.empty());
    REQUIRE(session.combat.turrets.empty());
    REQUIRE(session.combat.hazards.empty());
    REQUIRE(session.doors.size() == 2);
    REQUIRE_FALSE(RelayGame::find_default_spawn_overlap(session, "player_spawn").has_value());

    RelayGame::MissionRuntime mission;
    mission.reset(session.mission_definition);
    std::vector<std::string> inventory, activated, signaled;
    std::vector<physics::WorldCollider> blockers;
    auto position = session.spawn_position;
    physics::CollisionConfig body;
    constexpr float dt = 1.F / 120;
    const auto actor = [&] { return physics::make_player_aabb(position, body.radius, body.height); };
    const auto world = [&]() -> physics::WorldQuery {
        gameplay::collect_blocking_doors(session.doors, actor(), blockers);
        return {session.world_colliders, blockers};
    };
    const auto tick = [&] {
        static_cast<void>(gameplay::update_doors(dt, actor(), session.doors));
        gameplay::update_runtime_usables(session.doors, session.usables);
        mission.update(actor(), session.doors, inventory, activated, signaled);
    };
    const auto walk = [&](glm::vec2 to, int budget = 600) {
        for (int i = 0; i < budget; ++i)
        {
            const auto delta = to - glm::vec2{position.x, position.z};
            if (glm::length(delta) < .04F)
                return true;
            const auto v = 3.F * glm::normalize(delta);
            position = physics::move_and_collide(world(), position, {v.x, -1.F, v.y}, dt, body, true).position;
            tick();
        }
        return false;
    };
    const auto use = [&](std::string_view name) {
        CAPTURE(name);
        const auto item = std::ranges::find(session.usables, name, &gameplay::RuntimeUsable::name);
        REQUIRE(item != session.usables.end());
        const auto eye = position + glm::vec3{0, 1.65F, 0};
        const auto focus = gameplay::find_focused_usable(
            eye, glm::normalize(item->origin - eye), session.usables, 2.25F, .75F, world()
        );
        REQUIRE(focus.usable_index == item - session.usables.begin());
        const auto event = RelayGame::apply_usable_interaction(*item, session.doors, session.usables, inventory,
                                                               activated, signaled);
        const bool chamber_valve = name == "to_gallery" || name == "to_dock";
        CHECK(item->vent_on_cycle == chamber_valve);
        if (chamber_valve)
            CHECK(event.chain_applied == (event.kind == Result::ActivatedTarget));
        tick();
        return event.kind;
    };
    const auto wait_for_motor = [&] {
        for (int i = 0; i < 180; ++i)
            tick();
    };

    CHECK_FALSE(walk({0, 1.15F}, 260)); // Both sides start sealed.
    CHECK(mission.completed_steps().empty());
    REQUIRE(walk({1.55F, -2.85F}));
    REQUIRE(use("call_chamber") == Result::ActivatedTarget);
    wait_for_motor();
    REQUIRE(walk({0, -2.8F}));
    REQUIRE(walk({0, 1.15F}));
    CHECK_FALSE(walk({0, 5.F}, 250));
    REQUIRE(walk({.95F, 1.15F}));
    CHECK(use("to_dock") == Result::Locked);
    REQUIRE(walk({-.95F, 1.15F}));
    REQUIRE(use("to_gallery") == Result::ActivatedTarget);
    wait_for_motor();
    CHECK_FALSE(walk({0, -3.F}, 260)); // Delivery cycle closed the door we came through.
    REQUIRE(walk({0, 6.6F}));
    CHECK_FALSE(walk({0, 10.F}, 230)); // Trestle is too low for the standing body.
    REQUIRE(walk({0, 6.6F}));

    SUBCASE("the entire inspection is accessible standing, via the marked east aisle")
    {
        REQUIRE(walk({3.7F, 6.6F}));
        REQUIRE(walk({3.7F, 10.F}));
    }
    SUBCASE("the optional 1.32 m service opening fits a compact 1.08 m body")
    {
        body.height = 1.08F;
        REQUIRE(walk({0, 10.F}));
        body.height = 1.80F;
    }

    REQUIRE(walk({-1.4F, 12.6F}));
    REQUIRE(use("gallery_meter") == Result::ActivatedTarget);
    CHECK_FALSE(mission.completed()); // Recording the pressure isn't the end of the round trip.
    REQUIRE(walk({3.7F, 10.F}));
    REQUIRE(walk({3.7F, 6.6F}));
    REQUIRE(walk({0, 5.F}));
    REQUIRE(walk({0, 1.15F}));
    REQUIRE(walk({.95F, 1.15F}));
    REQUIRE(use("to_dock") == Result::ActivatedTarget);
    wait_for_motor();
    CHECK_FALSE(walk({0, 5.F}, 250)); // Reverse cycle seals the gallery side.
    CHECK_FALSE(mission.completed());
    REQUIRE(walk({0, -4.65F}));
    CHECK(mission.completed());
    CHECK(mission.status().total_steps == 4);
    CHECK(inventory.empty());
}

TEST_CASE("Sluice Gallery: operators can see the moving register while looking at its control")
{
    using namespace RelayCore;
    test::ScopedTempDirectory temp;
    test::ScopedTestLogger logger{temp.path() / "logs"};
    auto session = RelayGame::LevelSessionBuilder{{}}.build(core::asset_path("levels/sluice_gallery.toml"));
    for (const auto& console : session.usables)
    {
        if (console.name != "to_gallery" && console.name != "to_dock")
            continue;
        const auto door = std::ranges::find(session.doors, console.target, &gameplay::RuntimeDoor::name);
        REQUIRE(door != session.doors.end());
        const auto vent = std::ranges::find(session.environment, door->authored_entity_index,
                                             &RelayGame::EnvironmentEffect::door_entity);
        REQUIRE(vent != session.environment.end());
        CHECK(vent->kind == RelayGame::EnvironmentKind::DoorLouvers);
        // The register stays clear of the actual button face and the center of the walking lane.
        CHECK(vent->origin.z - .55F * vent->scale > console.origin.z + .19F);
        CHECK(std::abs(vent->origin.x) - .22F * vent->scale > 1.8F);
        CHECK(vent->origin.x * console.origin.x > 0);
        const auto eye = glm::vec3{console.origin.x * .50F, 1.65F, console.origin.z};
        const auto forward = glm::normalize(console.origin - eye);
        const auto right = glm::normalize(glm::cross(forward, glm::vec3{0, 1, 0}));
        const auto up = glm::cross(right, forward);
        // From the same E-use position as the walkthrough, with the reticle on the button,
        // the center of every blade stays in a 60-degree vertical, 4:3 frame (or wider).
        for (int i = 0; i < 4; ++i)
        {
            const auto axle = vent->origin + vent->scale * glm::vec3{
                (vent->origin.x < 0 ? 1.F : -1.F) * .159F, (i - 1.5F) * .17F, 0};
            const auto delta = axle - eye;
            const auto half_height = .57735027F * glm::dot(delta, forward);
            CHECK(std::abs(glm::dot(delta, right)) < half_height * (4.F / 3.F));
            CHECK(std::abs(glm::dot(delta, up)) < half_height);
        }
        const auto ray = vent->origin - eye;
        const physics::WorldQuery world{session.world_colliders};
        CHECK_FALSE(world.raycast(eye, glm::normalize(ray), glm::length(ray)).has_value());
    }
    REQUIRE(std::ranges::count(session.environment, RelayGame::EnvironmentKind::DoorLouvers,
                               &RelayGame::EnvironmentEffect::kind) == 2);
    auto wrong = std::ranges::find_if(session.level.entities, [](const auto& entity) {
        return entity.classname == "world_effect" && entity.properties.contains("door");
    });
    REQUIRE(wrong != session.level.entities.end());
    wrong->properties["door"] = "gallery_meter";
    CHECK_THROWS_AS((void)RelayGame::build_world_environment(session.level), std::runtime_error);
}
