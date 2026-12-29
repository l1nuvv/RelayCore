#include "relaycore/core/log.h"
#include "relaycore/core/paths.h"
#include "relaycore/render/camera.h"
#include "relaycore/render/render_authoring_config.h"
#include "relaycore/render/texture2d.h"
#include "relaycore/world/blockout_level.h"
#include "relaygame/world_scene_renderer.h"

#include <algorithm>
#include <array>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

TEST_CASE("pickup support height rejects malformed authored data")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::BlockoutLevel level;
    level.entities.push_back({.classname = "gameplay_entity", .properties = {{"kind", "pickup"}}});
    const auto authoring = RelayCore::render::load_default_render_authoring_config();
    const auto prepare = [&] {
        return RelayGame::build_prepared_world_scene_data(
            level,
            authoring,
            RelayCore::render::ColorPipelineMode::hardware_srgb
        );
    };
    CHECK_FALSE(prepare().pickup_surfaces[0].has_value());
    level.entities[0].properties["pickup_surface_y"] = "0.92";
    CHECK(*prepare().pickup_surfaces[0] == doctest::Approx(.92F));
    for (const auto* value : {"bench", "1.0junk", "nan", "inf"})
    {
        level.entities[0].properties["pickup_surface_y"] = value;
        CHECK_THROWS_WITH(prepare(), doctest::Contains("pickup_surface_y must be a finite height"));
    }
}

TEST_CASE("interactive panel presentation preserves authored roles and rejects unknown styles")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::BlockoutLevel level;
    for (const auto* kind : {"panel", "button", "terminal", "console"})
        level.entities.push_back({.classname = "gameplay_entity", .properties = {{"kind", kind}}});
    const auto authoring = RelayCore::render::load_default_render_authoring_config();
    const auto prepare = [&] {
        return RelayGame::build_prepared_world_scene_data(
            level,
            authoring,
            RelayCore::render::ColorPipelineMode::hardware_srgb
        );
    };
    using RelayGame::PanelPresentation;
    CHECK(
        prepare().panel_presentations
        == std::
            vector{PanelPresentation::Door, PanelPresentation::Door, PanelPresentation::Instrument, PanelPresentation::Instrument}
    );
    level.entities[0].properties["panel_style"] = "start";
    level.entities[2].properties["panel_style"] = "isolator";
    CHECK(
        prepare().panel_presentations
        == std::
            vector{PanelPresentation::Start, PanelPresentation::Door, PanelPresentation::Isolator, PanelPresentation::Instrument}
    );
    for (const auto [style, expected] :
         {std::pair{"rotary", PanelPresentation::Rotary},
          std::pair{"bridge", PanelPresentation::Bridge},
          std::pair{"starter", PanelPresentation::Starter},
          std::pair{"breaker", PanelPresentation::Breaker},
          std::pair{"rocker", PanelPresentation::Rocker},
          std::pair{"valve", PanelPresentation::Valve},
          std::pair{"emergency", PanelPresentation::Emergency}})
    {
        level.entities[0].properties["panel_style"] = style;
        CHECK(prepare().panel_presentations[0] == expected);
    }
    level.entities[0].properties["panel_style"] = "strat";
    CHECK_THROWS_WITH_AS(
        prepare(),
        doctest::Contains("gameplay_entity #0: unknown panel_style; got 'strat'"),
        std::runtime_error
    );
}

TEST_CASE("render authoring config loads shipped material and light contract")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const RelayCore::render::RenderAuthoringConfig config = RelayCore::render::load_default_render_authoring_config();

    CHECK(config.source_path.filename() == "render_authoring.toml");
    CHECK(RelayCore::render::material_authoring(config, RelayCore::SurfaceMaterial::Glass).transparent);
    CHECK(
        RelayCore::render::material_authoring(config, RelayCore::SurfaceMaterial::WallPanel).render_profile
        == RelayCore::render::MaterialRenderProfile::Default
    );
    CHECK(RelayCore::render::material_authoring(config, RelayCore::SurfaceMaterial::WallPanel).atlas_mix == 1.0F);
    const auto& matte = RelayCore::render::material_authoring(config, RelayCore::SurfaceMaterial::Matte);
    CHECK(matte.atlas_mix == 0.0F);
    CHECK(matte.render_profile == RelayCore::render::MaterialRenderProfile::Default);
    CHECK_FALSE(matte.transparent);
    CHECK(config.render_light.max_radius == doctest::Approx(48.0F));
    CHECK(config.lighting.local_light_gain == doctest::Approx(2.0F));
}

