#include "relaycore/core/paths.h"
#include "relaycore/physics/collision.h"
#include "relaycore/physics/collision_asset.h"
#include "relaycore/render/static_model.h"
#include "relaycore/world/blockout_level.h"
#include "relaygame/game_world_runtime.h"
#include "relaygame/level_editor_document.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/static_props.h"

#include <algorithm>
#include <array>
#include <doctest/doctest.h>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"
#include "world_query_fixture.h"

TEST_CASE("world shotgun retains supplied geometry and shares native viewmodel materials")
{
    using namespace RelayCore::render;
    const auto world = read_model_asset(RelayCore::core::asset_path("models/shotgun_world.rcmodel"));
    const auto body = read_model_asset(RelayCore::core::asset_path("models/shotgun_view_body.rcmodel"));
    const auto pump = read_model_asset(RelayCore::core::asset_path("models/shotgun_view_pump.rcmodel"));
    std::size_t triangles = 0;
    for (const auto& part : world.parts)
        triangles += world.meshes[part.mesh].geometry.indices.size() / 3;
    CHECK(triangles == 1586);
    REQUIRE(world.materials.size() == 4);
    for (const auto& surface : world.materials)
    {
        const auto same_surface = [&](const auto& candidate) {
            return surface.base_color.width == candidate.base_color.width
                   && surface.base_color.height == candidate.base_color.height
                   && surface.base_color.pixels == candidate.base_color.pixels
                   && surface.metallic_roughness == candidate.metallic_roughness;
        };
        CHECK((std::ranges::any_of(body.materials, same_surface) || std::ranges::any_of(pump.materials, same_surface)));
    }
}

TEST_CASE("native lab shares model resources and preserves transformed props through editor save")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::GameplayConfig config;
    const auto path = RelayCore::core::asset_path("levels/native_lab.toml");
    const auto session = RelayGame::LevelSessionBuilder{config}.build(path);
    REQUIRE(session.authoring_warnings.empty());
    const auto props = RelayGame::build_static_props(session.level);
    REQUIRE(props.size() == 8);
    REQUIRE(session.level.prop_colliders.size() == props.size());
    RelayCore::render::StaticModelCache cache;
    for (const auto& prop : props)
    {
        CAPTURE(prop.model.string());
        REQUIRE(prop.collider.has_value());
        CHECK(prop.texture.empty());
        const auto model = cache.load(prop.model, RelayCore::render::TextureEncoding::srgb);
        CHECK(cache.load(prop.model, RelayCore::render::TextureEncoding::srgb) == model);
        CHECK(model->materials.size() >= 2);
        for (const auto& part : model->parts)
            for (const auto& vertex : model->meshes[part.mesh].cpu_data()->vertices)
            {
                const auto world = glm::vec3{prop.transform * part.transform * glm::vec4{vertex.position, 1}};
                CHECK(glm::all(glm::greaterThanEqual(world, prop.collider->mins - glm::vec3{.002F})));
                CHECK(glm::all(glm::lessThanEqual(world, prop.collider->maxs + glm::vec3{.002F})));
            }
    }
    RelayGame::LevelEditorDocument editor;
    editor.reset(session.level);
    CHECK(editor.validation_messages(path) == std::vector<std::string>{"Нет задания или зоны выхода."});
    const auto saved = temp.path() / "native_lab.toml";
    editor.save(saved);
    const auto roundtrip = RelayGame::LevelSessionBuilder{config}.build(saved);
    const auto saved_props = RelayGame::build_static_props(roundtrip.level);
    REQUIRE(saved_props.size() == props.size());
    for (std::size_t i = 0; i < props.size(); ++i)
    {
        CHECK(saved_props[i].model == props[i].model);
        CHECK(saved_props[i].transform == props[i].transform);
        CHECK(saved_props[i].collider->mins == props[i].collider->mins);
        CHECK(saved_props[i].collider->maxs == props[i].collider->maxs);
    }
}

