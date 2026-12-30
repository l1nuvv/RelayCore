#include "relaycore/core/paths.h"
#include "relaycore/physics/collision.h"
#include "relaygame/game_world_runtime.h"
#include "relaygame/mission_runtime.h"

#include <algorithm>
#include <array>
#include <doctest/doctest.h>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

TEST_CASE("campaign route gates seven forward transitions and preserves eight map snapshots")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const RelayGame::LevelSessionBuilder builder{config.gameplay};
    const std::array maps{
        "power_restoration",
        "foundation_intake",
        "foundation_pump",
        "bench_relay",
        "pressure_transfer",
        "cooling_loop",
        "occult_lab_b17",
        "containment_loop"
    };
    std::vector<RelayGame::SavedGame> history;
    for (std::size_t i = 0; i < maps.size(); ++i)
    {
        CAPTURE(std::string{maps[i]});
        const auto path = RelayCore::core::asset_path(std::string{"levels/"} + maps[i] + ".toml");
        auto session = i == 0 ? builder.build(path) : builder.build_at_entry(path, "campaign_arrival");
        REQUIRE(session.authoring_warnings.empty());
        const auto step_count = session.mission_definition.steps.size();
        const auto exits = session.exits;
        for (const auto& exit : exits)
        {
            const auto destination = exit.destination.stem();
            const bool west =
                exit.requires_completion && (destination == "foundation_intake" || destination == "containment_loop");
            const glm::vec3 forward =
                west ? glm::vec3{-1, 0, 0} : glm::vec3{0, 0, exit.requires_completion ? 1.F : -1.F};
            auto eye = (exit.bounds.mins + exit.bounds.maxs) * .5F;
            eye.y = 1.65F;
            const auto world = session.physics_fixture ? RelayCore::physics::WorldQuery{*session.physics_fixture}
                                                       : RelayCore::physics::WorldQuery{session.world_colliders};
            eye -= forward * 2.8F;
            // A clear view through both jambs from the playable side of the threshold.
            for (const float offset : {-.7F, 0.F, .7F})
            {
                const auto start = eye + offset * glm::vec3{forward.z, 0, -forward.x};
                CHECK_FALSE(world.raycast(start, forward, 4.5F));
                auto feet = start;
                feet.y = .02F;
                for (int tick = 0; tick < 180; ++tick)
                    feet = RelayCore::physics::move_and_collide(
                               world,
                               feet,
                               2.F * forward - glm::vec3{0, 1.F, 0},
                               1.F / 120,
                               {},
                               true
                    )
                               .position;
                CAPTURE(feet.x);
                CAPTURE(feet.y);
                CAPTURE(feet.z);
                CHECK(RelayCore::physics::probe_ground(world, feet, {}));
                CHECK(
                    RelayCore::physics::overlaps(RelayCore::physics::make_player_aabb(feet, .3F, 1.8F), exit.bounds, 0)
                );
            }
        }
        RelayGame::GameWorldRuntime runtime;
        runtime.load_level_session(config, std::move(session));
        CHECK_FALSE(runtime.active_level_exit());
        auto save = runtime.capture_saved_game(42, true);
        save.world.inventory_item_ids = {"power_fuse", "service_key", "weapon_shotgun"};
        save.world.player_combat.health = 67;
        save.world.selected_weapon = RelayGame::PlayerWeapon::Shotgun;
        runtime.restore_saved_game(save);
        if (i + 1 < maps.size())
        {
            const auto next = std::ranges::find_if(exits, [](const auto& exit) {
                return exit.requires_completion;
            });
            REQUIRE(next != exits.end());
            CHECK(std::ranges::count(exits, true, &RelayGame::LevelExit::requires_completion) == 1);
            CHECK(next->destination.filename() == std::string{maps[i + 1]} + ".toml");
            REQUIRE_NOTHROW(static_cast<void>(builder.build_at_entry(next->destination, next->entry)));
            save.player.position = (next->bounds.mins + next->bounds.maxs) * .5F;
            save.player.position.y = .01F;
            runtime.restore_saved_game(save);
            CHECK_FALSE(runtime.active_level_exit());
            save.world.mission.current_step = static_cast<std::uint32_t>(step_count);
            save.world.mission.completed = true;
            for (auto& door : save.world.doors)
            {
                door.state = RelayCore::gameplay::DoorState::Open;
                door.open_fraction = 1;
            }
            runtime.restore_saved_game(save);
            REQUIRE(runtime.active_level_exit());
            CHECK(runtime.active_level_exit()->destination == next->destination);
            CHECK(runtime.has_completion_exit());
        } else
            CHECK_FALSE(runtime.has_completion_exit());
        save = runtime.capture_saved_game(42, true);
        save.visited_levels = history;
        const auto progress = temp.path() / "campaign.toml";
        RelayGame::write_saved_game(progress, save);
        const auto loaded = RelayGame::load_saved_game(progress);
        CHECK(loaded.visited_levels.size() == i);
        CHECK(loaded.world.inventory_item_ids == save.world.inventory_item_ids);
        CHECK(loaded.world.player_combat.health == 67);
        CHECK(loaded.world.selected_weapon == RelayGame::PlayerWeapon::Shotgun);
        CHECK(loaded.flashlight);
        CHECK(loaded.played_seconds == 42);
        RelayGame::GameWorldRuntime continued;
        continued.load_level_session(config, builder.build(path));
        REQUIRE_NOTHROW(continued.restore_saved_game(loaded));
        CHECK(continued.mission_status().completed == runtime.mission_status().completed);
        save.visited_levels.clear();
        history.push_back(std::move(save));
    }
    const auto pump = builder.build(RelayCore::core::asset_path("levels/foundation_pump.toml"));
    CHECK(std::ranges::any_of(pump.exits, [](const auto& exit) {
        return !exit.requires_completion && exit.destination.filename() == "foundation_intake.toml";
    }));
}

