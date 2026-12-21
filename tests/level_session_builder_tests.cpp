#include "relaycore/core/log.h"
#include "relaycore/core/profiling.h"
#include "relaygame/level_session_authoring_warnings.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/save_game.h"

#include <array>
#include <cmath>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <glm/trigonometric.hpp>
#include <limits>
#include <utility>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

namespace
{
    [[nodiscard]] auto spawn_angles_nearly_equal(const float lhs, const float rhs) -> bool
    {
        return std::abs(lhs - rhs) <= 0.0001F;
    }
} // namespace

TEST_CASE("continue explains how to recover a missing saved level after moving the folder")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto original_folder = temp.path() / "original";
    const auto moved_folder = temp.path() / "moved";
    const auto original_map = original_folder / "level.toml";
    const auto moved_map = moved_folder / "level.toml";
    std::filesystem::create_directory(original_folder);
    {
        std::ofstream out{original_map};
        REQUIRE(out.is_open());
        out << "[[solid]]\norigin = [0, -0.1, 0]\nsize = [4, 0.2, 4]\nmaterial = \"Floor\"\n"
            << "[[entity]]\nclassname = \"player_spawn\"\norigin = [0, 0.01, 0]\n";
    }

    RelayCore::core::GameplayConfig config;
    config.level_path = moved_map.string();
    const RelayGame::LevelSessionBuilder builder{config};
    RelayGame::SavedGame save;
    save.world.level_path = original_map.string();
    REQUIRE(builder.build_for_continue(save).level_path == original_map);

    std::filesystem::rename(original_folder, moved_folder);
    REQUIRE(builder.build().level_path == moved_map);
    CHECK_THROWS_WITH(
        static_cast<void>(builder.build_for_continue(save)),
        doctest::Contains("Если вы перенесли игру, верните её в прежнюю папку.")
    );

    std::filesystem::rename(moved_folder, original_folder);
    CHECK(builder.build_for_continue(save).level_path == original_map);
}

TEST_CASE("level session builder rejects an unresolvable presentation activation")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto path = temp.path() / "power.toml";
    for (const auto* classname : {"render_light", "audio_zone"})
    {
        std::ofstream out{path};
        out << "[[solid]]\norigin = [0, -0.1, 0]\nsize = [4, 0.2, 4]\nmaterial = \"Floor\"\n"
            << "[[entity]]\nclassname = \"" << classname
            << "\"\norigin = [0, 1, 0]\nrequired_target = \"missing_power\"\n";
        out.close();
        RelayCore::core::GameplayConfig config{};
        config.level_path = path.string();
        CHECK_THROWS_WITH_AS(
            (void) RelayGame::LevelSessionBuilder{config}.build(),
            doctest::Contains("required_target 'missing_power'"),
            std::runtime_error
        );
    }
}

TEST_CASE("disk and in-memory sessions reject unsafe solid coordinates before runtime construction")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto path = temp.path() / "unsafe.toml";
    RelayCore::core::GameplayConfig config{};
    RelayGame::LevelSessionBuilder builder{config};

    for (const auto [coordinate, diagnostic] : {
             std::pair{1.0e20F, "signed cell range"},
             std::pair{1000.0F, "too many cells"},
         })
    {
        RelayCore::BlockoutLevel level;
        level.solids.push_back({{-coordinate, 0.0F, -coordinate}, {coordinate, 1.0F, coordinate}});
        CHECK_THROWS_WITH(static_cast<void>(builder.build(level, path)), doctest::Contains(diagnostic));

        std::ofstream out{path};
        REQUIRE(out.is_open());
        out << "[[solid]]\nmins = [" << -coordinate << ", 0, " << -coordinate << "]\nmaxs = [" << coordinate << ", 1, "
            << coordinate << "]\nmaterial = \"Wall\"\n";
        out.close();
        CHECK_THROWS_WITH(static_cast<void>(builder.build(path)), doctest::Contains(diagnostic));
    }

    RelayCore::BlockoutLevel overflow;
    overflow.solids.push_back({{0.0F, 0.0F, 0.0F}, {std::numeric_limits<float>::infinity(), 1.0F, 1.0F}});
    CHECK_THROWS_WITH(
        static_cast<void>(builder.build(std::move(overflow), path)),
        doctest::Contains("non-finite bounds")
    );
}

