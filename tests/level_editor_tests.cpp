#include "relaycore/core/paths.h"
#include "relaycore/world/blockout_loader.h"
#include "relaygame/level_editor_document.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/static_props.h"
#include "relaygame/usable_interaction.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <fstream>
#include <string_view>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

namespace
{
    auto editor_entity(
        const RelayGame::LevelEditorDocument& document,
        std::string_view classname,
        const char* key,
        std::string_view value
    ) -> RelayGame::EditorSelection
    {
        const auto& entities = document.level().entities;
        const auto it = std::ranges::find_if(entities, [&](const auto& item) {
            const auto property = item.properties.find(key);
            return item.classname == classname && property != item.properties.end() && property->second == value;
        });
        REQUIRE(it != entities.end());
        return {true, static_cast<std::size_t>(it - entities.begin())};
    }
} // namespace

TEST_CASE("editor decals attach to surfaces and survive save reload undo")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::BlockoutLevel level;
    level.solids.push_back({{-2, 0, 4}, {2, 3, 4.2F}, RelayCore::SurfaceMaterial::Wall});
    RelayGame::LevelEditorDocument document;
    document.reset(level);
    document.add_effect({0, 1, 0}, "decal");
    document.set_property("mark", "02");
    REQUIRE(document.attach_decal({0, 1.5F, 0}, {0, 0, 1}));
    CHECK(document.level().entities.back().origin.z == doctest::Approx(3.992F));
    CHECK(document.level().entities.back().angles.x == 180);
    document.save(temp.path() / "decal.toml");
    const auto loaded = RelayCore::load_blockout_level(temp.path() / "decal.toml");
    CHECK(loaded.entities.back().properties.at("mark") == "02");
    CHECK(loaded.entities.back().angles.x == 180);
    document.undo();
    CHECK(document.level().entities.back().origin.z == 0);
    document.redo();
    CHECK(document.level().entities.back().origin.z == doctest::Approx(3.992F));
}

TEST_CASE("editor click placement mounts the Intake marking flush to the chosen face")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayGame::LevelEditorDocument document;
    document.reset(RelayCore::load_blockout_level(RelayCore::core::asset_path("levels/foundation_intake.toml")));
    const auto selected = editor_entity(document, "world_effect", "mark", "01");
    document.select(selected);
    const auto marking = [&]() -> const auto& {
        return document.level().entities.at(selected.index);
    };
    const auto original = marking();

    // Click the room side of the east wall: snap in the wall plane, not along its normal.
    REQUIRE(document.place_on_surface({3, 2.1F, 1.1F}, {1, 0, 0}, .25F));
    CHECK(marking().origin.x == doctest::Approx(3.875F - .008F));
    CHECK(marking().origin.y == 2);
    CHECK(marking().origin.z == 1);
    CHECK(marking().has_angles);
    CHECK(marking().angles == (glm::vec3{-90, 0, 0}));

    const auto placed = marking();
    const auto saved = temp.path() / "intake_marking.toml";
    document.save(saved);
    const auto reloaded = RelayCore::load_blockout_level(saved);
    const auto& restored = reloaded.entities.at(selected.index);
    CHECK(restored.origin == placed.origin);
    CHECK(restored.has_angles);
    CHECK(restored.angles == placed.angles);
    CHECK(restored.properties.at("mark") == "01");
    document.undo();
    CHECK(marking().origin == original.origin);
    CHECK(marking().has_angles == original.has_angles);
    document.redo();
    CHECK(marking().origin == placed.origin);
    CHECK(marking().angles == placed.angles);

    document.rotate_effect_quarter_turn();
    CHECK(marking().origin == placed.origin);
    CHECK(marking().angles == (glm::vec3{-90, 0, 90}));
    // Reattaching the same marking to the floor keeps its in-plane rotation.
    REQUIRE(document.attach_decal({1.1F, 1, .6F}, {0, -1, 0}));
    CHECK(marking().origin.y == doctest::Approx(.008F));
    CHECK(marking().origin.x == doctest::Approx(1.1F));
    CHECK(marking().origin.z == doctest::Approx(.6F));
    CHECK(marking().angles == (glm::vec3{0, -90, 90}));
}

