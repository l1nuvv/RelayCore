#include "relaycore/world/blockout_level.h"
#include "relaygame/save_game.h"

#include <doctest/doctest.h>
#include <fstream>
#include <limits>

#include "scoped_temp_directory.h"

namespace
{
    auto sample_save() -> RelayGame::SavedGame
    {
        RelayGame::SavedGame save;
        save.level_fingerprint = 12345678901234567890ULL;
        save.played_seconds = 145.5F;
        save.flashlight = true;
        save.player = {{3, 0, 8}, {1, 0, 2}, {0.8F, -0.4F}, true};
        auto& world = save.world;
        world.level_path = "test_level.toml";
        world.registry_signature = 9876543210987654321ULL;
        world.simulation_tick = 17550;
        world.doors = {{101, 0.4F, RelayCore::gameplay::DoorState::Opening}};
        world.usables = {{102, false, true}};
        world.triggers = {{103, true}};
        world.turrets = {{4, 25, 0.3F, 0.4F, true, false, true}};
        world.inventory_item_ids = {"power_fuse"};
        world.activated_target_ids = {"power", "cooling"};
        world.signaled_target_ids = {"door"};
        world.mission = {true, false, 3};
        world.player_combat.health = 75;
        world.player_combat.alive = true;
        world.player_combat.shots_fired = 8;
        world.player_combat.damage_taken = 25;
        world.player_combat.last_damage_source = "steam";
        return save;
    }
} // namespace

TEST_CASE("saved game survives disk round trip and atomic replacement")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "profile/progress.toml";
    auto save = sample_save();
    RelayGame::remember_instruction(save.instructions, {"map/test/blocked/air", "Пуск", "Воздух в корпусе."});
    RelayGame::remember_instruction(save.instructions, {"map/test/blocked/air", "Пуск", "Выпустите воздух."});
    RelayGame::remember_instruction(save.instructions, {"map/test/blocked/inlet", "Пуск", "Откройте клапан."});
    REQUIRE(save.instructions.size() == 2);
    CHECK(RelayGame::instruction_read_seconds("Клапан") == doctest::Approx(4.25F));
    CHECK(RelayGame::instruction_read_seconds(std::string(500, 'a')) == 8.F);
    RelayGame::write_saved_game(path, save);
    auto loaded = RelayGame::load_saved_game(path);
    REQUIRE(loaded.instructions.size() == 2);
    CHECK(loaded.instructions[0].id == "map/test/blocked/air");
    CHECK(loaded.instructions[0].text == "Выпустите воздух.");
    CHECK(loaded.instructions[1].text == "Откройте клапан.");
    CHECK(loaded.level_fingerprint == save.level_fingerprint);
    CHECK(loaded.world.registry_signature == save.world.registry_signature);
    CHECK(loaded.world.simulation_tick == save.world.simulation_tick);
    CHECK(loaded.player.position == save.player.position);
    CHECK(loaded.player.velocity == save.player.velocity);
    CHECK(loaded.player.view_angles == save.player.view_angles);
    CHECK(loaded.player.grounded);
    CHECK(loaded.flashlight);
    CHECK(loaded.played_seconds == save.played_seconds);
    REQUIRE(loaded.world.doors.size() == 1);
    CHECK(loaded.world.doors.front().state == RelayCore::gameplay::DoorState::Opening);
    CHECK(loaded.world.doors.front().open_fraction == doctest::Approx(0.4));
    CHECK(loaded.world.usables.front().consumed);
    CHECK_FALSE(loaded.world.usables.front().locked);
    CHECK(loaded.world.triggers.front().fired);
    CHECK(loaded.world.turrets.front().health == 25);
    CHECK(loaded.world.turrets.front().warming_up);
    CHECK(loaded.world.inventory_item_ids == save.world.inventory_item_ids);
    CHECK(loaded.world.activated_target_ids == save.world.activated_target_ids);
    CHECK(loaded.world.signaled_target_ids == save.world.signaled_target_ids);
    CHECK(loaded.world.player_combat.health == 75);
    CHECK(loaded.world.player_combat.last_damage_source == "steam");
    CHECK(loaded.world.mission.current_step == 3);
    save.world.mission.completed = true;
    save.player.position.z = 9;
    save.player.crouched = true;
    RelayGame::write_saved_game(path, save);
    loaded = RelayGame::load_saved_game(path);
    CHECK(loaded.world.mission.completed);
    CHECK(loaded.player.position.z == 9);
    CHECK(loaded.player.crouched);
    CHECK_FALSE(std::filesystem::exists(path.string() + ".tmp"));
}

