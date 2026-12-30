#include "relaycore/core/log.h"
#include "relaycore/core/profiling.h"
#include "relaycore/gameplay/interaction_runtime.h"
#include "relaycore/world/blockout_level.h"
#include "relaycore/world/blockout_loader.h"
#include "relaygame/mission_runtime.h"
#include "relaygame/usable_interaction.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <filesystem>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

namespace
{
    using RelayCore::gameplay::DoorState;
    using RelayCore::gameplay::RuntimeDoor;
    using RelayCore::gameplay::RuntimeTrigger;
    using RelayCore::gameplay::RuntimeUsable;
    using RelayCore::gameplay::UsableActionKind;
    using RelayCore::physics::Aabb;
    using RelayGame::MissionBuilder;
    using RelayGame::MissionDefinition;
    using RelayGame::MissionRuntime;
    using RelayGame::MissionStep;
    using RelayGame::MissionStepKind;

    [[nodiscard]] auto make_mission_bounds(const glm::vec3& center, const glm::vec3& half_extents) -> Aabb
    {
        return {center - half_extents, center + half_extents};
    }

    [[nodiscard]] auto bounds_center(const Aabb& bounds) -> glm::vec3
    {
        return (bounds.mins + bounds.maxs) * 0.5F;
    }
} // namespace

TEST_CASE("mission builder parses shipped-style step entities")
{
    RelayCore::BlockoutLevel level{};
    level.entities.push_back(RelayCore::EntitySpawnData{
        .classname = "mission_settings",
        .properties =
            {
                {"completion_title", "Observation lab secured"},
                {"completion_detail", "Route complete."},
            },
    });
    level.entities.push_back(RelayCore::EntitySpawnData{
        .classname = "mission_step",
        .properties =
            {
                {"kind", "door_open"},
                {"target", "outer_bulkhead"},
                {"title", "Cycle outer bulkhead"},
                {"detail", "Use the intake wall panel."},
            },
    });
    level.entities.push_back(RelayCore::EntitySpawnData{
        .classname = "mission_step",
        .origin = {0.0F, 0.1F, 6.5F},
        .properties =
            {
                {"kind", "zone"},
                {"size", "2.6 2.4 2.8"},
                {"title", "Enter the airlock"},
            },
    });
    level.entities.push_back(RelayCore::EntitySpawnData{
        .classname = "mission_step",
        .properties =
            {
                {"kind", "pickup_item"},
                {"target", "lab_keycard"},
                {"title", "Secure the keycard"},
            },
    });
    level.entities.push_back(RelayCore::EntitySpawnData{
        .classname = "mission_step",
        .properties =
            {
                {"kind", "signal"},
                {"target", "reader_lock"},
                {"title", "Ping the reader interlock"},
            },
    });
    level.entities.push_back(RelayCore::EntitySpawnData{
        .classname = "mission_step",
        .properties =
            {
                {"kind", "activate_target"},
                {"target", "lab_relay_console"},
                {"title", "Stabilize the relay core"},
            },
    });

    const MissionDefinition definition = MissionBuilder{level}.build();

    REQUIRE(definition.steps.size() == 5);
    CHECK(definition.completion_title == "Observation lab secured");
    CHECK(definition.completion_detail == "Route complete.");
    CHECK(definition.steps[0].kind == MissionStepKind::DoorOpened);
    CHECK(definition.steps[0].target == "outer_bulkhead");
    CHECK(definition.steps[1].kind == MissionStepKind::EnterZone);
    CHECK(definition.steps[1].bounds.mins.x == doctest::Approx(-1.3F));
    CHECK(definition.steps[1].bounds.maxs.y == doctest::Approx(2.5F));
    CHECK(definition.steps[1].bounds.maxs.z == doctest::Approx(7.9F));
    CHECK(definition.steps[2].kind == MissionStepKind::AcquireItem);
    CHECK(definition.steps[2].target == "lab_keycard");
    CHECK(definition.steps[3].kind == MissionStepKind::SignalTarget);
    CHECK(definition.steps[3].target == "reader_lock");
    CHECK(definition.steps[4].kind == MissionStepKind::ActivateTarget);
    CHECK(definition.steps[4].target == "lab_relay_console");
}