TEST_CASE("native lab cabinet controls lighting and a traversable storage door")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const auto path = RelayCore::core::asset_path("levels/native_lab.toml");
    const RelayGame::LevelSessionBuilder builder{config.gameplay};
    auto session = builder.build(path);
    REQUIRE(session.doors.size() == 1);
    REQUIRE(session.usables.size() == 2);
    std::vector<RelayCore::physics::Aabb> world;
    for (const auto* solids : {&session.level.solids, &session.level.prop_colliders})
        for (const auto& solid : *solids)
            world.push_back({solid.mins, solid.maxs});
    for (const char* entry : {"entrance", "controls"})
        CHECK(RelayCore::physics::probe_ground(
            RelayCore::test::WorldQueryFixture{world},
            builder.build_at_entry(path, entry).spawn_position,
            {}
        ));
    const auto walk = [&](bool closed) {
        auto blockers = world;
        if (closed)
            blockers.push_back(RelayCore::gameplay::current_door_bounds(session.doors.front()));
        auto position = session.spawn_position;
        for (int tick = 0; tick < 600; ++tick)
            position = RelayCore::physics::move_and_collide(
                           RelayCore::test::WorldQueryFixture{blockers},
                           position,
                           {0, -.1F, 2},
                           1.0F / 120,
                           {},
                           true
            )
                           .position;
        return position;
    };
    CHECK(walk(true).z < 4.6F);
    CHECK(walk(false).z > 6.4F);
    RelayGame::GameWorldRuntime runtime;
    runtime.load_level_session(config, session);
    const auto power =
        std::ranges::find(runtime.usables(), "native_power_control", &RelayCore::gameplay::RuntimeUsable::name);
    REQUIRE(power != runtime.usables().end());
    static_cast<void>(runtime.debug_apply_usable_interaction(std::size_t(power - runtime.usables().begin())));
    CHECK(std::ranges::find(runtime.activated_target_ids(), "native_power") != runtime.activated_target_ids().end());
    const auto control =
        std::ranges::find(runtime.usables(), "storage_control", &RelayCore::gameplay::RuntimeUsable::name);
    REQUIRE(control != runtime.usables().end());
    static_cast<void>(runtime.debug_apply_usable_interaction(std::size_t(control - runtime.usables().begin())));
    CHECK(runtime.doors().front().state == RelayCore::gameplay::DoorState::Opening);
    const auto saved = runtime.capture_saved_game(0, false);
    RelayGame::GameWorldRuntime restored;
    restored.load_level_session(config, std::move(session));
    restored.restore_saved_game(saved);
    CHECK(restored.activated_target_ids() == runtime.activated_target_ids());
    CHECK(restored.doors().front().state == RelayCore::gameplay::DoorState::Opening);
}

TEST_CASE("B17 laboratory loads native graphics and keeps its inspection routes traversable")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::core::EngineConfig config;
    const auto path = RelayCore::core::asset_path("levels/occult_lab_b17.toml");
    const RelayGame::LevelSessionBuilder builder{config.gameplay};
    auto session = builder.build(path);
    REQUIRE(session.authoring_warnings.empty());
    REQUIRE(session.physics_fixture);
    const auto& world = *session.physics_fixture;
    for (const char* entry : {"entrance", "observation", "containment"})
        CHECK(RelayCore::physics::probe_ground(world, builder.build_at_entry(path, entry).spawn_position, {}));
    auto position = session.spawn_position;
    for (int tick = 0; tick < 600; ++tick)
        position = RelayCore::physics::move_and_collide(world, position, {0, -.1F, 2}, 1.0F / 120, {}, true).position;
    CHECK(position.z > 1.5F);
    RelayCore::render::StaticModelCache cache;
    for (const auto& prop : RelayGame::build_static_props(session.level))
    {
        CAPTURE(prop.model.string());
        const auto model = cache.load(prop.model, RelayCore::render::TextureEncoding::srgb);
        REQUIRE_FALSE(model->meshes.empty());
        if (prop.model.stem() == "lab_notes_board" || prop.model.stem() == "occult_research_board"
            || prop.model.stem() == "safety_notice")
            CHECK(std::ranges::any_of(model->materials, [](const auto& material) {
                return material.base_color.cpu_data()->width > 1;
            }));
    }
    RelayGame::LevelEditorDocument editor;
    editor.reset(session.level);
    CHECK(editor.validation_messages(path).empty());
    RelayGame::GameWorldRuntime runtime;
    runtime.load_level_session(config, std::move(session));
    REQUIRE(runtime.usables().size() == 1);
    REQUIRE(runtime.doors().size() == 1);
    CHECK(runtime.doors().front().state == RelayCore::gameplay::DoorState::Closed);
    std::vector<RelayCore::physics::WorldCollider> blockers;
    RelayCore::gameplay::collect_blocking_doors(runtime.doors(), blockers);
    REQUIRE_FALSE(blockers.empty());
    const RelayCore::physics::WorldQuery locked{world, blockers};
    CHECK(locked.raycast({-3.8F, 1.6F, -2}, {0, 0, -1}, 5.F));
    const auto walk_to = [&](RelayCore::physics::WorldQuery route, float x, float z) {
        for (int tick = 0; tick < 480; ++tick)
        {
            const glm::vec3 delta{x - position.x, 0, z - position.z};
            if (glm::length(delta) < .04F)
                break;
            const auto velocity = glm::normalize(delta) * 2.F + glm::vec3{0, -1, 0};
            position = RelayCore::physics::move_and_collide(route, position, velocity, 1.F / 120, {}, true).position;
            runtime.debug_update_mission(RelayCore::physics::make_player_aabb(position, .3F, 1.8F));
        }
        runtime.debug_set_player_position(position);
        REQUIRE(glm::distance(position, glm::vec3{x, .01F, z}) < .06F);
        REQUIRE(RelayCore::physics::probe_ground(route, position, {}));
    };
    walk_to(locked, 0, 3);
    walk_to(locked, 4.2F, 3);
    const auto eye = position + glm::vec3{0, 1.62F, 0};
    const auto focus = RelayCore::gameplay::find_focused_usable(
        eye,
        glm::normalize(runtime.usables().front().origin - eye),
        runtime.usables(),
        2.25F,
        .75F,
        locked
    );
    REQUIRE(focus.usable_index == 0);
    static_cast<void>(runtime.debug_apply_usable_interaction(0));
    CHECK(std::ranges::find(runtime.activated_target_ids(), "b17_isolated") != runtime.activated_target_ids().end());
    CHECK(runtime.doors().front().state == RelayCore::gameplay::DoorState::Opening);

    // Visiting the observation post after isolation must still lead through the west turn to C-19.
    auto doors = runtime.doors();
    for (int tick = 0; tick < 240; ++tick)
        static_cast<void>(RelayCore::gameplay::update_doors(1.F / 120, doors));
    blockers.clear();
    RelayCore::gameplay::collect_blocking_doors(doors, blockers);
    const RelayCore::physics::WorldQuery open{world, blockers};
    walk_to(open, 0, 3);
    walk_to(open, 0, -2);
    walk_to(open, -3.8F, -2);
    walk_to(open, -3.8F, -7);
    CHECK_FALSE(runtime.active_level_exit());
    walk_to(open, -9.3F, -7);
    CHECK(runtime.mission_status().completed);
    REQUIRE(runtime.active_level_exit());
    CHECK(runtime.active_level_exit()->destination.filename() == "containment_loop.toml");
}

