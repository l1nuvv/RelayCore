#include "relaycore/core/paths.h"
#include "relaycore/physics/collision.h"
#include "relaycore/physics/physics_world.h"
#include "relaygame/game_world_runtime.h"
#include "relaygame/mission_runtime.h"
#include "relaygame/usable_interaction.h"
#include "relaygame/world_environment.h"

#include <algorithm>
#include <array>
#include <doctest/doctest.h>
#include <iostream>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

TEST_CASE("campaign route gates eight forward transitions and preserves nine map snapshots")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const RelayGame::LevelSessionBuilder builder{config.gameplay};
    const std::array maps{
        "power_restoration",
        "foundation_intake",
        "foundation_pump",
        "foundation_settling",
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
                const auto beyond = world.raycast(start, forward, 4.5F);
                if (i >= 1 && i <= 3)
                {
                    // A real stop bulkhead beyond the transition plane prevents
                    // entry into the static neighbouring set if loading fails.
                    REQUIRE(beyond.has_value());
                    CHECK(beyond->distance > 2.8F);
                } else
                    CHECK_FALSE(beyond);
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

TEST_CASE("portal rework accepts exact stock saves and returns escaped players to the playable side")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const RelayGame::LevelSessionBuilder builder{config.gameplay};
    struct Case {
        const char* map;
        const char* entry;
        std::uint64_t previous, current;
        glm::vec3 escaped, recovered;
    };
    const std::array cases{
        Case{
            "foundation_intake",
            "return",
            12977937808967399950ULL,
            12730800720740083874ULL,
            {0, .01F, 8.F},
            {0, .01F, 5.35F}
        },
        Case{
            "foundation_intake",
            "return",
            15029036863882876956ULL,
            12730800720740083874ULL,
            {0, .01F, 8.F},
            {0, .01F, 5.35F}
        },
        Case{
            "foundation_pump",
            "arrival",
            2674806887197688487ULL,
            14914738226502413271ULL,
            {6.65F, 1.1F, 5.6F},
            {0, 2.21F, -9.1F}
        },
        Case{
            "foundation_pump",
            "arrival",
            8214607868891669364ULL,
            14914738226502413271ULL,
            {0, .01F, -8.F},
            {0, 2.21F, -9.1F}
        },
        Case{
            "foundation_pump",
            "arrival",
            9118057716889797198ULL,
            14914738226502413271ULL,
            {0, .01F, -.24F},
            {0, 2.21F, -9.1F}
        },
        Case{
            "foundation_pump",
            "settling_return",
            8214607868891669364ULL,
            14914738226502413271ULL,
            {0, .01F, 12.F},
            {0, .01F, 9.F}
        },
        Case{
            "foundation_settling",
            "campaign_arrival",
            3606198226235919952ULL,
            14759400666536887879ULL,
            {0, .01F, -7.F},
            {0, .01F, -3.2F}
        },
        Case{
            "foundation_settling",
            "campaign_arrival",
            3606198226235919952ULL,
            14759400666536887879ULL,
            {2.4F, -3.59F, 24.45F},
            {0, .01F, 5.55F}
        }
    };
    for (const auto& test : cases)
    {
        SUBCASE((std::string{test.map} + "/" + test.entry + "/" + std::to_string(test.previous)).c_str())
        {
            CAPTURE(test.map);
            const auto path = RelayCore::core::asset_path(std::string{"levels/"} + test.map + ".toml");
            auto session = builder.build_at_entry(path, test.entry);
            CHECK(RelayGame::fingerprint_level(session.level) == test.current);
            CHECK(RelayGame::match_saved_level(session.level, test.previous) == RelayGame::LevelMatch::CampaignLayout);
            CHECK(
                RelayGame::match_saved_level(session.level, test.previous + 1) == RelayGame::LevelMatch::Incompatible
            );
            REQUIRE(RelayGame::repaired_portal_position(session.level, test.escaped).has_value());
            CHECK_FALSE(RelayGame::repaired_portal_position(session.level, test.recovered).has_value());
            if (std::string_view{test.map} == "foundation_pump")
            {
                const glm::vec3 current_hall_position{6.665F, 2.21F, 4.98F};
                CHECK(RelayGame::match_saved_level(session.level, 17360913367194296462ULL)
                      == RelayGame::LevelMatch::CampaignLayout);
                CHECK(RelayGame::match_saved_level(session.level, 5715940653288910421ULL)
                      == RelayGame::LevelMatch::CampaignLayout);
                CHECK_FALSE(RelayGame::repaired_portal_position(
                    session.level, current_hall_position, 5715940653288910421ULL
                ).has_value());
                CHECK_FALSE(RelayGame::repaired_portal_position(
                    session.level, current_hall_position, 17360913367194296462ULL
                ).has_value());
            }
            RelayGame::GameWorldRuntime runtime;
            runtime.load_level_session(config, std::move(session));
            auto save = runtime.capture_saved_game(23.F, true);
            save.level_fingerprint = test.previous;
            save.player.position = test.escaped;
            const auto original = save.world;
            REQUIRE_NOTHROW(runtime.restore_saved_game(save));
            const auto actual = runtime.capture_saved_game(23.F, true);
            CHECK(glm::distance(actual.player.position, test.recovered) < .06F);
            CHECK(actual.world.registry_signature == original.registry_signature);
            CHECK(actual.world.inventory_item_ids == original.inventory_item_ids);
            CHECK(actual.world.activated_target_ids == original.activated_target_ids);
            CHECK(actual.world.mission.current_step == original.mission.current_step);
            REQUIRE(actual.world.doors.size() == original.doors.size());
            for (std::size_t i = 0; i < original.doors.size(); ++i)
            {
                CHECK(actual.world.doors[i].runtime_id == original.doors[i].runtime_id);
                CHECK(actual.world.doors[i].open_fraction == original.doors[i].open_fraction);
                CHECK(actual.world.doors[i].state == original.doors[i].state);
            }
        }
    }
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
    // Starting directly in sector 02 leaves no completed workshop in history.
    REQUIRE_FALSE(intake.mission_status().completed);
    CHECK(intake.active_level_exit() == nullptr);
    intake.debug_set_player_position({0, .01F, 6.3F});
    const auto* reentry = intake.active_level_exit();
    REQUIRE(reentry != nullptr);
    REQUIRE(reentry->destination == pump.level_path);
    const auto resumed = builder.build_at_entry(reentry->destination, reentry->entry);
    CHECK(glm::distance(resumed.spawn_position, pump.spawn_position) < .01F);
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

TEST_CASE("settling well permits both return bowls and keeps the selected route after Continue")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const RelayGame::LevelSessionBuilder builder{config.gameplay};
    const auto pump_map = RelayCore::core::asset_path("levels/foundation_pump.toml");
    const auto pump = builder.build(pump_map);
    const auto destination = std::ranges::find(pump.exits, true, &RelayGame::LevelExit::requires_completion);
    REQUIRE(destination != pump.exits.end());
    auto session = builder.build_at_entry(destination->destination, destination->entry);
    REQUIRE(session.level_path.filename() == "foundation_settling.toml");
    REQUIRE(session.authoring_warnings.empty());
    REQUIRE(session.usables.size() == 5);
    CHECK(RelayGame::match_saved_level(session.level, 498376565409360375ULL) == RelayGame::LevelMatch::CampaignLayout);
    auto feet = session.spawn_position;
    RelayCore::physics::PhysicsWorld collision{session.world_colliders};
    RelayGame::MissionRuntime mission;
    mission.reset(session.mission_definition);
    std::vector<std::string> inventory{"service_key"}, activated, signaled;
    std::vector<RelayCore::physics::WorldCollider> dynamic;
    RelayCore::gameplay::PlayerCombatState player;
    std::uint64_t ticks = 0;
    const auto world = [&] {
        RelayCore::gameplay::collect_blocking_doors(session.doors, dynamic);
        return RelayCore::physics::WorldQuery{collision, dynamic};
    };
    const auto tick = [&] {
        const auto bounds = RelayCore::physics::make_player_aabb(feet, .3F, 1.8F);
        static_cast<void>(RelayGame::update_hydraulic_doors(1.F / 120, bounds, session.environment, session.doors));
        mission.update(bounds, session.doors, inventory, activated, signaled);
        ++ticks;
    };
    const auto settle = [&] {
        for (int i = 0; i < 510; ++i)
            tick();
    };
    const auto walk = [&](glm::vec3 destination) {
        for (int i = 0; i < 3000 && glm::distance(feet, destination) > .065F; ++i)
        {
            auto delta = destination - feet;
            delta.y = 0;
            const auto v = glm::length(delta) > .01F ? glm::normalize(delta) * 3.F : glm::vec3{};
            feet = RelayCore::physics::move_and_collide(world(), feet, v - glm::vec3{0, 1, 0}, 1.F / 120, {}, true)
                       .position;
            tick();
        }
        CAPTURE(feet.x);
        CAPTURE(feet.y);
        CAPTURE(feet.z);
        CAPTURE(destination.x);
        CAPTURE(destination.y);
        CAPTURE(destination.z);
        REQUIRE(glm::distance(feet, destination) < .075F);
        REQUIRE(RelayCore::physics::probe_ground(world(), feet, {}));
    };
    const auto operate = [&](std::string_view name, bool focus = true) {
        auto found = std::ranges::find(session.usables, name, &RelayCore::gameplay::RuntimeUsable::name);
        REQUIRE(found != session.usables.end());
        if (focus)
        {
            const auto eye = feet + glm::vec3{0, 1.65F, 0};
            const auto hit = RelayCore::gameplay::find_focused_usable(
                eye,
                glm::normalize(found->origin - eye),
                session.usables,
                2.25F,
                .75F,
                world()
            );
            CAPTURE(name);
            REQUIRE(hit.usable_index == found - session.usables.begin());
        }
        const auto result =
            RelayGame::apply_usable_interaction(*found, session.doors, session.usables, inventory, activated, signaled);
        tick();
        return result.kind;
    };
    const auto door = [&](std::string_view name) -> const RelayCore::gameplay::RuntimeDoor& {
        auto found = std::ranges::find(session.doors, name, &RelayCore::gameplay::RuntimeDoor::name);
        REQUIRE(found != session.doors.end());
        return *found;
    };
    const auto surface = [&](std::string_view name) {
        const auto found = std::ranges::find_if(session.environment, [&](const auto& effect) {
            return effect.kind == RelayGame::EnvironmentKind::WaterSurface
                   && effect.door_entity == door(name).authored_entity_index;
        });
        REQUIRE(found != session.environment.end());
        return RelayGame::water_surface_height(*found, session.doors);
    };
    const auto hydraulic = std::ranges::find_if(session.environment, [](const auto& effect) {
        return effect.hydraulic.has_value();
    });
    REQUIRE(hydraulic != session.environment.end());
    const auto& transfer = *hydraulic->hydraulic;
    const auto volume = [&] {
        double total = transfer.donor.volume_at(surface("settling_drain"));
        for (const auto& receiver : transfer.receivers)
        {
            const auto found = std::ranges::find(
                session.doors,
                receiver.drive,
                &RelayCore::gameplay::RuntimeDoor::authored_entity_index
            );
            REQUIRE(found != session.doors.end());
            total += receiver.curve.volume_at(surface(found->name));
        }
        return total;
    };
    const double capacity = transfer.total_volume;
    CHECK(capacity == doctest::Approx(227.78165).epsilon(.0001));
    const auto capture = [&] {
        RelayGame::SavedGame saved;
        saved.world = RelayGame::capture_runtime_level_snapshot(
            session.level_path.string(),
            session.runtime_registry,
            session.doors,
            session.triggers,
            session.usables,
            session.combat.turrets,
            inventory,
            activated,
            signaled,
            player,
            mission,
            ticks
        );
        saved.player.position = feet;
        saved.player.grounded = true;
        saved.level_entry = session.level_entry;
        saved.level_fingerprint = RelayGame::fingerprint_level(session.level);
        return saved;
    };
    using Outcome = RelayCore::gameplay::UseInteractionOutcome;
    REQUIRE(operate("settling_winch", false) == Outcome::Locked);
    CHECK(surface("settling_drain") == doctest::Approx(-1.71220F).epsilon(.0001));
    CHECK(volume() == doctest::Approx(capacity).epsilon(.0001));
    walk({-5.7F, .01F, 3});
    REQUIRE(operate("settling_measure_east") == Outcome::ActivatedTarget);
    settle();
    CHECK(door("settling_measure_float").open_fraction == 1.F);
    walk({-10.74F, .01F, 3});
    REQUIRE(operate("settling_measure_west") == Outcome::ActivatedTarget);
    settle();
    CHECK(door("settling_measure_float").open_fraction == 0.F);
    walk({-11.33F, .01F, 3});
    walk({-11.33F, .01F, 5.55F});
    walk({0, .01F, 5.55F});
    float side = -1;
    SUBCASE("west return") {}
    SUBCASE("east return")
    {
        side = 1;
    }
    const std::string chosen = side < 0 ? "east" : "west", dry = side < 0 ? "west" : "east";
    walk({-side * 6.F, .01F, 5.55F});
    walk({-side * 6.F, .01F, 7.42F});
    REQUIRE(operate("settling_choose_" + chosen) == Outcome::ActivatedTarget);
    for (int i = 0; i < 45; ++i)
        tick();
    REQUIRE(door("settling_drain").open_fraction > 0.F);
    REQUIRE(door("settling_drain").open_fraction < 1.F);
    CHECK(volume() == doctest::Approx(capacity).epsilon(.0001));
    auto midway = capture();
    auto checkpoint = temp.path() / "settling-partial.toml";
    RelayGame::write_saved_game(checkpoint, midway);
    RelayGame::GameWorldRuntime resumed;
    resumed.load_level_session(config, builder.build_for_continue(midway));
    REQUIRE_NOTHROW(resumed.restore_saved_game(RelayGame::load_saved_game(checkpoint)));
    const auto restored_drive =
        std::ranges::find(resumed.doors(), "settling_drain", &RelayCore::gameplay::RuntimeDoor::name);
    REQUIRE(restored_drive != resumed.doors().end());
    CHECK(restored_drive->open_fraction == doctest::Approx(door("settling_drain").open_fraction));
    const auto restored_source = std::ranges::find_if(resumed.environment(), [](const auto& effect) {
        return effect.hydraulic.has_value();
    });
    REQUIRE(restored_source != resumed.environment().end());
    const auto expected_reading = RelayGame::read_water_transfer(transfer, session.doors);
    const auto actual_reading = RelayGame::read_water_transfer(*restored_source->hydraulic, resumed.doors());
    CHECK(actual_reading.donor_volume == doctest::Approx(expected_reading.donor_volume));
    CHECK(actual_reading.received_volume == doctest::Approx(expected_reading.received_volume));
    CHECK(actual_reading.flow == doctest::Approx(expected_reading.flow));
    const auto repeat = resumed.capture_saved_game(0, false);
    RelayGame::write_saved_game(checkpoint, repeat);
    REQUIRE_NOTHROW(resumed.restore_saved_game(RelayGame::load_saved_game(checkpoint)));
    CHECK(
        RelayGame::read_water_transfer(*restored_source->hydraulic, resumed.doors()).received_volume
        == doctest::Approx(expected_reading.received_volume)
    );

    const auto restored_other =
        std::ranges::find(resumed.usables(), "settling_choose_" + dry, &RelayCore::gameplay::RuntimeUsable::name);
    REQUIRE(restored_other != resumed.usables().end());
    CHECK(restored_other->locked);
    auto previous_level = session.level;
    // All persistent controls occur after the three removed fixture_depth lines.
    for (const auto& entry : session.runtime_registry.objects())
    {
        REQUIRE(entry.authored_entity_index >= 0);
        previous_level.entity_sources[entry.authored_entity_index].line += 3;
    }
    RelayGame::RuntimeObjectRegistry legacy, legacy_hydraulic;
    legacy.build(previous_level, std::span{session.doors}.first(session.doors.size() - 2), {}, session.usables);
    legacy_hydraulic.build(previous_level, session.doors, session.triggers, session.usables);
    for (const auto old :
         {6945934273387386628ULL, 11323314834061785801ULL, 12516059229507796529ULL, 498376565409360375ULL})
    {
        auto previous_water = midway;
        previous_water.level_fingerprint = old;
        const bool had_valves = old == 498376565409360375ULL;
        const auto& prior = had_valves ? legacy_hydraulic : legacy;
        previous_water.world.registry_signature = prior.signature();
        if (!had_valves)
            previous_water.world.doors.resize(previous_water.world.doors.size() - 2);
        for (std::size_t i = 0; i < previous_water.world.doors.size(); ++i)
            previous_water.world.doors[i].runtime_id = prior.find_door(i)->id;
        for (std::size_t i = 0; i < previous_water.world.usables.size(); ++i)
            previous_water.world.usables[i].runtime_id = prior.find_usable(i)->id;
        REQUIRE_NOTHROW(resumed.restore_saved_game(previous_water));
        const auto migrated = resumed.capture_saved_game(0, false);
        CHECK(migrated.world.inventory_item_ids == inventory);
        CHECK(migrated.world.doors.size() == session.doors.size());
        const auto valve =
            std::ranges::find(resumed.doors(), "settling_valve_" + chosen, &RelayCore::gameplay::RuntimeDoor::name);
        REQUIRE(valve != resumed.doors().end());
        CHECK(
            valve->open_fraction
            == doctest::Approx(
                had_valves ? midway.world.doors[session.doors.size() - (chosen == "west" ? 2 : 1)].open_fraction : 1.F
            )
        );
    }

    settle();
    CHECK(surface("settling_drain") == doctest::Approx(-3.60F));
    CHECK(surface("settling_fill_" + chosen) == doctest::Approx(-.35F));
    CHECK(surface("settling_fill_" + dry) == doctest::Approx(-3.60F));
    CHECK(volume() == doctest::Approx(capacity).epsilon(.0001));
    CHECK(door("settling_" + chosen + "_lower_gate").open_fraction == 1.F);
    CHECK(door("settling_" + chosen + "_upper_gate").open_fraction == 1.F);
    CHECK(door("settling_" + dry + "_lower_gate").open_fraction == 0.F);
    REQUIRE(operate("settling_choose_" + dry, false) == Outcome::Locked);
    walk({-side * 6.F, .01F, 5.55F});
    walk({-3.75F, .01F, 5.55F});
    walk({-3.75F, -3.59F, 14.15F});
    walk({-3.75F, -3.59F, 13.85F});
    walk({0, -3.59F, 13.85F});
    REQUIRE(operate("settling_winch") == Outcome::ActivatedTarget);
    settle();
    CHECK(door("settling_grille").open_fraction == 1.F);
    walk({side * 2.F, -3.59F, 13.85F});
    walk({side * 2.F, -3.59F, 17.1F});
    walk({0, -3.59F, 17.1F});
    walk({0, -3.59F, 22.2F});
    REQUIRE_FALSE(mission.completed());
    // At the former gap behind the raised grille, the retaining side wall
    // must stop a normal-sized player rather than exposing the under-deck pocket.
    walk({0, -3.59F, 24.45F});
    for (int i = 0; i < 120; ++i)
    {
        feet = RelayCore::physics::move_and_collide(world(), feet, {3.F, -1.F, 0.F}, 1.F / 120, {}, true).position;
        tick();
    }
    CHECK(feet.x < 1.63F);
    walk({0, -3.59F, 24.45F});
    walk({0, -3.59F, 17.1F});
    CHECK(world().raycast({0, -1.94F, 17.1F}, {-side, 0, 0}, 7.8F).has_value());
    walk({side * 7.95F, -3.59F, 17.1F});
    walk({side * 7.95F, -3.59F, 12.35F});
    walk({side * 10.F, -3.59F, 12.35F});
    walk({side * 10.F, .01F, 21.F});
    walk({0, .01F, 24.F});
    REQUIRE(mission.completed());
    walk({0, .01F, 30.55F});
    const auto forward = std::ranges::find(session.exits, true, &RelayGame::LevelExit::requires_completion);
    REQUIRE(forward != session.exits.end());
    CHECK(forward->destination.filename() == "bench_relay.toml");
    const auto back = std::ranges::find(session.exits, false, &RelayGame::LevelExit::requires_completion);
    REQUIRE(back != session.exits.end());
    CHECK(back->destination == pump_map);
    CHECK(back->entry == "settling_return");
    RelayGame::GameWorldRuntime departed_pump;
    departed_pump.load_level_session(config, pump);
    auto parked = departed_pump.capture_saved_game(60, true);
    parked.level_fingerprint = 3996587296208963089ULL;
    parked.world.activated_target_ids = {"pump_i_inlet", "pump_i_primed"};
    parked.world.inventory_item_ids = {"service_key"};
    parked.world.doors.back().state = RelayCore::gameplay::DoorState::Open;
    parked.world.doors.back().open_fraction = 1.F;
    parked.world.usables.back().consumed = true;
    RelayGame::GameWorldRuntime returned;
    // The transition builds a visited map using the source path stored in its snapshot.
    returned.load_level_session(config, builder.build_at_entry(parked.world.level_path, back->entry));
    const auto arrival = returned.capture_saved_game(0, false);
    parked.player = arrival.player;
    parked.level_entry = arrival.level_entry;
    REQUIRE_NOTHROW(returned.restore_saved_game(parked));
    const auto original = returned.capture_saved_game(0, false);
    CHECK(original.world.inventory_item_ids == parked.world.inventory_item_ids);
    CHECK(original.world.activated_target_ids == parked.world.activated_target_ids);
    CHECK(original.world.doors.back().open_fraction == 1.F);
    CHECK(original.world.usables.back().consumed);
}

