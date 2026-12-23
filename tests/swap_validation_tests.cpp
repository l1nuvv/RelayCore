#include "relaycore/core/paths.h"
#include "relaycore/render/player_ui_data.h"
#include "relaygame/game_world_runtime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <doctest/doctest.h>
#include <fstream>
#include <iterator>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

namespace
{
    using namespace RelayCore::physics;
    using namespace RelayGame;
    using RelayCore::SurfaceMaterial;
    using RelayCore::gameplay::DoorState;

    void aim(SavedGame& save, glm::vec3 point)
    {
        const auto delta = point - save.player.position - glm::vec3{0, GroundedPlayerControllerConfig{}.eye_height, 0};
        save.player.view_angles = {std::atan2(delta.z, delta.x), std::atan2(delta.y, std::hypot(delta.x, delta.z))};
    }

    struct SwapRoom {
        RelayCore::test::ScopedTempDirectory temp;
        RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
        LevelSession session;
        GameWorldRuntime game;

        SwapRoom()
        {
            session.level_path = "countercurrent.toml";
            session.spawn_position = {};
            session.world_colliders.push_back({.bounds = {{-25, -1, -25}, {25, 0, 25}}});
            session.level.entities = {
                {.classname = "player_spawn"},
                {.classname = "enemy_rover", .origin = {6, 0, 0}, .properties = {{"attack_style", "lunge"}}},
            };
            session.enemies = build_enemies(session.level);
        }

        void load(glm::vec3 look_at = {6, .5F, 0})
        {
            session.runtime_registry.build(session.level, session.doors, {}, {});
            game.load_level_session({}, session);
            auto save = game.capture_saved_game(0, false);
            save.player.grounded = true;
            aim(save, look_at);
            game.restore_saved_game(save);
        }
    };

    struct Fight {
        RelayCore::gameplay::PlayerCombatState player;
        std::vector<WorldCollider> blockers;

        auto step(WorldQuery world, RuntimeEnemy& enemy, glm::vec3 feet) -> EnemyThreatResult
        {
            return update_enemies(
                world,
                make_player_aabb(feet, .3F, 1.8F),
                feet + glm::vec3{0, 1.62F, 0},
                player,
                std::span{&enemy, 1},
                1.F / 120,
                blockers,
                {},
                true
            );
        }
    };

    void rejected(const SwapValidation& result, SwapFailure failure)
    {
        CHECK(result.failure == failure);
        CHECK_FALSE(result.available());
        CHECK_FALSE(result.destinations);
    }
} // namespace

TEST_CASE("swap uses fresh feet, clears motion and preserves the weapon cycle")
{
    SwapRoom room;
    room.load();
    const auto selected = room.game.query_swap();
    REQUIRE(selected.available());
    auto save = room.game.capture_saved_game(0, false);
    save.player.velocity = {2, 0, -1};
    save.enemies.front().position.x = 5;
    save.world.inventory_item_ids.push_back("weapon_shotgun");
    room.game.restore_saved_game(save);
    SUBCASE("shotgun")
    {
        REQUIRE(room.game.select_weapon(PlayerWeapon::Shotgun));
    }
    SUBCASE("pistol") {}
    const auto eye = room.game.debug_player_eye_position();
    const auto forward = room.game.scientist_pose().forward;
    REQUIRE(room.game.debug_apply_player_fire(eye, {0, 0, 1}).fired);
    room.game.debug_tick_combat(.04F);
    const auto cooldown = room.game.player_combat_state().weapon_cooldown_remaining_seconds;
    const auto pump = room.game.shotgun_cycle_remaining_seconds();
    const auto pistol = room.game.pistol_cycle_remaining_seconds();
    REQUIRE(cooldown > 0);
    REQUIRE(pump + pistol > 0);
    REQUIRE(room.game.try_swap(*selected.target));
    const auto after = room.game.capture_saved_game(0, false);
    CHECK(room.game.relay_exchange().departure == after.enemies.front().position);
    CHECK(room.game.relay_exchange().arrival == after.player.position);
    CHECK(after.player.position == save.enemies.front().position);
    CHECK(after.enemies.front().position == save.player.position);
    CHECK(after.player.velocity == glm::vec3{});
    CHECK(after.player.grounded);
    CHECK(after.enemies.front().vertical_speed == 0);
    CHECK(room.game.scientist_pose().forward == forward);
    CHECK(room.game.debug_player_eye_position() == eye + after.player.position);
    CHECK(room.game.player_combat_state().weapon_cooldown_remaining_seconds == cooldown);
    CHECK(room.game.shotgun_cycle_remaining_seconds() == pump);
    CHECK(room.game.pistol_cycle_remaining_seconds() == pistol);
    CHECK_FALSE(room.game.debug_apply_player_fire(eye, {0, 0, 1}).fired);
}

using RelayCore::render::RelayState;