TEST_CASE("pre-crouch saves load in standing stance")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "progress.toml";
    RelayGame::write_saved_game(path, sample_save());
    std::ifstream input(path);
    std::string original, line;
    bool removed = false;
    while (std::getline(input, line))
    {
        if (line.starts_with("crouched = "))
            removed = true;
        else
            original += line + "\n";
    }
    REQUIRE(removed);
    input.close();
    std::ofstream(path, std::ios::trunc) << original;
    CHECK_FALSE(RelayGame::load_saved_game(path).player.crouched);
}

TEST_CASE("campaign save preserves inactive maps and rejects recursive or duplicate history")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "campaign.toml";
    auto save = sample_save();
    auto previous = sample_save();
    previous.world.level_path = "earlier.toml";
    previous.world.mission.completed = true;
    save.visited_levels.push_back(previous);
    RelayGame::write_saved_game(path, save);
    const auto loaded = RelayGame::load_saved_game(path);
    REQUIRE(loaded.visited_levels.size() == 1);
    CHECK(loaded.visited_levels[0].world.doors[0].open_fraction == doctest::Approx(.4F));
    CHECK(loaded.visited_levels[0].world.mission.completed);
    save.visited_levels[0].visited_levels.push_back(previous);
    CHECK_THROWS(RelayGame::write_saved_game(path, save));
    CHECK(RelayGame::load_saved_game(path).visited_levels.size() == 1);
    save.visited_levels = {sample_save()};
    CHECK_THROWS(RelayGame::write_saved_game(path, save));
}

TEST_CASE("version one progress remains loadable without map history")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "progress.toml";
    RelayGame::write_saved_game(path, sample_save());
    std::ifstream input(path);
    std::string text{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
    input.close();
    const auto version = text.find("format_version = 5");
    REQUIRE(version != std::string::npos);
    text.replace(version, 18, "format_version = 1");
    const auto history = text.find("visited_levels = []");
    REQUIRE(history != std::string::npos);
    text.erase(history, 19);
    std::ofstream(path) << text;
    const auto loaded = RelayGame::load_saved_game(path);
    CHECK(loaded.visited_levels.empty());
    CHECK(loaded.world.player_combat.health == 75);
    CHECK(loaded.player.position == sample_save().player.position);
}

TEST_CASE("version two progress remains loadable without enemies")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "progress.toml";
    RelayGame::write_saved_game(path, sample_save());
    std::ifstream input(path);
    std::string text{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
    input.close();
    const auto version = text.find("format_version = 5");
    REQUIRE(version != std::string::npos);
    text.replace(version, 18, "format_version = 2");
    const auto enemies = text.find("enemies = []");
    REQUIRE(enemies != std::string::npos);
    text.erase(enemies, 12);
    std::ofstream(path) << text;
    const auto loaded = RelayGame::load_saved_game(path);
    CHECK(loaded.enemies.empty());
    CHECK(loaded.world.player_combat.health == 75);
}

TEST_CASE("version four progress remains loadable without containment state")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "progress.toml";
    RelayGame::write_saved_game(path, sample_save());
    std::ifstream input(path);
    std::string text{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
    input.close();
    const auto version = text.find("format_version = 5");
    REQUIRE(version != std::string::npos);
    text.replace(version, 18, "format_version = 4");
    std::ofstream(path) << text;
    const auto loaded = RelayGame::load_saved_game(path);
    CHECK_FALSE(loaded.world.containment);
    CHECK(loaded.world.player_combat.health == 75);
}