TEST_CASE("Continue keeps the authored return entry as the respawn point")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const RelayGame::LevelSessionBuilder builder{config.gameplay};
    const auto pump = builder.build(RelayCore::core::asset_path("levels/foundation_pump.toml"));
    const auto back = std::ranges::find_if(pump.exits, [](const auto& exit) {
        return !exit.requires_completion && exit.destination.filename() == "foundation_intake.toml";
    });
    REQUIRE(back != pump.exits.end());

    RelayGame::GameWorldRuntime intake;
    intake.load_level_session(config, builder.build_at_entry(back->destination, back->entry));
    const auto arrival = intake.debug_player_position();
    REQUIRE(arrival.z == 5.35F);
    intake.debug_set_player_position({0, .01F, 2});
    const auto paused = intake.capture_saved_game(42, true);
    const auto checkpoint = temp.path() / "progress.toml";
    RelayGame::write_saved_game(checkpoint, paused);
    const auto saved = RelayGame::load_saved_game(checkpoint);
    REQUIRE(saved.level_entry == back->entry);

    const auto respawn = [](RelayGame::GameWorldRuntime& runtime) {
        auto dead = runtime.capture_saved_game(0, false);
        auto combat = runtime.player_combat_state();
        REQUIRE(RelayCore::gameplay::apply_player_damage(combat, combat.health, "Rover") > 0);
        REQUIRE_FALSE(combat.alive);
        dead.world.player_combat.health = combat.health;
        dead.world.player_combat.alive = combat.alive;
        dead.world.player_combat.deaths = combat.deaths;
        dead.world.player_combat.respawn_remaining_seconds = combat.respawn_remaining_seconds;
        runtime.restore_saved_game(dead);
        REQUIRE(runtime.debug_advance_player_respawn(combat.respawn_remaining_seconds + 1));
        return runtime.capture_saved_game(0, false).player;
    };

    RelayGame::GameWorldRuntime continued;
    continued.load_level_session(config, builder.build_for_continue(saved));
    continued.restore_saved_game(saved);
    CHECK(continued.debug_player_position() == paused.player.position);
    const auto after_restart = respawn(continued);
    const auto uninterrupted = respawn(intake);
    CHECK(after_restart.position == arrival);
    CHECK(after_restart.position == uninterrupted.position);
    CHECK(after_restart.view_angles == uninterrupted.view_angles);

    auto legacy = paused;
    legacy.level_entry.clear();
    RelayGame::write_saved_game(checkpoint, legacy);
    const auto loaded_legacy = RelayGame::load_saved_game(checkpoint);
    CHECK(loaded_legacy.level_entry.empty());
    continued.load_level_session(config, builder.build_for_continue(loaded_legacy));
    continued.restore_saved_game(loaded_legacy);
    CHECK(continued.debug_player_position() == paused.player.position);
    CHECK(respawn(continued).position.z == -2.0F);

    auto missing = saved;
    missing.level_entry = "missing-entry";
    CHECK_THROWS(static_cast<void>(builder.build_for_continue(missing)));
}

