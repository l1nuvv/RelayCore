#include "relaycore/core/paths.h"
#include "relaycore/physics/player_motion.h"
#include "relaygame/enemy_navigation.h"
#include "relaygame/level_session_builder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

namespace
{
    using namespace RelayCore::physics;
    constexpr float dt = 1.F / 120;
    constexpr glm::vec3 eye_height{0, 1.62F, 0};

    auto hall() -> RelayGame::LevelSession
    {
        return RelayGame::LevelSessionBuilder{{}}.build(RelayCore::core::asset_path("levels/countercurrent.toml"));
    }

    auto visible(WorldQuery world, glm::vec3 from, glm::vec3 to) -> bool
    {
        const auto delta = to - from;
        const auto distance = glm::length(delta);
        return distance > .001F && !world.raycast(from, delta / distance, distance);
    }

    void walk_to(WorldQuery world, PlayerMotionState& player, glm::vec3 goal)
    {
        const PlayerMotionConfig config{.max_speed = 3.5F};
        for (int tick = 0; tick < 1200; ++tick)
        {
            const auto delta = goal - player.position;
            const float distance = std::hypot(delta.x, delta.z);
            if (distance < .08F && player.grounded)
            {
                CHECK(std::abs(delta.y) < .025F);
                return;
            }
            update_grounded(
                player,
                {.forward_axis = std::min(distance, 1.F)},
                std::atan2(delta.z, delta.x),
                dt,
                world,
                config
            );
        }
        FAIL("Walking route blocked before waypoint " << goal.x << ", " << goal.y << ", " << goal.z);
    }
} // namespace

TEST_CASE("countercurrent stairs and upper threshold remain walkable without killing enemies")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto session = hall();
    REQUIRE(session.physics_fixture);
    CHECK(session.authoring_warnings.empty());
    CHECK(session.exits.empty());
    std::vector<WorldCollider> actors;
    for (const auto& enemy : session.enemies)
        actors.push_back({.bounds = RelayGame::enemy_bounds(enemy.state), .object = {WorldObjectKind::Enemy}});
    const auto world = WorldQuery{*session.physics_fixture}.with_actors(actors);
    PlayerMotionState player{.position = session.spawn_position, .grounded = true};
    const std::array route{
        glm::vec3{-1.8F, 0, 2},
        glm::vec3{-5.8F, .75F, 2},
        glm::vec3{-5.8F, 3, -4.3F},
        glm::vec3{-5.8F, 3, -5.35F},
        glm::vec3{0, 3, -5.06F}, // Diagonal approach to the rear corner of the switchbox.
        glm::vec3{5.1F, 3, -5.35F},
        glm::vec3{5.1F, 3, -7},
    };
    RelayGame::MissionRuntime mission;
    mission.reset(session.mission_definition);
    for (const auto& goal : route)
    {
        walk_to(world, player, goal);
        mission.update(make_player_aabb(player.position, .3F, 1.8F), session.doors, {}, {}, {});
        CHECK(mission.completed() == (goal == route.back()));
    }
    for (auto waypoint = route.rbegin() + 1; waypoint != route.rend(); ++waypoint)
        walk_to(world, player, *waypoint);
    walk_to(world, player, session.spawn_position);
}

TEST_CASE("walking down the countercurrent gallery stairs retains footing and accepts a jump")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto session = hall();
    REQUIRE(session.physics_fixture);
    const WorldQuery world{*session.physics_fixture};
    const PlayerMotionConfig config{.max_speed = 3.5F};
    PlayerMotionState player{.position = {-5.8F, 3.001F, -4.3F}, .grounded = true};
    constexpr float down_stairs = 1.570796327F; // +Z, from the gallery towards the inspection landing.
    bool tried_jump = false;
    int airborne_ticks = 0;
    for (int tick = 0; tick < 360 && player.position.z < 1.6F; ++tick)
    {
        update_grounded(player, {.forward_axis = 1}, down_stairs, dt, world, config);
        airborne_ticks += !player.grounded;
        if (!tried_jump && player.position.z > -2.13F)
        {
            // Press Space on the first lower tread, without interrupting the no-jump walk.
            auto jumper = player;
            GroundedMoveDiagnostics jump;
            update_grounded(jumper, {.forward_axis = 1, .jump_pressed = true}, down_stairs, dt, world, config, &jump);
            CHECK(jump.jumped);
            CHECK(jumper.velocity.y > 0);
            tried_jump = true;
        }
    }
    REQUIRE(tried_jump);
    CHECK(airborne_ticks == 0);
    CHECK(player.position.z >= 1.6F);
    CHECK(player.position.y == doctest::Approx(.75F).epsilon(.01));
}