TEST_CASE("disk sessions still validate generated static prop colliders")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto path = temp.path() / "invalid-prop.toml";
    std::ofstream out{path};
    REQUIRE(out.is_open());
    out << "[[entity]]\nclassname = \"prop_static\"\norigin = [0, 0, 0]\n"
        << "model = \"models/fixture.rcmodel\"\ncollision_mins = [0, 0, 0]\n"
        << "collision_maxs = [1e20, 1, 1e20]\ncollision_material = \"Wall\"\n";
    out.close();

    RelayCore::core::GameplayConfig config;
    config.level_path = path.string();
    CHECK_THROWS_WITH(
        static_cast<void>(RelayGame::LevelSessionBuilder{config}.build()),
        doctest::Contains("prop collider at index 0: ")
    );
}

TEST_CASE("session interactions retain authored indices and exclude mission-only aliases")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::BlockoutLevel level;
    level.entities = {
        {.classname = "gameplay_entity", .properties = {{"kind", "door"}, {"targetname", "gate"}}},
        {.classname = "mission_step",
         .properties = {{"kind", "door"}, {"targetname", "objective_only"}, {"target", "gate"}}},
        {.classname = "custom_interaction",
         .properties = {{"kind", "panel"}, {"targetname", "switch"}, {"target", "gate"}}}
    };
    const RelayCore::core::GameplayConfig config;
    const auto session = RelayGame::LevelSessionBuilder{config}.build(level, "mission-alias.toml");
    REQUIRE(session.mission_definition.steps.size() == 1);
    CHECK(session.mission_definition.steps[0].kind == RelayGame::MissionStepKind::DoorOpened);
    CHECK(session.mission_definition.steps[0].target == "gate");
    CHECK(session.level.entities[1].properties.at("kind") == "door");
    REQUIRE(session.doors.size() == 1);
    CHECK(session.doors[0].authored_entity_index == 0);
    REQUIRE(session.usables.size() == 1);
    CHECK(session.usables[0].authored_entity_index == 2);
    const auto* handle = session.runtime_registry.find_usable(0);
    REQUIRE(handle != nullptr);
    CHECK(handle->authored_entity_index == 2);
}

TEST_CASE("session validation rejects non-finite entity properties")
{
    RelayCore::core::GameplayConfig config{};
    RelayGame::LevelSessionBuilder builder{config};
    RelayCore::BlockoutLevel level;
    level.entities.push_back({.classname = "trigger", .properties = {{"kind", "trigger"}, {"width", "nan"}}});
    CHECK_THROWS_WITH(
        static_cast<void>(builder.build(level, "invalid-trigger.toml")),
        doctest::Contains("property 'width'")
    );

    level.entities.clear();
    level.entities.push_back(
        {.classname = "audio_zone", .properties = {{"size", "2 2 2"}, {"loop", "audio/ambient.wav"}, {"volume", "inf"}}}
    );
    CHECK_THROWS_WITH(
        static_cast<void>(builder.build(level, "invalid-audio.toml")),
        doctest::Contains("audio_zone.volume")
    );

    level.entities.clear();
    level.entities.push_back({.classname = "gameplay_entity", .properties = {{"kind", "door"}, {"targetname", "gate"}}}
    );
    level.entities.push_back(
        {.classname = "gameplay_entity", .properties = {{"kind", "panel"}, {"target", "gate"}, {"use_radius", "nan"}}}
    );
    CHECK_THROWS_WITH(
        static_cast<void>(builder.build(level, "invalid-radius.toml")),
        doctest::Contains("property 'use_radius'")
    );

    level.entities.clear();
    level.entities.push_back({.classname = "player_spawn", .origin = {std::numeric_limits<float>::infinity(), 0, 0}});
    CHECK_THROWS_WITH(
        static_cast<void>(builder.build(level, "invalid-origin.toml")),
        doctest::Contains("non-finite transform")
    );
}