TEST_CASE("swap requires a new charge after four seconds of simulation")
{
    SwapRoom room;
    room.session.enemies.push_back({.state = {.entity_index = 2, .position = {12, 0, 0}}});
    room.load();
    CHECK(room.game.build_hud_presentation().relay == RelayState::Available);
    REQUIRE(room.game.try_swap({1}));
    CHECK(room.game.build_hud_presentation().relay_charge == 0);
    CHECK(room.game.relay_exchange().active());
    CHECK(room.game.relay_exchange().departure == glm::vec3{});
    CHECK(room.game.relay_exchange().arrival == glm::vec3{6, 0, 0});
    CHECK(room.game.relay_exchange().sound_pending);
    REQUIRE(room.game.query_swap(SwapTargetId{2}).available());
    for (int tick = 0; tick < 240; ++tick)
        room.game.debug_tick_combat(1.F / 120);
    CHECK(room.game.build_hud_presentation().relay == RelayState::Charging);
    CHECK(room.game.build_hud_presentation().relay_charge == doctest::Approx(.5));
    CHECK_FALSE(room.game.relay_exchange().active());
    CHECK_FALSE(room.game.relay_exchange().sound_pending);
    for (int tick = 240; tick < 479; ++tick)
        room.game.debug_tick_combat(1.F / 120);
    CHECK_FALSE(room.game.try_swap({2}));
    CHECK_FALSE(room.game.relay_exchange().active());
    CHECK_FALSE(room.game.relay_exchange().sound_pending);
    CHECK_FALSE(room.game.enemies()[1].displaced);
    CHECK(room.game.enemies()[1].state.mode == EnemyMode::Idle);
    CHECK(room.game.debug_player_position().x == 6);
    room.game.debug_tick_combat(1.F / 120);
    CHECK(room.game.build_hud_presentation().relay == RelayState::Available);
    CHECK(room.game.try_swap({2}));
    CHECK(room.game.relay_exchange().active());
    CHECK(room.game.relay_exchange().departure == glm::vec3{6, 0, 0});
    CHECK(room.game.relay_exchange().arrival == glm::vec3{12, 0, 0});
    CHECK(room.game.debug_player_position().x == 12);
    CHECK(room.game.enemies()[0].state.last_seen.x == 6);
    CHECK(room.game.enemies()[1].state.last_seen.x == 12);
}

TEST_CASE("swap cancels windup once and restarts combat from the landing point")
{
    SwapRoom room;
    auto& source = room.session.enemies.front();
    SUBCASE("rover") {}
    SUBCASE("shooter")
    {
        source.ranged_attack = true;
        source.lunge_attack = false;
    }
    source.move_speed = 2.6F;
    source.state.mode = EnemyMode::Windup;
    source.state.timer = .001F;
    source.state.last_seen = {-4, 0, 0};
    source.route_points = {{3, 0, 0}};
    room.load();
    CHECK_FALSE(room.game.try_swap({2}));
    CHECK(room.game.enemies().front().state.mode == EnemyMode::Windup);
    CHECK(room.game.enemies().front().state.timer == .001F);
    REQUIRE(room.game.try_swap({1}));
    auto enemy = room.game.enemies().front();
    REQUIRE(enemy.state.mode == EnemyMode::Recovery);
    CHECK(enemy.state.timer == doctest::Approx(.95F));
    Fight fight;
    const WorldQuery world{room.session.world_colliders};
    const auto target = room.game.debug_player_position();
    unsigned warnings = 0, shots = 0, strikes = 0;
    for (int tick = 0; tick < 480 && !shots && !strikes; ++tick)
    {
        const auto events = fight.step(world, enemy, target);
        warnings += events.windups;
        strikes += events.strikes;
        shots += events.shots;
        if (tick == 110)
        {
            CHECK(glm::length(enemy.state.position) < .002F);
            CHECK(enemy.state.mode == EnemyMode::Recovery);
            CHECK(warnings + shots + strikes == 0);
        }
    }
    CHECK(warnings == 1);
    CHECK(shots == unsigned(source.ranged_attack));
    CHECK(strikes == unsigned(source.lunge_attack));
    CHECK(fight.player.health == (source.ranged_attack ? 88 : 86));
    if (source.ranged_attack)
        CHECK(glm::distance(enemy.shot_trace.start, glm::vec3{0, .75F, 0}) < .002F);
    else
        CHECK(enemy.state.position.x > 4);
    const auto trace = enemy.shot_trace;
    const auto health = fight.player.health;
    const auto origin = enemy.state.position;
    for (int i = 0; i < 3; ++i)
        fight.step(world, enemy, target);
    const auto timer = enemy.state.timer;
    enemy.route_count = 2;
    enemy.route_cursor = 1;
    enemy.route_replan_seconds = .4F;
    enemy.seeking_last_seen = true;
    land_enemy_after_swap(enemy, target);
    CHECK(enemy.route_count == 0);
    CHECK(enemy.route_cursor == 0);
    CHECK(enemy.route_replan_seconds == 0);
    CHECK_FALSE(enemy.seeking_last_seen);
    CHECK(enemy.state.timer == timer);
    CHECK(enemy.state.mode == EnemyMode::Recovery);
    CHECK(enemy.shot_trace.start == trace.start);
    CHECK(enemy.shot_trace.end == trace.end);
    if (source.ranged_attack)
        CHECK(enemy.shot_trace.remaining_seconds > 0);
    for (int i = 0; i < 100; ++i)
    {
        const auto events = fight.step(world, enemy, origin);
        REQUIRE(events.windups + events.shots + events.strikes == 0);
    }
    CHECK(fight.player.health == health);
}

