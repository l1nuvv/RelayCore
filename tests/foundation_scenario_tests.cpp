#include "relaycore/core/paths.h"
#include "relaygame/game_world_runtime.h"
#include "relaygame/usable_interaction.h"
#include "relaygame/world_audio_zones.h"
#include "relaygame/world_environment.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

TEST_CASE("two sectors route carries the key starts the pumps and preserves continue and retry")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const RelayGame::LevelSessionBuilder builder{config.gameplay};
    const auto workshop_map = RelayCore::core::asset_path("levels/foundation_intake.toml").lexically_normal();
    auto session = builder.build_at_entry(workshop_map, "campaign_arrival");
    REQUIRE(
        std::ranges::count(
            session.usables,
            RelayCore::gameplay::UsableVisualKind::Pickup,
            &RelayCore::gameplay::RuntimeUsable::visual_kind
        )
        == 2
    );
    REQUIRE(session.usables.size() == 9);
    RelayGame::MissionRuntime mission;
    mission.reset(session.mission_definition);
    auto position = session.spawn_position;
    RelayCore::gameplay::PlayerCombatState player;
    std::vector<std::string> inventory, activated, signaled;
    std::vector<RelayCore::physics::WorldCollider> doors, actors, scratch;
    std::uint64_t ticks = 0;
    const auto world = [&] {
        RelayCore::gameplay::collect_blocking_doors(session.doors, doors);
        return RelayCore::physics::WorldQuery{session.world_colliders, doors};
    };
    const auto tick = [&] {
        constexpr float dt = 1.0F / 120;
        ++ticks;
        const auto bounds = RelayCore::physics::make_player_aabb(position, .3F, 1.8F);
        const auto eye = position + glm::vec3{0, 1.65F, 0};
        RelayCore::gameplay::tick_combat_state(dt, player, session.combat.turrets);
        static_cast<void>(RelayCore::gameplay::update_doors(dt, bounds, session.doors));
        static_cast<void>(RelayCore::gameplay::update_combat_threats(
            world(),
            bounds,
            eye,
            player,
            session.combat.turrets,
            session.combat.hazards,
            dt
        ));
        static_cast<void>(RelayGame::update_enemies(world(), bounds, eye, player, session.enemies, dt, scratch));
        glm::vec3 target{};
        float nearest = player.weapon_range;
        for (const auto& enemy : session.enemies)
            if (enemy.state.mode != RelayGame::EnemyMode::Dead)
            {
                const auto center = enemy.state.position + glm::vec3{0, .45F, 0};
                if (glm::distance(eye, center) < nearest)
                {
                    nearest = glm::distance(eye, center);
                    target = center;
                }
            }
        for (const auto& turret : session.combat.turrets)
            if (!turret.destroyed && glm::distance(eye, turret.origin) < nearest)
            {
                nearest = glm::distance(eye, turret.origin);
                target = turret.origin;
            }
        if (nearest < player.weapon_range && !world().raycast(eye, glm::normalize(target - eye), nearest))
            static_cast<void>(RelayGame::fire_player_weapon(
                world(),
                eye,
                glm::normalize(target - eye),
                player,
                session.combat.turrets,
                session.enemies,
                RelayGame::PlayerWeapon::Precise
            ));
        mission.update(bounds, session.doors, inventory, activated, signaled);
    };
    const auto walk = [&](glm::vec3 destination) {
        for (int i = 0; i < 3000 && glm::distance(position, destination) > .06F; ++i)
        {
            actors.clear();
            for (const auto& enemy : session.enemies)
                if (enemy.state.mode != RelayGame::EnemyMode::Dead)
                    actors.push_back(
                        {.bounds = RelayGame::enemy_bounds(enemy.state),
                         .object = {RelayCore::physics::WorldObjectKind::Enemy}}
                    );
            auto delta = destination - position;
            delta.y = 0;
            position = RelayCore::physics::move_and_collide(
                           world().with_actors(actors),
                           position,
                           glm::normalize(delta) * 3.0F + glm::vec3{0, -1, 0},
                           1.0F / 120,
                           {},
                           true
            )
                           .position;
            tick();
            REQUIRE(player.alive);
        }
        CAPTURE(position.x);
        CAPTURE(position.y);
        CAPTURE(position.z);
        CAPTURE(destination.x);
        CAPTURE(destination.y);
        CAPTURE(destination.z);
        REQUIRE(glm::distance(position, destination) < .07F);
        REQUIRE(RelayCore::physics::probe_ground(world(), position, {}));
    };
    const auto use = [&](std::string_view name) {
        const auto found = std::ranges::find(session.usables, name, &RelayCore::gameplay::RuntimeUsable::name);
        REQUIRE(found != session.usables.end());
        const auto eye = position + glm::vec3{0, 1.65F, 0};
        const auto focus = RelayCore::gameplay::find_focused_usable(
            eye,
            glm::normalize(found->origin - eye),
            session.usables,
            2.25F,
            .75F,
            world()
        );
        REQUIRE(focus.usable_index == found - session.usables.begin());
        const auto result =
            RelayGame::apply_usable_interaction(*found, session.doors, session.usables, inventory, activated, signaled);
        tick();
        return result.kind;
    };
    const auto shadowgraph = std::ranges::find_if(session.environment, [](const auto& effect) {
        return effect.projection_fixture == RelayGame::ProjectionFixture::Shadowgraph;
    });
    REQUIRE(shadowgraph != session.environment.end());
    using namespace RelayGame::Shadowgraph;
    CHECK(fit(shadowgraph->shadowgraph, initial_pose) < acceptance);
    CHECK(fit(shadowgraph->shadowgraph, reference_pose) > .999F);
    CHECK(area(profile(shadowgraph->shadowgraph, reference_pose).aperture) > 0.F);
    const auto door = [&](std::string_view name) -> const auto& {
        const auto found = std::ranges::find(session.doors, name, &RelayCore::gameplay::RuntimeDoor::name);
        REQUIRE(found != session.doors.end());
        return *found;
    };
    const auto settle = [&](std::string_view name) {
        REQUIRE(use(name) == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
        for (int i = 0; i < 120; ++i)
            tick();
    };
    const auto capture = [&] {
        RelayGame::SavedGame save;
        save.world = RelayGame::capture_runtime_level_snapshot(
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
        save.player.position = position;
        save.player.grounded = true;
        save.level_entry = session.level_entry;
        save.level_fingerprint = RelayGame::fingerprint_level(session.level);
        for (const auto& enemy : session.enemies)
            save.enemies.push_back(enemy.state);
        return save;
    };
    walk({1.3F, .01F, 1.5F});
    CHECK(use("intake_button") == RelayCore::gameplay::UseInteractionOutcome::MissingRequiredItem);
    walk({0, .01F, -2.5F});
    walk({-2.6F, .01F, -3.2F});
    walk({-2.6F, .01F, -6.5F});
    walk({-5.55F, .01F, -7});
    walk({-5.55F, .01F, -11.05F});
    CHECK(door("intake_front_holder").state == RelayCore::gameplay::DoorState::Closed);
    CHECK(door("intake_hoist_blank").visual == RelayCore::gameplay::DoorVisualKind::SuspendedBlank);
    walk({-5.55F, .01F, -7});
    walk({-4.48F, .01F, -6.91F});
    const auto stencil =
        std::ranges::find(session.usables, "intake_training_stencil", &RelayCore::gameplay::RuntimeUsable::name);
    REQUIRE(stencil != session.usables.end());
    const auto training_eye = position + glm::vec3{0, 1.62F, 0};
    const auto to_stencil = stencil->origin - training_eye;
    const auto drawer_hit = world().raycast(training_eye, glm::normalize(to_stencil), glm::length(to_stencil));
    REQUIRE(drawer_hit.has_value());
    CHECK(drawer_hit->object.kind == RelayCore::physics::WorldObjectKind::Door);
    walk({-5.69F, .01F, -7});
    settle("intake_training_turn");
    walk({-4.48F, .01F, -6.91F});
    REQUIRE(use("intake_training_stencil") == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem);
    walk({-5.55F, .01F, -7});
    walk({-5.55F, .01F, -11.05F});
    // This direct world-route scenario models the accepted optical result;
    // input capture and dynamic shadow rendering require the game view.
    REQUIRE(fit(shadowgraph->shadowgraph, reference_pose) >= acceptance);
    settle("intake_front_turn");
    walk({-5.55F, .01F, -7});
    walk({-2.6F, .01F, -6.5F});
    const auto shortcut_hit = world().raycast({3.1F, .9F, -7.6F}, {0, 0, -1}, 1.2F);
    REQUIRE(shortcut_hit.has_value());
    CHECK(shortcut_hit->object.kind == RelayCore::physics::WorldObjectKind::Door);
    walk({.6F, .01F, -10.3F});
    const auto key = std::ranges::find(session.usables, "intake_key", &RelayCore::gameplay::RuntimeUsable::name);
    REQUIRE(key != session.usables.end());
    const auto eye = position + glm::vec3{0, 1.62F, 0};
    const auto to_key = key->origin - eye;
    CHECK_FALSE(world().raycast(eye, glm::normalize(to_key), glm::length(to_key)));
    CHECK(
        RelayCore::gameplay::find_focused_usable(eye, glm::normalize(to_key), session.usables, 2.25F, .75F, world())
            .usable_index
        != key - session.usables.begin()
    );

    walk({-8.5F, .01F, -6.9F});
    walk({-8.5F, -2.39F, -14});
    walk({-8.5F, .01F, -21});
    walk({-5.55F, .01F, -21});
    walk({-5.55F, .01F, -15.5F});
    walk({-5.55F, .01F, -21});
    walk({3.58F, .01F, -21});
    walk({3.58F, .01F, -19.35F});
    CHECK(use("intake_probe") == RelayCore::gameplay::UseInteractionOutcome::Locked);
    CHECK(door("intake_carriage").state == RelayCore::gameplay::DoorState::Closed);
    const auto carriage_hit = world().raycast({3.15F, .9F, -19.35F}, {0, 0, 1}, 1.5F);
    REQUIRE(carriage_hit.has_value());
    CHECK(carriage_hit->object.kind == RelayCore::physics::WorldObjectKind::Door);
    walk({3.58F, .01F, -21});
    walk({-5.55F, .01F, -21});
    walk({-5.55F, .01F, -15.5F});
    settle("intake_hoist_move");
    walk({-5.55F, .01F, -21});
    walk({-2.5F, .01F, -21});
    walk({-2.5F, 2.41F, -15.43F});
    const auto probe = std::ranges::find(session.usables, "intake_probe", &RelayCore::gameplay::RuntimeUsable::name);
    REQUIRE(probe != session.usables.end());
    CHECK(RelayGame::usable_targets_met(*probe, activated, session.doors));
    // The room-light switch is reversible and not an artificial gate.
    settle("intake_rear_turn");
    CHECK(RelayGame::usable_targets_met(*probe, activated, session.doors));
    settle("intake_rear_turn");
    CHECK(RelayGame::usable_targets_met(*probe, activated, session.doors));
    walk({-2.5F, .01F, -21});
    walk({3.58F, .01F, -21});
    walk({3.58F, .01F, -19.35F});
    REQUIRE(use("intake_probe") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    CHECK(door("intake_carriage").state == RelayCore::gameplay::DoorState::Opening);
    {
        const auto path = temp.path() / "workshop-progress.toml";
        RelayGame::write_saved_game(path, capture());
        const auto saved = RelayGame::load_saved_game(path);
        RelayGame::GameWorldRuntime continued;
        continued.load_level_session(config, builder.build_for_continue(saved));
        continued.restore_saved_game(saved);
        CHECK(continued.inventory_item_ids() == inventory);
        CHECK(
            std::ranges::find(
                continued.doors(),
                std::string_view{"intake_front_holder"},
                &RelayCore::gameplay::RuntimeDoor::name
            )
                ->state
            == RelayCore::gameplay::DoorState::Open
        );
        CHECK(
            std::ranges::find(
                continued.doors(),
                std::string_view{"intake_hoist_blank"},
                &RelayCore::gameplay::RuntimeDoor::name
            )
                ->state
            == RelayCore::gameplay::DoorState::Open
        );
        const auto resumed_cart =
            std::ranges::find(continued.doors(), "intake_carriage", &RelayCore::gameplay::RuntimeDoor::name);
        REQUIRE(resumed_cart != continued.doors().end());
        CHECK(resumed_cart->state == RelayCore::gameplay::DoorState::Opening);
        CHECK(resumed_cart->open_fraction == door("intake_carriage").open_fraction);
    }
    for (int i = 0; i < 150; ++i)
        tick();
    CHECK(door("intake_carriage").state == RelayCore::gameplay::DoorState::Open);
    walk({2.75F, .01F, -19.35F});
    walk({2.75F, .01F, -11.2F});
    CHECK(use("intake_key") == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem);
    walk({2.75F, .01F, -9.45F});
    walk({3.57F, .01F, -9.45F});
    settle("intake_office_latch");
    CHECK(door("intake_office_shortcut").state == RelayCore::gameplay::DoorState::Open);
    walk({3.1F, .01F, -6.5F});
    walk({-2.6F, .01F, -6.5F});
    walk({-2.6F, .01F, -3.2F});
    walk({0, .01F, -2.5F});
    walk({1.3F, .01F, 1.5F});
    CHECK(use("intake_button") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    for (int i = 0; i < 180; ++i)
        tick();
    walk({0, .01F, 1.5F});
    walk({0, .01F, 6.3F});
    REQUIRE(mission.completed());
    REQUIRE(session.exits.size() == 1);
    CHECK(session.exits[0].entry == "arrival");
    CHECK(player.kills == 1);
    auto workshop_history = capture();

    const auto pump_exit = session.exits.front();
    session = builder.build_at_entry(pump_exit.destination, pump_exit.entry);
    REQUIRE(session.authoring_warnings.empty());
    mission.reset(session.mission_definition);
    activated.clear();
    signaled.clear();
    position = session.spawn_position;
    REQUIRE(inventory == std::vector<std::string>{"intake_stencil", "service_key"});
    using RelayCore::gameplay::UseInteractionOutcome;
    bool direct = false;
    SUBCASE("direct pump route")
    {
        direct = true;
    }
    SUBCASE("training and early starter inspection") {}
    if (!direct)
    {
        walk({-1.60F, 2.21F, -8.F});
        CHECK(use("pump_train_start") == UseInteractionOutcome::Locked);
        CHECK(use("pump_train_fill") == UseInteractionOutcome::ActivatedTarget);
        CHECK(use("pump_train_start") == UseInteractionOutcome::ActivatedTarget);
    }
    walk({0, 2.21F, -8.F});
    walk({5.65F, .01F, -8.F});
    if (!direct)
    {
        // The same stair must work uphill for a player going back for the key.
        walk({0, 2.21F, -8.F});
        walk({0, 2.21F, -10.48F});
        CHECK(RelayCore::physics::overlaps(
            RelayCore::physics::make_player_aabb(position, .3F, 1.8F),
            session.exits.front().bounds,
            0.F
        ));
        walk({0, 2.21F, -8.F});
        walk({5.65F, .01F, -8.F});
    }
    walk({4.25F, .01F, -5.5F});
    if (!direct)
    {
        // Optional early inspection through the pipe crossing.
        walk({4.25F, .01F, .65F});
        walk({0, .01F, .65F});
        walk({-1.5F, .01F, 1.5F});
        walk({-3.9F, .01F, 1.5F});
        inventory.pop_back();
        CHECK(use("pump_control") == RelayCore::gameplay::UseInteractionOutcome::MissingRequiredItem);
        inventory.push_back("service_key");
        CHECK(use("pump_control") == UseInteractionOutcome::Locked);
        CHECK(door("pump_gallery_gate").state == RelayCore::gameplay::DoorState::Closed);
        const auto gate_control =
            std::ranges::find(session.usables, "pump_gallery_gate_local", &RelayCore::gameplay::RuntimeUsable::name);
        REQUIRE(gate_control != session.usables.end());
        const auto unopened_gate = RelayGame::apply_usable_interaction(
            *gate_control,
            session.doors,
            session.usables,
            inventory,
            activated,
            signaled
        );
        CHECK(unopened_gate.kind == UseInteractionOutcome::Locked);
        walk({0, .01F, 1.5F});
        walk({0, .01F, .35F});
        walk({4.55F, .01F, .35F});
    }
    walk({4.25F, .01F, 1.55F});
    CHECK(use("pump_i_intake") == UseInteractionOutcome::ActivatedTarget);
    walk({4.55F, .01F, -.5F});
    walk({4.55F, .01F, -4.85F});
    walk({6.665F, .01F, -4.85F});
    walk({6.665F, 2.21F, 1.5F});
    walk({6.24F, 2.21F, 2.12F});
    CHECK(use("pump_i_start") == UseInteractionOutcome::Locked);
    CHECK(use("pump_i_bleed") == UseInteractionOutcome::ActivatedTarget);
    CHECK(std::ranges::find(activated, "pump_i_discharge") != activated.end());
    CHECK(use("pump_i_start") == UseInteractionOutcome::Locked);
    CHECK(use("pump_i_bleed") == UseInteractionOutcome::ActivatedTarget);
    CHECK(std::ranges::find(activated, "pump_i_discharge") == activated.end());
    CHECK(use("pump_i_start") == UseInteractionOutcome::ActivatedTarget);
    walk({7.53F, 2.21F, 1.26F});
    if (!direct)
    {
        // Copying the first valve operation closes the initially open reserve inlet.
        CHECK(use("pump_ii_intake") == UseInteractionOutcome::ActivatedTarget);
        CHECK(use("pump_ii_bleed") == UseInteractionOutcome::ActivatedTarget);
        CHECK(std::ranges::find(activated, "pump_ii_primed") == activated.end());
        CHECK(std::ranges::find(activated, "pump_i_primed") != activated.end());
        CHECK(use("pump_ii_intake") == UseInteractionOutcome::ActivatedTarget);
        CHECK(std::ranges::find(activated, "pump_ii_discharge") != activated.end());
        CHECK(use("pump_ii_bleed") == UseInteractionOutcome::ActivatedTarget);
        CHECK(use("pump_ii_intake") == UseInteractionOutcome::ActivatedTarget);
        CHECK(std::ranges::find(activated, "pump_ii_primed") == activated.end());
        CHECK(std::ranges::find(activated, "pump_i_started") != activated.end());
        CHECK(use("pump_ii_intake") == UseInteractionOutcome::ActivatedTarget);
        CHECK(std::ranges::find(activated, "pump_ii_primed") == activated.end());
    }
    CHECK(use("pump_ii_bleed") == UseInteractionOutcome::ActivatedTarget);
    CHECK(use("pump_ii_bleed") == UseInteractionOutcome::ActivatedTarget);
    walk({6.665F, 2.21F, 2.88F});
    walk({6.665F, 2.21F, 4.98F});
    walk({11.54F, .01F, 4.98F});
    walk({11.54F, .01F, 3.45F});
    walk({10.87F, .01F, 2.55F});
    walk({8.96F, .01F, 2.55F});
    walk({8.96F, .01F, 3.35F});
    CHECK(use("pump_ii_start") == UseInteractionOutcome::ActivatedTarget);
    walk({4.55F, .01F, 3.32F});
    walk({4.55F, .01F, 4.525F});
    CHECK(door("pump_gallery_gate").state == RelayCore::gameplay::DoorState::Open);
    walk({0, .01F, 4.525F});
    walk({0, .01F, 1.5F});
    walk({-3.9F, .01F, 1.5F});
    CHECK(session.doors[0].state == RelayCore::gameplay::DoorState::Closed);
    const auto continue_at_pump = [&] {
        const auto save = capture();
        const auto path = temp.path() / "pump-progress.toml";
        RelayGame::write_saved_game(path, save);
        RelayGame::GameWorldRuntime runtime;
        runtime.load_level_session(config, builder.build(session.level_path));
        runtime.restore_saved_game(RelayGame::load_saved_game(path));
        CHECK(runtime.inventory_item_ids() == inventory);
        CHECK(runtime.activated_target_ids() == activated);
        CHECK(runtime.mission_status().current_step == mission.status().current_step);
        const auto checkpoint = runtime.capture_encounter_snapshot(0, 0, false);
        runtime.restore_encounter_snapshot(checkpoint);
        CHECK(runtime.debug_player_position() == position);
        auto dead = runtime.capture_saved_game(0, false);
        dead.world.player_combat.alive = false;
        dead.world.player_combat.health = 0;
        dead.world.player_combat.respawn_remaining_seconds = 1;
        runtime.restore_saved_game(dead);
        REQUIRE(runtime.debug_advance_player_respawn(2));
        CHECK(runtime.inventory_item_ids() == inventory);
        CHECK(runtime.activated_target_ids() == activated);
    };
    continue_at_pump();
    CHECK(use("pump_control") == UseInteractionOutcome::ActivatedTarget);
    continue_at_pump();
    walk({-1.4F, .01F, 1.5F});
    walk({-1.4F, .01F, 4.7F});
    CHECK(use("pump_button") == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget);
    walk({0, .01F, 4.7F});
    for (int i = 0; i < 180; ++i)
        tick();
    walk({0, .01F, 10.3F});
    CHECK(mission.completed());
    CHECK(player.kills == 3);
    CHECK(player.deaths == 0);
    CHECK(session.ending.has_value());
    continue_at_pump();

    const auto back = std::ranges::find_if(session.exits, [&](const auto& exit) {
        return exit.destination == std::filesystem::path(workshop_history.world.level_path);
    });
    REQUIRE(back != session.exits.end());
    CHECK_FALSE(back->requires_completion);
    RelayGame::GameWorldRuntime returned;
    const auto return_session = builder.build_at_entry(back->destination, back->entry);
    returned.load_level_session(config, return_session);
    const auto arrival = returned.capture_saved_game(0, false);
    workshop_history.player = arrival.player;
    workshop_history.world.level_path = arrival.world.level_path;
    workshop_history.level_entry = arrival.level_entry;
    workshop_history.world.inventory_item_ids = inventory;
    returned.restore_saved_game(workshop_history);
    const auto returned_save = returned.capture_saved_game(0, false);
    CHECK(returned_save.level_entry == back->entry);
    CHECK(returned_save.player.position.z == 5.35F);
    CHECK(returned_save.world.usables.front().consumed);
    CHECK(std::ranges::count(returned_save.world.inventory_item_ids, "service_key") == 1);
    CHECK_FALSE(returned.debug_apply_usable_interaction(0).primary_applied);
    returned.debug_set_player_position({0, .01F, 6.3F});
    const auto* again = returned.active_level_exit();
    REQUIRE(again != nullptr);
    CHECK(again->destination == pump_exit.destination);
    CHECK(again->entry == pump_exit.entry);
    for (const auto* name : {"intake_carriage", "intake_office_shortcut"})
    {
        const auto open = std::ranges::find(returned.doors(), name, &RelayCore::gameplay::RuntimeDoor::name);
        REQUIRE(open != returned.doors().end());
        CHECK(open->state == RelayCore::gameplay::DoorState::Open);
    }
}

TEST_CASE("pump checkpoints made before priming keep the original key and startup progress")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const auto level =
        RelayGame::LevelSessionBuilder{config.gameplay}.build(RelayCore::core::asset_path("levels/foundation_pump.toml")
        );
    RelayGame::GameWorldRuntime runtime;
    runtime.load_level_session(config, level);
    const auto seed = runtime.capture_saved_game(0, false);
    for (const auto fingerprint : {9282882850539547578ULL, 14381289495629835265ULL, 185008214727115226ULL})
    {
        CAPTURE(fingerprint);
        auto predecessor = level.level;
        const bool from_gallery = fingerprint == 185008214727115226ULL;
        predecessor.entity_sources.at(level.doors[0].authored_entity_index).line = from_gallery ? 75 : 71;
        predecessor.entity_sources.at(level.usables[0].authored_entity_index).line = from_gallery ? 83 : 79;
        predecessor.entity_sources.at(level.usables[1].authored_entity_index).line = from_gallery ? 98 : 94;
        RelayGame::RuntimeObjectRegistry legacy;
        legacy.build(predecessor, std::span{level.doors}.first(1), {}, std::span{level.usables}.first(2));
        for (const bool started : {false, true})
        {
            auto old = seed;
            old.level_fingerprint = fingerprint;
            old.world.registry_signature = legacy.signature();
            old.world.doors.resize(1);
            old.world.doors[0].runtime_id = legacy.find_door(0)->id;
            old.world.usables.resize(2);
            old.world.usables[0].runtime_id = legacy.find_usable(0)->id;
            old.world.usables[1].runtime_id = legacy.find_usable(1)->id;
            old.world.inventory_item_ids = {"service_key"};
            if (started)
            {
                old.world.activated_target_ids = {"pump_running"};
                old.world.signaled_target_ids = {"pump_button"};
                old.world.usables[0].locked = false;
                old.world.usables[1].consumed = true;
                old.world.mission.current_step = 1;
            }
            const auto path = temp.path() / "prior-pump.toml";
            RelayGame::write_saved_game(path, old);
            runtime.restore_saved_game(RelayGame::load_saved_game(path));
            const auto updated = runtime.capture_saved_game(0, false);
            CHECK(updated.world.inventory_item_ids == old.world.inventory_item_ids);
            CHECK(updated.world.mission.current_step == old.world.mission.current_step);
            CHECK(updated.world.usables[1].consumed == started);
            const auto& targets = runtime.activated_target_ids();
            CHECK((std::ranges::find(targets, "pump_i_primed") != targets.end()) == started);
            CHECK((std::ranges::find(targets, "pump_ii_primed") != targets.end()) == started);
            CHECK(updated.world.doors[1].open_fraction == (started ? 1.0F : 0.0F));
        }
    }
}

TEST_CASE("foundation control housings meet their mounting surfaces")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    for (const auto* map : {"levels/foundation_intake.toml", "levels/foundation_pump.toml"})
    {
        const auto session = RelayGame::LevelSessionBuilder{{}}.build(RelayCore::core::asset_path(map));
        const RelayCore::physics::WorldQuery world{session.world_colliders};
        for (const auto& usable : session.usables)
        {
            if (usable.visual_kind != RelayCore::gameplay::UsableVisualKind::Panel)
                continue;
            CAPTURE(map);
            CAPTURE(usable.name);
            using Axis = RelayCore::gameplay::PanelMountAxis;
            glm::vec3 normal{0, 0, -1};
            if (usable.panel_mount_axis == Axis::PositiveX)
                normal = {1, 0, 0};
            else if (usable.panel_mount_axis == Axis::NegativeX)
                normal = {-1, 0, 0};
            else if (usable.panel_mount_axis == Axis::PositiveZ)
                normal = {0, 0, 1};
            const auto center = (usable.visual_bounds.mins + usable.visual_bounds.maxs) * .5F;
            // The rendered housing extends 75 mm behind its model origin.
            const auto rear = center - normal * .075F;
            const auto contact = world.raycast(rear + normal * .02F, -normal, .04F);
            REQUIRE(contact.has_value());
            CHECK(contact->distance >= .01F);
            CHECK(contact->distance <= .03F);
        }
    }
}

TEST_CASE("pump shelter blocks turret fire while the rover retains a clear approach")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto session =
        RelayGame::LevelSessionBuilder{{}}.build(RelayCore::core::asset_path("levels/foundation_pump.toml"));
    const RelayCore::physics::WorldQuery world{session.world_colliders};
    REQUIRE(session.combat.turrets.size() == 1);
    const auto origin = session.combat.turrets[0].origin;
    const auto rear = origin + glm::vec3{0, 0, .78F * .48F};
    CHECK(std::ranges::any_of(session.level.solids, [&](const auto& solid) {
        return glm::all(glm::greaterThanEqual(rear, solid.mins + glm::vec3{.005F}))
               && glm::all(glm::lessThanEqual(rear, solid.maxs - glm::vec3{.005F}));
    }));
    const auto blocked = [&](glm::vec3 position) {
        const auto delta = origin - position;
        return world.raycast(position, glm::normalize(delta), glm::length(delta)).has_value();
    };
    CHECK(blocked({0, 1.65F, -1}));
    CHECK_FALSE(blocked({-1.5F, 1.65F, 1.5F}));
    auto enemies = session.enemies;
    RelayCore::gameplay::PlayerCombatState player;
    std::vector<RelayCore::physics::WorldCollider> scratch;
    const glm::vec3 position{0, .01F, .65F};
    for (int i = 0; i < 600 && enemies[0].state.mode != RelayGame::EnemyMode::Windup; ++i)
        static_cast<void>(RelayGame::update_enemies(
            world,
            RelayCore::physics::make_player_aabb(position, .3F, 1.8F),
            position + glm::vec3{0, 1.65F, 0},
            player,
            enemies,
            1.0F / 120,
            scratch
        ));
    CHECK(enemies[0].state.mode == RelayGame::EnemyMode::Windup);
}