TEST_CASE("selected weapon survives disk and version three selects the precise weapon")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "progress.toml";
    auto save = sample_save();
    save.world.inventory_item_ids.emplace_back(RelayGame::shotgun_item_id);
    save.world.selected_weapon = RelayGame::PlayerWeapon::Shotgun;
    save.world.player_combat.weapon_cooldown_remaining_seconds = .7F;
    RelayGame::write_saved_game(path, save);
    const auto loaded = RelayGame::load_saved_game(path);
    CHECK(loaded.world.selected_weapon == RelayGame::PlayerWeapon::Shotgun);
    CHECK(loaded.world.player_combat.weapon_cooldown_remaining_seconds == doctest::Approx(.7F));
    std::ifstream input(path);
    std::string text{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
    input.close();
    const auto version = text.find("format_version = 5");
    REQUIRE(version != std::string::npos);
    text.replace(version, 18, "format_version = 3");
    const auto selection = text.find("selected_weapon = 'shotgun'");
    const auto quoted_selection = text.find("selected_weapon = \"shotgun\"");
    const auto start = selection == std::string::npos ? quoted_selection : selection;
    REQUIRE(start != std::string::npos);
    text.erase(start, text.find('\n', start) - start + 1);
    std::ofstream(path) << text;
    CHECK(RelayGame::load_saved_game(path).world.selected_weapon == RelayGame::PlayerWeapon::Precise);
    text.replace(text.find("format_version = 3"), 18, "format_version = 5");
    std::ofstream(path) << text;
    CHECK_THROWS_WITH(
        static_cast<void>(RelayGame::load_saved_game(path)),
        "Save: missing or invalid field selected_weapon"
    );
}

TEST_CASE("invalid save cannot replace valid progress")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "progress.toml";
    auto save = sample_save();
    RelayGame::write_saved_game(path, save);
    SUBCASE("nonfinite position")
    {
        save.player.position.x = std::numeric_limits<float>::quiet_NaN();
    }
    SUBCASE("selected weapon is not owned")
    {
        save.world.selected_weapon = RelayGame::PlayerWeapon::Shotgun;
    }
    SUBCASE("unknown selected weapon")
    {
        save.world.selected_weapon = static_cast<RelayGame::PlayerWeapon>(20);
    }
    SUBCASE("invalid door state")
    {
        save.world.doors[0].state = static_cast<RelayCore::gameplay::DoorState>(20);
    }
    SUBCASE("duplicate inventory")
    {
        save.world.inventory_item_ids.push_back("power_fuse");
    }
    SUBCASE("duplicate runtime identifier")
    {
        save.world.triggers[0].runtime_id = 101;
    }
    SUBCASE("contradictory health")
    {
        save.world.player_combat.alive = false;
    }
    CHECK_THROWS(RelayGame::write_saved_game(path, save));
    CHECK(RelayGame::load_saved_game(path).player.position == glm::vec3(3, 0, 8));
}

TEST_CASE("malformed and unsupported saves fail explicitly")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "progress.toml";
    for (const auto* text : {"format_version = 2", "format_version = 1", "invalid = ["})
    {
        std::ofstream(path) << text;
        CHECK_THROWS(static_cast<void>(RelayGame::load_saved_game(path)));
    }
    std::ofstream(path) << "format_version = 99";
    CHECK_THROWS_WITH(
        static_cast<void>(RelayGame::load_saved_game(path)),
        doctest::Contains("unsupported format version 99; expected 5")
    );
}

TEST_CASE("save compatibility follows geometry and entity properties")
{
    RelayCore::BlockoutLevel level;
    level.solids.push_back({{-1, -1, -1}, {1, 0, 1}, RelayCore::SurfaceMaterial::Concrete});
    RelayCore::EntitySpawnData entity;
    entity.classname = "player_spawn";
    entity.properties = {{"first", "one"}, {"second", "two"}};
    level.entities.push_back(entity);
    const auto fingerprint = RelayGame::fingerprint_level(level);
    level.entities[0].properties = {{"second", "two"}, {"first", "one"}};
    CHECK(RelayGame::fingerprint_level(level) == fingerprint);
    level.entities[0].properties["panel_style"] = "isolator";
    CHECK(RelayGame::fingerprint_level(level) == fingerprint);
    level.entities[0].properties["panel_style"] = "start";
    CHECK(RelayGame::fingerprint_level(level) == fingerprint);
    level.entities[0].properties["pickup_surface_y"] = "0.92";
    CHECK(RelayGame::fingerprint_level(level) == fingerprint);
    level.entities[0].properties["first"] = "changed";
    CHECK(RelayGame::fingerprint_level(level) != fingerprint);
    level.entities[0].properties["first"] = "one";
    level.entities[0].origin.x = 2;
    CHECK(RelayGame::fingerprint_level(level) != fingerprint);
    level.entities[0].origin.x = 0;
    level.solids[0].maxs.z = 2;
    CHECK(RelayGame::fingerprint_level(level) != fingerprint);
    level.entities[0].classname = "gameplay_entity";
    level.entities[0].properties = {{"kind", "door"}, {"targetname", "carriage"}};
    const auto door_fingerprint = RelayGame::fingerprint_level(level);
    level.entities[0].properties["door_visual"] = "carriage";
    CHECK(RelayGame::fingerprint_level(level) == door_fingerprint);
    level.entities[0].properties["move_offset"] = "-2 0 0";
    CHECK(RelayGame::fingerprint_level(level) != door_fingerprint);
}