TEST_CASE("swap shooter checks new sight and the actual firing ray")
{
    SwapRoom room;
    auto& enemy = room.session.enemies.front();
    enemy.ranged_attack = true;
    enemy.lunge_attack = false;
    enemy.state.mode = EnemyMode::Windup;
    land_enemy_after_swap(enemy, {});
    const glm::vec3 target{6, 0, 0};
    auto& walls = room.session.world_colliders;
    walls.push_back({.bounds = {{2, 0, -1}, {3, 3, 1}}});
    Fight fight;
    for (int i = 0; i < 150; ++i)
        REQUIRE(fight.step(WorldQuery{walls}, enemy, target).windups == 0);
    walls.pop_back();
    REQUIRE(fight.step(WorldQuery{walls}, enemy, target).windups == 1);
    walls.push_back({.bounds = {{2, 0, -1}, {3, 3, 1}}});
    unsigned shots = 0;
    for (int i = 0; i < 90; ++i)
        shots += fight.step(WorldQuery{walls}, enemy, target).shots;
    REQUIRE(shots == 1);
    CHECK(enemy.shot_trace.end.x == doctest::Approx(2));
    CHECK(fight.player.health == 100);
}

TEST_CASE("swap preserves fixed hazard contacts at world coordinates")
{
    SwapRoom room;
    room.session.combat.hazards.push_back({.bounds = {{5, 0, -1}, {7, 2, 1}}, .damage_per_second = 20});
    room.load();
    REQUIRE(room.game.try_swap({1}));
    const auto contacts = room.game.debug_apply_combat_threats(
        make_player_aabb(room.game.debug_player_position(), .3F, 1.8F),
        room.game.debug_player_eye_position(),
        .1F
    );
    CHECK(contacts.hazard_contacts == 1);
    CHECK(room.game.player_combat_state().health == 98);
}

TEST_CASE("swap execution is unavailable outside the exact countercurrent map")
{
    SwapRoom room;
    room.session.level_path = "other_countercurrent.toml";
    room.load();
    CHECK(room.game.build_hud_presentation().relay == RelayState::Hidden);
    REQUIRE(room.game.query_swap().available());
    CHECK_FALSE(room.game.try_swap({1}));
    CHECK(room.game.debug_player_position() == glm::vec3{});
    CHECK(room.game.enemies().front().state.position.x == 6);
}

TEST_CASE("swap measures the inclusive 16 metre limit between feet in three dimensions")
{
    SwapRoom room;
    for (const float x : {std::nextafter(16.F, 0.F), 16.F, std::nextafter(16.F, 17.F)})
    {
        CAPTURE(x);
        room.session.enemies.front().state.position = {x, 0, 0};
        room.load({x, .5F, 0});
        const auto result = room.game.query_swap();
        if (x > 16)
        {
            rejected(result, SwapFailure::OutOfRange);
            CHECK_FALSE(result.target);
            continue;
        }
        REQUIRE(result.available());
        CHECK(result.failure == SwapFailure::None);
        CHECK(result.target == SwapTargetId{1});
        CHECK(result.destinations->player_feet == glm::vec3{x, 0, 0});
        CHECK(result.destinations->enemy_feet == glm::vec3{});
    }
    room.session.enemies.front().state.position = {15.9F, 3, 0};
    room.session.world_colliders.push_back({.bounds = {{15, 2.8F, -1}, {17, 3, 1}}});
    room.load({15.9F, 3.5F, 0});
    rejected(room.game.query_swap(), SwapFailure::OutOfRange);
}

