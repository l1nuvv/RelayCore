#include "relaycore/core/engine_config.h"
#include "relaycore/core/log.h"
#include "relaycore/gameplay/combat_runtime.h"
#include "relaycore/gameplay/interaction_runtime.h"
#include "relaycore/physics/collision.h"
#include "relaycore/physics/player_motion.h"
#include "relaycore/world/blockout_loader.h"
#include "relaygame/enemy_runtime.h"
#include "relaygame/game_world_runtime.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/mission_runtime.h"
#include "relaygame/runtime_model.h"
#include "relaygame/static_props.h"
#include "relaygame/usable_interaction.h"
#include "relaygame/world_audio_zones.h"

#include <algorithm>
#include <array>
#include <doctest/doctest.h>
#include <filesystem>
#include <glm/geometric.hpp>
#include <string_view>
#include <vector>

#include "acceptance_slice_harness.h"
#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"
#include "world_query_fixture.h"

namespace
{
    using RelayCore::gameplay::CombatTargetActionKind;
    using RelayCore::gameplay::CombatTargetEvent;
    using RelayCore::gameplay::DoorState;
    using RelayCore::gameplay::InteractionEvent;
    using RelayCore::gameplay::PlayerCombatState;
    using RelayCore::gameplay::RuntimeDoor;
    using RelayCore::gameplay::RuntimeHazardVolume;
    using RelayCore::gameplay::RuntimeTrigger;
    using RelayCore::gameplay::RuntimeTurret;
    using RelayCore::gameplay::RuntimeUsable;
    using RelayCore::gameplay::UsableActionKind;
    using RelayCore::gameplay::UseInteractionOutcome;
    using RelayGame::MissionBuilder;
    using RelayGame::MissionDefinition;
    using RelayGame::MissionRuntime;

    struct ShippedMapExpectation {
        std::string_view file_name{};
        std::size_t min_solids = 0;
        std::size_t min_entities = 0;
        std::size_t door_count = 0;
        std::size_t trigger_count = 0;
        std::size_t pickup_count = 0;
        std::size_t turret_count = 0;
        std::size_t audio_zone_count = 0;
        std::size_t mission_step_count = 0;
    };

    constexpr std::array power_route_actions{
        "spare_fuse",
        "maintenance_isolator",
        "bus_relay",
        "power_breaker",
        "switchroom_load_exhaust",
        "exhaust_damper",
        "filter_load_pump",
        "filter_purge",
        "cooling_bypass",
        "cooling_control",
    };

    constexpr std::array kShippedMaps{
        ShippedMapExpectation{
            .file_name = "power_restoration.toml",
            .min_solids = 90,
            .min_entities = 15,
            .door_count = 6,
            .trigger_count = 0,
            .pickup_count = 1,
            .turret_count = 2,
            .audio_zone_count = 3,
            .mission_step_count = 11,
        },
        ShippedMapExpectation{
            .file_name = "test_room.toml",
            .min_solids = 24,
            .min_entities = 12,
            .door_count = 2,
            .trigger_count = 1,
            .pickup_count = 1,
            .turret_count = 1,
            .audio_zone_count = 4,
            .mission_step_count = 6,
        },
        ShippedMapExpectation{
            .file_name = "stress_room_01.toml",
            .min_solids = 40,
            .min_entities = 11,
            .door_count = 4,
            .trigger_count = 1,
            .pickup_count = 0,
            .turret_count = 0,
            .audio_zone_count = 5,
            .mission_step_count = 0,
        },
        ShippedMapExpectation{
            .file_name = "stress_room_02.toml",
            .min_solids = 70,
            .min_entities = 20,
            .door_count = 2,
            .trigger_count = 1,
            .pickup_count = 1,
            .turret_count = 0,
            .audio_zone_count = 5,
            .mission_step_count = 6,
        },
    };

    auto repo_root() -> std::filesystem::path
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path();
    }

    auto find_usable_index(const RelayGame::GameWorldRuntime& runtime, const auto& predicate) -> std::size_t
    {
        const auto& usables = runtime.usables();
        const auto it = std::find_if(usables.begin(), usables.end(), predicate);
        REQUIRE(it != usables.end());
        return static_cast<std::size_t>(std::distance(usables.begin(), it));
    }

    auto find_door_index(const RelayGame::GameWorldRuntime& runtime, const auto& predicate) -> std::size_t
    {
        const auto& doors = runtime.doors();
        const auto it = std::find_if(doors.begin(), doors.end(), predicate);
        REQUIRE(it != doors.end());
        return static_cast<std::size_t>(std::distance(doors.begin(), it));
    }

    auto find_farthest_hazard(const RelayGame::LevelSession& session) -> const RuntimeHazardVolume&
    {
        REQUIRE_FALSE(session.combat.hazards.empty());
        const auto it = std::max_element(
            session.combat.hazards.begin(),
            session.combat.hazards.end(),
            [&session](const RuntimeHazardVolume& lhs, const RuntimeHazardVolume& rhs) {
                const float lhs_distance =
                    glm::distance(AcceptanceHarness::bounds_center(lhs.bounds), session.spawn_position);
                const float rhs_distance =
                    glm::distance(AcceptanceHarness::bounds_center(rhs.bounds), session.spawn_position);
                return lhs_distance < rhs_distance;
            }
        );
        REQUIRE(it != session.combat.hazards.end());
        return *it;
    }

    void progress_test_room_runtime_to_turret_unlock(
        RelayGame::GameWorldRuntime& runtime,
        const RelayGame::LevelSession& session
    )
    {
        const std::size_t outer_panel_index = find_usable_index(runtime, [](const RuntimeUsable& usable) {
            return usable.label == "Открыть внешний шлюз";
        });
        const std::size_t pickup_index = find_usable_index(runtime, [](const RuntimeUsable& usable) {
            return usable.action_kind == UsableActionKind::PickupItem && usable.item_id == "lab_keycard";
        });
        const std::size_t reader_index = find_usable_index(runtime, [](const RuntimeUsable& usable) {
            return usable.label == "Подтвердить допуск";
        });

        const RelayCore::physics::Aabb spawn_bounds =
            AcceptanceHarness::make_actor_bounds({0.0F, 1.0F, -1.4F}, {0.3F, 0.9F, 0.3F});
        const RelayCore::physics::Aabb airlock_bounds = AcceptanceHarness::make_actor_bounds(
            AcceptanceHarness::bounds_center(session.mission_definition.steps[1].bounds),
            {0.3F, 0.9F, 0.3F}
        );

        CHECK(runtime.debug_apply_usable_interaction(outer_panel_index).kind == UseInteractionOutcome::ActivatedTarget);
        runtime.debug_update_mission(spawn_bounds);
        runtime.debug_update_mission(airlock_bounds);
        CHECK(runtime.debug_apply_usable_interaction(pickup_index).kind == UseInteractionOutcome::PickedUpItem);
        runtime.debug_update_mission(spawn_bounds);
        CHECK(runtime.debug_apply_usable_interaction(reader_index).kind == UseInteractionOutcome::ActivatedTarget);
        runtime.debug_update_mission(spawn_bounds);

        REQUIRE(runtime.turrets().size() == 1);
        const glm::vec3 shot_origin = runtime.turrets()[0].origin + glm::vec3{-1.8F, 0.0F, -1.2F};
        const glm::vec3 shot_direction = runtime.turrets()[0].origin - shot_origin;

        const auto first_shot = runtime.debug_apply_player_fire(shot_origin, shot_direction);
        CHECK(first_shot.fired);
        CHECK(first_shot.hit_turret);
        CHECK_FALSE(first_shot.killed_turret);

        for (int shot = 0; shot < 3; ++shot)
        {
            runtime.debug_tick_combat(0.30F);
            const auto hit = runtime.debug_apply_player_fire(shot_origin, shot_direction);
            CHECK(hit.fired);
            CHECK(hit.hit_turret);
            CHECK(hit.killed_turret == (shot == 2));
        }
    }

} // namespace