TEST_CASE("editor effect controls keep their placement ranges and non-decal yaw")
{
    RelayGame::LevelEditorDocument document;
    document.add_solid({0, 2, 41}, {4, 4, 2}, RelayCore::SurfaceMaterial::Wall);
    document.add_effect({0, 2, 0}, "decal");
    const auto revision = document.revision();
    CHECK_FALSE(document.attach_decal({0, 2, 0}, {0, 0, 1}));
    CHECK_FALSE(document.place_on_surface({0, 2, 0}, {0, 0, 1}, 0));
    CHECK(document.revision() == revision);
    REQUIRE(document.place_on_surface({0, 2, 0}, {0, 0, 1}, .25F));
    CHECK(document.level().entities.back().origin.z == doctest::Approx(39.992F));

    document.add_effect({0, 2, 0}, "fan");
    document.rotate_effect_quarter_turn();
    CHECK(document.level().entities.back().angles == (glm::vec3{90, 0, 0}));
    CHECK_FALSE(document.attach_decal({0, 2, 39}, {0, 0, 1}));
    REQUIRE(document.place_on_surface({0, 2, 39}, {0, 0, 1}, .25F));
    CHECK(document.level().entities.back().origin.z == doctest::Approx(39.82F));
}

TEST_CASE("editor transforms undo and redo without touching the original level")
{
    RelayCore::BlockoutLevel original;
    original.solids.push_back({{-1, 0, -1}, {1, 2, 1}, RelayCore::SurfaceMaterial::Wall});
    RelayGame::LevelEditorDocument document;
    document.reset(original);
    document.select(document.pick({0, 1, -5}, {0, 0, 1}));
    REQUIRE(document.selection().has_value());
    document.transform({3, 1, 0}, {2, 2, 2});
    CHECK(document.level().solids[0].mins.x == 2);
    CHECK(original.solids[0].mins.x == -1);
    document.undo();
    CHECK(document.level().solids[0].mins.x == -1);
    document.redo();
    CHECK(document.level().solids[0].mins.x == 2);
    document.duplicate();
    REQUIRE(document.level().solids.size() == 2);
    document.erase();
    CHECK(document.level().solids.size() == 1);
    document.undo();
    CHECK(document.level().solids.size() == 2);
    CHECK_THROWS_AS(document.transform({0, 0, 0}, {1, 0, 1}), std::invalid_argument);
}

TEST_CASE("editor save roundtrip preserves entity properties and supports replacing the user copy")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayGame::LevelEditorDocument document;
    document.reset({});
    document.add_solid({0, -0.1F, 0}, {10, 0.2F, 10}, RelayCore::SurfaceMaterial::Floor);
    document.place_spawn({0, 0.01F, 0});
    document.add_door({0, 0, 3});
    document.add_light({0, 2, 0});
    const auto path = temp.path() / "levels" / "editor.toml";
    document.save(path);
    CHECK_FALSE(document.dirty());
    const auto loaded = RelayCore::load_blockout_level(path);
    REQUIRE(loaded.entities.size() == document.level().entities.size());
    for (std::size_t i = 0; i < loaded.entities.size(); ++i)
        CHECK(loaded.entities[i].properties == document.level().entities[i].properties);
    RelayCore::core::GameplayConfig config;
    const auto session = RelayGame::LevelSessionBuilder{config}.build(loaded, path);
    REQUIRE(session.doors.size() == 1);
    REQUIRE(session.usables.size() == 1);
    CHECK(session.usables[0].target == session.doors[0].name);
    document.add_solid({4, 1, 0}, {1, 2, 1}, RelayCore::SurfaceMaterial::Crate);
    document.save(path);
    CHECK(RelayCore::load_blockout_level(path).solids.size() == 2);
}

TEST_CASE("editor saves world positions without reapplying authored placement offsets")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto source = temp.path() / "placed.toml";
    {
        std::ofstream out{source};
        REQUIRE(out.is_open());
        out << R"([[entity]]
classname = "gameplay_entity"
kind = "door"
targetname = "intake_door"
origin = [0,0,1]
offset = [0,0,2]
move_offset = [2.2,0,0]
[[entity_group]]
classname = "render_light"
offset = [2,0,1]
entries = [{ origin = [1,2,0], offset = [-1,0,2], fixture_offset = 0.3065 }]
)";
    }

    RelayGame::LevelEditorDocument document;
    document.reset(RelayCore::load_blockout_level(source));
    const auto copy = temp.path() / "user_copy.toml";
    for (int save = 0; save < 2; ++save)
    {
        document.save(copy);
        const auto level = RelayCore::load_blockout_level(copy);
        REQUIRE(level.entities.size() == 2);
        CHECK(level.entities[0].origin == (glm::vec3{0, 0, 3}));
        CHECK(level.entities[0].properties.at("move_offset") == "2.2 0 0");
        CHECK(level.entities[1].origin == (glm::vec3{2, 2, 3}));
        CHECK(level.entities[1].properties.at("fixture_offset") == "0.3065");
        document.reset(level);
    }
}