TEST_CASE("level session builder resolves mission retry entries and rejects unsafe poses")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::GameplayConfig config;
    const RelayGame::LevelSessionBuilder builder{config};
    RelayCore::BlockoutLevel level;
    level.entities.push_back({.classname = "mission_step", .properties = {{"kind", "zone"}, {"retry_entry", "retry"}}});
    CHECK_THROWS_WITH(
        static_cast<void>(builder.build(level, "retry.toml")),
        doctest::Contains("does not name a level_entry")
    );
    level.entities.push_back(
        {.classname = "level_entry",
         .origin = {2, .01F, 2},
         .angles = {180, 15, 0},
         .has_angles = true,
         .properties = {{"targetname", "retry"}}}
    );
    const auto session = builder.build(level, "retry.toml");
    REQUIRE(session.retry_spawns.size() == 1);
    CHECK(session.retry_spawns[0].completed_steps == 1);
    CHECK(session.retry_spawns[0].position == level.entities[1].origin);
    REQUIRE(session.retry_spawns[0].view_angles);
    CHECK(session.retry_spawns[0].view_angles->x == doctest::Approx(glm::radians(-90.0F)));
    CHECK(session.retry_spawns[0].view_angles->y == doctest::Approx(glm::radians(15.0F)));

    SUBCASE("empty reference")
    {
        level.entities[0].properties["retry_entry"] = "";
        CHECK_THROWS_WITH(
            static_cast<void>(builder.build(level, "retry.toml")),
            doctest::Contains("must name a level_entry")
        );
    }
    SUBCASE("duplicate entry")
    {
        level.entities.push_back(level.entities[1]);
        CHECK_THROWS_WITH(
            static_cast<void>(builder.build(level, "retry.toml")),
            doctest::Contains("Duplicate entity targetname: retry")
        );
    }
    SUBCASE("solid")
    {
        level.solids.push_back({{1, 0, 1}, {3, 2, 3}});
        CHECK_THROWS_WITH(
            static_cast<void>(builder.build(level, "retry.toml")),
            doctest::Contains("intersects solid geometry")
        );
    }
    SUBCASE("door travel")
    {
        level.entities.push_back(
            {.classname = "gameplay_entity",
             .origin = {4, 1, 2},
             .properties = {{"kind", "door"}, {"targetname", "gate"}, {"size", "1 2 1"}, {"move_offset", "-4 0 0"}}}
        );
        CHECK_THROWS_WITH(
            static_cast<void>(builder.build(level, "retry.toml")),
            doctest::Contains("intersects door geometry")
        );
    }
    SUBCASE("exit")
    {
        level.entities.push_back(
            {.classname = "level_exit",
             .origin = {2, 0, 2},
             .properties = {{"next_map", "./next.toml"}, {"next_entry", "in"}, {"size", "2 2 2"}}}
        );
        CHECK_THROWS_WITH(
            static_cast<void>(builder.build(level, "retry.toml")),
            doctest::Contains("overlaps a level_exit")
        );
    }
    SUBCASE("native collision")
    {
        const std::array triangles{RelayCore::physics::PhysicsTriangle{{1, 0, 2}, {3, 0, 2}, {2, 3, 2}}};
        const std::array meshes{
            RelayCore::physics::PhysicsMesh{triangles, {RelayCore::physics::WorldObjectKind::CollisionMesh, 0}}
        };
        CHECK_THROWS_WITH(
            static_cast<void>(builder.build_physics_fixture(level, "retry.toml", meshes)),
            doctest::Contains("intersects native collision geometry")
        );
    }
}

TEST_CASE("level session builder applies authored spawn view angles")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path path = temp.path() / "relaycore_level_session_builder_spawn_angles.toml";

    {
        std::ofstream out{path, std::ios::trunc};
        REQUIRE(out.is_open());
        out << "[[solid]]\n";
        out << "origin = [0.0, 0.0, 0.0]\n";
        out << "size = [4.0, 0.2, 4.0]\n";
        out << "material = \"Floor\"\n\n";
        out << "[[entity]]\n";
        out << "classname = \"player_spawn\"\n";
        out << "origin = [1.0, 0.25, -2.0]\n";
        out << "angles = [180.0, 15.0, 0.0]\n";
    }

    RelayCore::core::GameplayConfig config{};
    config.level_path = path.string();
    RelayGame::LevelSessionBuilder builder{config};
    const RelayGame::LevelSession session = builder.build();

    CHECK(session.level_path == path);
    CHECK(session.spawn_position.x == doctest::Approx(1.0F));
    CHECK(session.spawn_position.y == doctest::Approx(0.25F));
    CHECK(session.spawn_position.z == doctest::Approx(-2.0F));
    REQUIRE(session.spawn_view_angles.has_value());
    CHECK(spawn_angles_nearly_equal(session.spawn_view_angles->x, -1.5707963268F));
    CHECK(spawn_angles_nearly_equal(session.spawn_view_angles->y, 0.2617993951F));

    std::filesystem::remove(path);
    RelayCore::log::shutdown();
}

