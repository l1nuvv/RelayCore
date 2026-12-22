#include "relaycore/core/paths.h"
#include "relaycore/physics/collision.h"
#include "relaycore/render/model_asset.h"
#include "relaycore/world/blockout_loader.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/static_props.h"
#include "relaygame/usable_interaction.h"

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <ranges>

TEST_CASE("Signal Exchange: trace a working line across the two bays and collect its acknowledgement")
{
    using namespace RelayCore;
    using Result = gameplay::UseInteractionOutcome;
    test::ScopedTempDirectory temp;
    test::ScopedTestLogger logger{temp.path() / "logs"};
    auto session = RelayGame::LevelSessionBuilder{{}}.build(core::asset_path("levels/signal_exchange.toml"));
    REQUIRE(session.exits.empty()); // This route must not advance into the campaign.
    REQUIRE(session.enemies.empty());
    REQUIRE(session.combat.turrets.empty());
    REQUIRE(session.combat.hazards.empty());
    REQUIRE(session.doors.size() == 1);

    RelayGame::MissionRuntime mission;
    mission.reset(session.mission_definition);
    std::vector<std::string> inventory, activated, signaled;
    std::vector<physics::WorldCollider> doors;
    auto position = session.spawn_position;
    const auto world = [&]() -> physics::WorldQuery {
        gameplay::collect_blocking_doors(session.doors, doors);
        if (session.physics_fixture)
            return {*session.physics_fixture, doors};
        return {session.world_colliders, doors};
    };
    constexpr float dt = 1.F / 120;
    auto repeaters = std::views::filter(session.environment, [](const auto& effect) {
        return effect.kind == RelayGame::EnvironmentKind::LineRepeater;
    });
    REQUIRE(std::ranges::distance(repeaters) == 2);
    const auto repeater_strength = [&](float expected) {
        for (const auto& effect : repeaters)
        {
            CHECK(effect.mark == "02");
            CHECK(effect.strength == doctest::Approx(expected));
        }
    };
    const auto check_local_indicator_visible = [&] {
        const auto indicator = std::ranges::find_if(repeaters, [&](const auto& effect) {
            return (effect.origin.x > 0) == (position.x > 0);
        });
        REQUIRE(indicator != repeaters.end());
        const auto eye = position + glm::vec3{0, 1.65F, 0};
        const auto sight = indicator->origin - eye;
        CHECK_FALSE(world().raycast(eye, glm::normalize(sight), glm::length(sight)).has_value());
    };
    const auto tick = [&] {
        const auto actor = physics::make_player_aabb(position, .3F, 1.8F);
        static_cast<void>(gameplay::update_doors(dt, actor, session.doors));
        mission.update(actor, session.doors, inventory, activated, signaled);
        RelayGame::update_world_environment(session.environment, activated, dt);
    };
    const auto approach = [&](glm::vec2 destination, int budget = 600) {
        for (int i = 0; i < budget; ++i)
        {
            const auto delta = destination - glm::vec2{position.x, position.z};
            if (glm::length(delta) < .04F)
                return true;
            const auto velocity = 3.F * glm::normalize(delta);
            position = physics::move_and_collide(world(), position, {velocity.x, -1.F, velocity.y}, dt, {}, true)
                           .position;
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
        tick();
        return event.kind;
    };

    // The booth cannot be reached by simply walking to the visible door.
    REQUIRE(approach({2.5F, -.5F}));
    CHECK_FALSE(approach({2.5F, 6.5F}, 360));
    CHECK(position.z < 5.5F);
    REQUIRE(approach({3.7F, 4.F}));
    CHECK(use("dispatch_selector") == Result::Locked);
    check_local_indicator_visible();
    repeater_strength(0);

    // Return through the central junction; the partition separates the two bays.
    REQUIRE(approach({2.5F, -.7F}));
    REQUIRE(approach({-2.5F, -.7F}));
    REQUIRE(approach({-3.1F, 1.7F}));
    bool early_pickup = false;
    SUBCASE("discover the spare fuse before checking the receiver")
    {
        early_pickup = true;
        REQUIRE(use("spare_fuse") == Result::PickedUpItem);
    }
    SUBCASE("trace the line first and try an unpowered transmitter") {}

    REQUIRE(approach({-1.1F, 4.2F}));
    check_local_indicator_visible();
    repeater_strength(0);
    REQUIRE(use("receiver") == Result::ActivatedTarget);
    for (int i = 0; i < 39; ++i)
        tick();
    repeater_strength(.5F); // Both needles are in motion before walking to the transmitting bay.
    const auto cross = [&](float from, float to) {
        REQUIRE(approach({from, -.7F}));
        REQUIRE(approach({to, -.7F}));
    };
    if (!early_pickup)
    {
        cross(-1.1F, 2.5F);
        REQUIRE(approach({3.7F, 4.F}));
        CHECK(use("dispatch_selector") == Result::MissingRequiredItem);
        cross(2.5F, -2.5F);
        REQUIRE(approach({-3.1F, 1.7F}));
        REQUIRE(use("spare_fuse") == Result::PickedUpItem);
    }
    cross(-2.2F, 2.5F);
    REQUIRE(approach({3.7F, 1.85F}));
    CHECK(use("loop_selector") == Result::ActivatedTarget);
    repeater_strength(1); // The local loop cannot erase the received reading.
    CHECK(gameplay::is_door_blocking(session.doors.front()));
    CHECK_FALSE(mission.completed());
    REQUIRE(approach({3.7F, 4.F}));
    REQUIRE(use("dispatch_selector") == Result::ActivatedTarget);
    REQUIRE(approach({2.5F, 4.F}));
    for (int i = 0; i < 180; ++i)
        tick();
    REQUIRE(approach({2.5F, 7.7F}));
    CHECK_FALSE(mission.completed());
    REQUIRE(use("receipt_printer") == Result::ActivatedTarget);
    CHECK(mission.completed());
    CHECK(mission.status().total_steps == 4);
}

TEST_CASE("Signal Exchange: the receiving bay has a staged, noninteractive paper recorder")
{
    using namespace RelayCore;
    test::ScopedTempDirectory temp;
    test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto level = load_blockout_level(core::asset_path("levels/signal_exchange.toml"));
    const auto props = RelayGame::build_static_props(level);
    const auto wanted = core::asset_path("models/relay_trace_recorder.rcmodel");
    const auto prop = std::ranges::find(props, wanted, &RelayGame::StaticProp::model);
    REQUIRE(prop != props.end());
    CHECK_FALSE(prop->collider.has_value());
    CHECK(prop->collision_product.empty());
    const auto model = render::read_model_asset(prop->model);
    CHECK_FALSE(model.meshes.empty());
    CHECK_FALSE(model.parts.empty());
}