TEST_CASE("editor only asks to discard edits outside the saved history state")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto path = temp.path() / "history.toml";
    RelayGame::LevelEditorDocument document;
    document.add_solid({0, -0.1F, 0}, {10, 0.2F, 10}, RelayCore::SurfaceMaterial::Floor);
    document.place_spawn({0, 0.01F, 0});
    document.save(path);

    document.add_light({0, 2, 0});
    CHECK(document.dirty());
    const auto edited_revision = document.revision();
    document.undo();
    CHECK_FALSE(document.dirty());
    CHECK(document.revision() > edited_revision);
    REQUIRE(document.level().entities.size() == 1);

    document.redo();
    CHECK(document.dirty());
    document.save(path);
    REQUIRE(RelayCore::load_blockout_level(path).entities.size() == 2);
    document.undo();
    CHECK(document.dirty());
    document.redo();
    CHECK_FALSE(document.dirty());

    document.undo();
    document.add_effect({1, 1, 1}, "steam"); // New branch at the same undo depth as the saved light.
    CHECK(document.dirty());
    CHECK_THROWS(document.save(path / "invalid.toml"));
    CHECK(document.dirty());
    document.redo();
    CHECK(document.dirty());
    CHECK(document.level().entities.back().classname == "world_effect");
}

TEST_CASE("editor protects the spawn and linked doors and gives duplicates unique names")
{
    RelayGame::LevelEditorDocument document;
    document.reset({});
    document.place_spawn({0, 0, 0});
    CHECK_THROWS(document.duplicate());
    CHECK_THROWS(document.erase());
    document.add_door({0, 0, 0});
    CHECK_THROWS(document.erase());
    document.select(RelayGame::EditorSelection{true, 2});
    document.duplicate();
    CHECK(
        document.level().entities[2].properties.at("targetname")
        != document.level().entities[3].properties.at("targetname")
    );
    CHECK(document.level().entities[2].properties.at("target") == document.level().entities[3].properties.at("target"));
    document.place_spawn({1, 0, 1});
    CHECK(document.level().entities.size() == 4);
}

TEST_CASE("editor flattened episode preserves the full mission and authored values")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto original = RelayCore::load_blockout_level(RelayCore::core::asset_path("levels/power_restoration.toml"));
    RelayGame::LevelEditorDocument document;
    document.reset(original);
    const auto path = temp.path() / "episode.toml";
    document.save(path);
    const auto loaded = RelayCore::load_blockout_level(path);
    REQUIRE(loaded.solids.size() == original.solids.size());
    REQUIRE(loaded.entities.size() == original.entities.size());
    for (std::size_t i = 0; i < original.solids.size(); ++i)
    {
        CHECK(loaded.solids[i].mins == original.solids[i].mins);
        CHECK(loaded.solids[i].maxs == original.solids[i].maxs);
        CHECK(loaded.solids[i].tint == original.solids[i].tint);
        CHECK(loaded.solids[i].material == original.solids[i].material);
    }
    for (std::size_t i = 0; i < original.entities.size(); ++i)
    {
        CHECK(loaded.entities[i].origin == original.entities[i].origin);
        CHECK(loaded.entities[i].properties == original.entities[i].properties);
    }
    RelayCore::core::GameplayConfig config;
    auto session = RelayGame::LevelSessionBuilder{config}.build(loaded, path);
    const auto original_mission = RelayGame::MissionBuilder{original}.build();
    const auto& loaded_mission = session.mission_definition;
    REQUIRE_FALSE(original_mission.steps.empty());
    REQUIRE(loaded_mission.steps.size() == original_mission.steps.size());
    CHECK(loaded_mission.completion_title == original_mission.completion_title);
    CHECK(loaded_mission.completion_detail == original_mission.completion_detail);
    for (std::size_t i = 0; i < original_mission.steps.size(); ++i)
    {
        CAPTURE(i);
        const auto& expected = original_mission.steps[i];
        const auto& actual = loaded_mission.steps[i];
        CHECK(actual.kind == expected.kind);
        CHECK(actual.title == expected.title);
        CHECK(actual.detail == expected.detail);
        CHECK(actual.target == expected.target);
        CHECK(actual.bounds.mins == expected.bounds.mins);
        CHECK(actual.bounds.maxs == expected.bounds.maxs);
    }
    REQUIRE(session.ending.has_value());
    std::vector<std::string> inventory, activated, signaled;
    for (const auto* name :
         {"power_breaker", "exhaust_damper", "filter_purge", "cooling_bypass", "cooling_control", "airlock_reader"})
    {
        CAPTURE(name);
        auto usable = std::ranges::find(session.usables, std::string{name}, &RelayCore::gameplay::RuntimeUsable::name);
        REQUIRE(usable != session.usables.end());
        CHECK(
            RelayGame::apply_usable_interaction(*usable, session.doors, session.usables, inventory, activated, signaled)
                .kind
            == RelayCore::gameplay::UseInteractionOutcome::Locked
        );
    }
    for (const auto* name :
         {"spare_fuse",
          "maintenance_isolator",
          "bus_relay",
          "power_breaker",
          "switchroom_load_exhaust",
          "exhaust_damper",
          "filter_load_pump",
          "filter_purge",
          "cooling_bypass",
          "cooling_control",
          "airlock_reader"})
    {
        CAPTURE(name);
        auto usable = std::ranges::find(session.usables, std::string{name}, &RelayCore::gameplay::RuntimeUsable::name);
        REQUIRE(usable != session.usables.end());
        if (usable->target.starts_with("power_load_"))
            usable->locked = false; // The preview fixture drives the generic interaction path.
        const auto event = RelayGame::apply_usable_interaction(
            *usable,
            session.doors,
            session.usables,
            inventory,
            activated,
            signaled
        );
        CHECK(event.primary_applied);
        if (!usable->chain_target.empty())
            CHECK(event.chain_applied);
    }
    for (const auto* name : {"maintenance_shutter", "sector_airlock"})
    {
        CAPTURE(name);
        const auto door = std::ranges::find(session.doors, std::string{name}, &RelayCore::gameplay::RuntimeDoor::name);
        REQUIRE(door != session.doors.end());
        CHECK(door->state == RelayCore::gameplay::DoorState::Opening);
    }
}