TEST_CASE("level session builder rotates module spawn yaw while preserving pitch")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto path = temp.path() / "rotated_spawn.toml";

    for (const int rotation : {0, 90, 180, 270, -90, 450})
    {
        CAPTURE(rotation);
        {
            std::ofstream out{path};
            REQUIRE(out.is_open());
            out << "[[module_template]]\nname = \"spawn_room\"\n"
                   "solids = [{ origin = [0, -0.1, 0], size = [4, 0.2, 4], material = \"Floor\" }]\n"
                   "entities = [{ classname = \"player_spawn\", origin = [0, 0, 0], angles = [180, 15, 0] }]\n"
                   "[[module_instance]]\ntemplate = \"spawn_room\"\nrotation_y = "
                << rotation << '\n';
        }
        RelayCore::core::GameplayConfig config{};
        config.level_path = path.string();
        const auto session = RelayGame::LevelSessionBuilder{config}.build();
        REQUIRE(session.spawn_view_angles.has_value());
        const float normalized_rotation = static_cast<float>((rotation % 360 + 360) % 360);
        const float expected_yaw = glm::radians(90.0F - (180.0F + normalized_rotation));
        CHECK(spawn_angles_nearly_equal(session.spawn_view_angles->x, expected_yaw));
        CHECK(spawn_angles_nearly_equal(session.spawn_view_angles->y, glm::radians(15.0F)));
    }
}

TEST_CASE("level session builder collects authoring overlap warnings")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path path = temp.path() / "relaycore_level_session_builder_warnings.toml";

    {
        std::ofstream out{path, std::ios::trunc};
        REQUIRE(out.is_open());
        out << "[[solid]]\n";
        out << "origin = [0.0, -0.1, 0.0]\n";
        out << "size = [8.0, 0.2, 8.0]\n";
        out << "material = \"Floor\"\n\n";
        out << "[[entity]]\n";
        out << "classname = \"gameplay_entity\"\n";
        out << "kind = \"door\"\n";
        out << "origin = [0.0, 1.2, 2.0]\n";
        out << "size = [2.0, 2.4, 0.2]\n";
        out << "targetname = \"door_a\"\n\n";
        out << "[[entity]]\n";
        out << "classname = \"gameplay_entity\"\n";
        out << "kind = \"trigger\"\n";
        out << "origin = [0.0, 1.2, 2.0]\n";
        out << "size = [2.4, 2.4, 0.8]\n";
        out << "target = \"door_a\"\n";
        out << "action = \"activate_target\"\n";
    }

    RelayCore::core::GameplayConfig config{};
    config.level_path = path.string();
    RelayGame::LevelSessionBuilder builder{config};
    const RelayGame::LevelSession session = builder.build();

    REQUIRE(session.authoring_warnings.size() == 1);
    CHECK(session.authoring_warnings.front().message.find("Suspicious overlap between trigger") != std::string::npos);
    CHECK(session.authoring_warnings.front().primary_line > 0);
    CHECK(session.authoring_warnings.front().secondary_line > 0);

    std::filesystem::remove(path);
    RelayCore::log::shutdown();
}

TEST_CASE("level session builder collects unresolved authored target warnings")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const std::filesystem::path path = temp.path() / "relaycore_level_session_builder_unresolved_target.toml";

    {
        std::ofstream out{path, std::ios::trunc};
        REQUIRE(out.is_open());
        out << "[[solid]]\n";
        out << "origin = [0.0, -0.1, 0.0]\n";
        out << "size = [8.0, 0.2, 8.0]\n";
        out << "material = \"Floor\"\n\n";
        out << "[[entity]]\n";
        out << "classname = \"gameplay_entity\"\n";
        out << "kind = \"usable\"\n";
        out << "origin = [0.0, 1.0, 1.0]\n";
        out << "size = [0.4, 0.6, 0.2]\n";
        out << "label = \"Broken panel\"\n";
        out << "targetname = \"broken_panel\"\n";
        out << "target = \"missing_bulkhead\"\n";
        out << "action = \"activate_target\"\n";
    }

    RelayCore::core::GameplayConfig config{};
    config.level_path = path.string();
    RelayGame::LevelSessionBuilder builder{config};
    const RelayGame::LevelSession session = builder.build();

    REQUIRE(session.authoring_warnings.size() == 1);
    CHECK(
        session.authoring_warnings.front().message.find("Unresolved authored activate_target link") != std::string::npos
    );
    CHECK(session.authoring_warnings.front().message.find("missing_bulkhead") != std::string::npos);
    CHECK(session.authoring_warnings.front().primary_line > 0);
    CHECK(session.authoring_warnings.front().primary_column > 0);

    std::filesystem::remove(path);
    RelayCore::log::shutdown();
}