TEST_CASE("power restoration requires a fuse and preserves powered presentation across snapshots")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::EngineConfig config{};
    config.gameplay.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    const auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
    REQUIRE(session.combat.hazards.size() == 1);
    RelayGame::GameWorldRuntime runtime{};
    runtime.load_level_session(config, session);
    REQUIRE(runtime.usables().size() == 13);
    CHECK(session.authoring_warnings.empty());
    const auto reader = find_usable_index(runtime, [](const auto& usable) {
        return usable.name == "airlock_reader";
    });
    const auto fuse = find_usable_index(runtime, [](const auto& usable) {
        return usable.item_id == "power_fuse";
    });
    const auto breaker = find_usable_index(runtime, [](const auto& usable) {
        return usable.name == "power_breaker";
    });
    const auto isolator = find_usable_index(runtime, [](const auto& usable) {
        return usable.name == "maintenance_isolator";
    });
    const auto bus_relay = find_usable_index(runtime, [](const auto& usable) {
        return usable.name == "bus_relay";
    });
    const auto cooling = find_usable_index(runtime, [](const auto& usable) {
        return usable.name == "cooling_control";
    });
    const auto filter = find_usable_index(runtime, [](const auto& usable) {
        return usable.name == "filter_purge";
    });
    const auto use = [&](std::string_view name) {
        return runtime.debug_apply_usable_interaction(find_usable_index(runtime, [name](const auto& usable) {
            return usable.name == name;
        }));
    };
    const auto bounds = RelayCore::physics::make_player_aabb(session.spawn_position, 0.3F, 1.8F);
    const auto unpowered = runtime.capture_runtime_snapshot();
    CHECK(runtime.debug_apply_usable_interaction(reader).kind == UseInteractionOutcome::Locked);
    CHECK(runtime.debug_apply_usable_interaction(cooling).kind == UseInteractionOutcome::Locked);
    CHECK(runtime.debug_apply_usable_interaction(breaker).kind == UseInteractionOutcome::Locked);
    CHECK(runtime.activated_target_ids().empty());
    CHECK(
        runtime.mission_status().detail
        == "Вера Сомова, аварийная смена. Верхний шлюз держим вручную. Верни питание насосам."
    );
    REQUIRE(session.audio_zones.size() == 3);
    CHECK(session.audio_zones[2].loop_path.filename() == "intake_drips.wav");
    CHECK(RelayGame::find_active_audio_zone(session.audio_zones, bounds) == 2);
    CHECK(runtime.debug_apply_usable_interaction(fuse).kind == UseInteractionOutcome::PickedUpItem);
    runtime.debug_update_mission(bounds);
    CHECK(runtime.mission_status().title == "Открыть дверь к резервному питанию");
    CHECK(runtime.debug_apply_usable_interaction(isolator).kind == UseInteractionOutcome::ActivatedTarget);
    runtime.debug_update_mission(bounds);
    CHECK(runtime.mission_status().title == "Подключить резервное питание");
    CHECK(runtime.doors()[2].state == DoorState::Opening);
    const auto isolated_save_path = temp.path() / "isolated-progress.toml";
    RelayGame::write_saved_game(isolated_save_path, runtime.capture_saved_game(42, false));
    RelayGame::GameWorldRuntime isolated_runtime{};
    isolated_runtime.load_level_session(config, session);
    isolated_runtime.restore_saved_game(RelayGame::load_saved_game(isolated_save_path));
    CHECK(isolated_runtime.doors()[2].state == DoorState::Opening);
    CHECK(isolated_runtime.mission_status().title == "Подключить резервное питание");
    CHECK(isolated_runtime.usables()[breaker].locked);
    CHECK(runtime.debug_apply_usable_interaction(bus_relay).chain_applied);
    runtime.debug_update_mission(bounds);
    CHECK(runtime.mission_status().title == "Восстановить питание");
    CHECK_FALSE(runtime.usables()[breaker].locked);
    const auto power = runtime.debug_apply_usable_interaction(breaker);
    CHECK(power.kind == UseInteractionOutcome::ActivatedTarget);
    CHECK(power.chain_applied);
    runtime.debug_update_mission(bounds);
    CHECK(runtime.mission_status().title == "Открыть заслонку вытяжки");
    CHECK(runtime.usables()[reader].locked);
    CHECK(runtime.usables()[cooling].locked);
    CHECK(runtime.usables()[filter].locked);
    CHECK(RelayGame::find_active_audio_zone(session.audio_zones, bounds, 2, runtime.activated_target_ids()) == 0);
    CHECK(session.audio_zones[0].name == "powered_intake");
    CHECK(RelayGame::find_active_audio_zone(session.audio_zones, bounds, -1, runtime.activated_target_ids()) == 0);
    const auto power_only = runtime.capture_runtime_snapshot();
    CHECK(use("exhaust_damper").kind == UseInteractionOutcome::Locked);
    REQUIRE(use("switchroom_load_exhaust").primary_applied);
    CHECK(use("exhaust_damper").chain_applied);
    CHECK(runtime.debug_apply_usable_interaction(filter).kind == UseInteractionOutcome::Locked);
    REQUIRE(use("filter_load_pump").primary_applied);
    REQUIRE(use("switchroom_load_exhaust").primary_applied);
    CHECK(runtime.debug_apply_usable_interaction(filter).kind == UseInteractionOutcome::Locked);
    REQUIRE(use("switchroom_load_exhaust").primary_applied);
    CHECK(runtime.debug_apply_usable_interaction(filter).chain_applied);
    runtime.debug_update_mission(bounds);
    CHECK(runtime.mission_status().title == "Восстановить поток");
    CHECK(runtime.debug_apply_usable_interaction(cooling).kind == UseInteractionOutcome::Locked);
    REQUIRE(use("switchroom_load_exhaust").primary_applied);
    CHECK(use("cooling_bypass").chain_applied);
    runtime.debug_update_mission(bounds);
    CHECK(runtime.mission_status().title == "Включить охлаждение");
    CHECK_FALSE(runtime.usables()[cooling].locked);
    CHECK(runtime.debug_apply_usable_interaction(cooling).chain_applied);
    runtime.debug_update_mission(RelayCore::physics::make_player_aabb({7, 0.01F, 8}, 0.3F, 1.8F));
    CHECK(runtime.mission_status().title == "Вернуться к входному залу");
    CHECK(runtime.doors()[1].state == DoorState::Opening);
    runtime.debug_update_mission(RelayCore::physics::make_player_aabb({3.5F, 0.1F, 7}, 0.3F, 1.8F));
    CHECK(runtime.mission_status().title == "Открыть выход");
    const auto returned = runtime.completed_mission_steps();
    REQUIRE_FALSE(returned.empty());
    REQUIRE(returned.back().pipe_knock_origin.has_value());
    CHECK(*returned.back().pipe_knock_origin == glm::vec3(4.65F, 2.85F, 2.8F));
    CHECK(std::filesystem::exists(repo_root() / "assets/audio/environment/pipe_knocks.wav"));
    runtime.debug_update_mission(bounds);
    CHECK(runtime.completed_mission_steps().size() == returned.size());
    CHECK_FALSE(runtime.usables()[reader].locked);
    CHECK(RelayGame::find_active_audio_zone(session.audio_zones, bounds, -1, runtime.activated_target_ids()) == 0);
    const auto powered = runtime.capture_runtime_snapshot();
    REQUIRE(runtime.restore_runtime_snapshot(power_only).restored);
    CHECK(runtime.usables()[reader].locked);
    CHECK(runtime.usables()[cooling].locked);
    CHECK(runtime.usables()[filter].locked);
    CHECK(RelayGame::find_active_audio_zone(session.audio_zones, bounds, 0, runtime.activated_target_ids()) == 0);
    REQUIRE(runtime.restore_runtime_snapshot(unpowered).restored);
    CHECK(runtime.usables()[reader].locked);
    CHECK(RelayGame::find_active_audio_zone(session.audio_zones, bounds, 0, runtime.activated_target_ids()) == 2);
    REQUIRE(runtime.restore_runtime_snapshot(powered).restored);
    CHECK_FALSE(runtime.usables()[reader].locked);
    CHECK(RelayGame::find_active_audio_zone(session.audio_zones, bounds, -1, runtime.activated_target_ids()) == 0);
    const auto corridor_bounds = RelayCore::physics::make_player_aabb({8.0F, 0.05F, 8.0F}, 0.3F, 1.8F);
    CHECK(
        RelayGame::find_active_audio_zone(session.audio_zones, corridor_bounds, -1, runtime.activated_target_ids()) == 1
    );
    CHECK(runtime.debug_apply_usable_interaction(reader).kind == UseInteractionOutcome::ActivatedTarget);
    runtime.debug_update_mission(bounds);
    CHECK_FALSE(runtime.mission_status().completed);
    runtime.debug_update_mission(RelayCore::physics::make_player_aabb({0.0F, 0.1F, 9.0F}, 0.3F, 1.8F));
    CHECK(runtime.mission_status().completed);
}

TEST_CASE("power restoration can finish after returning through the original corridor")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::EngineConfig config;
    config.gameplay.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    const auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
    RelayGame::GameWorldRuntime runtime;
    runtime.load_level_session(config, session);
    for (const auto name : power_route_actions)
    {
        const auto index = find_usable_index(runtime, [name](const auto& usable) {
            return usable.name == name;
        });
        static_cast<void>(runtime.debug_apply_usable_interaction(index));
        runtime.debug_update_mission(RelayCore::physics::make_player_aabb({7, 0.01F, 8}, 0.3F, 1.8F));
    }
    CHECK(runtime.mission_status().current_step == 9);
    // Return to the intake from the original corridor, without visiting the shortcut zone.
    runtime.debug_update_mission(RelayCore::physics::make_player_aabb({4, 0.01F, 0}, 0.3F, 1.8F));
    CHECK(runtime.mission_status().current_step == 10);
    const auto reader = find_usable_index(runtime, [](const auto& usable) {
        return usable.name == "airlock_reader";
    });
    CHECK(runtime.debug_apply_usable_interaction(reader).kind == UseInteractionOutcome::ActivatedTarget);
    runtime.debug_update_mission(RelayCore::physics::make_player_aabb({2.1F, 0.01F, 3.5F}, 0.3F, 1.8F));
    CHECK(runtime.mission_status().current_step == 11);
    CHECK_FALSE(runtime.mission_status().completed);
    runtime.debug_update_mission(RelayCore::physics::make_player_aabb({0, 0.01F, 9}, 0.3F, 1.8F));
    CHECK(runtime.mission_status().completed);
}