TEST_CASE("swap follows the nearest actual hit and breaks shared edges by authored id")
{
    SwapRoom room;
    auto& enemies = room.session.enemies;
    enemies.push_back({.state = {.entity_index = 2, .position = {9, 0, .18F}}});
    for (int order = 0; order < 2; ++order)
    {
        for (float z : {-.025F, 0.F, .025F})
        {
            room.load({6, .7F, z});
            const auto hit = room.game.query_swap();
            REQUIRE(hit.available());
            CHECK(hit.target == SwapTargetId{1});
        }
        std::ranges::reverse(enemies);
    }
    room.load({6, .7F, -.46F});
    CHECK(room.game.build_hud_presentation().relay == RelayState::Idle);
    rejected(room.game.query_swap(), SwapFailure::NoTarget);
    enemies[0].state.position.z = -enemy_collision.radius;
    enemies[1].state.position = {6, 0, enemy_collision.radius};
    for (int order = 0; order < 2; ++order)
    {
        room.load();
        const auto hit = room.game.query_swap();
        REQUIRE(hit.available());
        CHECK(hit.target == SwapTargetId{1});
        std::ranges::reverse(enemies);
    }
}

TEST_CASE("swap revalidates the same live target through windup lunge recovery and death")
{
    SwapRoom room;
    room.session.enemies.push_back({.state = {.entity_index = 2, .position = {8, 0, 0}}});
    room.load();
    auto save = room.game.capture_saved_game(0, false);
    auto& first = save.enemies[0];
    const auto id = room.game.query_swap().target;
    REQUIRE(id == SwapTargetId{1});
    for (const auto mode : {EnemyMode::Chasing, EnemyMode::Windup, EnemyMode::Lunging, EnemyMode::Recovery})
    {
        first.mode = mode;
        first.timer = .15F;
        room.game.restore_saved_game(save);
        const auto result = room.game.query_swap(id);
        if (mode == EnemyMode::Lunging)
        {
            rejected(result, SwapFailure::Lunging);
            const auto hud = room.game.build_hud_presentation();
            CHECK(hud.relay == RelayState::Blocked);
            CHECK(hud.relay_hint == "Подождите");
            CHECK_FALSE(result.target);
        } else
            CHECK(result.available());
        CHECK(room.game.enemies()[0].state.mode == mode);
        CHECK(room.game.enemies()[0].state.timer == .15F);
    }
    first.position.x = 5;
    room.game.restore_saved_game(save);
    const auto moved = room.game.query_swap(id);
    REQUIRE(moved.available());
    CHECK(moved.destinations->player_feet == first.position);
    first.health = 0;
    first.mode = EnemyMode::Dead;
    room.game.restore_saved_game(save);
    rejected(room.game.query_swap(id), SwapFailure::TargetLost);
    CHECK_FALSE(room.game.try_swap(*id));
    CHECK(room.game.debug_player_position() == save.player.position);
    CHECK(room.game.enemies()[1].state.position == save.enemies[1].position);
    CHECK(room.game.query_swap().target == SwapTargetId{2});
    CHECK(room.game.build_hud_presentation().relay == RelayState::Available);
    save.enemies[1].health = 0;
    room.game.restore_saved_game(save);
    rejected(room.game.query_swap(), SwapFailure::NoTarget);
    CHECK(room.game.build_hud_presentation().relay == RelayState::Idle);
    save.world.player_combat.alive = false;
    save.world.player_combat.health = 0;
    room.game.restore_saved_game(save);
    rejected(room.game.query_swap(), SwapFailure::PlayerUnavailable);
    CHECK(room.game.build_hud_presentation().relay == RelayState::Hidden);
}

TEST_CASE("swap cannot see through walls glass railings or an obstacle flush with the target")
{
    SwapRoom room;
    auto& boxes = room.session.world_colliders;
    SUBCASE("wall")
    {
        boxes.push_back({.bounds = {{2, 0, -1}, {3, 2, 1}}});
    }
    SUBCASE("glass")
    {
        boxes.push_back({{{3, 0, -1}, {3.04F, 2, 1}}, SurfaceMaterial::Glass});
    }
    SUBCASE("rail")
    {
        boxes.push_back({{{2.95F, 1, -1}, {3.05F, 1.12F, 1}}, SurfaceMaterial::Metal, {WorldObjectKind::PropCollider}});
    }
    SUBCASE("coplanar")
    {
        const float front = enemy_bounds(room.session.enemies.front().state).mins.x;
        boxes.push_back({.bounds = {{front, 0, -1}, {front + .05F, 2, 1}}});
    }
    SUBCASE("coplanar native triangle")
    {
        const float x = enemy_bounds(room.session.enemies.front().state).mins.x;
        const std::array triangles{PhysicsTriangle{{x, 0, -1}, {x, 2, 0}, {x, 0, 1}, SurfaceMaterial::Glass}};
        const std::array meshes{PhysicsMesh{triangles, {WorldObjectKind::CollisionMesh}}};
        room.session.physics_fixture = std::make_shared<PhysicsWorld>(boxes, meshes);
    }
    room.load();
    const auto hit = room.game.query_swap();
    rejected(hit, SwapFailure::Occluded);
    CHECK_FALSE(hit.target);
    const auto hud = room.game.build_hud_presentation();
    CHECK(hud.relay == RelayState::Idle);
    CHECK(hud.relay_hint.empty());
}