TEST_CASE("renaming a cooling loop entry keeps mission respawns linked through preview and save")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto source = RelayCore::core::asset_path("levels/cooling_loop.toml");
    constexpr auto old_name = "isolated_retry";
    constexpr auto new_name = "isolated_retry_renamed";
    RelayGame::LevelEditorDocument document;
    document.reset(RelayCore::load_blockout_level(source));
    const auto index_of = [&](std::string_view classname, const char* key, std::string_view value) {
        const auto& entities = document.level().entities;
        const auto found = std::ranges::find_if(entities, [&](const auto& entity) {
            const auto property = entity.properties.find(key);
            return entity.classname == classname && property != entity.properties.end() && property->second == value;
        });
        REQUIRE(found != entities.end());
        return static_cast<std::size_t>(found - entities.begin());
    };
    const auto property = [&](std::size_t index, const char* key) -> const std::string& {
        return document.level().entities[index].properties.at(key);
    };
    const auto entry = index_of("level_entry", "targetname", old_name);
    const auto first_retry = index_of("mission_step", "retry_entry", old_name);
    const auto exit = index_of("level_exit", "next_entry", "campaign_arrival");
    const auto external_map = property(exit, "next_map");
    const auto spawn = document.level().entities[entry].origin;
    RelayCore::core::GameplayConfig config;
    const RelayGame::LevelSessionBuilder builder{config};
    std::size_t retry_count = 1;
    std::string_view external_entry = "campaign_arrival";
    SUBCASE("the shipped link is intact") {}
    SUBCASE("two local steps share the checkpoint and an external reference uses the same name")
    {
        REQUIRE(document.level().entities[first_retry + 1].classname == "mission_step");
        document.select(RelayGame::EditorSelection{true, first_retry + 1});
        document.set_property("retry_entry", old_name);
        ++retry_count;
        document.select(RelayGame::EditorSelection{true, exit});
        document.set_property("next_entry", old_name);
        external_entry = old_name;
    }
    const auto verify = [&](const std::string& name) {
        CHECK(property(entry, "targetname") == name);
        for (std::size_t i = 0; i < retry_count; ++i)
            CHECK(property(first_retry + i, "retry_entry") == name);
        CHECK(property(exit, "next_map") == external_map);
        CHECK(property(exit, "next_entry") == external_entry);
        const auto preview = builder.build(document.level(), source);
        REQUIRE(preview.retry_spawns.size() == retry_count);
        for (const auto& retry : preview.retry_spawns)
            CHECK(retry.position == spawn);
    };
    verify(old_name);
    document.select(RelayGame::EditorSelection{true, entry});
    const auto revision = document.revision();
    CHECK_THROWS(document.set_property("targetname", "campaign_arrival"));
    CHECK(document.revision() == revision);
    verify(old_name);
    document.set_property("targetname", new_name);
    verify(new_name);
    document.undo();
    verify(old_name);
    document.redo();
    verify(new_name);

    const auto destination = temp.path() / "cooling_loop.toml";
    static_cast<void>(builder.build(document.level(), destination));
    document.save(destination);
    const auto reopened = builder.build(destination);
    REQUIRE(reopened.retry_spawns.size() == retry_count);
    for (const auto& retry : reopened.retry_spawns)
        CHECK(retry.position == spawn);
    for (std::size_t i = 0; i < retry_count; ++i)
        CHECK(reopened.level.entities[first_retry + i].properties.at("retry_entry") == new_name);
    CHECK(reopened.level.entities[exit].properties.at("next_entry") == external_entry);
}