TEST_CASE("power restoration repeated death and disk continue preserve progress at each power phase")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::EngineConfig config;
    config.gameplay.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    const auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
    for (const std::size_t phase : {std::size_t{0}, std::size_t{4}, power_route_actions.size()})
    {
        CAPTURE(phase);
        RelayGame::GameWorldRuntime runtime;
        runtime.load_level_session(config, session);
        for (std::size_t i = 0; i < phase; ++i)
        {
            const auto index = find_usable_index(runtime, [&](const auto& usable) {
                return usable.name == power_route_actions[i];
            });
            static_cast<void>(runtime.debug_apply_usable_interaction(index));
            runtime.debug_update_mission(RelayCore::physics::make_player_aabb({7, .01F, 8}, .3F, 1.8F));
        }
        if (phase > 0)
        {
            const glm::vec3 eye{1.75F, -1.98F, 31.25F};
            for (int shot = 0; shot < 4; ++shot)
            {
                runtime.debug_tick_combat(.3F);
                REQUIRE(
                    runtime.debug_apply_player_fire(eye, glm::normalize(runtime.turrets()[1].origin - eye)).hit_turret
                );
            }
            REQUIRE(runtime.turrets()[1].destroyed);
            runtime.debug_tick_combat(.3F);
            const auto rover = RelayGame::enemy_bounds(runtime.enemies()[0].state);
            const auto aim = (rover.mins + rover.maxs) * .5F;
            const auto origin = aim - glm::vec3{2, 0, 0};
            static_cast<void>(runtime.debug_apply_player_fire(origin, {1, 0, 0}));
            REQUIRE(runtime.enemies()[0].state.health < session.enemies[0].max_health);
        }
        const auto before = runtime.capture_saved_game(60, true);
        for (int death = 1; death <= 2; ++death)
        {
            runtime.debug_set_player_position({2.9F, -3.45F, 30.65F});
            const auto bounds = RelayCore::physics::make_player_aabb(runtime.debug_player_position(), .3F, 1.8F);
            REQUIRE(runtime.debug_apply_combat_threats(bounds, runtime.debug_player_eye_position(), 100).player_died);
            CHECK_FALSE(runtime.debug_advance_player_respawn(0));
            REQUIRE(runtime.debug_advance_player_respawn(2));
            CHECK(runtime.player_combat_state().alive);
            CHECK(runtime.player_combat_state().health == runtime.player_combat_state().max_health);
            CHECK(runtime.player_combat_state().deaths == death);
            CHECK(runtime.debug_player_position() == session.spawn_position);
            const auto after = runtime.capture_saved_game(60, true);
            CHECK(after.world.inventory_item_ids == before.world.inventory_item_ids);
            CHECK(after.world.activated_target_ids == before.world.activated_target_ids);
            CHECK(after.world.mission.current_step == before.world.mission.current_step);
            for (std::size_t i = 0; i < after.world.doors.size(); ++i)
            {
                if (before.world.doors[i].state == DoorState::Closed)
                    CHECK(after.world.doors[i].state == DoorState::Closed);
                else
                    CHECK(
                        (after.world.doors[i].state == DoorState::Opening
                         || after.world.doors[i].state == DoorState::Open)
                    );
                CHECK(after.world.doors[i].open_fraction >= before.world.doors[i].open_fraction);
            }
            for (std::size_t i = 0; i < after.world.turrets.size(); ++i)
            {
                CHECK(after.world.turrets[i].destroyed == before.world.turrets[i].destroyed);
                CHECK(after.world.turrets[i].health == before.world.turrets[i].health);
            }
            REQUIRE(after.world.usables.size() == before.world.usables.size());
            for (std::size_t i = 0; i < after.world.usables.size(); ++i)
            {
                CHECK(after.world.usables[i].consumed == before.world.usables[i].consumed);
                CHECK(after.world.usables[i].locked == before.world.usables[i].locked);
            }
            REQUIRE(after.enemies.size() == before.enemies.size());
            for (std::size_t i = 0; i < after.enemies.size(); ++i)
                CHECK(after.enemies[i].health == before.enemies[i].health);
            const auto path = temp.path() / "phase.toml";
            RelayGame::write_saved_game(path, after);
            RelayGame::GameWorldRuntime resumed;
            resumed.load_level_session(config, session);
            resumed.restore_saved_game(RelayGame::load_saved_game(path));
            CHECK(resumed.player_combat_state().alive);
            CHECK(resumed.player_combat_state().deaths == death);
            CHECK(resumed.debug_player_position() == session.spawn_position);
            CHECK(resumed.mission_status().current_step == runtime.mission_status().current_step);
            runtime = std::move(resumed);
        }
    }
}

TEST_CASE("power restoration return passage opens with cooling and remains walkable without jumping")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::EngineConfig config;
    config.gameplay.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    const auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
    RelayGame::GameWorldRuntime runtime;
    runtime.load_level_session(config, session);
    std::vector<RelayCore::physics::Aabb> blockers;
    for (const auto& solid : session.level.solids)
        blockers.push_back({solid.mins, solid.maxs});
    const auto static_count = blockers.size();
    blockers.push_back(RelayCore::gameplay::current_door_bounds(runtime.doors()[1]));
    auto position = glm::vec3{7, 0.01F, 8};
    for (int i = 0; i < 120; ++i)
        position = RelayCore::physics::move_and_collide(
                       RelayCore::test::WorldQueryFixture{blockers},
                       position,
                       {-2, 0, 0},
                       1.0F / 60,
                       {},
                       true
        )
                       .position;
    CHECK(position.x > 5.3F);
    for (const auto name : power_route_actions)
    {
        const auto index = find_usable_index(runtime, [name](const auto& usable) {
            return usable.name == name;
        });
        static_cast<void>(runtime.debug_apply_usable_interaction(index));
        runtime.debug_update_mission(RelayCore::physics::make_player_aabb({7, 0.01F, 8}, 0.3F, 1.8F));
    }
    auto doors = runtime.doors();
    CHECK(doors[1].state == DoorState::Opening);
    static_cast<void>(RelayCore::gameplay::update_doors(5, {}, doors));
    CHECK(doors[1].state == DoorState::Open);
    blockers.resize(static_count);
    for (const auto& door : doors)
        if (RelayCore::gameplay::is_door_blocking(door))
            blockers.push_back(RelayCore::gameplay::current_door_bounds(door));
    const std::array route{glm::vec3{7, 0.01F, 8}, glm::vec3{3.5F, 0.01F, 8}, glm::vec3{3.5F, 0.01F, 3.5F}};
    for (std::size_t i = 1; i < route.size(); ++i)
    {
        position = route[i - 1];
        const auto velocity = (route[i] - position) * 0.5F;
        for (int frame = 0; frame < 120; ++frame)
            position = RelayCore::physics::move_and_collide(
                           RelayCore::test::WorldQueryFixture{blockers},
                           position,
                           velocity,
                           1.0F / 60,
                           {},
                           true
            )
                           .position;
        CHECK(glm::distance(position, route[i]) < 0.03F);
    }
    runtime.debug_set_player_position({3.5F, 0.01F, 7});
    runtime.debug_update_mission(RelayCore::physics::make_player_aabb(runtime.debug_player_position(), 0.3F, 1.8F));
    const auto path = temp.path() / "progress.toml";
    RelayGame::write_saved_game(path, runtime.capture_saved_game(123, true));
    RelayGame::GameWorldRuntime resumed;
    resumed.load_level_session(config, session);
    const auto save = RelayGame::load_saved_game(path);
    resumed.restore_saved_game(save);
    CHECK(resumed.debug_player_position() == runtime.debug_player_position());
    CHECK(resumed.inventory_item_ids() == runtime.inventory_item_ids());
    CHECK(resumed.activated_target_ids() == runtime.activated_target_ids());
    CHECK(resumed.mission_status().title == "Открыть выход");
    REQUIRE(resumed.ending());
    CHECK(resumed.ending()->closing_door == 0);
    auto edited = session;
    edited.level.solids[0].maxs.z += 0.2F;
    RelayGame::GameWorldRuntime incompatible;
    incompatible.load_level_session(config, edited);
    CHECK_THROWS(incompatible.restore_saved_game(save));
    CHECK(incompatible.inventory_item_ids().empty());
}

TEST_CASE("power restoration bridge turret threatens the crossing only while powered")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::EngineConfig config;
    config.gameplay.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    const auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
    RelayGame::GameWorldRuntime runtime;
    runtime.load_level_session(config, session);
    const auto apply = [&](std::string_view name) {
        return runtime.debug_apply_usable_interaction(find_usable_index(runtime, [name](const auto& usable) {
            return usable.name == name;
        }));
    };
    const glm::vec3 feet{-6.6F, .01F, 31.3F};
    const glm::vec3 eye = feet + glm::vec3{0, 1.61F, 0};
    const auto bounds = RelayCore::physics::make_player_aabb(feet, .3F, 1.8F);
    static_cast<void>(runtime.debug_apply_combat_threats(bounds, eye, .1F));
    CHECK_FALSE(runtime.turrets().front().warming_up);
    for (const auto* name :
         {"spare_fuse", "maintenance_isolator", "bus_relay", "power_breaker", "switchroom_load_bridge"})
        REQUIRE(apply(name).primary_applied);
    static_cast<void>(runtime.debug_apply_combat_threats(bounds, eye, .1F));
    CHECK(runtime.turrets().front().warming_up);
    runtime.debug_tick_combat(1.F);
    static_cast<void>(runtime.debug_apply_combat_threats(bounds, eye, .1F));
    CHECK(runtime.turrets().front().fire_flash_remaining_seconds > 0);
    REQUIRE(apply("filter_load_bridge").primary_applied);
    runtime.debug_tick_combat(2.F);
    static_cast<void>(runtime.debug_apply_combat_threats(bounds, eye, .1F));
    CHECK(runtime.turrets().front().fire_flash_remaining_seconds == 0);
}

TEST_CASE("power restoration gallery and gated lower return are walkable without the bridge")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::EngineConfig config;
    config.gameplay.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    const auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
    RelayGame::GameWorldRuntime runtime;
    runtime.load_level_session(config, session);

    const auto walk = [&](const std::vector<RuntimeDoor>& doors, glm::vec3 start, glm::vec3 finish) {
        const RelayCore::test::WorldQueryFixture world{session.level, doors};
        const glm::vec3 velocity{(finish.x - start.x) * .5F, -4.F, (finish.z - start.z) * .5F};
        for (int tick = 0; tick < 120; ++tick)
            start = RelayCore::physics::move_and_collide(world, start, velocity, 1.F / 60, {}, true).position;
        return start;
    };
    const auto walk_route = [&](const std::vector<RuntimeDoor>& doors, std::span<const glm::vec3> route) {
        auto position = route.front();
        for (const auto& target : route.subspan(1))
        {
            CAPTURE(target.x);
            CAPTURE(target.y);
            CAPTURE(target.z);
            position = walk(doors, position, target);
            CAPTURE(position.x);
            CAPTURE(position.y);
            CAPTURE(position.z);
            REQUIRE(glm::distance(position, target) < .18F);
        }
    };
    const std::array approach{
        glm::vec3{8.43F, .01F, 21.2F},
        glm::vec3{8.43F, .01F, 39.0F},
        glm::vec3{-7.5F, .01F, 39.0F},
        glm::vec3{-7.5F, .01F, 35.4F},
        glm::vec3{.5F, -3.59F, 35.4F},
    };
    walk_route(runtime.doors(), approach);
    const std::array reserve_stair{glm::vec3{12.95F, .01F, 21.6F}, glm::vec3{12.95F, -3.59F, 30.25F}};
    walk_route(runtime.doors(), reserve_stair);

    auto deployed = runtime.doors();
    const auto bridge = std::ranges::find(deployed, "power_load_bridge", &RuntimeDoor::name);
    REQUIRE(bridge != deployed.end());
    bridge->state = DoorState::Open;
    bridge->open_fraction = 1.F;
    const std::array crossing{glm::vec3{7.5F, .01F, 31.3F}, glm::vec3{-7.5F, .01F, 31.3F}};
    walk_route(deployed, crossing);
    const glm::vec3 filter_side{4.5F, -3.59F, 32.55F};
    const glm::vec3 bypass_side{6.45F, -3.59F, 32.55F};
    CHECK(walk(runtime.doors(), filter_side, bypass_side).x < 5.1F);

    for (std::size_t i = 0; i < power_route_actions.size() - 1; ++i)
    {
        const auto index = find_usable_index(runtime, [&](const auto& usable) {
            return usable.name == power_route_actions[i];
        });
        REQUIRE(runtime.debug_apply_usable_interaction(index).primary_applied);
    }
    auto doors = runtime.doors();
    (void) RelayCore::gameplay::update_doors(5, {}, doors);
    const std::array lower_return{
        filter_side,
        bypass_side,
        glm::vec3{6.45F, .01F, 23.62F},
        glm::vec3{8.43F, .01F, 23.62F},
        glm::vec3{8.43F, .01F, 21.2F},
    };
    walk_route(doors, lower_return);
}