TEST_CASE("swap checks the current door leaf even for walk-through doors and a closing ceiling")
{
    SwapRoom room;
    auto& door = room.session.doors.emplace_back();
    door.closed_bounds = {{2.9F, 0, -1}, {3.1F, 2, 1}};
    bool ceiling = false;
    SUBCASE("closed")
    {
        door.blocks_when_closed = true;
    }
    SUBCASE("nonblocking for walking")
    {
        door.blocks_when_closed = false;
    }
    SUBCASE("descending over the enemy")
    {
        door.closed_bounds = {{5.85F, 0, -.5F}, {6.15F, 2, .5F}};
        ceiling = true;
    }
    door.state = DoorState::Open;
    door.open_fraction = 1;
    room.load();
    const auto original = room.game.query_swap();
    REQUIRE(original.available());
    auto save = room.game.capture_saved_game(0, false);
    auto& leaf = save.world.doors.front();
    leaf.state = ceiling ? DoorState::Closing : DoorState::Closed;
    leaf.open_fraction = ceiling ? .6F : 0.F;
    room.game.restore_saved_game(save);
    rejected(room.game.query_swap(original.target), ceiling ? SwapFailure::PlayerBlocked : SwapFailure::Occluded);
    CHECK(room.game.doors().front().open_fraction == leaf.open_fraction);
    CHECK_FALSE(room.game.try_swap(*original.target));
    CHECK(room.game.debug_player_position() == save.player.position);
    CHECK(room.game.enemies().front().state.position == save.enemies.front().position);
    leaf.state = DoorState::Open;
    leaf.open_fraction = 1;
    room.game.restore_saved_game(save);
    CHECK(room.game.try_swap(*original.target));
}

TEST_CASE("swap accepts a solid closed leaf as support only while stationary")
{
    SwapRoom room;
    room.session.world_colliders.front().bounds.maxs.x = 4;
    auto& leaf = room.session.doors.emplace_back();
    leaf.closed_bounds = {{5, -.2F, -1}, {7, 0, 1}};
    room.load();
    const auto valid = room.game.query_swap();
    REQUIRE(valid.available());
    auto save = room.game.capture_saved_game(0, false);
    save.world.doors.front().state = DoorState::Opening;
    room.game.restore_saved_game(save);
    rejected(room.game.query_swap(valid.target), SwapFailure::EnemyAirborne);
    leaf.blocks_when_closed = false;
    room.load();
    rejected(room.game.query_swap(), SwapFailure::EnemyAirborne);
}

TEST_CASE("swap reserves both final volumes against equipment and live third bodies")
{
    SwapRoom room;
    auto& session = room.session;
    SwapFailure failure = SwapFailure::EnemyBlocked;
    SUBCASE("low ceiling above the shorter rover")
    {
        session.world_colliders.push_back({.bounds = {{5.5F, 1.1F, -.5F}, {6.5F, 1.2F, .5F}}});
        failure = SwapFailure::PlayerBlocked;
    }
    SUBCASE("native mesh above the rover")
    {
        const std::array triangles{PhysicsTriangle{{5, 1.3F, -1}, {6, 1.3F, 1}, {7, 1.3F, -1}, SurfaceMaterial::Metal}};
        const std::array meshes{PhysicsMesh{triangles, {WorldObjectKind::CollisionMesh}}};
        session.physics_fixture = std::make_shared<PhysicsWorld>(session.world_colliders, meshes);
        failure = SwapFailure::PlayerBlocked;
    }
    SUBCASE("the player fits beside a step but the wider rover does not")
    {
        session.world_colliders.push_back({.bounds = {{-.5F, 0, .36F}, {.5F, .1875F, .735F}}});
    }
    SUBCASE("another enemy overlaps only the future rover")
    {
        session.enemies.push_back({.state = {.entity_index = 2, .position = {0, 0, .78F}}});
    }
    SUBCASE("mounted turret")
    {
        session.combat.turrets.emplace_back().bounds = {{-.2F, 0, .35F}, {.2F, .9F, .7F}};
    }
    room.load();
    const auto result = room.game.query_swap();
    CHECK(result.target == SwapTargetId{1});
    rejected(result, failure);
}

TEST_CASE("swap excludes the guardian and turret as targets but keeps their occlusion")
{
    SwapRoom room;
    auto& session = room.session;
    session.spawn_position = {0, 0, 20};
    session.enemies.front().state.position.z = 20;
    SUBCASE("guardian")
    {
        session.containment.emplace().state.position = {3, 0, 20};
        session.doors.push_back({.name = "containment_exit", .closed_bounds = {{10, 0, 16}, {11, 2, 18}}});
    }
    SUBCASE("turret")
    {
        session.combat.turrets.emplace_back().bounds = {{2.6F, .6F, 19.6F}, {3.4F, 1.5F, 20.4F}};
    }
    room.load({6, .5F, 20});
    rejected(room.game.query_swap(), SwapFailure::Occluded);
    session.enemies.clear();
    room.load({6, .5F, 20});
    rejected(room.game.query_swap(), SwapFailure::NoTarget);
}