TEST_CASE("render authoring config rejects duplicate material entries")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const std::filesystem::path temp_path = temp.path() / "relaycore_render_authoring_duplicate.toml";

    {
        std::ofstream out{temp_path, std::ios::trunc};
        REQUIRE(out.is_open());
        out << "[[materials]]\n";
        out << "name = \"floor\"\n";
        out << "[[materials]]\n";
        out << "name = \"floor\"\n";
    }

    const auto load_config = [&temp_path]() {
        static_cast<void>(RelayCore::render::load_render_authoring_config(temp_path));
    };
    CHECK_THROWS_WITH_AS(
        load_config(),
        doctest::Contains("Duplicate render authoring material entry"),
        std::runtime_error
    );
}

TEST_CASE("render authoring config rejects transparent non-glass materials")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const std::filesystem::path temp_path = temp.path() / "relaycore_render_authoring_invalid_transparent.toml";

    {
        std::ofstream out{temp_path, std::ios::trunc};
        REQUIRE(out.is_open());
        out << "[[materials]]\n";
        out << "name = \"wall\"\n";
        out << "transparent = true\n";
    }

    const auto load_config = [&temp_path]() {
        static_cast<void>(RelayCore::render::load_render_authoring_config(temp_path));
    };
    CHECK_THROWS_WITH_AS(
        load_config(),
        doctest::Contains("may only use transparent=true with profile=glass"),
        std::runtime_error
    );
}

TEST_CASE("render authoring config rejects light strip materials without emissive contract")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const std::filesystem::path temp_path = temp.path() / "relaycore_render_authoring_invalid_light_strip.toml";

    {
        std::ofstream out{temp_path, std::ios::trunc};
        REQUIRE(out.is_open());
        out << "[[materials]]\n";
        out << "name = \"light_strip\"\n";
        out << "emissive_strength = 0.0\n";
    }

    const auto load_config = [&temp_path]() {
        static_cast<void>(RelayCore::render::load_render_authoring_config(temp_path));
    };
    CHECK_THROWS_WITH_AS(load_config(), doctest::Contains("requires emissive_strength > 0"), std::runtime_error);
}

TEST_CASE("render authoring config rejects render light defaults outside configured bounds")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const std::filesystem::path temp_path = temp.path() / "relaycore_render_authoring_invalid_render_light.toml";

    {
        std::ofstream out{temp_path, std::ios::trunc};
        REQUIRE(out.is_open());
        out << "[render_light]\n";
        out << "default_radius = 64.0\n";
    }

    const auto load_config = [&temp_path]() {
        static_cast<void>(RelayCore::render::load_render_authoring_config(temp_path));
    };
    CHECK_THROWS_WITH_AS(
        load_config(),
        doctest::Contains("default_radius inside [min_radius, max_radius]"),
        std::runtime_error
    );
}

TEST_CASE("scene preparation can omit unused turret models without retaining stale resources")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    using namespace RelayCore::render;
    using RelayGame::WorldSceneRenderer;
    const RelayCore::BlockoutLevel level;
    const auto data = RelayGame::build_prepared_world_scene_data(
        level,
        load_default_render_authoring_config(),
        ColorPipelineMode::hardware_srgb
    );
    StaticModelCache models;
    WorldSceneRenderer scene;

    scene.initialize(data, models);
    const auto preloaded = scene.resource_items().size();
    scene.initialize(data, models, WorldSceneRenderer::TurretAssets::Unneeded);
    CHECK(scene.resource_items().size() + 3 == preloaded);

    const std::array turrets{RelayCore::gameplay::RuntimeTurret{}};
    const PerspectiveCamera camera;
    CHECK_THROWS_WITH_AS(
        scene.prepare_render_queue(camera, 0, {}, turrets, {}, -1, {}, false),
        "Turret render items require preloaded turret assets",
        std::logic_error
    );

    scene.initialize(data, models, WorldSceneRenderer::TurretAssets::Preload);
    CHECK(scene.resource_items().size() == preloaded);
    CHECK_NOTHROW(scene.prepare_render_queue(camera, 0, {}, turrets, {}, -1, {}, false));
}

