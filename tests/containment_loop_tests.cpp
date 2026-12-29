#include "relaygame/game_world_runtime.h"
#include "relaygame/level_editor_document.h"

#include <doctest/doctest.h>
#include <limits>

#include "containment_loop_route.h"
#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

TEST_CASE("stock containment remaps only the known pre-G023 v5 object identities")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const RelayGame::LevelSessionBuilder builder{config.gameplay};
    const auto path = RelayCore::core::asset_path("levels/containment_loop.toml").lexically_normal();
    const auto current = builder.build(path);

    // Recreate the bda3ae6 snapshot registry at the native installation path without copying shipped content.
    // The actual predecessor asset's only registry change in 5d450fe was this panel's source line (592 → 638).
    auto old_level = current.level;
    const auto handles = current.runtime_registry.objects();
    const auto panel = std::ranges::find(handles, "containment_fire", &RelayGame::RuntimeObjectHandle::name);
    REQUIRE(panel != handles.end());
    REQUIRE(panel->source_line == 638);
    old_level.entity_sources.at(static_cast<std::size_t>(panel->authored_entity_index)).line = 592;
    RelayGame::GameWorldRuntime predecessor;
    predecessor.load_level_session(config, builder.build(std::move(old_level), path));
    auto legacy = predecessor.capture_saved_game(12, true);
    legacy.level_fingerprint = 5536036153648614057ULL;
    legacy.player.position = {3.1F, .01F, 7.2F}; // A new rack occupies this part of the observation post.
    legacy.world.player_combat.health = 58;
    REQUIRE(legacy.world.registry_signature != current.runtime_registry.signature());

    RelayGame::GameWorldRuntime runtime;
    runtime.load_level_session(config, current);
    CHECK_THROWS(runtime.restore_saved_game(legacy));
    const auto updated = RelayGame::remap_pre_g023_containment_save(current, legacy);
    REQUIRE(updated);
    CHECK(updated->world.registry_signature == current.runtime_registry.signature());
    const auto legacy_handles = predecessor.runtime_registry().objects();
    const auto legacy_panel =
        std::ranges::find(legacy_handles, "containment_fire", &RelayGame::RuntimeObjectHandle::name);
    REQUIRE(legacy_panel != legacy_handles.end());
    CHECK(legacy_panel->id != panel->id);
    CHECK(
        std::ranges::find(updated->world.usables, panel->id, &RelayGame::RuntimeUsableSnapshot::runtime_id)
        != updated->world.usables.end()
    );
    CHECK(updated->played_seconds == 12);
    CHECK(updated->flashlight);
    CHECK_NOTHROW(runtime.restore_saved_game(*updated));
    const auto resumed = runtime.capture_saved_game(12, true);
    CHECK(resumed.level_fingerprint == RelayGame::fingerprint_level(current.level));
    CHECK(resumed.world.player_combat.health == 58);
    CHECK(glm::distance(resumed.player.position, legacy.player.position) < 1.F);
    const RelayCore::physics::WorldQuery world{current.world_colliders};
    CHECK_FALSE(world.overlaps_box(RelayCore::physics::make_player_aabb(resumed.player.position, .3F, 1.8F), .001F));

    ++legacy.world.registry_signature;
    CHECK_THROWS_WITH(
        static_cast<void>(RelayGame::remap_pre_g023_containment_save(current, legacy)),
        doctest::Contains("Сохранение не изменено")
    );
    --legacy.world.registry_signature;
    std::swap(legacy.world.doors.front().runtime_id, legacy.world.usables.front().runtime_id);
    CHECK_THROWS(static_cast<void>(RelayGame::remap_pre_g023_containment_save(current, legacy)));
}

TEST_CASE("containment encounter update restores the preceding chapter checkpoint")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    RelayGame::GameWorldRuntime runtime;
    runtime.load_level_session(
        config,
        RelayGame::LevelSessionBuilder{config.gameplay}.build(RelayCore::core::asset_path("levels/containment_loop.toml"
        ))
    );
    auto save = runtime.capture_saved_game(42, true);
    save.level_fingerprint = 4279632659466838497ULL;
    save.enemies.at(0).position = {-21, .01F, 23};
    save.enemies.at(3).position = {24, .01F, 48};
    save.enemies.at(3).health = 90;
    REQUIRE_NOTHROW(runtime.restore_saved_game(save));
    CHECK(runtime.enemies()[0].state.position == save.enemies[0].position);
    CHECK(runtime.enemies()[3].state.position == save.enemies[3].position);
    CHECK(runtime.enemies()[3].state.health == 90);
    CHECK(runtime.capture_saved_game(42, true).level_fingerprint != save.level_fingerprint);
    save.level_fingerprint = 2138242597752017864ULL;
    REQUIRE_NOTHROW(runtime.restore_saved_game(save));
}