TEST_CASE("swap rejects a final pair that intersects across a height change")
{
    SwapRoom room;
    room.session.enemies.front().state.position.x = .65F;
    room.session.world_colliders.push_back({.bounds = {{-1, 1.1F, -1}, {.2F, 1.2F, 1}}});
    const WorldQuery world{room.session.world_colliders};
    const CollisionConfig player;
    const auto landing = world.move_axis({0, 1.25F, 0}, player, 1, -player.ground_probe_distance);
    REQUIRE(landing.hit);
    room.session.spawn_position.y = landing.position_axis;
    const auto high = room.session.spawn_position;
    const auto low = room.session.enemies.front().state.position;
    REQUIRE(probe_ground(world, high, player));
    REQUIRE(probe_ground(world, low, enemy_collision));
    CHECK_FALSE(world.overlaps_box(make_player_aabb(low, player.radius, player.height), player.epsilon));
    CHECK_FALSE(world.overlaps_box(
        make_player_aabb(high, enemy_collision.radius, enemy_collision.height),
        enemy_collision.epsilon
    ));
    room.load({.65F, .5F, 0});
    rejected(room.game.query_swap(), SwapFailure::ParticipantsOverlap);
}

TEST_CASE("swap requires grounded actors and stable support at both exact destinations")
{
    SwapRoom room;
    auto& floor = room.session.world_colliders.front().bounds;
    auto& enemy = room.session.enemies.front().state;
    SwapFailure failure = SwapFailure::EnemyAirborne;
    SUBCASE("no floor below the enemy")
    {
        floor.maxs.x = 5;
    }
    SUBCASE("above the ground probe")
    {
        enemy.position.y = enemy_collision.ground_probe_distance + .01F;
    }
    SUBCASE("falling within probe distance")
    {
        enemy.vertical_speed = -1;
    }
    SUBCASE("only the wider rover catches the ledge")
    {
        floor.maxs.x = 5.65F;
        failure = SwapFailure::PlayerUnsupported;
    }
    SUBCASE("both boxes catch the edge but the centre hangs over the drop")
    {
        floor.maxs.x = 5.95F;
        failure = SwapFailure::PlayerUnsupported;
    }
    SUBCASE("the rover would be left over the drop")
    {
        floor.mins.x = .1F;
        failure = SwapFailure::EnemyUnsupported;
    }
    SUBCASE("the controller just jumped")
    {
        room.load();
        auto save = room.game.capture_saved_game(0, false);
        save.player.grounded = false;
        save.player.velocity.y = 1;
        room.game.restore_saved_game(save);
        rejected(room.game.query_swap(), SwapFailure::PlayerAirborne);
        CHECK(room.game.build_hud_presentation().relay_hint == "Встаньте на опору");
        return;
    }
    room.load();
    rejected(room.game.query_swap(), failure);
    const auto hud = room.game.build_hud_presentation();
    CHECK(hud.relay == RelayState::Blocked);
    CHECK(hud.relay_hint == (failure == SwapFailure::PlayerUnsupported ? "Смените цель"
                             : failure == SwapFailure::EnemyUnsupported ? "Встаньте на опору"
                                                                        : "Подождите"));
}

TEST_CASE("countercurrent discharge tracks, locks and samples each occupant once per cycle")
{
    using Phase = Discharge::Phase;
    Discharge hazard;
    RelayCore::gameplay::PlayerCombatState player;
    std::array<RuntimeEnemy, 3> enemies{};
    enemies[0].ranged_attack = true;
    enemies[1].lunge_attack = true;
    enemies[1].state.health = 32;
    enemies[2].state.position.y = 3;
    auto advance = [&](int ticks, glm::vec3 feet) {
        while (ticks-- > 0)
            hazard.step(1.0 / 120, feet, player, enemies);
    };
    advance(240, {0, 0, 5});
    advance(240, {0, 3, -3});
    CHECK(hazard.phase == Phase::Idle);
    advance(1, {1, 0, 2});
    CHECK(hazard.phase == Phase::Tracking);
    advance(71, {1, 0, 1});
    CHECK(hazard.center == glm::vec3(1, 0, 1));
    advance(1, {});
    REQUIRE(hazard.phase == Phase::Locked);
    advance(143, {3, 0, 0});
    CHECK(hazard.center == glm::vec3{});
    CHECK(player.health == 100);
    CHECK(enemies[0].state.health == 60);
    const auto outside = std::nextafter(Discharge::radius, 2.F);
    enemies[0].state.position.x = outside;
    enemies[1].state.position.z = -Discharge::radius;
    advance(1, {Discharge::radius, 0, 0});
    CHECK(hazard.phase == Phase::Recovering);
    CHECK(player.health == 68);
    CHECK(player.last_damage_source == "Разрядник");
    CHECK(enemies[0].state.health == 60);
    CHECK(enemies[1].state.mode == EnemyMode::Dead);
    CHECK(enemies[2].state.health == 60);
    enemies[0].state.position.x = 0;
    advance(479, {});
    CHECK(player.health == 68);
    CHECK(enemies[0].state.health == 60);
    CHECK(hazard.phase == Phase::Recovering);
    advance(1, {});
    CHECK(hazard.phase == Phase::Tracking);
    advance(72, {});
    advance(144, {outside, 0, 0});
    CHECK(player.health == 68);
    CHECK(enemies[0].state.health == 28);
    advance(480, {0, 0, 5});
    CHECK(hazard.phase == Phase::Idle);
}