TEST_CASE("retry progress previews durable actions without changing the mission or crediting zones")
{
    const auto zone = make_mission_bounds({0, 1, 0}, {1, 1, 1});
    MissionRuntime runtime;
    runtime.reset(MissionDefinition{
        .steps = {
            {.kind = MissionStepKind::ActivateTarget, .target = "cooling_access"},
            {.kind = MissionStepKind::EnterZone, .bounds = zone},
            {.kind = MissionStepKind::AcquireItem, .target = "service_key"},
        },
    });
    const std::vector<std::string> activated{"cooling_access"};
    const std::vector<std::string> inventory{"service_key"};
    CHECK(runtime.retry_progress({}, inventory, {}, {}) == 0);
    CHECK(runtime.retry_progress({}, inventory, activated, {}) == 1);
    CHECK(runtime.snapshot().current_step == 0);
    CHECK_FALSE(runtime.completed());
    runtime.update(zone, {}, inventory, activated, {});
    CHECK(runtime.completed());
    CHECK(runtime.retry_progress({}, inventory, activated, {}) == 3);
}

TEST_CASE("mission runtime advances through door and zone objectives")
{
    MissionDefinition definition{};
    definition.completion_title = "Observation lab secured";
    definition.completion_detail = "Route complete.";
    definition.steps = {
        MissionStep{
            .kind = MissionStepKind::DoorOpened,
            .title = "Cycle outer bulkhead",
            .detail = "Use the intake panel.",
            .target = "outer_bulkhead",
        },
        MissionStep{
            .kind = MissionStepKind::EnterZone,
            .title = "Enter the airlock",
            .detail = "Move into the chamber.",
            .bounds = make_mission_bounds({0.0F, 1.2F, 6.5F}, {1.3F, 1.2F, 1.4F}),
        },
    };

    MissionRuntime runtime{};
    runtime.reset(definition);

    std::vector<RuntimeDoor> doors{
        RuntimeDoor{.name = "outer_bulkhead", .open_fraction = 0.0F, .state = DoorState::Closed},
    };
    std::vector<std::string> inventory_items;
    std::vector<std::string> signaled_targets;

    auto status = runtime.status();
    CHECK(status.active);
    CHECK_FALSE(status.completed);
    CHECK(status.current_step == 1);
    CHECK(status.total_steps == 2);
    CHECK(status.title == "Cycle outer bulkhead");
    CHECK(runtime.completed_steps().empty());

    std::vector<std::string> activated_targets;

    runtime.update(
        make_mission_bounds({0.0F, 1.0F, 0.0F}, {0.3F, 0.9F, 0.3F}),
        doors,
        inventory_items,
        activated_targets,
        signaled_targets
    );
    CHECK(runtime.status().current_step == 1);

    doors[0].state = DoorState::Opening;
    doors[0].open_fraction = 0.15F;
    runtime.update(
        make_mission_bounds({0.0F, 1.0F, 0.0F}, {0.3F, 0.9F, 0.3F}),
        doors,
        inventory_items,
        activated_targets,
        signaled_targets
    );

    status = runtime.status();
    CHECK_FALSE(status.completed);
    CHECK(status.current_step == 2);
    CHECK(status.title == "Enter the airlock");
    REQUIRE(runtime.completed_steps().size() == 1);
    CHECK(runtime.completed_steps().front().title == definition.steps[0].title);

    runtime.update(
        make_mission_bounds({0.0F, 1.2F, 6.5F}, {0.3F, 0.9F, 0.3F}),
        doors,
        inventory_items,
        activated_targets,
        signaled_targets
    );

    status = runtime.status();
    REQUIRE(runtime.completed_steps().size() == 2);
    CHECK(runtime.completed_steps()[0].title == definition.steps[0].title);
    CHECK(runtime.completed_steps()[1].title == definition.steps[1].title);
    CHECK(status.completed);
    CHECK(status.current_step == 2);
    CHECK(status.title == "Observation lab secured");
    CHECK(status.detail == "Route complete.");
}