TEST_CASE("a live rover's visual contact pulse and wheel placement follow its separate parts")
{
    using namespace RelayCore::render;
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayCore::BlockoutLevel level;
    auto data = RelayGame::build_prepared_world_scene_data(
        level,
        load_default_render_authoring_config(),
        ColorPipelineMode::hardware_srgb
    );
    data.has_enemies = true;
    StaticModelCache models;
    RelayGame::WorldSceneRenderer scene;
    scene.initialize(data, models, RelayGame::WorldSceneRenderer::TurretAssets::Unneeded);

    std::array<std::filesystem::path, 5> paths;
    paths[0] = RelayCore::core::asset_path("models/security_rover_body.obj");
    for (std::size_t i = 1; i < paths.size(); ++i)
        paths[i] = RelayCore::core::asset_path("models/security_rover_wheel_" + std::to_string(i - 1) + ".obj");
    const auto parts =
        models.load_obj_group(paths, RelayCore::core::asset_path("models/security_rover.bmp"), TextureEncoding::srgb);
    const auto prepared = scene.resource_items();
    const PerspectiveCamera camera;
    std::array<RelayGame::RuntimeEnemy, 1> rover;
    SUBCASE("tyres stay on the floor throughout a tread interval")
    {
        rover[0].state.position = {0, .75F, 0};
        for (float angle : {0.F, .10F, .19635F})
        {
            rover[0].presentation.wheel_angles.fill(angle);
            scene.prepare_render_queue(camera, 0, {}, {}, {}, -1, {}, false, {}, {}, {}, rover);
            const auto draws = scene.render_items();
            for (std::size_t i = 1; i < parts.size(); ++i)
            {
                CAPTURE(angle);
                CAPTURE(i);
                const auto item = std::ranges::find(draws, &parts[i]->mesh, &RenderItem::mesh);
                REQUIRE(item != draws.end());
                const auto& vertices = item->mesh->cpu_data()->vertices;
                REQUIRE_FALSE(vertices.empty());
                const auto height = [&](const ColorVertex& vertex) {
                    return (item->model_matrix * glm::vec4{vertex.position, 1}).y;
                };
                const auto contact = std::ranges::min_element(vertices, {}, height);
                CHECK(height(*contact) == doctest::Approx(rover[0].state.position.y).epsilon(.002));
            }
        }
    }
    SUBCASE("the pulse covers the separate wheels and expires together")
    {
        rover[0].hit_feedback.normal = {0, 1, 0};
        for (const bool hit : {false, true, false})
        {
            rover[0].hit_feedback.remaining_seconds = hit ? RelayCore::gameplay::actor_hit_seconds : 0.0F;
            scene.prepare_render_queue(camera, 0, {}, {}, {}, -1, {}, false, {}, {}, {}, rover);
            const auto draws = scene.render_items();
            const auto body = std::ranges::find(draws, &parts.front()->mesh, &RenderItem::mesh);
            REQUIRE(body != draws.end());
            CHECK((body->emissive_factor != glm::vec3{0}) == hit);
            for (const auto& part : parts)
            {
                const auto item = std::ranges::find(draws, &part->mesh, &RenderItem::mesh);
                REQUIRE(item != draws.end());
                CHECK(item->emissive_factor == body->emissive_factor);
                CHECK(std::ranges::any_of(prepared, [&](const RenderItem& resource) {
                    return resource.mesh == item->mesh && resource.diffuse_texture == item->diffuse_texture
                           && resource.emissive_factor == body->emissive_factor;
                }));
            }
        }
    }
}