TEST_CASE("power restoration corridor edges keep the player grounded")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::GameplayConfig config{};
    config.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    const auto session = RelayGame::LevelSessionBuilder{config}.build();
    std::vector<RelayCore::physics::Aabb> blockers;
    for (const auto& solid : session.level.solids)
        blockers.push_back({solid.mins, solid.maxs});

    // The cable basement stair now crosses the former reserve corridor.
    for (const glm::vec3 support : {glm::vec3{13.F, -2.1F, 27.F}, glm::vec3{9.72F, 0.F, -.99F}})
    {
        RelayCore::physics::PlayerMotionState state{};
        state.position = {support.x, 0.01F, support.z};
        for (int frame = 0; frame < 120; ++frame)
            RelayCore::physics::update_grounded(
                state,
                {},
                0,
                1.0F / 60.0F,
                RelayCore::test::WorldQueryFixture{blockers},
                {}
            );
        CAPTURE(support.x);
        CAPTURE(support.z);
        CHECK(state.grounded);
        CHECK(std::abs(state.position.y - support.y) < .005F);
    }
}

TEST_CASE("power restoration shares two load cells and resumes occupied bridge retraction")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::EngineConfig config{};
    config.gameplay.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    const auto session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
    RelayGame::GameWorldRuntime runtime{};
    runtime.load_level_session(config, session);
    const auto usable = [&](std::string_view name) {
        return find_usable_index(runtime, [name](const auto& item) {
            return item.name == name;
        });
    };
    const auto apply = [&](std::string_view name) {
        return runtime.debug_apply_usable_interaction(usable(name));
    };
    const auto bridge = std::ranges::find(session.doors, "power_load_bridge", &RuntimeDoor::name);
    REQUIRE(bridge != session.doors.end());
    const auto bridge_index = static_cast<std::size_t>(bridge - session.doors.begin());
    auto lowered_bridge = *bridge;
    lowered_bridge.open_fraction = 1.F;
    const auto deck_bounds = RelayCore::gameplay::current_door_bounds(lowered_bridge);
    const RelayCore::physics::Aabb swept{deck_bounds.mins, bridge->closed_bounds.maxs};
    for (const auto& solid : session.level.solids)
        CHECK_FALSE(RelayCore::physics::overlaps(swept, {solid.mins, solid.maxs}, .001F));

    for (const auto& turret : runtime.turrets())
    {
        CAPTURE(turret.name);
        CHECK(std::ranges::any_of(session.level.solids, [&](const auto& solid) {
            return std::abs(solid.maxs.y - turret.bounds.mins.y) < .02F && solid.mins.x <= turret.bounds.mins.x
                   && solid.maxs.x >= turret.bounds.maxs.x && solid.mins.z <= turret.bounds.mins.z
                   && solid.maxs.z >= turret.bounds.maxs.z;
        }));
    }
    const auto bridge_turret = std::ranges::find(runtime.turrets(), "return_passage_turret", &RuntimeTurret::name);
    REQUIRE(bridge_turret != runtime.turrets().end());
    const auto turret_index = static_cast<std::size_t>(bridge_turret - runtime.turrets().begin());
    CHECK_FALSE(runtime.turrets()[turret_index].enabled);
    CHECK(apply("filter_load_pump").kind == UseInteractionOutcome::Locked);
    for (const auto* name : {"spare_fuse", "maintenance_isolator", "bus_relay", "power_breaker"})
        REQUIRE(apply(name).primary_applied);

    CHECK(apply("cooling_bypass").kind == UseInteractionOutcome::Locked);
    CHECK(apply("filter_load_bridge").kind == UseInteractionOutcome::Locked);
    REQUIRE(apply("switchroom_load_exhaust").primary_applied);
    REQUIRE(apply("switchroom_load_bridge").primary_applied);
    CHECK(runtime.turrets()[turret_index].enabled);
    CHECK(runtime.usables()[usable("filter_load_bridge")].latched_on);
    const auto full = runtime.activated_target_ids();
    CHECK(apply("filter_load_pump").kind == UseInteractionOutcome::Locked);
    CHECK(runtime.activated_target_ids() == full);

    const auto step_bridge = [&](float dt, glm::vec3 position) {
        const auto bounds = RelayCore::physics::make_player_aabb(position, .3F, 1.8F);
        auto doors = runtime.doors();
        (void) RelayCore::gameplay::update_doors(dt, bounds, doors);
        auto snapshot = runtime.capture_runtime_snapshot();
        snapshot.doors[bridge_index].state = doors[bridge_index].state;
        snapshot.doors[bridge_index].open_fraction = doors[bridge_index].open_fraction;
        REQUIRE(runtime.restore_runtime_snapshot(snapshot).restored);
    };
    const glm::vec3 landing{7.5F, .01F, 31.3F};
    const glm::vec3 deck{0, deck_bounds.maxs.y + .01F, 31.3F};
    step_bridge(2.F, landing);
    CHECK(runtime.doors()[bridge_index].state == DoorState::Open);
    CHECK(RelayCore::gameplay::is_door_blocking(runtime.doors()[bridge_index]));
    REQUIRE(apply("filter_load_bridge").primary_applied);
    CHECK_FALSE(runtime.turrets()[turret_index].enabled);
    CHECK(apply("filter_load_bridge").kind == UseInteractionOutcome::Locked);
    step_bridge(2.F, deck);
    CHECK(runtime.doors()[bridge_index].state == DoorState::Closing);
    CHECK(runtime.doors()[bridge_index].open_fraction == 1.F);
    CHECK(apply("filter_load_pump").kind == UseInteractionOutcome::Locked);

    runtime.debug_set_player_position(deck);
    const auto path = temp.path() / "bridge-progress.toml";
    RelayGame::write_saved_game(path, runtime.capture_saved_game(10, false));
    runtime.load_level_session(config, session);
    runtime.restore_saved_game(RelayGame::load_saved_game(path));
    CHECK(runtime.debug_player_position() == deck);
    CHECK_FALSE(runtime.turrets()[turret_index].enabled);
    CHECK(runtime.usables()[usable("switchroom_load_exhaust")].latched_on);
    step_bridge(2.F, runtime.debug_player_position());
    CHECK(runtime.doors()[bridge_index].state == DoorState::Closing);
    CHECK(runtime.doors()[bridge_index].open_fraction == 1.F);
    step_bridge(.5F, landing);
    CHECK(runtime.doors()[bridge_index].state == DoorState::Closing);
    CHECK(runtime.doors()[bridge_index].open_fraction < 1.F);
    CHECK(apply("filter_load_pump").kind == UseInteractionOutcome::Locked);
    step_bridge(2.F, landing);
    CHECK(runtime.doors()[bridge_index].state == DoorState::Closed);
    REQUIRE(apply("filter_load_pump").primary_applied);
    CHECK(runtime.usables()[usable("filter_load_pump")].latched_on);
}

TEST_CASE("power restoration filtration threatens the player past the spill")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::GameplayConfig config{};
    config.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    const auto session = RelayGame::LevelSessionBuilder{config}.build();
    REQUIRE(session.combat.hazards.size() == 1);
    REQUIRE(session.combat.turrets.size() == 2);
    auto turrets = session.combat.turrets;
    PlayerCombatState player{};
    const auto spill = RelayCore::physics::make_player_aabb({2.9F, -3.45F, 30.65F}, 0.3F, 1.8F);
    const auto hazard = RelayCore::gameplay::update_combat_threats(
        RelayCore::test::WorldQueryFixture{session.level, session.doors},
        spill,
        {2.9F, -1.84F, 30.65F},
        player,
        turrets,
        session.combat.hazards,
        0.5F
    );
    CHECK(hazard.hazard_contacts == 1);
    CHECK(hazard.damage_taken > 0);
    CHECK(hazard.turret_shots == 0);

    const auto approach = RelayCore::physics::make_player_aabb({1.75F, -3.59F, 31.25F}, 0.3F, 1.8F);
    const auto sighted = RelayCore::gameplay::update_combat_threats(
        RelayCore::test::WorldQueryFixture{session.level, session.doors},
        approach,
        {1.75F, -1.98F, 31.25F},
        player,
        turrets,
        {},
        0.1F
    );
    CHECK(sighted.turret_shots == 0);
    CHECK(turrets[1].warming_up);

    const auto retreat = RelayCore::physics::make_player_aabb({8.4F, .01F, 22}, .3F, 1.8F);
    RelayCore::gameplay::tick_combat_state(1, player, turrets);
    const auto safe = RelayCore::gameplay::update_combat_threats(
        RelayCore::test::WorldQueryFixture{session.level, session.doors},
        retreat,
        {8.4F, 1.62F, 22},
        player,
        turrets,
        {},
        .1F
    );
    CHECK(safe.turret_shots == 0);
    CHECK_FALSE(turrets[1].warming_up);
    for (int i = 0; i < 4; ++i)
    {
        RelayCore::gameplay::tick_combat_state(.3F, player, turrets);
        const glm::vec3 eye{1.75F, -1.98F, 31.25F};
        const auto hit = RelayCore::gameplay::apply_player_fire(
            RelayCore::test::WorldQueryFixture{session.level, session.doors},
            eye,
            glm::normalize(turrets[1].origin - eye),
            player,
            turrets
        );
        CHECK(hit.hit_turret);
    }
    CHECK(turrets[1].destroyed);
    CHECK(
        RelayCore::gameplay::update_combat_threats(
            RelayCore::test::WorldQueryFixture{session.level, session.doors},
            approach,
            {1.75F, -1.98F, 31.25F},
            player,
            turrets,
            {},
            1
        )
            .turret_shots
        == 0
    );
}