TEST_CASE("mission runtime advances when required item is collected")
{
    MissionDefinition definition{};
    definition.steps = {
        MissionStep{
            .kind = MissionStepKind::AcquireItem,
            .title = "Secure the keycard",
            .detail = "Grab the access card from the airlock rack.",
            .target = "lab_keycard",
        },
    };

    MissionRuntime runtime{};
    runtime.reset(definition);

    std::vector<RuntimeDoor> doors;
    std::vector<std::string> inventory_items;
    std::vector<std::string> activated_targets;
    std::vector<std::string> signaled_targets;
    const Aabb player_bounds = make_mission_bounds({0.0F, 1.0F, 0.0F}, {0.3F, 0.9F, 0.3F});

    runtime.update(player_bounds, doors, inventory_items, activated_targets, signaled_targets);
    CHECK_FALSE(runtime.completed());

    inventory_items.push_back("lab_keycard");
    runtime.update(player_bounds, doors, inventory_items, activated_targets, signaled_targets);

    const auto status = runtime.status();
    CHECK(status.completed);
    CHECK(status.current_step == 1);
}

TEST_CASE("mission runtime advances when required target is activated")
{
    MissionDefinition definition{};
    definition.steps = {
        MissionStep{
            .kind = MissionStepKind::ActivateTarget,
            .title = "Stabilize the relay core",
            .detail = "Use the lab console.",
            .target = "lab_relay_console",
        },
    };

    MissionRuntime runtime{};
    runtime.reset(definition);

    std::vector<RuntimeDoor> doors;
    std::vector<std::string> inventory_items;
    std::vector<std::string> activated_targets;
    std::vector<std::string> signaled_targets;
    const Aabb player_bounds = make_mission_bounds({0.0F, 1.0F, 0.0F}, {0.3F, 0.9F, 0.3F});

    runtime.update(player_bounds, doors, inventory_items, activated_targets, signaled_targets);
    CHECK_FALSE(runtime.completed());

    activated_targets.push_back("lab_relay_console");
    runtime.update(player_bounds, doors, inventory_items, activated_targets, signaled_targets);

    const auto status = runtime.status();
    CHECK(status.completed);
    CHECK(status.current_step == 1);
}

TEST_CASE("mission runtime advances when required target is signaled")
{
    MissionDefinition definition{};
    definition.steps = {
        MissionStep{
            .kind = MissionStepKind::SignalTarget,
            .title = "Unlock the reader interlock",
            .detail = "Send a signal to the reader lock.",
            .target = "reader_lock",
        },
    };

    MissionRuntime runtime{};
    runtime.reset(definition);

    std::vector<RuntimeDoor> doors;
    std::vector<std::string> inventory_items;
    std::vector<std::string> activated_targets;
    std::vector<std::string> signaled_targets;
    const Aabb player_bounds = make_mission_bounds({0.0F, 1.0F, 0.0F}, {0.3F, 0.9F, 0.3F});

    runtime.update(player_bounds, doors, inventory_items, activated_targets, signaled_targets);
    CHECK_FALSE(runtime.completed());

    signaled_targets.push_back("reader_lock");
    runtime.update(player_bounds, doors, inventory_items, activated_targets, signaled_targets);

    const auto status = runtime.status();
    CHECK(status.completed);
    CHECK(status.current_step == 1);
}