TEST_CASE("upper landing screen protects the pump approach and survives Continue")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    auto session =
        RelayGame::LevelSessionBuilder{config.gameplay}.build(RelayCore::core::asset_path("levels/foundation_pump.toml")
        );
    auto runtime = RelayGame::GameWorldRuntime{};
    runtime.load_level_session(config, session);
    const auto index = [&](std::string_view name) {
        const auto found = std::ranges::find(session.usables, name, &RelayCore::gameplay::RuntimeUsable::name);
        REQUIRE(found != session.usables.end());
        return static_cast<std::size_t>(found - session.usables.begin());
    };
    const auto panel = index("pump_screen_control");
    CAPTURE(panel);
    CAPTURE(session.usables.size());
    REQUIRE(panel == session.usables.size() - 1);
    REQUIRE(session.usables[panel].single_use);
    const auto shield = [&]() -> const RelayCore::gameplay::RuntimeDoor& {
        auto found = std::ranges::find(session.doors, "pump_screen", &RelayCore::gameplay::RuntimeDoor::name);
        REQUIRE(found != session.doors.end());
        return *found;
    };
    std::vector<RelayCore::physics::WorldCollider> dynamic;
    auto world = [&] {
        RelayCore::gameplay::collect_blocking_doors(session.doors, dynamic);
        return RelayCore::physics::WorldQuery{session.world_colliders, dynamic};
    };
    const glm::vec3 player{-1.5F, 1.65F, 1.5F};
    const auto turret = session.combat.turrets.front().origin;
    const auto ray = turret - player;
    CHECK_FALSE(world().raycast(player, glm::normalize(ray), glm::length(ray)));
    const glm::vec3 landing{6.62F, 2.21F, 3.55F};
    CHECK(RelayCore::physics::probe_ground(world(), landing, {}));
    const auto eye = landing + glm::vec3{0, 1.65F, 0};
    const auto focus = RelayCore::gameplay::find_focused_usable(
        eye,
        glm::normalize(session.usables[panel].origin - eye),
        session.usables,
        2.25F,
        .75F,
        world()
    );
    CHECK(focus.usable_index == static_cast<int>(panel));
    std::vector<std::string> inventory, activated, signaled;
    REQUIRE(RelayGame::apply_usable_interaction(
                session.usables[panel],
                session.doors,
                session.usables,
                inventory,
                activated,
                signaled
    )
                .primary_applied);
    for (int i = 0; i < 300; ++i)
        static_cast<void>(RelayCore::gameplay::update_doors(
            1.F / 120,
            RelayCore::physics::make_player_aabb(landing, .3F, 1.8F),
            session.doors
        ));
    CHECK(shield().open_fraction == 1.F);
    CHECK(world().raycast(player, glm::normalize(ray), glm::length(ray)).has_value());
    // West lane remains wide enough for a standing player around the lowered screen.
    const auto feet =
        RelayCore::physics::move_and_collide(world(), {-1.45F, .01F, 3.10F}, {0, 0, 2}, .4F, {}, true).position;
    CHECK(feet.z > 3.65F);

    auto previous = runtime.capture_saved_game(0, false);
    RelayGame::RuntimeObjectRegistry old;
    old.build(session.level, std::span{session.doors}.first(2), {}, std::span{session.usables}.first(11));
    previous.level_fingerprint = 1474642022333991540ULL;
    previous.world.registry_signature = old.signature();
    previous.world.doors.resize(2);
    previous.world.usables.resize(11);
    previous.world.inventory_item_ids = {"service_key"};
    previous.world.activated_target_ids = {"pump_i_inlet", "pump_i_primed"};
    REQUIRE_NOTHROW(runtime.restore_saved_game(previous));
    const auto bridged = runtime.capture_saved_game(0, false);
    CHECK(bridged.world.inventory_item_ids == previous.world.inventory_item_ids);
    CHECK(bridged.world.activated_target_ids == previous.world.activated_target_ids);
    CHECK(bridged.world.doors.back().open_fraction == 0.F);
    const auto screen_use = runtime.debug_apply_usable_interaction(panel);
    REQUIRE(screen_use.primary_applied);
    REQUIRE(screen_use.source_consumed);
    auto saved = runtime.capture_saved_game(0, false);
    saved.world.doors.back().open_fraction = .43F;
    saved.world.doors.back().state = RelayCore::gameplay::DoorState::Opening;
    auto file = temp.path() / "pump-screen.toml";
    RelayGame::write_saved_game(file, saved);
    RelayGame::GameWorldRuntime continued;
    continued.load_level_session(config, session);
    REQUIRE_NOTHROW(continued.restore_saved_game(RelayGame::load_saved_game(file)));
    const auto resumed = continued.capture_saved_game(0, false);
    CHECK(resumed.world.doors.back().open_fraction == doctest::Approx(.43F));
    const auto screen_id = session.runtime_registry.find_usable(panel)->id;
    const auto restored_panel =
        std::ranges::find(resumed.world.usables, screen_id, &RelayGame::RuntimeUsableSnapshot::runtime_id);
    REQUIRE(restored_panel != resumed.world.usables.end());
    CHECK(restored_panel->consumed);
    CHECK(resumed.world.inventory_item_ids == previous.world.inventory_item_ids);
}