TEST_CASE("precision walking allows a short approach to the open gallery edge")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto session = hall();
    REQUIRE(session.physics_fixture);
    const WorldQuery world{*session.physics_fixture};
    const PlayerMotionConfig config{.max_speed = 3.5F, .sprint_multiplier = 1.5F};

    // +Z faces the unguarded gallery edge. Apply the same short input and let the player come to rest.
    auto approach = [&](bool precision, bool sprint) {
        PlayerMotionState player{.position = {.5F, 3.001F, -3.4F}, .grounded = true};
        for (int tick = 0; tick < 240; ++tick)
            update_grounded(player, {.forward_axis = tick < 40 ? 1.F : 0.F, .sprint = sprint, .slow = precision},
                            1.570796327F, dt, world, config);
        return player;
    };
    const auto careful = approach(true, false);
    CHECK(careful.position.z > -3.2F);
    CHECK(careful.position.y == doctest::Approx(3.001F));
    CHECK(careful.grounded);
    CHECK(approach(true, true).position == careful.position);
    CHECK(approach(false, false).position.y < .01F);
}

TEST_CASE("countercurrent intake exposes the threats while allowing a safe survey")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto session = hall();
    REQUIRE(session.physics_fixture);
    const WorldQuery world{*session.physics_fixture};
    REQUIRE(session.enemies.size() == 2);
    const auto eye = session.spawn_position + eye_height;
    REQUIRE_FALSE(session.mission_definition.steps.empty());
    const auto& exit = session.mission_definition.steps.back().bounds;
    const auto target = (exit.mins + exit.maxs) * .5F;
    CHECK(visible(world, eye, target));
    for (const auto& enemy : session.enemies)
    {
        const auto body = RelayGame::enemy_bounds(enemy.state);
        CHECK(visible(world, eye, (body.mins + body.maxs) * .5F));
        if (enemy.ranged_attack)
        {
            const auto gallery_eye = enemy.state.position + eye_height;
            CHECK(visible(world, gallery_eye, eye));
            CHECK(visible(world, gallery_eye, {target.x, target.y, -5.9F})); // Face of the recessed exit.
        }
    }
    RelayCore::gameplay::PlayerCombatState player;
    std::vector<WorldCollider> blockers;
    const auto bounds = make_player_aabb(session.spawn_position, .3F, 1.8F);
    for (int tick = 0; tick < 1200; ++tick)
    {
        const auto threats = RelayGame::update_enemies(world, bounds, eye, player, session.enemies, dt, blockers);
        REQUIRE(threats.windups == 0);
    }
    CHECK(player.health == player.max_health);
}

TEST_CASE("countercurrent enemies threaten the exposed floor and traverse the gallery")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto session = hall();
    REQUIRE(session.physics_fixture);
    const WorldQuery world{*session.physics_fixture};
    RelayGame::prepare_enemy_navigation(world, session.enemies);
    const auto shooter = std::ranges::find(session.enemies, true, &RelayGame::RuntimeEnemy::ranged_attack);
    const auto rover = std::ranges::find(session.enemies, true, &RelayGame::RuntimeEnemy::lunge_attack);
    REQUIRE(shooter != session.enemies.end());
    REQUIRE(rover != session.enemies.end());
    std::vector<WorldCollider> blockers;
    RelayCore::gameplay::PlayerCombatState player;
    const auto advance = [&](glm::vec3 feet) {
        return RelayGame::update_enemies(
            world,
            make_player_aabb(feet, .3F, 1.8F),
            feet + eye_height,
            player,
            session.enemies,
            dt,
            blockers
        );
    };
    // A visible lens alone is insufficient: the deck lip can intercept both shots.
    const glm::vec3 plate{0, .01F, .24F};
    const auto body = RelayGame::enemy_bounds(shooter->state);
    CHECK(visible(world, plate + eye_height, (body.mins + body.maxs) * .5F));
    CHECK_FALSE(visible(world, {4.2F, 1.62F, 2}, shooter->state.position + glm::vec3{0, .75F, 0}));
    unsigned shots = 0;
    for (int tick = 0; tick < 240; ++tick)
        shots += advance(plate).shots;
    CHECK(shots > 0);
    CHECK(player.health < player.max_health);

    player = {};
    const glm::vec3 upper{-.1F, 3.01F, -3.45F};
    const auto initial_distance = glm::distance(rover->state.position, upper);
    unsigned strikes = 0;
    for (int tick = 0; tick < 1200 && strikes == 0; ++tick)
    {
        strikes += advance(upper).strikes;
        REQUIRE(rover->state.position.y > 2.9F);
    }
    CHECK(strikes > 0);
    CHECK(glm::distance(rover->state.position, upper) < initial_distance);
    CHECK(glm::distance(rover->state.position, upper) < 1.2F);
}