TEST_CASE("power restoration reserve room stays sealed until the isolator opens it")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::GameplayConfig config{};
    config.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    const auto session = RelayGame::LevelSessionBuilder{config}.build();
    std::vector<RelayCore::physics::Aabb> blockers;
    for (const auto& solid : session.level.solids)
        blockers.push_back({solid.mins, solid.maxs});
    auto doors = session.doors;
    const auto walk_to_relay = [&] {
        auto position = glm::vec3{15.5F, -3.59F, 34.0F};
        for (int frame = 0; frame < 180; ++frame)
            position = RelayCore::physics::move_and_collide(
                           RelayCore::test::WorldQueryFixture{blockers},
                           position,
                           {3, 0, 0},
                           1.0F / 60,
                           {},
                           true
            )
                           .position;
        return position;
    };
    for (const auto& door : doors)
        blockers.push_back(RelayCore::gameplay::current_door_bounds(door));
    CHECK(walk_to_relay().x < 16.8F);

    std::vector<std::string> inventory, activated, signaled;
    auto usables = session.usables;
    const auto use = [&](std::string_view name) {
        const auto it = std::ranges::find(usables, name, &RuntimeUsable::name);
        REQUIRE(it != usables.end());
        return RelayGame::apply_usable_interaction(*it, doors, usables, inventory, activated, signaled);
    };
    CHECK(use("spare_fuse").kind == UseInteractionOutcome::PickedUpItem);
    CHECK(use("maintenance_isolator").kind == UseInteractionOutcome::ActivatedTarget);
    static_cast<void>(RelayCore::gameplay::update_doors(5, {}, doors));
    blockers.resize(session.level.solids.size());
    for (const auto& door : doors)
        if (RelayCore::gameplay::is_door_blocking(door))
            blockers.push_back(RelayCore::gameplay::current_door_bounds(door));
    CHECK(walk_to_relay().x > 23.0F);
}

TEST_CASE("power restoration final threshold needs no jump at walking speed")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::core::GameplayConfig config;
    config.level_path = (repo_root() / "assets/levels/power_restoration.toml").string();
    auto session = RelayGame::LevelSessionBuilder{config}.build();
    auto& door = session.doors.front();
    door.state = RelayCore::gameplay::DoorState::Open;
    door.open_fraction = 1;
    std::vector<RelayCore::physics::Aabb> blockers;
    for (const auto& solid : session.level.solids)
        blockers.push_back({solid.mins, solid.maxs});
    if (RelayCore::gameplay::is_door_blocking(door))
        blockers.push_back(RelayCore::gameplay::current_door_bounds(door));
    for (float x : {-0.7F, 0.0F, 0.7F})
    {
        glm::vec3 position{x, 0.001F, 3.5F};
        for (int tick = 0; tick < 180; ++tick)
            position = RelayCore::physics::move_and_collide(
                           RelayCore::test::WorldQueryFixture{blockers},
                           position,
                           {0, -0.1F, 3.5F},
                           1.0F / 120,
                           {},
                           true
            )
                           .position;
        CAPTURE(x);
        CHECK(position.z > 8.5F);
        CHECK(position.y < 0.03F);
    }
}

TEST_CASE("power pump pipes filter equipment and laboratory camera block queries without filling service aisles")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::GameplayConfig config{};
    const RelayGame::LevelSessionBuilder builder{config};
    const auto pump = builder.build(repo_root() / "assets/levels/power_restoration.toml");
    REQUIRE(pump.physics_fixture);
    const RelayCore::physics::WorldQuery pump_query{*pump.physics_fixture};
    const auto pipe = pump_query.raycast({5.8F, 2.19F, 7.7F}, {-1, 0, 0}, 0.7F);
    REQUIRE(pipe);
    CHECK(pipe->object.kind == RelayCore::physics::WorldObjectKind::CollisionMesh);
    CHECK(pipe->surface == RelayCore::SurfaceMaterial::Metal);
    CHECK(pump_query.move_axis({5.8F, 0.6F, 7.7F}, {}, 0, -0.7F).hit);
    CHECK_FALSE(pump_query.raycast({5.8F, 1.5F, 7.7F}, {-1, 0, 0}, 0.4F));
    for (const auto& ray : std::array{
             std::pair{glm::vec3{3.9F, -1.74F, 26.6F}, glm::vec3{0, 0, 1}},
             std::pair{glm::vec3{-3.8F, -1.38F, 30.08F}, glm::vec3{-1, 0, 0}}
         })
    {
        const auto filter_pipe = pump_query.raycast(ray.first, ray.second, 1.5F);
        REQUIRE(filter_pipe);
        CHECK(filter_pipe->object.kind == RelayCore::physics::WorldObjectKind::Solid);
        CHECK(filter_pipe->surface == RelayCore::SurfaceMaterial::Metal);
    }
    CHECK(pump_query.move_axis({3.9F, -3.58F, 28.8F}, {}, 2, 0.7F).hit);
    CHECK(pump_query.move_axis({-3.8F, -3.58F, 31.68F}, {}, 0, -1).hit);
    CHECK_FALSE(pump_query.move_axis({4.5F, -3.59F, 32.55F}, {}, 0, 1.95F).hit);

    auto paint_level = pump.level;
    const auto paint = std::find_if(paint_level.entities.begin(), paint_level.entities.end(), [](const auto& entity) {
        const auto model = entity.properties.find("model");
        return model != entity.properties.end() && model->second == "models/blood_pentagram.rcmodel";
    });
    REQUIRE(paint != paint_level.entities.end());
    const auto props = RelayGame::build_static_props(paint_level);
    const auto painted_prop = std::find_if(props.begin(), props.end(), [](const auto& prop) {
        return prop.model.filename() == "blood_pentagram.rcmodel";
    });
    REQUIRE(painted_prop != props.end());
    CHECK_FALSE(painted_prop->casts_shadow);
    paint->properties["casts_shadow"] = "invalid";
    CHECK_THROWS_WITH(
        static_cast<void>(RelayGame::build_static_props(paint_level)),
        doctest::Contains("casts_shadow requires true or false")
    );

    const auto lab = builder.build(repo_root() / "assets/levels/occult_lab_b17.toml");
    REQUIRE(lab.physics_fixture);
    const RelayCore::physics::WorldQuery camera_query{*lab.physics_fixture};
    for (const float height : {1.2F, 1.65F})
    {
        const auto camera = camera_query.raycast({-0.82F, height, -2.9F}, {0, 0, -1}, 1);
        REQUIRE(camera);
        CHECK(camera->object.kind == RelayCore::physics::WorldObjectKind::CollisionMesh);
        CHECK(camera->surface == RelayCore::SurfaceMaterial::Metal);
    }
    CHECK_FALSE(camera_query.raycast({-0.45F, 1.2F, -2.9F}, {0, 0, -1}, 1));
    CHECK(camera_query.move_axis({-0.82F, 0.02F, -2.3F}, {}, 2, -1.8F).hit);
    CHECK_FALSE(camera_query.move_axis({0.4F, 0.02F, -2.3F}, {}, 2, -1.8F).hit);
}

TEST_CASE("all shipped maps build clean runtime content")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path root = repo_root();
    const std::filesystem::path asset_root = root / "assets";
    const std::filesystem::path levels_dir = asset_root / "levels";

    for (const ShippedMapExpectation& expectation : kShippedMaps)
    {
        INFO(expectation.file_name);

        const std::filesystem::path level_path = levels_dir / expectation.file_name;
        REQUIRE(std::filesystem::exists(level_path));

        const RelayCore::BlockoutLevel level = RelayCore::load_blockout_level(level_path);
        CHECK(level.solids.size() >= expectation.min_solids);
        CHECK(level.entities.size() >= expectation.min_entities);
        CHECK(
            std::count_if(
                level.entities.begin(),
                level.entities.end(),
                [](const RelayCore::EntitySpawnData& entity) {
                    return entity.classname == "player_spawn";
                }
            )
            == 1
        );
        CHECK(
            std::count_if(
                level.entities.begin(),
                level.entities.end(),
                [](const RelayCore::EntitySpawnData& entity) {
                    return entity.classname == "render_light";
                }
            )
            > 0
        );

        std::vector<RuntimeDoor> doors;
        std::vector<RuntimeTrigger> triggers;
        std::vector<RuntimeUsable> usables;
        RelayCore::gameplay::build_runtime_interactions(level, doors, triggers, usables);
        const auto combat = RelayCore::gameplay::build_runtime_combat(level);

        CHECK(doors.size() == expectation.door_count);
        CHECK(triggers.size() == expectation.trigger_count);
        CHECK(
            std::count_if(
                usables.begin(),
                usables.end(),
                [](const RuntimeUsable& usable) {
                    return usable.action_kind == UsableActionKind::PickupItem;
                }
            )
            == expectation.pickup_count
        );
        CHECK(combat.turrets.size() == expectation.turret_count);

        const auto audio_zones = RelayGame::build_audio_zones(level, asset_root);
        CHECK(audio_zones.size() == expectation.audio_zone_count);
        for (const RelayGame::RuntimeAudioZone& zone : audio_zones)
        {
            CHECK(std::filesystem::exists(zone.loop_path));
        }

        const MissionDefinition definition = MissionBuilder{level}.build();
        CHECK(definition.steps.size() == expectation.mission_step_count);

        RelayCore::core::GameplayConfig config{};
        config.level_path = level_path.string();
        const RelayGame::LevelSession session = RelayGame::LevelSessionBuilder{config}.build();
        CHECK(session.doors.size() == expectation.door_count);
        CHECK(session.triggers.size() == expectation.trigger_count);
        CHECK(session.authoring_warnings.empty());
        CHECK_FALSE(session.runtime_registry.empty());
        CHECK(session.combat.turrets.size() == expectation.turret_count);
        CHECK(session.mission_definition.steps.size() == expectation.mission_step_count);
        CHECK(session.audio_zones.size() == expectation.audio_zone_count);
        for (const RelayGame::RuntimeAudioZone& zone : session.audio_zones)
        {
            CHECK(std::filesystem::exists(zone.loop_path));
        }
    }

    RelayCore::log::shutdown();
}