TEST_CASE("countercurrent discharge follows a swap only before lock")
{
    SwapRoom room;
    room.load();
    Discharge hazard;
    RelayCore::gameplay::PlayerCombatState player;
    auto enemies = room.session.enemies;
    const auto step = [&](int ticks) {
        while (ticks-- > 0)
            hazard.step(1.0 / 120, room.game.debug_player_position(), player, enemies);
    };
    bool early = false;
    SUBCASE("before lock")
    {
        early = true;
    }
    SUBCASE("after lock") {}
    step(early ? 72 : 73);
    REQUIRE(room.game.try_swap({1}));
    enemies.front() = room.game.enemies().front();
    if (early)
        step(1);
    const auto center = hazard.center;
    CHECK(center.x == (early ? 6 : 0));
    enemies.front().state.mode = EnemyMode::Windup;
    const auto health = enemies.front().state.health;
    step(144);
    CHECK(hazard.center == center);
    CHECK(player.health == (early ? 68 : 100));
    CHECK(enemies.front().state.health == health - (early ? 0 : 32));
}

TEST_CASE("countercurrent swap rebuilds a route across the stairs and resumes attacks")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto session = LevelSessionBuilder{{}}.build(RelayCore::core::asset_path("levels/countercurrent.toml"));
    REQUIRE(session.physics_fixture);
    const WorldQuery world{*session.physics_fixture};
    for (const bool down : {false, true})
        for (const auto& original : session.enemies)
        {
            CAPTURE(down);
            CAPTURE(original.ranged_attack);
            GameWorldRuntime game;
            game.load_level_session({}, session);
            auto save = game.capture_saved_game(0, false);
            save.player.grounded = true;
            auto& target = original.ranged_attack ? save.enemies.front() : save.enemies.back();
            if (down)
            {
                save.enemies.front().mode = EnemyMode::Dead;
                target.mode = EnemyMode::Idle;
                save.player.position = save.enemies.front().position;
                target.position = session.spawn_position;
            }
            aim(save, target.position + glm::vec3{0, .5F, 0});
            game.restore_saved_game(save);
            REQUIRE(game.try_swap({target.entity_index}));
            CHECK(game.relay_exchange().departure == save.player.position);
            CHECK(game.relay_exchange().arrival == target.position);
            auto enemy = original.ranged_attack ? game.enemies().front() : game.enemies().back();
            Fight fight;
            unsigned warnings = 0;
            for (int tick = 0; tick < 1440 && fight.player.health == 100; ++tick)
            {
                const auto events = fight.step(world, enemy, target.position);
                warnings += events.windups;
                if (tick == 0 && !original.ranged_attack)
                {
                    CHECK(enemy.route_goal == target.position);
                    CHECK(enemy.route_count > 1);
                }
            }
            CAPTURE(enemy.state.position.x);
            CAPTURE(enemy.state.position.y);
            CAPTURE(enemy.state.position.z);
            CAPTURE(enemy.route_count);
            CAPTURE(enemy.route_cursor);
            CHECK(warnings > 0);
            CHECK(fight.player.health < 100);
            if (!original.ranged_attack)
                CHECK(std::abs(enemy.state.position.y - target.position.y) < .1F);
        }
}