TEST_CASE("B17 shallow native camera contact permits moving away but cannot pass another contact")
{
    using namespace RelayCore;
    using namespace RelayCore::physics;
    const auto camera = read_collision_asset(
        core::asset_path("collision/b17_observation_camera.rccollision"),
        "models/b17_observation_camera.rcmodel"
    );
    const std::array camera_mesh{PhysicsMesh{camera.triangles, {WorldObjectKind::CollisionMesh, 0}}};
    const PhysicsWorld camera_world{{}, camera_mesh};
    const WorldQuery camera_only{camera_world};
    const CollisionConfig config;

    // Reached on the normal return to the B-17 corridor; the leading leg stops travel on Z.
    const glm::vec3 shallow{-0.28734F, 0.001F, -3.27248F};
    const glm::vec3 near{-0.28665F, shallow.y, shallow.z};
    for (const auto& position : {shallow, near})
    {
        const auto away = camera_only.move_axis(position, config, 0, 0.03F);
        CHECK_FALSE(away.hit);
        CHECK(away.position_axis == doctest::Approx(position.x + 0.03F));
        const auto toward = camera_only.move_axis(position, config, 0, -0.03F);
        CHECK(toward.hit);
        CHECK(toward.position_axis == position.x);
    }
    const auto forward = camera_only.move_axis(shallow, config, 2, -0.03F);
    CHECK(forward.hit);
    CHECK(forward.position_axis == shallow.z);
    CHECK_FALSE(camera_only.move_axis(shallow, config, 2, 0.03F).hit);

    const glm::vec3 deep{-0.30F, shallow.y, shallow.z};
    const auto deep_away = camera_only.move_axis(deep, config, 0, 0.03F);
    CHECK(deep_away.hit);
    CHECK(deep_away.position_axis == deep.x);

    const auto wall = [](float x) {
        return std::array{
            PhysicsTriangle{{x, 0, -4}, {x, 2, -2}, {x, 2, -4}, SurfaceMaterial::Metal},
            PhysicsTriangle{{x, 0, -4}, {x, 0, -2}, {x, 2, -2}, SurfaceMaterial::Metal},
        };
    };
    const auto farther_wall = wall(0.06F);
    const std::array farther_meshes{
        camera_mesh.front(),
        PhysicsMesh{farther_wall, {WorldObjectKind::CollisionMesh, 1}}
    };
    const PhysicsWorld farther_world{{}, farther_meshes};
    const auto toward_other_mesh = WorldQuery{farther_world}.move_axis(shallow, config, 0, 0.15F);
    CHECK(toward_other_mesh.hit);
    CHECK(toward_other_mesh.position_axis > shallow.x);
    CHECK(toward_other_mesh.position_axis == doctest::Approx(0.06F - config.radius));

    const auto touching_wall = wall(0.0123F);
    const std::array touching_meshes{
        camera_mesh.front(),
        PhysicsMesh{touching_wall, {WorldObjectKind::CollisionMesh, 1}}
    };
    const PhysicsWorld touching_world{{}, touching_meshes};
    const auto toward_initial_contact = WorldQuery{touching_world}.move_axis(shallow, config, 0, 0.15F);
    CHECK(toward_initial_contact.hit);
    CHECK(toward_initial_contact.position_axis == shallow.x);
}