TEST_CASE("stress_room_02 preserves the second acceptance flow")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path level_path = repo_root() / "assets" / "levels" / "stress_room_02.toml";
    const RelayCore::BlockoutLevel level = RelayCore::load_blockout_level(level_path);

    std::vector<RuntimeDoor> doors;
    std::vector<RuntimeTrigger> triggers;
    std::vector<RuntimeUsable> usables;
    RelayCore::gameplay::build_runtime_interactions(level, doors, triggers, usables);

    const MissionDefinition definition = MissionBuilder{level}.build();
    REQUIRE(definition.steps.size() == 6);
    CHECK(definition.steps[0].target == "south_bulkhead");
    CHECK(definition.steps[2].target == "turbine_badge");
    CHECK(definition.steps[3].target == "spine_checkpoint_event");
    CHECK(definition.steps[4].target == "north_bulkhead");
    CHECK(definition.steps[5].target == "turbine_sync_console");

    auto south_panel = std::find_if(usables.begin(), usables.end(), [](const RuntimeUsable& usable) {
        return usable.label == "Spine access";
    });
    auto pickup = std::find_if(usables.begin(), usables.end(), [](const RuntimeUsable& usable) {
        return usable.action_kind == UsableActionKind::PickupItem && usable.item_id == "turbine_badge";
    });
    auto reader = std::find_if(usables.begin(), usables.end(), [](const RuntimeUsable& usable) {
        return usable.label == "Authorize turbine access";
    });
    auto terminal = std::find_if(usables.begin(), usables.end(), [](const RuntimeUsable& usable) {
        return usable.action_kind == UsableActionKind::ActivateTarget && usable.target == "turbine_sync_console";
    });
    auto south_door = std::find_if(doors.begin(), doors.end(), [](const RuntimeDoor& door) {
        return door.name == "south_bulkhead";
    });
    auto north_door = std::find_if(doors.begin(), doors.end(), [](const RuntimeDoor& door) {
        return door.name == "north_bulkhead";
    });
    auto checkpoint_trigger = std::find_if(triggers.begin(), triggers.end(), [](const RuntimeTrigger& trigger) {
        return trigger.target == "spine_checkpoint_event";
    });

    REQUIRE(south_panel != usables.end());
    REQUIRE(pickup != usables.end());
    REQUIRE(reader != usables.end());
    REQUIRE(terminal != usables.end());
    REQUIRE(south_door != doors.end());
    REQUIRE(north_door != doors.end());
    REQUIRE(checkpoint_trigger != triggers.end());

    std::vector<std::string> inventory_items;
    std::vector<std::string> activated_targets;
    std::vector<std::string> signaled_targets;
    MissionRuntime mission_runtime{};
    mission_runtime.reset(definition);

    const RelayCore::physics::Aabb spawn_bounds =
        AcceptanceHarness::make_actor_bounds({0.0F, 1.0F, -36.0F}, {0.3F, 0.9F, 0.3F});
    CHECK(mission_runtime.status().title == "Open the south bulkhead");

    CHECK(
        RelayGame::apply_usable_interaction(
            *south_panel,
            doors,
            usables,
            inventory_items,
            activated_targets,
            signaled_targets
        )
            .kind
        == UseInteractionOutcome::ActivatedTarget
    );
    CHECK(south_door->state == DoorState::Opening);

    mission_runtime.update(spawn_bounds, doors, inventory_items, activated_targets, signaled_targets);
    CHECK(mission_runtime.status().title == "Reach the cargo junction");

    const glm::vec3 zone_center = AcceptanceHarness::bounds_center(definition.steps[1].bounds);
    mission_runtime.update(
        AcceptanceHarness::make_actor_bounds(zone_center, {0.3F, 0.9F, 0.3F}),
        doors,
        inventory_items,
        activated_targets,
        signaled_targets
    );
    CHECK(mission_runtime.status().title == "Pick up the turbine badge");

    CHECK(
        RelayGame::apply_usable_interaction(
            *pickup,
            doors,
            usables,
            inventory_items,
            activated_targets,
            signaled_targets
        )
            .kind
        == UseInteractionOutcome::PickedUpItem
    );
    CHECK(pickup->consumed);
    mission_runtime.update(spawn_bounds, doors, inventory_items, activated_targets, signaled_targets);
    CHECK(mission_runtime.status().title == "Cross the north checkpoint");

    InteractionEvent last_event{};
    const RelayCore::physics::Aabb checkpoint_bounds =
        AcceptanceHarness::make_actor_bounds({0.0F, 1.0F, 74.0F}, {0.3F, 0.9F, 0.3F});
    CHECK(
        RelayCore::gameplay::update_trigger_overlaps(
            checkpoint_bounds,
            triggers,
            doors,
            usables,
            activated_targets,
            signaled_targets,
            last_event
        )
        == 1
    );
    CHECK(checkpoint_trigger->fired);
    CHECK(last_event.target == "spine_checkpoint_event");
    CHECK(
        RelayCore::gameplay::update_trigger_overlaps(
            checkpoint_bounds,
            triggers,
            doors,
            usables,
            activated_targets,
            signaled_targets,
            last_event
        )
        == 0
    );

    mission_runtime.update(checkpoint_bounds, doors, inventory_items, activated_targets, signaled_targets);
    CHECK(mission_runtime.status().title == "Authorize turbine hall access");

    CHECK(
        RelayGame::apply_usable_interaction(
            *reader,
            doors,
            usables,
            inventory_items,
            activated_targets,
            signaled_targets
        )
            .kind
        == UseInteractionOutcome::ActivatedTarget
    );
    CHECK(reader->consumed);
    CHECK(north_door->state == DoorState::Opening);

    mission_runtime.update(checkpoint_bounds, doors, inventory_items, activated_targets, signaled_targets);
    CHECK(mission_runtime.status().title == "Stabilize the turbine relay");

    CHECK(
        RelayGame::apply_usable_interaction(
            *terminal,
            doors,
            usables,
            inventory_items,
            activated_targets,
            signaled_targets
        )
            .kind
        == UseInteractionOutcome::ActivatedTarget
    );
    mission_runtime.update(checkpoint_bounds, doors, inventory_items, activated_targets, signaled_targets);

    const auto status = mission_runtime.status();
    CHECK(status.completed);
    CHECK(status.current_step == definition.steps.size());
    CHECK(status.title == "Turbine hall stabilized");

    RelayCore::log::shutdown();
}

TEST_CASE("test_room preserves the combat acceptance slice")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path level_path = repo_root() / "assets" / "levels" / "test_room.toml";
    auto scenario = AcceptanceHarness::TestRoomScenario::build(level_path);

    REQUIRE(scenario.find_outer_panel() != nullptr);
    REQUIRE(scenario.find_pickup() != nullptr);
    REQUIRE(scenario.find_reader() != nullptr);
    REQUIRE(scenario.find_terminal() != nullptr);
    REQUIRE(scenario.find_outer_door() != nullptr);
    REQUIRE(scenario.find_inner_door() != nullptr);
    REQUIRE(scenario.turrets.size() == 1);
    CHECK(scenario.find_terminal()->locked);

    CHECK(scenario.mission_runtime.status().title == "Открыть внешний шлюз");
    CHECK(scenario.open_outer_bulkhead() == UseInteractionOutcome::ActivatedTarget);
    CHECK(scenario.find_outer_door()->state == DoorState::Opening);

    scenario.update_mission_at_spawn();
    CHECK(scenario.mission_runtime.status().title == "Войти в шлюзовую камеру");

    scenario.update_mission_at_airlock();
    CHECK(scenario.mission_runtime.status().title == "Забрать ключ-карту лаборатории");

    CHECK(scenario.pick_up_lab_keycard() == UseInteractionOutcome::PickedUpItem);
    CHECK(scenario.find_pickup()->consumed);
    CHECK(scenario.mission_runtime.status().title == "Разблокировать внутренний шлюз");

    CHECK(scenario.authorize_inner_bulkhead() == UseInteractionOutcome::ActivatedTarget);
    CHECK(scenario.find_reader()->consumed);
    CHECK(scenario.find_inner_door()->state == DoorState::Opening);
    CHECK(scenario.mission_runtime.status().title == "Стабилизировать ядро ретранслятора");

    CHECK(scenario.activate_terminal() == UseInteractionOutcome::Locked);
    CHECK(scenario.find_terminal()->locked);

    const AcceptanceHarness::TurretKillSequence shots = scenario.destroy_turret();
    CHECK(shots.first_shot.fired);
    CHECK(shots.first_shot.hit_turret);
    CHECK_FALSE(shots.first_shot.killed_turret);
    CHECK(shots.lethal_shot.fired);
    CHECK(shots.lethal_shot.hit_turret);
    CHECK(shots.lethal_shot.killed_turret);
    CHECK(scenario.turrets[0].destroyed);
    CHECK_FALSE(scenario.find_terminal()->locked);
    CHECK(
        std::find(scenario.signaled_targets.begin(), scenario.signaled_targets.end(), "lab_console_lock")
        != scenario.signaled_targets.end()
    );

    CHECK(scenario.activate_terminal() == UseInteractionOutcome::ActivatedTarget);
    scenario.update_mission_at_spawn();

    const auto post_console_status = scenario.mission_runtime.status();
    CHECK_FALSE(post_console_status.completed);
    CHECK(post_console_status.current_step == 6);
    CHECK(post_console_status.title == "Выйти к реакторной галерее");

    scenario.update_mission_at_gallery();

    const auto status = scenario.mission_runtime.status();
    CHECK(status.completed);
    CHECK(status.current_step == scenario.session.mission_definition.steps.size());
    CHECK(status.title == "Проход к реакторной галерее открыт");

    RelayCore::log::shutdown();
}