TEST_CASE("shipped test_room preserves the authored bulkhead to terminal mission flow")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path repo_root = std::filesystem::path(__FILE__).parent_path().parent_path();
    const RelayCore::BlockoutLevel level =
        RelayCore::load_blockout_level(repo_root / "assets" / "levels" / "test_room.toml");

    std::vector<RuntimeDoor> doors;
    std::vector<RuntimeTrigger> triggers;
    std::vector<RuntimeUsable> usables;
    RelayCore::gameplay::build_runtime_interactions(level, doors, triggers, usables);

    const MissionDefinition definition = MissionBuilder{level}.build();
    REQUIRE(definition.steps.size() == 6);
    CHECK(definition.steps[0].target == "intake/outer_bulkhead");
    CHECK(definition.steps[1].kind == MissionStepKind::EnterZone);
    CHECK(definition.steps[2].target == "lab_keycard");
    CHECK(definition.steps[3].target == "inner_bulkhead");
    CHECK(definition.steps[4].target == "lab_relay_console");
    CHECK(definition.steps[5].kind == MissionStepKind::EnterZone);

    const auto outer_door = std::find_if(doors.begin(), doors.end(), [](const RuntimeDoor& door) {
        return door.name == "intake/outer_bulkhead";
    });
    REQUIRE(outer_door != doors.end());
    CHECK(outer_door->move_speed == doctest::Approx(1.75F));

    const auto inner_door = std::find_if(doors.begin(), doors.end(), [](const RuntimeDoor& door) {
        return door.name == "inner_bulkhead";
    });
    REQUIRE(inner_door != doors.end());
    CHECK(inner_door->move_speed == doctest::Approx(1.90F));

    const auto keycard_pickup = std::find_if(usables.begin(), usables.end(), [](const RuntimeUsable& usable) {
        return usable.action_kind == UsableActionKind::PickupItem && usable.item_id == "lab_keycard";
    });
    REQUIRE(keycard_pickup != usables.end());
    CHECK(keycard_pickup->label == "Взять: Ключ-карта лаборатории");

    const auto inner_reader = std::find_if(usables.begin(), usables.end(), [](const RuntimeUsable& usable) {
        return usable.label == "Подтвердить допуск";
    });
    REQUIRE(inner_reader != usables.end());
    CHECK(inner_reader->single_use);
    CHECK(inner_reader->required_item == "lab_keycard");
    CHECK(inner_reader->denied_message == "Нужна ключ-карта лаборатории");

    const auto terminal = std::find_if(usables.begin(), usables.end(), [](const RuntimeUsable& usable) {
        return usable.action_kind == UsableActionKind::ActivateTarget && usable.target == "lab_relay_console";
    });
    REQUIRE(terminal != usables.end());
    CHECK(terminal->success_message == "Ядро ретранслятора стабилизировано");

    MissionRuntime runtime{};
    runtime.reset(definition);

    std::vector<std::string> inventory_items;
    std::vector<std::string> activated_targets;
    std::vector<std::string> signaled_targets;
    const Aabb player_bounds = make_mission_bounds({0.0F, 1.0F, 0.0F}, {0.3F, 0.9F, 0.3F});

    CHECK(runtime.status().title == "Открыть внешний шлюз");

    outer_door->state = DoorState::Opening;
    outer_door->open_fraction = 0.2F;
    runtime.update(player_bounds, doors, inventory_items, activated_targets, signaled_targets);
    CHECK(runtime.status().title == "Войти в шлюзовую камеру");

    const glm::vec3 zone_center = bounds_center(definition.steps[1].bounds);
    runtime.update(
        make_mission_bounds(zone_center, {0.3F, 0.9F, 0.3F}),
        doors,
        inventory_items,
        activated_targets,
        signaled_targets
    );
    CHECK(runtime.status().title == "Забрать ключ-карту лаборатории");

    inventory_items.push_back("lab_keycard");
    runtime.update(player_bounds, doors, inventory_items, activated_targets, signaled_targets);
    CHECK(runtime.status().title == "Разблокировать внутренний шлюз");

    inner_door->state = DoorState::Opening;
    inner_door->open_fraction = 0.2F;
    runtime.update(player_bounds, doors, inventory_items, activated_targets, signaled_targets);
    CHECK(runtime.status().title == "Стабилизировать ядро ретранслятора");

    activated_targets.push_back("lab_relay_console");
    runtime.update(player_bounds, doors, inventory_items, activated_targets, signaled_targets);

    const auto post_console_status = runtime.status();
    CHECK_FALSE(post_console_status.completed);
    CHECK(post_console_status.current_step == 6);
    CHECK(post_console_status.title == "Выйти к реакторной галерее");

    const glm::vec3 gallery_center = bounds_center(definition.steps[5].bounds);
    runtime.update(
        make_mission_bounds(gallery_center, {0.3F, 0.9F, 0.3F}),
        doors,
        inventory_items,
        activated_targets,
        signaled_targets
    );

    const auto status = runtime.status();
    CHECK(status.completed);
    CHECK(status.title == "Проход к реакторной галерее открыт");
    CHECK(status.detail == "Ядро ретранслятора стабилизировано. Лабораторный сектор зачищен.");

    RelayCore::log::shutdown();
}