TEST_CASE("containment room ambience follows both routes and resolves on fresh entry")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::test::ContainmentLoopRoute route;
    const auto& zones = route.session.audio_zones;
    int current = -1;
    const auto visit = [&](float x, float z, std::string_view expected) {
        const RelayCore::physics::Aabb listener{{x - .3F, 0, z - .3F}, {x + .3F, 1.8F, z + .3F}};
        current = RelayGame::find_active_audio_zone(zones, listener, current);
        REQUIRE(current >= 0);
        CHECK(current == RelayGame::find_active_audio_zone(zones, listener));
        const auto& zone = zones.at(static_cast<std::size_t>(current));
        CHECK(zone.name == expected);
        CHECK(std::filesystem::is_regular_file(zone.loop_path));
    };
    visit(-22, 10, "containment_standby");
    visit(-24, 17, "workshop_drive");
    visit(-16, 27, "archive_air");
    visit(-24, 50, "archive_air");
    visit(0, 50, "containment_standby");
    visit(19, 48, "lab_circulation");
    visit(0, 50, "containment_standby");
    visit(-17, 51, "archive_air");
    visit(-16, 24, "workshop_drive");
    visit(-10, 20, "containment_standby");
}

TEST_CASE("containment graybox branches stairs shortcut and final passage are walkable")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    for (bool equipment_first : {false, true})
    {
        CAPTURE(equipment_first);
        RelayCore::test::ContainmentLoopRoute route;
        REQUIRE(route.session.authoring_warnings.empty());
        if (equipment_first)
            route.observe_and_enter_service();
        else
        {
            // Follow the left wall to the service door without approaching the window.
            route.walk({-5.5F, .01F, 7.9F});
            route.walk({-5.5F, .01F, 9});
            route.walk({-8, .01F, 9});
            route.walk({-8, .01F, 14});
            route.walk({-16, .01F, 14});
        }
        REQUIRE(route.session.enemies.size() == 4);
        CHECK(route.player.shots_fired == 0);
        CHECK(route.session.enemies[0].state.mode == RelayGame::EnemyMode::Idle);
        CHECK(route.mission.status().current_step == 2);
        if (equipment_first)
        {
            route.east_stairs(true);
            CHECK(route.session.enemies[3].state.mode == RelayGame::EnemyMode::Dead);
            CHECK(route.enemy_windups > 0);
            CHECK(route.use("grip_service") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
            route.east_stairs(false);
        } else
        {
            route.walk({-24, .01F, 14});
            route.walk({-24, .01F, 17.6F});
            CHECK(route.use("containment_shotgun") == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem);
            route.walk({-24, .01F, 14});
            route.walk({-16, .01F, 14});
        }
        const auto before = route.player;
        const auto incoming = route.enemy_shots;
        if (equipment_first)
            route.east_archive_return();
        else
            route.archive();
        CHECK(route.use("limiter_cassette") == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem);
        const std::string approach = equipment_first ? "east return" : "workshop";
        MESSAGE(
            approach,
            " to cassette: damage=",
            route.player.damage_taken - before.damage_taken,
            "; shots=",
            route.player.shots_fired - before.shots_fired,
            "; enemy shots=",
            route.enemy_shots - incoming,
            "; kills=",
            route.player.kills - before.kills
        );
        route.west_stairs_and_bridge();
        if (!equipment_first)
            CHECK(route.use("grip_service") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
        route.east_stairs(false);
        CHECK(route.session.enemies[3].state.mode == RelayGame::EnemyMode::Dead);
        route.walk({-8, .01F, 29});
        route.walk({-7, .01F, 29});
        CHECK(route.use("limiter_socket") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
        CHECK(route.session.doors.back().state == RelayCore::gameplay::DoorState::Closed);
        route.walk({-8, .01F, 36});
        CHECK(route.world().raycast({-10, 1.65F, 36}, {-1, 0, 0}, 4).has_value());
        route.walk({-8, .01F, 20});
        route.walk({-15, .01F, 20});
        route.walk({-15, .01F, 28});
        route.walk({-14, .01F, 28});
        route.walk({-14, .01F, 36});
        route.walk({-13.1F, .01F, 36.3F});
        CHECK(route.use("shortcut_release") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
        route.walk({-8, .01F, 36});
        route.lure_and_capture();
        CHECK(route.player.deaths == 0);
        route.walk({-7, .01F, 39});
        route.walk({0, .01F, 39});
        route.walk({0, .01F, 49});
        CHECK(route.mission.completed());
        CHECK(route.session.exits.empty());
    }
}

TEST_CASE("containment graybox editor round trip preserves elevated entries and authored gates")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::test::ContainmentLoopRoute route;
    RelayGame::LevelEditorDocument document;
    document.reset(route.session.level);
    const auto messages = document.validation_messages();
    CHECK_MESSAGE(messages.empty(), (messages.empty() ? "" : messages.front()));
    const auto path = temp.path() / "containment_loop.toml";
    document.save(path);
    const auto restored = RelayGame::LevelSessionBuilder{{}}.build(path);
    CHECK(restored.authoring_warnings.empty());
    CHECK(restored.level.solids.size() == route.session.level.solids.size());
    CHECK(restored.level.entities.size() == route.session.level.entities.size());
    CHECK(restored.mission_definition.steps.size() == route.session.mission_definition.steps.size());
    CHECK(restored.exits.empty());
    CHECK(restored.retry_spawns.size() == 1);
    CHECK(restored.spawn_position == route.session.spawn_position);
    REQUIRE(restored.enemies.size() == 4);
    CHECK(restored.enemies[0].route_points == route.session.enemies[0].route_points);
    CHECK(restored.enemies[2].ranged_attack);
    CHECK(restored.enemies[2].route_points == route.session.enemies[2].route_points);
}

namespace
{
    auto containment_runtime() -> RelayGame::GameWorldRuntime
    {
        RelayGame::GameWorldRuntime runtime;
        runtime.load_level_session(
            {},
            RelayGame::LevelSessionBuilder{{}}.build(RelayCore::core::asset_path("levels/containment_loop.toml"))
        );
        return runtime;
    }

    auto use(RelayGame::GameWorldRuntime& runtime, std::string_view name) -> RelayCore::gameplay::UseInteractionOutcome
    {
        const auto found = std::ranges::find(runtime.usables(), name, &RelayCore::gameplay::RuntimeUsable::name);
        if (found == runtime.usables().end())
            throw std::runtime_error("Missing containment usable");
        return runtime.debug_apply_usable_interaction(static_cast<std::size_t>(found - runtime.usables().begin())).kind;
    }

    void prepare(RelayGame::GameWorldRuntime& runtime)
    {
        REQUIRE(use(runtime, "limiter_cassette") == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem);
        REQUIRE(use(runtime, "limiter_socket") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
        REQUIRE(use(runtime, "grip_service") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
        for (int i = 0; i < 361; ++i)
            runtime.debug_update_containment(1.0F / 120);
    }
} // namespace

TEST_CASE("containment mobile shooter warning position and recovery survive disk continue and retry")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto runtime = containment_runtime();
    REQUIRE(runtime.enemies().size() == 4);
    for (const auto mode :
         {RelayGame::EnemyMode::Chasing, RelayGame::EnemyMode::Windup, RelayGame::EnemyMode::Recovery})
    {
        auto saved = runtime.capture_saved_game(12, true);
        saved.enemies[2].position = {-17.5F, .01F, 51.5F};
        saved.enemies[2].last_seen = {-26, .01F, 51};
        saved.enemies[2].mode = mode;
        saved.enemies[2].timer = .35F;
        RelayGame::write_saved_game(temp.path() / "progress.toml", saved);
        runtime.restore_saved_game(RelayGame::load_saved_game(temp.path() / "progress.toml"));
        CHECK(runtime.enemies()[2].state.position == saved.enemies[2].position);
        CHECK(runtime.enemies()[2].state.last_seen == saved.enemies[2].last_seen);
        CHECK(runtime.enemies()[2].state.mode == mode);
        CHECK(runtime.enemies()[2].state.timer == doctest::Approx(.35F));
        CHECK(runtime.enemies()[2].route_count == 0);
        saved = runtime.capture_saved_game(12, true);
        saved.world.player_combat.health = 0;
        saved.world.player_combat.alive = false;
        saved.world.player_combat.respawn_remaining_seconds = 0;
        runtime.restore_saved_game(saved);
        REQUIRE(runtime.debug_advance_player_respawn(0));
        CHECK(runtime.enemies()[2].state.mode == mode);
        CHECK(runtime.enemies()[2].state.timer == doctest::Approx(.35F));
    }
}

TEST_CASE("containment archive crossfire drives relocation while entrance cannot clear the hidden shooters")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::test::ContainmentLoopRoute route;
    REQUIRE(route.session.enemies.size() == 4);
    const auto world = route.world();
    for (const auto& enemy : route.session.enemies)
        if (enemy.ranged_attack)
        {
            const auto origin = glm::vec3{-16, 1.66F, 14};
            const auto delta = enemy.state.position + glm::vec3{0, .6F, 0} - origin;
            CHECK(world.raycast(origin, glm::normalize(delta), glm::length(delta)).has_value());
        }
    // Reach the encounter through the same movement/focus path as the chapter, then withhold fire.
    route.observe_and_enter_service();
    route.fight = false;
    const auto rover_before = route.session.enemies[1].state.position;
    const auto before = route.session.enemies[2].state.position;
    route.walk({-15, .01F, 24});
    route.walk({-15, .01F, 28});
    route.walk({-26, .01F, 28});
    route.walk({-26, .01F, 42});
    route.walk({-26, .01F, 51});
    for (int i = 0; i < 240; ++i)
        route.tick();
    CHECK(route.enemy_shots > 0);
    CHECK(glm::distance(before, route.session.enemies[2].state.position) > .5F);
    CHECK(glm::distance(rover_before, route.session.enemies[1].state.position) > 1);
    CHECK(route.player.health < 100);
    const auto shots_before_return = route.player.shots_fired;
    route.fight = true;
    route.walk({-26, .01F, 48});
    REQUIRE(route.player.alive);
    route.walk({-26, .01F, 51});
    route.walk({-25.2F, .01F, 51});
    REQUIRE(route.player.alive);
    CHECK(route.player.shots_fired > shots_before_return);
    CHECK(route.use("limiter_cassette") == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem);
}

TEST_CASE("containment HUD follows inventory and both repair orders, with strike warnings first")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto runtime = containment_runtime();
    const auto hint = [&] {
        return runtime.build_hud_presentation().hint;
    };
    CHECK_FALSE(runtime.build_hud_presentation().objective_title.empty());
    CHECK(runtime.build_hud_presentation().event.empty());
    CHECK(hint().find("архив") != std::string::npos);
    auto save = runtime.capture_saved_game(0, false);
    save.world.containment->mode = RelayGame::GuardianMode::Windup;
    save.world.containment->timer = .3F;
    save.world.containment->strike_target = {0, 1, 31};
    runtime.restore_saved_game(save);
    CHECK(hint().find("круга") != std::string::npos);
    runtime.debug_update_containment(.4F);
    SUBCASE("drive first")
    {
        REQUIRE(use(runtime, "grip_service") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
        CHECK(hint().find("архив") != std::string::npos);
        REQUIRE(use(runtime, "limiter_cassette") == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem);
        CHECK(hint().find("Установите") != std::string::npos);
        REQUIRE(use(runtime, "limiter_socket") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    }
    SUBCASE("cassette first")
    {
        REQUIRE(use(runtime, "limiter_cassette") == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem);
        CHECK(hint().find("до ремонта") != std::string::npos);
        REQUIRE(use(runtime, "limiter_socket") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
        CHECK(hint().find("Восстановите") != std::string::npos);
        REQUIRE(use(runtime, "grip_service") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    }
    CHECK(hint().find("рабочее положение") != std::string::npos);
}

TEST_CASE("containment cassette can be installed before repairing the drive")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::test::ContainmentLoopRoute route;
    route.observe_and_enter_service();
    route.archive();
    REQUIRE(route.use("limiter_cassette") == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem);
    route.walk({-26, .01F, 28});
    route.walk({-15, .01F, 28});
    route.walk({-15, .01F, 20});
    route.walk({-8, .01F, 20});
    route.walk({-7, .01F, 29});
    CHECK(route.use("limiter_socket") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    CHECK(route.session.containment->state.grip_fraction == 0);
    route.east_stairs(true);
    CHECK(route.use("grip_service") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    route.east_stairs(false);
    route.lure_and_capture();
}

TEST_CASE("containment disk continue preserves a kill and the unused cassette during drive repair")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto runtime = containment_runtime();
    auto encounter = runtime.capture_saved_game(0, false);
    encounter.enemies.at(0).health = 1;
    runtime.restore_saved_game(encounter);
    const auto target = runtime.enemies().front().state.position + glm::vec3{0, .6F, 0};
    (void) runtime.debug_apply_player_fire(target - glm::vec3{3, 0, 0}, {1, 0, 0});
    REQUIRE(runtime.enemies()[0].state.mode == RelayGame::EnemyMode::Dead);
    REQUIRE(use(runtime, "limiter_cassette") == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem);
    REQUIRE(use(runtime, "grip_service") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    runtime.debug_update_containment(.25F);
    const auto fraction = runtime.containment()->state.grip_fraction;
    REQUIRE(fraction > 0);
    REQUIRE(fraction < 1);
    const auto slot = temp.path() / "progress.toml";
    RelayGame::write_saved_game(slot, runtime.capture_saved_game(12, true));

    auto resumed = containment_runtime();
    resumed.restore_saved_game(RelayGame::load_saved_game(slot));
    CHECK(resumed.enemies()[0].state.mode == RelayGame::EnemyMode::Dead);
    CHECK(resumed.player_combat_state().kills == 1);
    CHECK(resumed.containment()->state.grip_fraction == doctest::Approx(fraction));
    CHECK(use(resumed, "limiter_cassette") == RelayCore::gameplay::UseInteractionOutcome::None);
    CHECK(use(resumed, "limiter_socket") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    CHECK(use(resumed, "limiter_socket") == RelayCore::gameplay::UseInteractionOutcome::None);
    resumed.debug_update_containment(.25F);
    CHECK(resumed.containment()->state.grip_fraction > fraction);
}

TEST_CASE("containment drive eases under load and presses only after approach")
{
    RelayGame::ContainmentState state;
    const auto drive = [&](float fraction) {
        state.grip_fraction = fraction;
        return RelayGame::containment_pose(state);
    };
    const auto idle = drive(0), starting = drive(.1F), running = drive(.5F), braking = drive(.9F), ready = drive(1);
    CHECK(idle.load == 0);
    CHECK(starting.load < running.load);
    CHECK(braking.load < running.load);
    CHECK(ready.load == 0);
    CHECK(idle.grip_y - starting.grip_y < (starting.grip_y - running.grip_y) / 4);
    CHECK(braking.grip_y - ready.grip_y < (running.grip_y - braking.grip_y) / 4);
    state.mode = RelayGame::GuardianMode::Capturing;
    state.capture_fraction = .4F;
    const auto approach = RelayGame::containment_pose(state);
    CHECK(approach.grip_y < ready.grip_y);
    CHECK(approach.compression == 0);
    state.capture_fraction = .75F;
    const auto pressing = RelayGame::containment_pose(state);
    CHECK(pressing.compression > 0);
    CHECK(pressing.compression < 1);
    state.capture_fraction = 1;
    state.mode = RelayGame::GuardianMode::Contained;
    const auto locked = RelayGame::containment_pose(state);
    CHECK(locked.grip_y < pressing.grip_y);
    CHECK(locked.compression == 1);
    CHECK(locked.load == 0);
}

TEST_CASE("containment rejects early and out of sector activation and missed windows remain repeatable")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto runtime = containment_runtime();
    CHECK(use(runtime, "containment_fire") == RelayCore::gameplay::UseInteractionOutcome::Locked);
    CHECK(runtime.build_hud_presentation().hint.find("ОКНО") == std::string::npos);
    CHECK(use(runtime, "limiter_socket") == RelayCore::gameplay::UseInteractionOutcome::MissingRequiredItem);
    prepare(runtime);
    auto save = runtime.capture_saved_game(0, false);
    save.world.containment->mode = RelayGame::GuardianMode::Recovery;
    save.world.containment->timer = 2;
    runtime.restore_saved_game(save);
    CHECK(use(runtime, "containment_fire") == RelayCore::gameplay::UseInteractionOutcome::Locked);
    save.world.containment->position = {0, .241F, 28};
    runtime.restore_saved_game(save);
    CHECK(runtime.build_hud_presentation().hint.find("ОКНО") != std::string::npos);
    runtime.debug_set_player_position({-7, .01F, 26});
    for (int i = 0; i < 241; ++i)
        runtime.debug_update_containment(1.0F / 120);
    CHECK(use(runtime, "containment_fire") == RelayCore::gameplay::UseInteractionOutcome::Locked);
    CHECK(runtime.build_hud_presentation().hint.find("ОКНО") == std::string::npos);
    CHECK(
        std::ranges::find(runtime.activated_target_ids(), "containment_engaged") == runtime.activated_target_ids().end()
    );
    runtime.debug_set_player_position({0, .241F, 25.75F});
    runtime.debug_update_containment(.01F);
    REQUIRE(runtime.containment()->state.mode == RelayGame::GuardianMode::Windup);
    runtime.debug_set_player_position({-7, .01F, 26});
    runtime.debug_update_containment(1);
    CHECK(runtime.build_hud_presentation().hint.find("ОКНО") != std::string::npos);
    CHECK(use(runtime, "containment_fire") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    runtime.debug_update_containment(.01F);
    runtime.debug_update_containment(1);
    CHECK(runtime.containment()->state.mode == RelayGame::GuardianMode::Capturing);
    CHECK(runtime.doors().back().state == RelayCore::gameplay::DoorState::Closed);
    runtime.debug_update_containment(1);
    CHECK(runtime.containment()->state.mode == RelayGame::GuardianMode::Contained);
    CHECK(runtime.doors().back().state == RelayCore::gameplay::DoorState::Opening);
}

TEST_CASE("containment disk and encounter snapshots restore every moving and timed state atomically")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto runtime = containment_runtime();
    prepare(runtime);
    const auto prepared = runtime.capture_saved_game(5, true);
    for (const auto mode :
         {RelayGame::GuardianMode::Watching,
          RelayGame::GuardianMode::Pursuing,
          RelayGame::GuardianMode::Windup,
          RelayGame::GuardianMode::Recovery,
          RelayGame::GuardianMode::Suppressed,
          RelayGame::GuardianMode::Capturing,
          RelayGame::GuardianMode::Contained})
    {
        CAPTURE(mode);
        auto save = prepared;
        auto& state = *save.world.containment;
        state.mode = mode;
        state.position = {0, .241F, 28};
        state.strike_target = {0, 1, 25};
        state.yaw = 1.27F;
        if (mode == RelayGame::GuardianMode::Capturing)
            state.recovery_at_capture = 3.9F;
        state.timer =
            mode == RelayGame::GuardianMode::Recovery
                ? 2.3F
                : (mode == RelayGame::GuardianMode::Windup || mode == RelayGame::GuardianMode::Suppressed ? .3F : 0);
        if (mode == RelayGame::GuardianMode::Capturing || mode == RelayGame::GuardianMode::Contained)
        {
            save.world.activated_target_ids.push_back("containment_engaged");
            state.capture_fraction = mode == RelayGame::GuardianMode::Contained ? 1 : .4F;
            if (mode == RelayGame::GuardianMode::Contained)
            {
                save.world.activated_target_ids.push_back("guardian_contained");
                save.world.doors.back().state = RelayCore::gameplay::DoorState::Opening;
            }
            const auto fire =
                std::ranges::find(runtime.usables(), "containment_fire", &RelayCore::gameplay::RuntimeUsable::name);
            const auto id =
                runtime.runtime_registry().find_usable(static_cast<std::size_t>(fire - runtime.usables().begin()))->id;
            for (auto& usable : save.world.usables)
                if (id == usable.runtime_id)
                    usable.consumed = true;
        }
        RelayGame::write_saved_game(temp.path() / "progress.toml", save);
        runtime.restore_saved_game(RelayGame::load_saved_game(temp.path() / "progress.toml"));
        CHECK(runtime.containment()->state.timer == doctest::Approx(state.timer));
        CHECK(runtime.containment()->state.yaw == doctest::Approx(state.yaw));
        CHECK(
            RelayGame::containment_pose(runtime.containment()->state).arm
            == doctest::Approx(RelayGame::containment_pose(state).arm)
        );
        CHECK(runtime.containment()->state.capture_fraction == doctest::Approx(state.capture_fraction));
        CHECK(runtime.containment()->state.position == state.position);
        const auto snapshot = runtime.capture_encounter_snapshot(5, 2, true);
        runtime.debug_update_containment(.1F);
        runtime.restore_encounter_snapshot(snapshot);
        CHECK(runtime.containment()->state.mode == mode);
        CHECK(runtime.containment()->state.timer == doctest::Approx(state.timer));
        auto invalid = runtime.capture_runtime_snapshot();
        invalid.containment->position.x = std::numeric_limits<float>::quiet_NaN();
        CHECK_FALSE(runtime.restore_runtime_snapshot(invalid).restored);
        CHECK(runtime.containment()->state.position == state.position);
        invalid = runtime.capture_runtime_snapshot();
        invalid.containment.reset();
        CHECK_FALSE(runtime.restore_runtime_snapshot(invalid).restored);
    }
    auto moving = prepared;
    moving.world.containment->grip_fraction = .45F;
    runtime.restore_saved_game(moving);
    RelayGame::write_saved_game(temp.path() / "progress.toml", runtime.capture_saved_game(5, false));
    runtime.debug_update_containment(1);
    runtime.restore_saved_game(RelayGame::load_saved_game(temp.path() / "progress.toml"));
    CHECK(runtime.containment()->state.grip_fraction == doctest::Approx(.45F));
}

TEST_CASE("containment bullets suppress but never kill and walls prevent strikes")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto runtime = containment_runtime();
    const auto hit = runtime.debug_apply_player_fire({0, 1.65F, 20}, {0, 0, 1});
    REQUIRE(hit.world_impact);
    CHECK(hit.world_impact->object.authored_entity_index == runtime.containment()->entity_index);
    CHECK(runtime.containment()->state.mode == RelayGame::GuardianMode::Suppressed);
    for (int i = 0; i < 60; ++i)
    {
        runtime.debug_tick_combat(1);
        runtime.debug_update_containment(1);
        CHECK(runtime.debug_apply_player_fire({0, 1.65F, 20}, {0, 0, 1}).fired);
    }
    CHECK(runtime.player_combat_state().kills == 0);
    CHECK(runtime.containment()->state.mode != RelayGame::GuardianMode::Contained);
    CHECK(runtime.doors().back().state == RelayCore::gameplay::DoorState::Closed);
    auto save = runtime.capture_saved_game(0, false);
    save.world.containment->mode = RelayGame::GuardianMode::Windup;
    save.world.containment->position = {-10, .01F, 28};
    CHECK_THROWS(runtime.restore_saved_game(save));
    save.world.containment->position = {0, .01F, 34};
    save.world.containment->strike_target = {0, 1, 9};
    save.world.containment->timer = .1F;
    runtime.restore_saved_game(save);
    runtime.debug_update_containment(.2F);
    CHECK(runtime.player_combat_state().health == 100);

    auto encounter = *runtime.containment();
    encounter.state = {
        .position = {0, .01F, 34},
        .strike_target = {0, 1, 31.5F},
        .timer = .1F,
        .mode = RelayGame::GuardianMode::Windup
    };
    RelayCore::gameplay::PlayerCombatState player;
    RelayCore::gameplay::reset_player_combat_state(player);
    const auto bounds = RelayCore::physics::make_player_aabb({0, .01F, 31.5F}, .3F, 1.8F);
    const auto wall = RelayCore::physics::WorldCollider{{{-2, 0, 32}, {2, 4, 32.2F}}};
    std::vector<std::string> activated;
    std::vector<RelayCore::gameplay::RuntimeDoor> doors;
    encounter.update({{&wall, 1}}, bounds, {0, 1.65F, 31.5F}, player, .2F, doors, activated);
    CHECK(player.health == 100);
    const auto health_after_strike = [&](float x, float z) {
        RelayCore::gameplay::reset_player_combat_state(player);
        encounter.state.mode = RelayGame::GuardianMode::Windup;
        encounter.state.timer = .1F;
        const auto moved = RelayCore::physics::make_player_aabb({x, .01F, z}, .3F, 1.8F);
        encounter.update({}, moved, {x, 1.65F, z}, player, .0999F, doors, activated);
        CHECK(player.health == 100);
        const auto contact = RelayGame::containment_pose(encounter.state);
        encounter.update({}, moved, {x, 1.65F, z}, player, .1001F, doors, activated);
        REQUIRE(encounter.state.mode == RelayGame::GuardianMode::Recovery);
        CHECK(contact.pitch > .45F);
        CHECK(RelayGame::containment_pose(encounter.state).arm == doctest::Approx(contact.arm));
        encounter.begin_capture();
        CHECK(RelayGame::containment_pose(encounter.state).pitch == doctest::Approx(contact.pitch));
        return player.health;
    };
    CHECK(health_after_strike(0, 31.5F) == 68);
    CHECK(health_after_strike(1.499F, 31.5F) == 68);
    CHECK(health_after_strike(1.5F, 31.5F) == 100);
    CHECK(health_after_strike(1.501F, 31.5F) == 100);
    CHECK(health_after_strike(1.2F, 32.7F) == 100);
}

TEST_CASE("containment pressure release follows recovery through the clamp transition")
{
    RelayGame::ContainmentEncounter encounter;
    encounter.state.mode = RelayGame::GuardianMode::Recovery;
    encounter.state.timer = 4.F;
    const auto start = encounter.state;
    auto release = start;
    release.timer = 3.75F;
    CHECK_FALSE(RelayGame::containment_pressure_release_due(start, start));
    CHECK(RelayGame::containment_pressure_release_due(start, release));

    encounter.begin_capture();
    CHECK_FALSE(RelayGame::containment_pressure_release_due(start, encounter.state));
    const auto early_capture = encounter.state;
    encounter.state.capture_fraction = 0.125F;
    CHECK(RelayGame::containment_pressure_release_due(early_capture, encounter.state));
    CHECK_FALSE(RelayGame::containment_pressure_release_due(encounter.state, encounter.state));

    encounter.state = release;
    encounter.begin_capture();
    CHECK_FALSE(RelayGame::containment_pressure_release_due(release, encounter.state));
}

TEST_CASE("containment malformed apparatus definitions fail with actionable errors")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::test::ContainmentLoopRoute route;
    auto level = route.session.level;
    auto marker = std::ranges::find(level.entities, "containment_apparatus", &RelayCore::EntitySpawnData::classname);
    REQUIRE(marker != level.entities.end());
    marker->properties.erase("trap_origin");
    CHECK_THROWS_WITH_AS(
        static_cast<void>(RelayGame::LevelSessionBuilder{{}}.build(level, "invalid.toml")),
        "containment_apparatus requires one marker, finite trap_origin and positive trap_size wider than the Guardian",
        std::runtime_error
    );
    level = route.session.level;
    auto socket = std::ranges::find_if(level.entities, [](const auto& entity) {
        const auto name = entity.properties.find("targetname");
        return name != entity.properties.end() && name->second == "limiter_socket";
    });
    socket->properties["single_use"] = "false";
    CHECK_THROWS_WITH_AS(
        static_cast<void>(RelayGame::LevelSessionBuilder{{}}.build(level, "invalid.toml")),
        "containment_apparatus requires single-use activate_target binding: limiter_socket",
        std::runtime_error
    );
}

TEST_CASE("containment death retry preserves repairs and resets the unsolved threat")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto runtime = containment_runtime();
    prepare(runtime);
    auto save = runtime.capture_saved_game(0, false);
    save.world.containment->position = {0, .241F, 28};
    save.world.containment->mode = RelayGame::GuardianMode::Windup;
    save.world.containment->timer = .2F;
    save.world.player_combat.health = 0;
    save.world.player_combat.alive = false;
    save.world.player_combat.respawn_remaining_seconds = 0;
    runtime.restore_saved_game(save);
    runtime.debug_update_containment(1);
    CHECK(runtime.containment()->state.timer == doctest::Approx(.2F));
    REQUIRE(runtime.debug_advance_player_respawn(.1F));
    CHECK(runtime.containment()->state.position == runtime.containment()->home);
    CHECK(runtime.containment()->state.mode == RelayGame::GuardianMode::Watching);
    CHECK(runtime.containment()->state.grip_fraction == 1);
    CHECK(use(runtime, "limiter_socket") == RelayCore::gameplay::UseInteractionOutcome::None);
    CHECK(runtime.player_combat_state().alive);
    save = runtime.capture_saved_game(0, false);
    save.world.containment->position = {0, .241F, 28};
    save.world.containment->mode = RelayGame::GuardianMode::Recovery;
    save.world.containment->timer = 2;
    runtime.restore_saved_game(save);
    REQUIRE(use(runtime, "containment_fire") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    runtime.debug_update_containment(.5F);
    for (bool completed : {false, true})
    {
        if (completed)
            runtime.debug_update_containment(2);
        save = runtime.capture_saved_game(0, false);
        save.world.player_combat.health = 0;
        save.world.player_combat.alive = false;
        save.world.player_combat.respawn_remaining_seconds = 0;
        runtime.restore_saved_game(save);
        runtime.debug_update_containment(1);
        CHECK(runtime.containment()->state.capture_fraction == save.world.containment->capture_fraction);
        REQUIRE(runtime.debug_advance_player_respawn(.1F));
        CHECK(runtime.containment()->state.mode == save.world.containment->mode);
        CHECK(runtime.containment()->state.position == save.world.containment->position);
        CHECK(runtime.activated_target_ids() == save.world.activated_target_ids);
    }
}