TEST_CASE("test_room level session preserves the typed acceptance contract")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path level_path = repo_root() / "assets" / "levels" / "test_room.toml";
    RelayCore::core::GameplayConfig config{};
    config.level_path = level_path.string();

    const RelayGame::LevelSession session = RelayGame::LevelSessionBuilder{config}.build();

    CHECK(session.level_path == level_path);
    CHECK(session.spawn_view_angles.has_value());
    CHECK(session.doors.size() == 2);
    CHECK(session.triggers.size() == 1);
    CHECK(session.usables.size() >= 4);
    CHECK(session.combat.turrets.size() == 1);
    CHECK_FALSE(session.combat.hazards.empty());
    CHECK(session.mission_definition.steps.size() == 6);
    CHECK(session.mission_definition.steps[0].target == "intake/outer_bulkhead");
    CHECK(session.mission_definition.steps[4].target == "lab_relay_console");
    CHECK(session.audio_zones.size() == 4);
    CHECK(session.authoring_warnings.empty());
    CHECK_FALSE(session.runtime_registry.empty());

    const auto console = std::find_if(session.usables.begin(), session.usables.end(), [](const RuntimeUsable& usable) {
        return usable.name == "lab_console_lock";
    });
    REQUIRE(console != session.usables.end());
    CHECK(console->locked);

    for (const RelayGame::RuntimeAudioZone& zone : session.audio_zones)
    {
        CHECK(std::filesystem::exists(zone.loop_path));
    }

    RelayCore::log::shutdown();
}

TEST_CASE("test_room snapshot restore preserves mid-slice runtime progress")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path level_path = repo_root() / "assets" / "levels" / "test_room.toml";
    auto scenario = AcceptanceHarness::TestRoomScenario::build(level_path);

    REQUIRE(scenario.find_outer_panel() != nullptr);
    REQUIRE(scenario.find_pickup() != nullptr);
    REQUIRE(scenario.find_reader() != nullptr);
    REQUIRE(scenario.find_terminal() != nullptr);
    REQUIRE(scenario.find_outer_door() != nullptr);
    REQUIRE(scenario.find_inner_door() != nullptr);
    REQUIRE(scenario.turrets.size() == 1);

    scenario.progress_to_turret_unlock_state();
    CHECK(scenario.mission_runtime.status().title == "Стабилизировать ядро ретранслятора");
    CHECK(scenario.turrets[0].destroyed);
    CHECK_FALSE(scenario.find_terminal()->locked);

    const auto snapshot = scenario.capture_snapshot(77);
    scenario.corrupt_runtime_state_after_snapshot();

    const auto restore = scenario.restore_snapshot(snapshot);

    CHECK(restore.restored);
    CHECK(restore.restored_doors == 2);
    CHECK(restore.restored_usables >= 3);
    CHECK(restore.restored_turrets == 1);
    REQUIRE(scenario.find_outer_door() != nullptr);
    REQUIRE(scenario.find_inner_door() != nullptr);
    REQUIRE(scenario.find_pickup() != nullptr);
    REQUIRE(scenario.find_reader() != nullptr);
    REQUIRE(scenario.find_terminal() != nullptr);
    CHECK(scenario.find_outer_door()->state == DoorState::Opening);
    CHECK(scenario.find_inner_door()->state == DoorState::Opening);
    CHECK(scenario.find_pickup()->consumed);
    CHECK(scenario.find_reader()->consumed);
    CHECK_FALSE(scenario.find_terminal()->locked);
    REQUIRE(scenario.inventory_items.size() == 1);
    CHECK(scenario.inventory_items[0] == "lab_keycard");
    CHECK(
        std::find(scenario.signaled_targets.begin(), scenario.signaled_targets.end(), "lab_console_lock")
        != scenario.signaled_targets.end()
    );
    CHECK(scenario.turrets[0].destroyed);
    CHECK(scenario.player_combat.alive);
    CHECK(scenario.player_combat.kills == 1);
    CHECK(scenario.player_combat.shots_fired == 4);
    CHECK(scenario.mission_runtime.status().title == "Стабилизировать ядро ретранслятора");
    CHECK(scenario.mission_runtime.status().current_step == 5);

    RelayCore::log::shutdown();
}

TEST_CASE("test_room snapshot restore preserves the completed acceptance slice")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path level_path = repo_root() / "assets" / "levels" / "test_room.toml";
    auto scenario = AcceptanceHarness::TestRoomScenario::build(level_path);

    scenario.complete_acceptance_slice();
    const auto completed_status = scenario.mission_runtime.status();
    REQUIRE(completed_status.completed);
    REQUIRE(completed_status.current_step == scenario.session.mission_definition.steps.size());

    const auto snapshot = scenario.capture_snapshot(128);
    scenario.corrupt_runtime_state_after_snapshot();
    scenario.mission_runtime.reset(scenario.session.mission_definition);
    scenario.player_combat.kills = 0;
    scenario.player_combat.shots_fired = 0;

    const auto restore = scenario.restore_snapshot(snapshot);

    CHECK(restore.restored);
    CHECK(scenario.mission_runtime.status().completed);
    CHECK(scenario.mission_runtime.status().current_step == scenario.session.mission_definition.steps.size());
    CHECK(scenario.mission_runtime.status().title == "Проход к реакторной галерее открыт");
    CHECK_FALSE(scenario.find_terminal()->locked);
    CHECK(scenario.turrets[0].destroyed);
    CHECK(scenario.player_combat.alive);
    CHECK(scenario.player_combat.kills == 1);
    CHECK(scenario.player_combat.shots_fired == 4);
    REQUIRE(scenario.inventory_items.size() == 1);
    CHECK(scenario.inventory_items[0] == "lab_keycard");

    RelayCore::log::shutdown();
}

TEST_CASE("test_room game world runtime preserves the golden path progression")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path level_path = repo_root() / "assets" / "levels" / "test_room.toml";
    RelayCore::core::EngineConfig config{};
    config.gameplay.level_path = level_path.string();

    const RelayGame::LevelSession session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
    RelayGame::GameWorldRuntime runtime{};
    runtime.load_level_session(config, session);

    const std::size_t outer_door_index = find_door_index(runtime, [](const RuntimeDoor& door) {
        return door.name == "intake/outer_bulkhead";
    });
    const std::size_t inner_door_index = find_door_index(runtime, [](const RuntimeDoor& door) {
        return door.name == "inner_bulkhead";
    });
    const std::size_t terminal_index = find_usable_index(runtime, [](const RuntimeUsable& usable) {
        return usable.name == "lab_console_lock";
    });

    const RelayCore::physics::Aabb spawn_bounds =
        AcceptanceHarness::make_actor_bounds({0.0F, 1.0F, -1.4F}, {0.3F, 0.9F, 0.3F});
    const RelayCore::physics::Aabb gallery_bounds = AcceptanceHarness::make_actor_bounds(
        AcceptanceHarness::bounds_center(session.mission_definition.steps.back().bounds),
        {0.3F, 0.9F, 0.3F}
    );

    CHECK(runtime.mission_status().title == "Открыть внешний шлюз");
    progress_test_room_runtime_to_turret_unlock(runtime, session);

    CHECK(runtime.doors()[outer_door_index].state == DoorState::Opening);
    CHECK(runtime.doors()[inner_door_index].state == DoorState::Opening);
    CHECK(runtime.mission_status().title == "Стабилизировать ядро ретранслятора");
    CHECK(runtime.turrets()[0].destroyed);
    CHECK_FALSE(runtime.usables()[terminal_index].locked);
    CHECK(runtime.player_combat_state().shots_fired == 4);
    CHECK(runtime.player_combat_state().kills == 1);
    CHECK(
        std::find(runtime.inventory_item_ids().begin(), runtime.inventory_item_ids().end(), "lab_keycard")
        != runtime.inventory_item_ids().end()
    );
    CHECK(
        std::find(runtime.signaled_target_ids().begin(), runtime.signaled_target_ids().end(), "lab_console_lock")
        != runtime.signaled_target_ids().end()
    );

    CHECK(runtime.debug_apply_usable_interaction(terminal_index).kind == UseInteractionOutcome::ActivatedTarget);
    runtime.debug_update_mission(spawn_bounds);

    const auto post_console_status = runtime.mission_status();
    CHECK_FALSE(post_console_status.completed);
    CHECK(post_console_status.current_step == 6);
    CHECK(post_console_status.title == "Выйти к реакторной галерее");

    runtime.debug_update_mission(gallery_bounds);

    const auto status = runtime.mission_status();
    CHECK(status.completed);
    CHECK(status.current_step == session.mission_definition.steps.size());
    CHECK(status.title == "Проход к реакторной галерее открыт");

    RelayCore::log::shutdown();
}