TEST_CASE("static prop draws follow the installed scene and color mode")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    using namespace RelayCore::render;

    RelayGame::PreparedWorldSceneData data;
    data.props.emplace_back();
    auto& prop = data.props.front();
    StaticModelCache models;
    RelayGame::WorldSceneRenderer scene;
    PerspectiveCamera camera;
    const auto verify = [&](const char* model_path, ColorPipelineMode mode, TextureEncoding encoding, bool shadow) {
        data.color_pipeline_mode = mode;
        prop.model = RelayCore::core::asset_path(model_path);
        prop.transform[3].x += 2.0F;
        prop.casts_shadow = shadow;
        scene.initialize(data, models, RelayGame::WorldSceneRenderer::TurretAssets::Unneeded);
        const auto model = models.load(prop.model, encoding);
        for (const float time : {0.0F, 1.0F})
        {
            scene.prepare_render_queue(camera, time, {}, {}, {}, -1, {}, false);
            const auto draws = scene.render_items();
            REQUIRE(draws.size() == model->parts.size());
            for (std::size_t i = 0; i < draws.size(); ++i)
            {
                const auto& part = model->parts[i];
                CHECK(draws[i].mesh == &model->meshes[part.mesh]);
                CHECK(draws[i].model_matrix == prop.transform * part.transform);
                CHECK(draws[i].previous_model_matrix == draws[i].model_matrix);
                CHECK(draws[i].diffuse_texture == &model->materials[part.material].base_color);
                CHECK(draws[i].casts_shadow == shadow);
            }
        }
    };
    verify("models/service_key.rcmodel", ColorPipelineMode::hardware_srgb, TextureEncoding::srgb, false);
    verify("models/panel_door.rcmodel", ColorPipelineMode::legacy_gamma, TextureEncoding::linear, true);
    scene.shutdown();
    CHECK(scene.render_items().empty());
}

TEST_CASE("opaque shadow draw items retain the usual render queue defaults")
{
    using namespace RelayCore::render;
    const StaticColorMesh mesh;
    const Texture2D texture;
    glm::mat4 transform{1};
    transform[3].x = 3.0F;
    RenderQueue ordinary;
    RenderQueue shadow;
    ordinary.push(mesh, transform, RenderPass::Opaque, &texture, false);
    ordinary.push(mesh, glm::mat4{1}, RenderPass::Opaque, nullptr, true);
    shadow.push_opaque_shadow(mesh, transform, &texture, false);
    shadow.push_opaque_shadow(mesh, glm::mat4{1}, nullptr, true);

    REQUIRE(shadow.items().size() == ordinary.items().size());
    for (std::size_t i = 0; i < ordinary.items().size(); ++i)
    {
        const auto& expected = ordinary.items()[i];
        const auto& actual = shadow.items()[i];
        CHECK(actual.mesh == expected.mesh);
        CHECK(actual.model_matrix == expected.model_matrix);
        CHECK(actual.pass == expected.pass);
        CHECK(actual.diffuse_texture == expected.diffuse_texture);
        CHECK(actual.casts_directional_shadow == expected.casts_directional_shadow);
        CHECK(actual.casts_shadow == expected.casts_shadow);
        CHECK(actual.normal_texture == expected.normal_texture);
        CHECK(actual.normal_scale == expected.normal_scale);
        CHECK(actual.metallic_roughness == expected.metallic_roughness);
        CHECK(actual.metallic_roughness_map == expected.metallic_roughness_map);
        CHECK(actual.occlusion_texture == expected.occlusion_texture);
        CHECK(actual.occlusion_strength == expected.occlusion_strength);
        CHECK(actual.emissive_texture == expected.emissive_texture);
        CHECK(actual.emissive_factor == expected.emissive_factor);
        CHECK(actual.previous_model_matrix == expected.previous_model_matrix);
    }
}