TEST_CASE("editor delete protects the local Cooling Loop mission retry entry")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto source = RelayCore::core::asset_path("levels/cooling_loop.toml");
    RelayGame::LevelEditorDocument document;
    document.reset(RelayCore::load_blockout_level(source));
    const auto preview = [&] {
        const RelayCore::core::GameplayConfig config;
        return RelayGame::LevelSessionBuilder{config}.build_for_editor_preview(document.level(), source);
    };
    const auto original = preview();
    REQUIRE(original.retry_spawns.size() == 1);
    constexpr auto retry_name = "isolated_retry";
    const auto entry = editor_entity(document, "level_entry", "targetname", retry_name);
    document.select(entry);
    const auto revision = document.revision();
    CHECK_THROWS_WITH(document.erase(), doctest::Contains("mission_step.retry_entry"));
    CHECK(document.selection() == entry);
    CHECK(document.revision() == revision);
    CHECK_FALSE(document.dirty());
    CHECK(document.level().entities.size() == original.level.entities.size());
    CHECK_NOTHROW(static_cast<void>(preview()));
    REQUIRE(document.selection() == entry);
    REQUIRE(preview().retry_spawns.size() == 1);
    CHECK(preview().retry_spawns[0].position == original.retry_spawns[0].position);
    document.undo();
    CHECK(document.revision() == revision);

    document.select(editor_entity(document, "mission_step", "retry_entry", retry_name));
    document.erase();
    document.select(editor_entity(document, "level_entry", "targetname", retry_name));
    document.erase();
    CHECK(preview().retry_spawns.empty());
    CHECK(document.level().entities.size() == original.level.entities.size() - 2);
    document.undo();
    CHECK(document.selection() == entry);
    document.undo();
    REQUIRE(preview().retry_spawns.size() == 1);
    document.select(entry);
    CHECK_THROWS_WITH(document.erase(), doctest::Contains("isolated_retry"));
    document.redo();
    document.redo();
    CHECK(preview().retry_spawns.empty());
    CHECK(document.level().entities.size() == original.level.entities.size() - 2);
}

TEST_CASE("editor delete protects the Foundation Pump ending door independently of panels and mission steps")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto source = RelayCore::core::asset_path("levels/foundation_pump.toml");
    RelayGame::LevelEditorDocument document;
    document.reset(RelayCore::load_blockout_level(source));
    const auto preview = [&] {
        const RelayCore::core::GameplayConfig config;
        return RelayGame::LevelSessionBuilder{config}.build_for_editor_preview(document.level(), source);
    };
    constexpr auto door = "pump_door";
    document.add_door({2, 0, 7});
    const auto replacement = document.level().entities[document.selection()->index].properties.at("targetname");
    document.select(editor_entity(document, "gameplay_entity", "targetname", "pump_button"));
    document.set_property("target", replacement);
    document.select(editor_entity(document, "mission_step", "target", door));
    document.erase();
    const auto before = preview();
    REQUIRE(before.ending.has_value());
    CHECK(before.doors.at(before.ending->closing_door).name == door);

    const auto selection = editor_entity(document, "gameplay_entity", "targetname", door);
    document.select(selection);
    const auto blocked_revision = document.revision();
    CHECK_THROWS_WITH(document.erase(), doctest::Contains("episode_end.close_door"));
    CHECK(document.selection() == selection);
    CHECK(document.revision() == blocked_revision);
    CHECK_NOTHROW(static_cast<void>(preview()));
    REQUIRE(document.selection() == selection);
    const auto preserved = preview();
    REQUIRE(preserved.ending.has_value());
    CHECK(preserved.doors.at(preserved.ending->closing_door).name == door);
}