TEST_CASE("test_room game world runtime snapshot restore preserves mid-slice progression")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path level_path = repo_root() / "assets" / "levels" / "test_room.toml";
    RelayCore::core::EngineConfig config{};
    config.gameplay.level_path = level_path.string();

    const RelayGame::LevelSession session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
    RelayGame::GameWorldRuntime runtime{};
    runtime.load_level_session(config, session);
    progress_test_room_runtime_to_turret_unlock(runtime, session);

    const auto snapshot = runtime.capture_runtime_snapshot();

    RelayGame::GameWorldRuntime restored_runtime{};
    restored_runtime.load_level_session(config, RelayGame::LevelSessionBuilder{config.gameplay}.build());
    const auto restore = restored_runtime.restore_runtime_snapshot(snapshot);

    const std::size_t outer_door_index = find_door_index(restored_runtime, [](const RuntimeDoor& door) {
        return door.name == "intake/outer_bulkhead";
    });
    const std::size_t inner_door_index = find_door_index(restored_runtime, [](const RuntimeDoor& door) {
        return door.name == "inner_bulkhead";
    });
    const std::size_t pickup_index = find_usable_index(restored_runtime, [](const RuntimeUsable& usable) {
        return usable.action_kind == UsableActionKind::PickupItem && usable.item_id == "lab_keycard";
    });
    const std::size_t reader_index = find_usable_index(restored_runtime, [](const RuntimeUsable& usable) {
        return usable.label == "Подтвердить допуск";
    });
    const std::size_t terminal_index = find_usable_index(restored_runtime, [](const RuntimeUsable& usable) {
        return usable.name == "lab_console_lock";
    });

    CHECK(restore.restored);
    CHECK(restore.restored_doors == 2);
    CHECK(restore.restored_usables >= 3);
    CHECK(restore.restored_turrets == 1);
    CHECK(restored_runtime.doors()[outer_door_index].state == DoorState::Opening);
    CHECK(restored_runtime.doors()[inner_door_index].state == DoorState::Opening);
    CHECK(restored_runtime.usables()[pickup_index].consumed);
    CHECK(restored_runtime.usables()[reader_index].consumed);
    CHECK_FALSE(restored_runtime.usables()[terminal_index].locked);
    CHECK(restored_runtime.turrets()[0].destroyed);
    CHECK(restored_runtime.player_combat_state().alive);
    CHECK(restored_runtime.player_combat_state().kills == 1);
    CHECK(restored_runtime.player_combat_state().shots_fired == 4);
    CHECK(restored_runtime.mission_status().title == "Стабилизировать ядро ретранслятора");
    CHECK(restored_runtime.mission_status().current_step == 5);
    CHECK(
        std::find(
            restored_runtime.inventory_item_ids().begin(),
            restored_runtime.inventory_item_ids().end(),
            "lab_keycard"
        )
        != restored_runtime.inventory_item_ids().end()
    );
    CHECK(
        std::find(
            restored_runtime.signaled_target_ids().begin(),
            restored_runtime.signaled_target_ids().end(),
            "lab_console_lock"
        )
        != restored_runtime.signaled_target_ids().end()
    );

    RelayCore::log::shutdown();
}

TEST_CASE("test_room game world runtime respawn preserves mid-slice progression")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path level_path = repo_root() / "assets" / "levels" / "test_room.toml";
    RelayCore::core::EngineConfig config{};
    config.gameplay.level_path = level_path.string();

    const RelayGame::LevelSession session = RelayGame::LevelSessionBuilder{config.gameplay}.build();
    RelayGame::GameWorldRuntime runtime{};
    runtime.load_level_session(config, session);
    progress_test_room_runtime_to_turret_unlock(runtime, session);

    const std::size_t terminal_index = find_usable_index(runtime, [](const RuntimeUsable& usable) {
        return usable.name == "lab_console_lock";
    });
    const RuntimeHazardVolume& hazard = find_farthest_hazard(session);
    const glm::vec3 hazard_center = AcceptanceHarness::bounds_center(hazard.bounds);
    const glm::vec3 hazard_position{hazard_center.x, session.spawn_position.y, hazard_center.z};
    const RelayCore::physics::Aabb hazard_bounds =
        AcceptanceHarness::make_actor_bounds(hazard_position, {0.3F, 0.9F, 0.3F});

    runtime.debug_set_player_position(hazard_position);
    const glm::vec3 position_before_death = runtime.debug_player_position();
    CHECK(position_before_death.x == doctest::Approx(hazard_position.x));
    CHECK(position_before_death.y == doctest::Approx(hazard_position.y));
    CHECK(position_before_death.z == doctest::Approx(hazard_position.z));

    const auto threat = runtime.debug_apply_combat_threats(hazard_bounds, runtime.debug_player_eye_position(), 6.0F);
    CHECK(threat.player_died);
    CHECK(threat.damage_taken >= runtime.player_combat_state().max_health);
    CHECK(threat.hazard_contacts >= 1);
    CHECK_FALSE(runtime.player_combat_state().alive);
    CHECK(runtime.player_combat_state().deaths == 1);
    CHECK(runtime.player_combat_state().last_damage_source == hazard.label);
    CHECK(runtime.mission_status().title == "Стабилизировать ядро ретранслятора");
    CHECK(runtime.mission_status().current_step == 5);
    CHECK(runtime.turrets()[0].destroyed);
    CHECK_FALSE(runtime.usables()[terminal_index].locked);
    CHECK(
        std::find(runtime.inventory_item_ids().begin(), runtime.inventory_item_ids().end(), "lab_keycard")
        != runtime.inventory_item_ids().end()
    );
    CHECK(
        std::find(runtime.signaled_target_ids().begin(), runtime.signaled_target_ids().end(), "lab_console_lock")
        != runtime.signaled_target_ids().end()
    );

    CHECK_FALSE(runtime.debug_advance_player_respawn(0.60F));
    CHECK_FALSE(runtime.player_combat_state().alive);
    CHECK(runtime.player_combat_state().respawn_remaining_seconds == doctest::Approx(0.60F));

    CHECK(runtime.debug_advance_player_respawn(0.60F));
    CHECK(runtime.player_combat_state().alive);
    CHECK(runtime.player_combat_state().health == doctest::Approx(runtime.player_combat_state().max_health));
    CHECK(runtime.player_combat_state().deaths == 1);
    CHECK(runtime.player_combat_state().last_damage_source.empty());

    const glm::vec3 respawn_position = runtime.debug_player_position();
    CHECK(respawn_position.x == doctest::Approx(session.spawn_position.x));
    CHECK(respawn_position.y == doctest::Approx(session.spawn_position.y));
    CHECK(respawn_position.z == doctest::Approx(session.spawn_position.z));
    CHECK(runtime.mission_status().title == "Стабилизировать ядро ретранслятора");
    CHECK(runtime.mission_status().current_step == 5);
    CHECK(runtime.turrets()[0].destroyed);
    CHECK_FALSE(runtime.usables()[terminal_index].locked);
    CHECK(
        std::find(runtime.inventory_item_ids().begin(), runtime.inventory_item_ids().end(), "lab_keycard")
        != runtime.inventory_item_ids().end()
    );

    RelayCore::log::shutdown();
}

TEST_CASE("shipped combat balance preserves weapon roles and enemy survival thresholds")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    for (const auto* map :
         {"power_restoration.toml",
          "foundation_intake.toml",
          "foundation_pump.toml",
          "bench_relay.toml",
          "pressure_transfer.toml",
          "cooling_loop.toml",
          "test_room.toml",
          "containment_loop.toml",
          "development_sandbox.toml"})
    {
        INFO(map);
        const auto level = RelayCore::load_blockout_level(repo_root() / "assets" / "levels" / map);
        const auto enemies = RelayGame::build_enemies(level);
        const auto combat = RelayCore::gameplay::build_runtime_combat(level);
        // Isolate authored targets from map occlusion to measure actual weapon rays, not an HP formula.
        const auto kill_time = [](auto mobile, auto turrets, const RelayGame::PlayerWeapon weapon) {
            PlayerCombatState player;
            float elapsed = 0;
            for (int shots = 0; shots < 20; ++shots)
            {
                const auto attack =
                    RelayGame::fire_player_weapon({}, {0, .45F, 0}, {0, 0, 1}, player, turrets, mobile, weapon);
                REQUIRE(attack.combat.fired);
                if (player.kills == 1)
                    return elapsed;
                const float cooldown = player.weapon_cooldown_remaining_seconds;
                RelayCore::gameplay::tick_combat_state(cooldown, player, turrets);
                elapsed += cooldown;
            }
            FAIL("authored target survived twenty centered shots");
            return elapsed;
        };
        for (auto enemy : enemies)
        {
            CAPTURE(enemy.state.entity_index);
            const int pistol_hits = enemy.ranged_attack ? 6 : 5;
            for (const float distance : {2.F, 12.F})
            {
                CAPTURE(distance);
                enemy.state.position = {0, 0, distance};
                const std::vector mobile{enemy};
                const float pistol = kill_time(mobile, std::vector<RuntimeTurret>{}, RelayGame::PlayerWeapon::Precise);
                const float shotgun = kill_time(mobile, std::vector<RuntimeTurret>{}, RelayGame::PlayerWeapon::Shotgun);
                CHECK(pistol == doctest::Approx((pistol_hits - 1) * .24F));
                if (distance == 2)
                {
                    CHECK(shotgun == doctest::Approx(.85F));
                    CHECK(shotgun < pistol);
                } else
                    CHECK(pistol < shotgun);
            }
        }
        for (auto turret : combat.turrets)
        {
            CAPTURE(turret.name);
            const bool introductory = turret.max_health == 75;
            const auto half_size = (turret.bounds.maxs - turret.bounds.mins) * .5F;
            turret.origin = {0, .45F, 2};
            turret.bounds = {turret.origin - half_size, turret.origin + half_size};
            CHECK(
                kill_time(std::vector<RelayGame::RuntimeEnemy>{}, std::vector{turret}, RelayGame::PlayerWeapon::Precise)
                == doctest::Approx((introductory ? 2 : 3) * .24F)
            );
            CHECK(
                kill_time(std::vector<RelayGame::RuntimeEnemy>{}, std::vector{turret}, RelayGame::PlayerWeapon::Shotgun)
                == doctest::Approx(0)
            );
        }
    }
}