TEST_CASE("hydraulic volume union is exact even for overlapping submerged solids")
{
    const std::array solids{
        RelayCore::BlockoutSolid{.mins = {0, 0, 0}, .maxs = {2, 2, 2}},
        RelayCore::BlockoutSolid{.mins = {1, 0, 1}, .maxs = {3, 1, 3}}
    };
    const auto curve = RelayGame::build_water_volume_curve(solids, {2, 0, 2}, 4, 4, 0, 2);
    CHECK(curve.capacity == doctest::Approx(21));
    CHECK(curve.volume_at(0) == 0);
    CHECK(curve.volume_at(1) == doctest::Approx(9));
    CHECK(curve.volume_at(1.5) == doctest::Approx(15));
    CHECK(curve.height_at(15) == doctest::Approx(1.5));
    CHECK(curve.height_at(200) == 2);
}

TEST_CASE("hydraulic discharge is bounded and conservative at three tick rates")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const auto base = RelayGame::LevelSessionBuilder{config.gameplay}.build(
        RelayCore::core::asset_path("levels/foundation_settling.toml")
    );
    for (const auto* side : {"west", "east"})
        for (const int hz : {60, 120, 240})
            for (const bool initially_blocked : {false, true})
            {
                auto session = base;
                const auto source = std::ranges::find_if(session.environment, [](const auto& e) {
                    return e.hydraulic.has_value();
                });
                REQUIRE(source != session.environment.end());
                const auto& transfer = *source->hydraulic;
                auto panel = std::ranges::find(
                    session.usables,
                    std::string{"settling_choose_"} + side,
                    &RelayCore::gameplay::RuntimeUsable::name
                );
                REQUIRE(panel != session.usables.end());
                std::vector<std::string> inventory, activated, signaled;
                REQUIRE(RelayGame::apply_usable_interaction(
                            *panel,
                            session.doors,
                            session.usables,
                            inventory,
                            activated,
                            signaled
                )
                            .primary_applied);
                const auto receiver = std::ranges::find_if(transfer.receivers, [&](const auto& r) {
                    return std::ranges::any_of(session.doors, [&](const auto& d) {
                        return d.authored_entity_index == r.drive && d.name == std::string{"settling_fill_"} + side;
                    });
                });
                REQUIRE(receiver != transfer.receivers.end());
                const auto receiving_effect = std::ranges::find_if(session.environment, [&](const auto& effect) {
                    return effect.kind == RelayGame::EnvironmentKind::WaterSurface
                           && effect.door_entity == receiver->drive;
                });
                REQUIRE(receiving_effect != session.environment.end());
                REQUIRE(receiving_effect->water_inlet.has_value());
                const auto& inlet = *receiving_effect->water_inlet;
                CHECK(inlet.direction == glm::vec2{side == std::string_view{"west"} ? -1.F : 1.F, 0.F});
                CHECK(inlet.position.y == doctest::Approx(10.4F));
                CHECK_FALSE(source->water_inlet.has_value());
                const auto actor = RelayCore::physics::make_player_aabb({0, .01F, 5.55F}, .3F, 1.8F);
                const auto active = std::ranges::find(
                    session.doors,
                    receiver->drive,
                    &RelayCore::gameplay::RuntimeDoor::authored_entity_index
                );
                REQUIRE(active != session.doors.end());
                const auto access = std::ranges::find(
                    session.doors,
                    source->door_entity,
                    &RelayCore::gameplay::RuntimeDoor::authored_entity_index
                );
                REQUIRE(access != session.doors.end());
                // Occupied float cannot advance (and must not silently drain the donor).
                const auto blocked = RelayCore::physics::make_player_aabb(
                    (active->closed_bounds.mins + active->closed_bounds.maxs) * .5F + glm::vec3{0, .3F, 0},
                    .3F,
                    1.8F
                );
                if (initially_blocked)
                    for (int i = 0; i < hz / 2; ++i)
                        static_cast<void>(
                            RelayGame::update_hydraulic_doors(1.F / hz, blocked, session.environment, session.doors)
                        );
                CHECK(active->open_fraction == 0.F);
                CHECK(RelayGame::read_water_transfer(transfer, session.doors).received_volume == 0.);
                CHECK(source->water_agitation == 0.F);
                // Save and compare a stationary step; the hydraulic rate is derived, not integrated twice.
                static_cast<void>(RelayGame::update_hydraulic_doors(0, actor, session.environment, session.doors));
                double previous = 0, peak = 0, peak_delivered = 0, largest_error = 0;
                float peak_agitation = 0;
                int done = -1, gate = -1;
                for (int i = 0; i < hz * 6; ++i)
                {
                    static_cast<void>(
                        RelayGame::update_hydraulic_doors(1.F / hz, actor, session.environment, session.doors)
                    );
                    const auto reading = RelayGame::read_water_transfer(transfer, session.doors);
                    CHECK(reading.received_volume + 1e-6 >= previous);
                    CHECK(reading.received_volume <= transfer.total_volume + 1e-6);
                    CHECK(reading.donor_volume >= 0);
                    if (reading.donor_volume > .005)
                        CHECK(access->open_fraction <= .25001F);
                    double independent =
                        transfer.donor.volume_at(RelayGame::water_surface_height(*source, session.doors));
                    for (const auto& basin : transfer.receivers)
                    {
                        const auto effect = std::ranges::find_if(session.environment, [&](const auto& e) {
                            return e.kind == RelayGame::EnvironmentKind::WaterSurface && e.door_entity == basin.drive;
                        });
                        REQUIRE(effect != session.environment.end());
                        independent += basin.curve.volume_at(RelayGame::water_surface_height(*effect, session.doors));
                        CHECK(
                            effect->water_agitation == (basin.drive == receiver->drive ? source->water_agitation : 0.F)
                        );
                    }
                    peak_agitation = std::max(peak_agitation, source->water_agitation);
                    largest_error = std::max(largest_error, std::abs(independent - transfer.total_volume));
                    CHECK(largest_error < .002);
                    peak = std::max(peak, reading.flow);
                    peak_delivered =
                        std::max(peak_delivered, (reading.received_volume - previous) * hz / transfer.time_scale);
                    previous = reading.received_volume;
                    if (done < 0 && reading.donor_volume <= .005)
                        done = i + 1;
                    if (access->open_fraction == 1.F)
                    {
                        gate = i + 1;
                        break;
                    }
                }
                CAPTURE(side);
                CAPTURE(hz);
                CAPTURE(done);
                CAPTURE(gate);
                CAPTURE(peak);
                CAPTURE(largest_error);
                CHECK(done > 0);
                CHECK(gate > done);
                CHECK(double(gate) / hz < 4.25);
                CHECK(peak > 1.0);
                CHECK(peak < 8.0);
                CHECK(peak_delivered > 1.0);
                CHECK(peak_delivered < 8.0);
                CHECK(peak_agitation > .2F);
                CHECK(source->water_agitation < peak_agitation * .1F);
                const auto final = RelayGame::read_water_transfer(transfer, session.doors);
                CHECK(final.received_volume == doctest::Approx(transfer.total_volume).epsilon(.00001));
                CHECK(final.flow == 0);
                CHECK(active->open_fraction == 1.F);
                std::cout << "HYDRAULICS " << side << " " << hz << "Hz "
                          << (initially_blocked ? "after-block" : "normal") << " volume=" << transfer.total_volume
                          << " peak_m3s=" << peak << " delivered_peak_m3s=" << peak_delivered
                          << " drain_s=" << double(done) / hz << " access_s=" << double(gate) / hz
                          << " max_balance_error_m3=" << largest_error << '\n';
            }
}