TEST_CASE("named retry points announce the crossing once; mission completion takes precedence")
{
    using RelayGame::MissionMilestone;
    const auto target = [](const char* id, const char* retry = "") {
        return MissionStep{.kind = MissionStepKind::ActivateTarget, .target = id, .retry_entry = retry};
    };
    MissionDefinition definition{.steps = {target("start"), target("isolate", "corridor"), target("finish")}};
    MissionRuntime mission;
    mission.reset(definition);
    std::vector<std::string> active{};
    const auto advance = [&] { return mission.update({}, {}, {}, active, {}); };
    CHECK(advance() == MissionMilestone::None);
    active.emplace_back("start");
    CHECK(advance() == MissionMilestone::None);
    active.emplace_back("isolate");
    CHECK(advance() == MissionMilestone::RetryPoint);
    CHECK(advance() == MissionMilestone::None);
    auto saved = mission.snapshot();
    mission.reset(definition);
    std::string error;
    REQUIRE(mission.restore(saved, error));
    CHECK(advance() == MissionMilestone::None);
    active.emplace_back("finish");
    CHECK(advance() == MissionMilestone::Completed);
    CHECK(advance() == MissionMilestone::None);
    mission.reset(definition);
    CHECK(advance() == MissionMilestone::Completed);
    mission.reset({});
    CHECK(advance() == MissionMilestone::None);
}

TEST_CASE("campaign guidance follows current pump constraints without advancing mission")
{
    const MissionStep step{.kind = MissionStepKind::ActivateTarget, .target = "pump_running"};
    const RelayGame::MissionStatus status{.active = true, .current_step = 1, .total_steps = 3};
    std::vector<std::string> active;
    const std::vector<std::string> inventory{"service_key"};
    const auto guidance = [&] {
        return RelayGame::guide_campaign_objective(status, step, "levels/foundation_pump.toml", {}, inventory, active);
    };
    CHECK(guidance().title == "Откройте подачу воды насоса I");
    CHECK_FALSE(RelayGame::pump_instruction("pump_i_started", active)->allowed);
    active.emplace_back("pump_i_inlet");
    CHECK(guidance().title == "Выпустите воздух из насоса I");
    active.insert(active.end(), {"pump_i_primed", "pump_i_vent"});
    CHECK(guidance().title == "Закройте воздушник насоса I");
    active.pop_back();
    CHECK(guidance().title == "Нажмите пуск насоса I");
    CHECK(RelayGame::pump_instruction("pump_i_started", active)->allowed);
    active.emplace_back("pump_i_started");
    CHECK(guidance().title == "Выпустите воздух из насоса II");
    active.insert(active.end(), {"pump_ii_primed", "pump_ii_started"});
    CHECK(guidance().title == "Вставьте ключ в пульт P-02");
    CHECK(guidance().current_step == 1);
    CHECK(guidance().total_steps == 3);
    CHECK_FALSE(guidance().completed);
}