TEST_CASE("countercurrent swap queries both gallery enemies and preserves live state")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto session = LevelSessionBuilder{{}}.build(RelayCore::core::asset_path("levels/countercurrent.toml"));
    REQUIRE(session.physics_fixture);
    REQUIRE(session.enemies.size() == 2);
    GameWorldRuntime game;
    game.load_level_session({}, session);
    auto save = game.capture_saved_game(0, false);
    save.player.grounded = true;
    const auto serialized = [&](const auto& path) {
        write_saved_game(path, game.capture_saved_game(0, false));
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    for (auto& enemy : save.enemies)
    {
        enemy.mode = EnemyMode::Windup;
        enemy.timer = .1F;
        aim(save, enemy.position + glm::vec3{0, .5F, 0});
        game.restore_saved_game(save);
        const auto before = serialized(temp.path() / "before.toml");
        const auto view = game.scientist_pose().forward;
        const auto eye = game.debug_player_eye_position();
        const auto trace = session.physics_fixture->raycast(eye, view, 16);
        const SwapTargetId id{enemy.entity_index};
        for (int repeat = 0; repeat < 3; ++repeat)
        {
            const auto result = repeat == 0 ? game.query_swap() : game.query_swap(id);
            REQUIRE(result.available());
            CHECK(result.target == id);
            CHECK(result.destinations->player_feet == enemy.position);
            CHECK(result.destinations->enemy_feet == save.player.position);
        }
        CHECK(game.scientist_pose().forward == view);
        CHECK(game.debug_player_eye_position() == eye);
        CHECK_FALSE(before.empty());
        CHECK(serialized(temp.path() / "after.toml") == before);
        const auto after = session.physics_fixture->raycast(eye, view, 16);
        REQUIRE(trace);
        REQUIRE(after);
        CHECK(after->object == trace->object);
        CHECK(after->distance == trace->distance);
    }
    auto& shooter = save.enemies.front();
    const auto gallery = shooter.position;
    shooter.position = session.spawn_position;
    save.player.position = gallery;
    aim(save, shooter.position + glm::vec3{0, .5F, 0});
    game.restore_saved_game(save);
    const auto down = game.query_swap();
    REQUIRE(down.available());
    CHECK(down.destinations->player_feet == session.spawn_position);
    CHECK(down.destinations->enemy_feet == gallery);
    const auto forward = game.scientist_pose().forward;
    REQUIRE(game.try_swap(*down.target));
    CHECK(game.relay_exchange().departure == gallery);
    CHECK(game.relay_exchange().arrival == session.spawn_position);
    CHECK(game.debug_player_position() == session.spawn_position);
    CHECK(game.enemies().front().state.position == gallery);
    CHECK(game.scientist_pose().forward == forward);
    CHECK(game.scientist_pose().grounded);

    shooter.position = gallery;
    save.player.position = {-3.16F, .1885F, 2};
    aim(save, gallery + glm::vec3{0, .5F, 0});
    game.restore_saved_game(save);
    rejected(game.query_swap(), SwapFailure::EnemyBlocked);

    save.player.position = {4.25F, .001F, 2.2F};
    aim(save, save.enemies.back().position + glm::vec3{0, .5F, 0});
    game.restore_saved_game(save);
    rejected(game.query_swap(), SwapFailure::Occluded);
}

TEST_CASE("countercurrent retains a usable exchange when either gallery machine is absent")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto session = LevelSessionBuilder{{}}.build(RelayCore::core::asset_path("levels/countercurrent.toml"));
    REQUIRE(session.enemies.size() == 2);
    for (std::size_t remaining : {0U, 1U})
    {
        CAPTURE(remaining);
        GameWorldRuntime game;
        game.load_level_session({}, session);
        auto saved = game.capture_saved_game(0, false);
        auto& removed = saved.enemies[1 - remaining];
        removed.mode = EnemyMode::Dead;
        removed.health = 0;
        auto& live = saved.enemies[remaining];
        saved.player.grounded = true;
        aim(saved, live.position + glm::vec3{0, .5F, 0});
        game.restore_saved_game(saved);
        auto available = game.query_swap();
        REQUIRE(available.available());
        CHECK(available.target == SwapTargetId{live.entity_index});
        REQUIRE(game.try_swap(*available.target));
        CHECK(game.debug_player_position() == live.position);
        CHECK(game.enemies()[1 - remaining].state.mode == EnemyMode::Dead);
        CHECK(game.enemies()[remaining].state.mode != EnemyMode::Dead);
    }
}

TEST_CASE("countercurrent keeps an exchange opportunity after leaving intake")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto session = LevelSessionBuilder{{}}.build(RelayCore::core::asset_path("levels/countercurrent.toml"));
    GameWorldRuntime game;
    game.load_level_session({}, session);
    auto saved = game.capture_saved_game(0, false);
    // A reachable lower-floor sample used by the existing encounter test,
    // not a simulated playthrough or a required sequence.
    saved.player.position = {0, .01F, .24F};
    saved.player.grounded = true;
    bool has_available = false;
    for (const auto& live : saved.enemies)
    {
        aim(saved, live.position + glm::vec3{0, .5F, 0});
        game.restore_saved_game(saved);
        const auto selection = game.query_swap();
        if (selection.available())
        {
            has_available = true;
            CHECK(selection.destinations->enemy_feet == saved.player.position);
            CHECK(game.debug_player_position() == saved.player.position);
        }
    }
    CHECK(has_available);
}