TEST_CASE("pre-airlock B17 saves retain the isolator, mission and visited workshop")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const RelayGame::LevelSessionBuilder builder{config.gameplay};
    const auto lab = builder.build(RelayCore::core::asset_path("levels/occult_lab_b17.toml").lexically_normal());
    const auto intake = builder.build(RelayCore::core::asset_path("levels/foundation_intake.toml").lexically_normal());
    RelayGame::GameWorldRuntime runtime;
    runtime.load_level_session(config, intake);
    const auto workshop_seed = runtime.capture_saved_game(41, true);
    auto workshop = workshop_seed;
    const auto use_legacy_registry = [&](RelayGame::SavedGame& saved,
                                         std::span<const std::uint32_t> door_lines,
                                         std::span<const std::uint32_t> usable_lines) {
        auto predecessor = intake.level;
        for (std::size_t i = 0; i < door_lines.size(); ++i)
            predecessor.entity_sources.at(intake.doors.at(i).authored_entity_index).line = door_lines[i];
        for (std::size_t i = 0; i < usable_lines.size(); ++i)
            predecessor.entity_sources.at(intake.usables.at(i).authored_entity_index).line = usable_lines[i];
        RelayGame::RuntimeObjectRegistry legacy;
        legacy.build(
            predecessor,
            std::span{intake.doors}.first(door_lines.size()),
            {},
            std::span{intake.usables}.first(usable_lines.size())
        );
        saved.world.registry_signature = legacy.signature();
        saved.world.doors.resize(door_lines.size());
        for (std::size_t i = 0; i < door_lines.size(); ++i)
            saved.world.doors[i].runtime_id = legacy.find_door(i)->id;
        saved.world.usables.resize(usable_lines.size());
        for (std::size_t i = 0; i < usable_lines.size(); ++i)
            saved.world.usables[i].runtime_id = legacy.find_usable(i)->id;
    };
    workshop.level_fingerprint = 15807246144113286635ULL;
    use_legacy_registry(workshop, std::array{80U}, std::array{72U, 87U});
    workshop.player.position = {2.4F, .01F, 0}; // Now occupied by an instrument rack.
    workshop.world.inventory_item_ids = {"service_key"};
    workshop.world.usables.at(0).consumed = true;

    RelayGame::RuntimeObjectRegistry previous;
    previous.build(lab.level, {}, {}, lab.usables);
    runtime.load_level_session(config, lab);
    auto old = runtime.capture_saved_game(72, true);
    old.level_fingerprint = 9229601518091353902ULL;
    old.world.registry_signature = previous.signature();
    old.world.doors.clear();
    old.world.player_combat.health = 61;
    old.visited_levels.push_back(workshop);
    const auto file = temp.path() / "progress.toml";
    for (const bool isolated : {false, true})
    {
        if (isolated)
        {
            old.world.activated_target_ids = {"b17_isolated"};
            old.world.usables.at(0).consumed = true;
            old.world.mission = {true, true, 2};
        }
        RelayGame::write_saved_game(file, old);
        const auto disk = RelayGame::load_saved_game(file);
        runtime.restore_saved_game(disk);
        const auto resumed = runtime.capture_saved_game(72, true);
        REQUIRE(resumed.world.doors.size() == 1);
        CHECK(resumed.world.doors.front().open_fraction == (isolated ? 1.F : 0.F));
        CHECK(resumed.world.mission.completed == isolated);
        CHECK(resumed.world.mission.current_step == (isolated ? 3 : 0));
        CHECK(resumed.world.player_combat.health == 61);
        CHECK(resumed.world.usables.front().consumed == isolated);
        CHECK(resumed.player.position == old.player.position);
        REQUIRE_NOTHROW(runtime.restore_saved_game(resumed));
    }
    auto invalid = old;
    ++invalid.world.registry_signature;
    CHECK_THROWS(runtime.restore_saved_game(invalid));
    invalid = old;
    ++invalid.level_fingerprint;
    CHECK_THROWS(runtime.restore_saved_game(invalid));
    invalid = old;
    invalid.world.activated_target_ids.clear();
    CHECK_THROWS(runtime.restore_saved_game(invalid));

    const auto disk = RelayGame::load_saved_game(file);
    const RelayCore::physics::WorldQuery world{intake.world_colliders};
    for (const auto fingerprint : {
             workshop.level_fingerprint,
             std::uint64_t{9298560201205353421ULL},
             std::uint64_t{11221346971171919501ULL},
         })
    {
        auto visited = disk.visited_levels.at(0);
        visited.level_fingerprint = fingerprint;
        if (fingerprint == 11221346971171919501ULL)
            use_legacy_registry(visited, std::array{83U}, std::array{75U, 90U});
        runtime.load_level_session(config, intake);
        runtime.restore_saved_game(visited);
        const auto restored = runtime.capture_saved_game(41, true);
        CHECK(restored.world.inventory_item_ids == workshop.world.inventory_item_ids);
        CHECK(restored.world.usables.at(0).consumed);
        CHECK(restored.world.usables.size() == intake.usables.size());
        CHECK(restored.world.doors.size() == intake.doors.size());
        CHECK(restored.world.doors.back().state == RelayCore::gameplay::DoorState::Open);
        CHECK(restored.world.usables.back().consumed);
        CHECK(glm::distance(restored.player.position, workshop.player.position) < 1.F);
        CHECK_FALSE(world.overlaps_box(RelayCore::physics::make_player_aabb(restored.player.position, .3F, 1.8F), .001F)
        );
    }

    auto early_office = workshop_seed;
    early_office.level_fingerprint = 761091978289729387ULL;
    early_office.player.position = {2.75F, .01F, -11.2F};
    use_legacy_registry(
        early_office,
        std::array{83U, 433U, 434U, 435U, 436U},
        std::array{75U, 90U, 438U, 439U, 440U, 441U, 442U}
    );
    early_office.world.doors[3].open_fraction = 1;
    early_office.world.doors[3].state = RelayCore::gameplay::DoorState::Open;
    runtime.load_level_session(config, intake);
    runtime.restore_saved_game(early_office);
    const auto moved = runtime.capture_saved_game(41, true);
    CHECK(moved.player.position.z == doctest::Approx(-19.75F));
    CHECK_FALSE(moved.world.usables[0].consumed);
    CHECK(moved.world.doors[3].state == RelayCore::gameplay::DoorState::Open);
    CHECK(moved.world.doors.back().state == RelayCore::gameplay::DoorState::Closed);
    ++early_office.world.registry_signature;
    CHECK_THROWS(runtime.restore_saved_game(early_office));
}