TEST_CASE("editor preserves settling valve links through rename preview save and undo")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto source = RelayCore::core::asset_path("levels/foundation_settling.toml");
    RelayGame::LevelEditorDocument document;
    document.reset(RelayCore::load_blockout_level(source));
    const auto valve = editor_entity(document, "gameplay_entity", "targetname", "settling_valve_west");
    document.select(valve);
    CHECK_THROWS_WITH(document.erase(), doctest::Contains("chain_targets"));
    CHECK_FALSE(document.dirty());

    document.set_property("targetname", "settling_valve_west_renamed");
    const RelayCore::core::GameplayConfig config;
    const RelayGame::LevelSessionBuilder builder{config};
    const auto check_links = [](const RelayGame::LevelSession& session, std::string_view expected) {
        const auto panel =
            std::ranges::find(session.usables, "settling_choose_west", &RelayCore::gameplay::RuntimeUsable::name);
        REQUIRE(panel != session.usables.end());
        REQUIRE(panel->chain_targets.size() == 7);
        CHECK(panel->chain_targets.back() == expected);
        const auto donor = std::ranges::find_if(session.environment, [](const auto& effect) {
            return effect.hydraulic.has_value();
        });
        REQUIRE(donor != session.environment.end());
        REQUIRE(donor->hydraulic->receivers.size() == 2);
        const auto& receiver = donor->hydraulic->receivers.front();
        const auto door =
            std::ranges::find(session.doors, receiver.valve, &RelayCore::gameplay::RuntimeDoor::authored_entity_index);
        REQUIRE(door != session.doors.end());
        CHECK(door->name == expected);
    };
    check_links(builder.build_for_editor_preview(document.level(), source), "settling_valve_west_renamed");
    const auto copy = temp.path() / "settling.toml";
    document.save(copy);
    check_links(builder.build(copy), "settling_valve_west_renamed");
    document.undo();
    check_links(builder.build_for_editor_preview(document.level(), source), "settling_valve_west");
}

TEST_CASE("editor floor placement uses the selected object's bottom and undo restores height")
{
    RelayGame::LevelEditorDocument document;
    document.reset({});
    document.add_solid({0, -0.1F, 0}, {10, 0.2F, 10}, RelayCore::SurfaceMaterial::Floor);
    document.add_solid({0, 3, 0}, {1, 2, 1}, RelayCore::SurfaceMaterial::Crate);
    document.drop_to_floor();
    CHECK(document.level().solids[1].mins.y == doctest::Approx(0));
    document.undo();
    CHECK(document.level().solids[1].mins.y == 2);
    document.place_spawn({3, 3, 0});
    document.drop_to_floor();
    CHECK(document.level().entities[0].origin.y == doctest::Approx(0));
}

TEST_CASE("editor drops an overhanging crate onto the first supporting platform")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayGame::LevelEditorDocument document;
    document.reset(RelayCore::load_blockout_level(RelayCore::core::asset_path("levels/stress_room_01.toml")));
    // The upper platform ends at x=2.2 (top 1.8); the wider tier below tops out at 1.1.
    document.add_solid({2.5F, 4, 0}, {1, 1, 1}, RelayCore::SurfaceMaterial::Crate);
    const auto selected = *document.selection();
    document.drop_to_floor();
    CHECK(document.bounds(selected).mins.y == doctest::Approx(1.8F));
    const auto saved = temp.path() / "stacked.toml";
    document.save(saved);
    const auto loaded = RelayCore::load_blockout_level(saved);
    CHECK(loaded.solids.at(selected.index).mins.y == doctest::Approx(1.8F));
    document.undo();
    CHECK(document.bounds(selected).mins.y == doctest::Approx(3.5F));
    document.redo();
    CHECK(document.bounds(selected).mins.y == doctest::Approx(1.8F));

    // Merely touching the upper platform's side does not support the object.
    document.transform({2.7F, 4, 0}, {1, 1, 1});
    document.drop_to_floor();
    CHECK(document.bounds(selected).mins.y == doctest::Approx(1.1F));
}