TEST_CASE("countercurrent rover takes the rear lane around the shooter")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto session = hall();
    REQUIRE(session.physics_fixture);
    const WorldQuery world{*session.physics_fixture};
    RelayGame::prepare_enemy_navigation(world, session.enemies);
    const auto rover = std::ranges::find(session.enemies, true, &RelayGame::RuntimeEnemy::lunge_attack);
    const auto shooter = std::ranges::find(session.enemies, true, &RelayGame::RuntimeEnemy::ranged_attack);
    REQUIRE(rover != session.enemies.end());
    REQUIRE(shooter != session.enemies.end());

    const glm::vec3 feet{-3.25F, 3.01F, -4.30F};
    REQUIRE(probe_ground(world, feet, {}));
    const auto player_bounds = make_player_aabb(feet, .3F, 1.8F);
    RelayCore::gameplay::PlayerCombatState player;
    std::vector<WorldCollider> blockers;
    bool took_rear_lane = false;
    unsigned strikes = 0;
    for (int tick = 0; tick < 960 && strikes == 0 && player.alive; ++tick)
    {
        const auto threats =
            RelayGame::update_enemies(world, player_bounds, feet + eye_height, player, session.enemies, dt, blockers);
        strikes += threats.strikes;
        took_rear_lane |= rover->state.position.z < -4.6F;
        REQUIRE(rover->state.position.y > 2.9F);
        REQUIRE_FALSE(overlaps(RelayGame::enemy_bounds(rover->state), RelayGame::enemy_bounds(shooter->state), .001F));
    }
    CHECK(took_rear_lane);
    CHECK(strikes > 0);
    CHECK(rover->state.position.x < -1.4F);
}

TEST_CASE("countercurrent right gallery retains an encounter signal before the recessed exit")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto session = hall();
    REQUIRE(session.physics_fixture);
    const WorldQuery world{*session.physics_fixture};
    const auto shooter = std::ranges::find(session.enemies, true, &RelayGame::RuntimeEnemy::ranged_attack);
    const auto rover = std::ranges::find(session.enemies, true, &RelayGame::RuntimeEnemy::lunge_attack);
    REQUIRE(shooter != session.enemies.end());
    REQUIRE(rover != session.enemies.end());
    const auto source = shooter->state.position + glm::vec3{0, .75F, 0};

    // Compare actual positions on the authored gallery, not a simulated human route.
    const std::array approach{
        rover->state.position,
        glm::vec3{3.4F, 3.01F, -4.3F},
        glm::vec3{4.1F, 3.01F, -4.9F},
        glm::vec3{5.1F, 3.01F, -5.35F},
    };
    for (const auto& feet : approach)
    {
        CAPTURE(feet.x);
        CAPTURE(feet.z);
        REQUIRE(probe_ground(world, feet, {}));
        CHECK_FALSE(world.overlaps_box(make_player_aabb(feet, .3F, 1.8F), .001F));
        CHECK(visible(world, source, feet + glm::vec3{0, 1.F, 0}));
    }
    // A sheltered endpoint still exists: no requirement to remove the remaining machine.
    CHECK_FALSE(visible(world, source, {5.1F, 4.01F, -5.9F}));
}