TEST_CASE("authoring warnings retain overlap order and binding consumer precedence")
{
    using RelayCore::gameplay::RuntimeDoor;
    using RelayCore::gameplay::RuntimeTrigger;
    using RelayGame::RuntimeBindingInfo;
    using RelayGame::RuntimeBindingKind;

    RelayCore::BlockoutLevel level;
    level.entities = {
        {.properties = {{"kind", "trigger"}, {"targetname", "first"}}},
        {.properties = {{"kind", "door"}, {"targetname", "gate"}}},
        {.properties = {{"kind", "trigger"}, {"targetname", "second"}}},
        {.properties = {{"kind", "trigger"}, {"targetname", "epsilon_touch"}}},
        {.classname = "world_effect", .properties = {{"required_target", "shared"}}},
        {.classname = "prop_static", .properties = {{"stop_target", "not_a_consumer"}}},
        {.classname = "containment_apparatus"},
    };
    level.entity_sources = {
        {.file_path = "level.toml", .line = 4, .column = 3},
        {.file_path = "prefab.toml",
         .line = 8,
         .column = 2,
         .placement_file_path = "level.toml",
         .placement_line = 20,
         .placement_column = 6},
        {.file_path = "level.toml", .line = 9, .column = 2},
    };

    const RelayCore::physics::Aabb box{{0, 0, 0}, {1, 1, 1}};
    const std::array doors{RuntimeDoor{.authored_entity_index = 1, .closed_bounds = box}};
    const std::array triggers{
        RuntimeTrigger{.authored_entity_index = 0, .bounds = box},
        RuntimeTrigger{.authored_entity_index = 2, .bounds = box},
        RuntimeTrigger{.authored_entity_index = 3, .bounds = {{1.0F - 0.001F, 0, 0}, {2, 1, 1}}},
    };
    const std::array bindings{
        RuntimeBindingInfo{.target = "shared", .resolved_target_count = 1},
        RuntimeBindingInfo{.target = "shared", .resolved_target_count = 2},
        RuntimeBindingInfo{.target = "shared"},
        RuntimeBindingInfo{.kind = RuntimeBindingKind::SignalTarget, .target = "shared"},
        RuntimeBindingInfo{.kind = RuntimeBindingKind::ChainTarget, .target = "mission"},
        RuntimeBindingInfo{.target = "not_a_consumer"},
        RuntimeBindingInfo{.target = "containment_engaged"},
    };
    RelayGame::MissionDefinition mission;
    mission.steps.push_back({.target = "mission"});

    const auto warnings = RelayGame::detail::collect_authoring_warnings(level, doors, triggers, bindings, mission);
    REQUIRE(warnings.size() == 6);
    CHECK(
        warnings[0].message
        == "Suspicious overlap between trigger trigger 'first' [entity 0] and door door 'gate' [entity 1]"
    );
    CHECK(warnings[0].source_bucket == "instanced");
    CHECK(warnings[0].primary_line == 4);
    CHECK(warnings[0].secondary_file_path == "level.toml");
    CHECK(warnings[0].secondary_line == 20);
    CHECK(warnings[0].secondary_column == 6);
    CHECK(
        warnings[1].message
        == "Suspicious overlapping triggers trigger 'first' [entity 0] and trigger 'second' [entity 2]"
    );
    CHECK(warnings[1].source_bucket == "direct");
    CHECK(warnings[2].primary_label == "trigger 'second' [entity 2]");
    CHECK(warnings[2].secondary_label == "door 'gate' [entity 1]");
    CHECK(
        warnings[3].message
        == "Ambiguous authored activate_target link: none -> 'shared' resolved to 2 runtime objects"
    );
    CHECK(
        warnings[4].message
        == "Unresolved authored signal_target link: none -> 'shared'"
           " has no runtime object, mission-step or environment consumer"
    );
    CHECK(warnings[5].message.find("'not_a_consumer'") != std::string::npos);
}