TEST_CASE("exact identity text updates preserve map compatibility and old journal clues")
{
    RelayCore::BlockoutLevel level;
    level.entities = {
        {.classname = "gameplay_entity", .properties = {
            {"kind","pickup"}, {"targetname","power_fuse"},
            {"success_message","Предохранитель взят. На листе «Нижние галереи свободны. В. Сомова»."}}},
        {.classname = "mission_step", .properties = {
            {"target","power_fuse"},
            {"detail","Вера Сомова, аварийная смена. Верхний шлюз держим вручную. Верни питание насосам."}}},
        {.classname = "gameplay_entity", .properties = {
            {"kind","pickup"}, {"targetname","intake_key"},
            {"success_message","Внизу числится ещё один дежурный — Л. Рудин."}}},
    };
    const auto previous = RelayGame::fingerprint_level(level);
    level.entities[0].properties["success_message"] = "Предохранитель взят. На листе «Нижние галереи свободны. Клэр Морган».";
    level.entities[1].properties["detail"] = "Клэр Морган, аварийная смена. Верхний шлюз держим вручную. Верни питание насосам.";
    level.entities[2].properties["success_message"] = "Внизу числится ещё один дежурный — Томас Рид.";
    CHECK(RelayGame::fingerprint_level(level) == previous);
    level.entities[2].properties["targetname"] = "different_key";
    CHECK(RelayGame::fingerprint_level(level) != previous);
    level.entities[2].properties["targetname"] = "intake_key";
    level.entities[2].properties["success_message"] = "Unrelated content change.";
    CHECK(RelayGame::fingerprint_level(level) != previous);

    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "progress.toml";
    auto save = sample_save();
    save.instructions = {
        {"power_restoration/power_fuse/pickup","Предохранитель", "Предохранитель взят. На листе «Нижние галереи свободны. В. Сомова»."},
        {"foundation_intake/intake_key/pickup","Ключ","Внизу числится ещё один дежурный — Л. Рудин."},
        {"another/map/pickup","Запись","Внизу числится ещё один дежурный — Л. Рудин."},
    };
    RelayGame::write_saved_game(path, save);
    const auto restored = RelayGame::load_saved_game(path);
    REQUIRE(restored.instructions.size() == 3);
    CHECK(restored.instructions[0].text.find("Клэр Морган") != std::string::npos);
    CHECK(restored.instructions[1].text.find("Томас Рид") != std::string::npos);
    CHECK(restored.instructions[2].text == save.instructions[2].text);
    CHECK(restored.instructions[0].id == save.instructions[0].id);
    CHECK(restored.world.mission.current_step == save.world.mission.current_step);
}

TEST_CASE("Saved glass damage retains broken state, settled debris and ordinary window marks")
{
    using namespace RelayCore;
    using namespace RelayCore::physics;
    using namespace RelayGame;
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "profile/glass.toml";
    auto save = sample_save();
    GlassPane pane{"transom",{{1.98F,2.7F,3.56F},{2.02F,3.31F,4.44F}},0};
    fracture_glass(pane,pane.center());
    pane.shards[1].settled = true;
    pane.shards[1].position = {2.3F,1.F,4.2F};
    save.glass_panes.push_back({pane.id,pane.hits,2.F,pane.shards});
    save.glass_marks.push_back({{0,0,{0,1,2},{-1,0,0},SurfaceMaterial::Glass,{WorldObjectKind::Solid,4}},.1F});
    write_saved_game(path,save);
    const auto loaded = load_saved_game(path);
    REQUIRE(loaded.glass_panes.size() == 1);
    CHECK(loaded.glass_panes[0].hits == glass_break_hits);
    CHECK(loaded.glass_panes[0].shards[1].settled);
    CHECK(loaded.glass_panes[0].shards[1].position == pane.shards[1].position);
    REQUIRE(loaded.glass_marks.size() == 1);
    CHECK(loaded.glass_marks[0].hit.object.index == 4);
    CHECK(loaded.glass_marks[0].hit.position == save.glass_marks[0].hit.position);
}