TEST_CASE("editor preview refuses blocked starts but keeps draft saves and undo")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto source = RelayCore::core::asset_path("levels/foundation_intake.toml");
    RelayGame::LevelEditorDocument document;
    document.reset(RelayCore::load_blockout_level(source));
    const RelayCore::core::GameplayConfig config{};
    const RelayGame::LevelSessionBuilder builder{config};
    const auto preview = [&] {
        return builder.build_for_editor_preview(document.level(), source);
    };
    const auto start = preview().spawn_position;

    const glm::vec3 wall{-4, .01F, -2};
    document.place_spawn(wall);
    CHECK_THROWS_WITH(static_cast<void>(preview()), doctest::Contains("[-4, 0.01, -2]"));
    CHECK(std::ranges::any_of(document.validation_messages(source), [](const auto& message) {
        return message.find("[-4, 0.01, -2]") != std::string::npos && message.find("геометрию") != std::string::npos;
    }));
    const auto draft = temp.path() / "blocked_intake.toml";
    document.save(draft);
    CHECK(builder.build(draft).spawn_position == wall);
    document.undo();
    CHECK(preview().spawn_position == start);
    document.redo();
    CHECK_THROWS_WITH(static_cast<void>(preview()), doctest::Contains("геометрию"));

    document.place_spawn({-3, .01F, 1.5F});
    CHECK_THROWS_WITH(static_cast<void>(preview()), doctest::Contains("коллайдер объекта"));
    document.place_spawn({0, 0, -2});
    CHECK(preview().spawn_position == (glm::vec3{0, 0, -2}));
}

TEST_CASE("editor markers do not swallow scene picks from inside the player spawn")
{
    RelayGame::LevelEditorDocument document;
    document.reset({});
    document.place_spawn({0, 0, 0});
    document.add_light({0, 1, 2});
    document.add_solid({0, 1, 4}, {3, 2, 0.2F}, RelayCore::SurfaceMaterial::Wall);
    const auto picked = document.pick({0, 1, 0}, {0, 0, 1});
    REQUIRE(picked.has_value());
    CHECK_FALSE(picked->entity);
    CHECK(picked->index == 0);
}

TEST_CASE("editor room model placement and links survive two saved maps")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayGame::LevelEditorDocument document;
    document.new_room();
    CHECK(document.validation_messages().empty());
    document.select(RelayGame::EditorSelection{true, 1});
    document.set_property("targetname", "workshop_door");
    document.add_door_objective();
    document.add_model({2, 2, 0}, "models/service_cylinder.obj", "models/service_cylinder.bmp");
    document.set_model_collision(true);
    REQUIRE(document.place_on_surface({2, 2, 0}, {0, -1, 0}, .25F));
    CHECK(document.bounds(*document.selection()).mins.y == doctest::Approx(.005F));
    const auto position = document.level().entities.back().origin;
    document.set_property("scale", "2 1 1");
    CHECK(
        document.bounds(*document.selection()).maxs.x - document.bounds(*document.selection()).mins.x
        == doctest::Approx(1)
    );
    document.undo();
    CHECK(document.level().entities.back().origin == position);
    const auto first = temp.path() / "first.toml", second = temp.path() / "second.toml";
    document.save(first);
    document.duplicate();
    document.save(second);
    CHECK(
        RelayCore::load_blockout_level(second).entities.size()
        == RelayCore::load_blockout_level(first).entities.size() + 1
    );
    const RelayCore::core::GameplayConfig config;
    const auto session = RelayGame::LevelSessionBuilder{config}.build(first);
    CHECK(session.usables[0].target == "workshop_door");
    CHECK(session.mission_definition.steps[0].target == "workshop_door");
    CHECK(session.level.prop_colliders.size() == 1);
    document.select(RelayGame::EditorSelection{true, 2});
    document.set_property("target", "missing_door");
    CHECK_FALSE(document.validation_messages().empty());
}

TEST_CASE("editor reports a disconnected exit")
{
    RelayGame::LevelEditorDocument document;
    document.new_room();
    document.add_solid({0, 1.5F, 1}, {8, 3, .5F}, RelayCore::SurfaceMaterial::Wall);
    const auto issues = document.validation_messages();
    CHECK(std::ranges::any_of(issues, [](const auto& text) {
        return text.find("Нет пешего пути") != std::string::npos;
    }));
}

TEST_CASE("linked user maps still resolve after their folder is moved")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto original = temp.path() / "original";
    const auto moved = temp.path() / "moved";
    std::filesystem::create_directories(original);
    const auto first = original / "workshop.toml";
    const auto second = original / "pump.toml";

    RelayGame::LevelEditorDocument pump;
    pump.new_room();
    pump.add_level_link({0, .01F, -2}, true, {}, {});
    const auto entry = pump.level().entities.back().properties.at("targetname");
    pump.save(second);

    RelayGame::LevelEditorDocument workshop;
    workshop.new_room();
    const auto reference = RelayGame::make_level_exit_reference(first, second);
    CHECK(reference == "./pump.toml");
    workshop.add_level_link({0, 0, 4.5F}, false, reference, entry);
    workshop.save(first);
    std::filesystem::rename(original, moved);

    const RelayCore::core::GameplayConfig config;
    const auto relocated = moved / "workshop.toml";
    const auto destination = moved / "pump.toml";
    const auto session = RelayGame::LevelSessionBuilder{config}.build(relocated);
    REQUIRE(session.exits.size() == 1);
    CHECK(session.exits[0].destination == destination);
    CHECK_NOTHROW(static_cast<void>(RelayGame::LevelSessionBuilder{config}.build_at_entry(destination, entry)));
    CHECK(
        RelayGame::resolve_level_exit_destination(relocated, "levels/foundation_pump.toml")
        == RelayCore::core::asset_path("levels/foundation_pump.toml")
    );
    CHECK(RelayGame::resolve_level_exit_destination(relocated, destination.generic_string()) == destination);

    std::filesystem::rename(destination, moved / "missing-pump.toml");
    const auto issues = workshop.validation_messages(relocated);
    CHECK(std::ranges::any_of(issues, [&](const auto& issue) {
        return issue.find(destination.string()) != std::string::npos && issue.find(entry) != std::string::npos;
    }));
}

TEST_CASE("editor exit destination and named entry update together through undo and redo")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto source = RelayCore::core::asset_path("levels/foundation_pump.toml");
    const auto intake = RelayCore::core::asset_path("levels/foundation_intake.toml");
    const auto cooling = RelayCore::core::asset_path("levels/cooling_loop.toml");
    const auto bench = RelayCore::core::asset_path("levels/bench_relay.toml");
    const RelayCore::core::GameplayConfig config;
    const RelayGame::LevelSessionBuilder builder{config};
    RelayGame::LevelEditorDocument document;
    document.reset(RelayCore::load_blockout_level(source));
    const auto selected = editor_entity(document, "level_exit", "next_entry", "return");
    const auto original = document.level().entities[selected.index].properties;
    const auto modified_map = RelayGame::make_level_exit_reference(source, cooling);
    constexpr auto modified_entry = "campaign_arrival";
    document.select(selected);

    const auto check_links = [&](const RelayGame::LevelSession& session,
                                 const std::filesystem::path& destination,
                                 const std::string& entry,
                                 float entry_z) {
        REQUIRE(session.exits.size() == 2);
        const auto& edited = session.exits[0];
        CHECK(edited.destination == destination);
        CHECK(edited.entry == entry);
        CHECK_FALSE(edited.requires_completion);
        const auto target = builder.build_at_entry(edited.destination, edited.entry);
        CHECK(target.spawn_position == (glm::vec3{0, .01F, entry_z}));
        CHECK(session.exits[1].destination == bench);
        CHECK(session.exits[1].entry == "campaign_arrival");
        CHECK(session.exits[1].requires_completion);
    };
    const auto preview = [&] {
        return builder.build_for_editor_preview(document.level(), source);
    };
    const auto revision = document.revision();
    document.set_level_exit_destination(original.at("next_map"), original.at("next_entry"));
    document.undo();
    CHECK(document.revision() == revision);
    CHECK_FALSE(document.dirty());
    check_links(preview(), intake, "return", 3.5F);

    document.set_level_exit_destination(modified_map, modified_entry);
    CHECK(document.revision() == revision + 1);
    CHECK(document.dirty());
    check_links(preview(), cooling, modified_entry, 2.F);
    document.undo();
    CHECK(document.revision() == revision + 2);
    CHECK(document.selection() == selected);
    CHECK(document.level().entities[selected.index].properties == original);
    check_links(preview(), intake, "return", 3.5F);

    document.set_level_exit_destination(original.at("next_map"), original.at("next_entry"));
    CHECK(document.revision() == revision + 2);
    document.redo();
    CHECK(document.revision() == revision + 3);
    CHECK(document.selection() == selected);
    check_links(preview(), cooling, modified_entry, 2.F);

    const auto absolute_map = cooling.generic_string();
    document.set_level_exit_destination(absolute_map, modified_entry);
    CHECK(document.level().entities[selected.index].properties.at("next_map") == absolute_map);
    const auto draft = temp.path() / "redirected_pump.toml";
    document.save(draft);
    const auto reopened = builder.build(draft);
    CHECK(reopened.level.entities[selected.index].properties.at("next_map") == absolute_map);
    check_links(reopened, cooling, modified_entry, 2.F);
}
