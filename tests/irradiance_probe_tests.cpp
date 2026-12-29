#include "relaycore/core/paths.h"
#include "relaycore/render/bake_triangles.h"
#include "relaycore/render/irradiance_probes.h"
#include "relaycore/render/mesh.h"
#include "relaycore/render/model_asset.h"
#include "relaycore/world/blockout_loader.h"
#include "relaygame/world_irradiance.h"
#include "relaygame/world_scene_renderer.h"

#include <cmath>
#include <doctest/doctest.h>
#include <fstream>
#include <limits>
#include <utility>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

using namespace RelayCore::render;

TEST_CASE("irradiance probes preserve constant radiance and interpolate the grid")
{
    IrradianceProbeVolume volume{{{-1, -1, -1}, {1, 1, 1}, {2, 2, 2}, 64}, 0, {}};
    volume.probes.resize(8);
    for (auto& probe : volume.probes)
        probe[0] = glm::vec3{2, .4F, .1F} / .282094792F;
    for (const auto normal : {glm::vec3{1, 0, 0}, glm::vec3{0, 1, 0}, glm::vec3{0, 0, -1}})
    {
        const auto value = sample_irradiance_probes(volume, {}, normal);
        CHECK(value.x == doctest::Approx(2));
        CHECK(value.y == doctest::Approx(.4F));
        CHECK(value.z == doctest::Approx(.1F));
    }
    CHECK(sample_irradiance_probes(volume, {1.001F, 0, 0}, {0, 1, 0}) == glm::vec3{0});
    for (std::size_t i = 0; i < 8; ++i)
        volume.probes[i][0] = glm::vec3{static_cast<float>(i)} / .282094792F;
    CHECK(sample_irradiance_probes(volume, {}, {0, 1, 0}).x == doctest::Approx(3.5F));
    CHECK(sample_irradiance_probes(volume, {1, 1, 1}, {0, 1, 0}).x == doctest::Approx(7));
    CHECK(sample_irradiance_probes(volume, {-1, -1, -1}, {0, 1, 0}).x == doctest::Approx(0));
    volume.probes[0][3].x = 4;
    CHECK(sample_irradiance_probes(volume, {-1, -1, -1}, {1, 0, 0}).x > 1.9F);
    CHECK(sample_irradiance_probes(volume, {-1, -1, -1}, {-1, 0, 0}).x == 0);
}

TEST_CASE("irradiance bake transports colored diffuse light and respects opaque blockers")
{
    IrradianceBakeScene scene;
    scene.triangles = {
        {{-20, -1, -20}, {-20, -1, 20}, {20, -1, 20}, {.8F, 0, 0}},
        {{-20, -1, -20}, {20, -1, 20}, {20, -1, -20}, {.8F, 0, 0}}
    };
    scene.lights.push_back({{0, 1, 0}, {8, 8, 8}, 12});
    IrradianceProbeSettings settings{{-1, 0, -1}, {1, 2, 1}, {2, 2, 2}, 512};
    const auto open = bake_irradiance_probes(scene, settings);
    CHECK(irradiance_inputs_match(open, scene, settings));
    CHECK(open.probes == bake_irradiance_probes(scene, settings).probes);
    const auto bounce = sample_irradiance_probes(open, {0, .2F, 0}, {0, -1, 0});
    CHECK(bounce.x > .3F);
    CHECK(bounce.y == 0);
    CHECK(bounce.z == 0);
    CHECK(bounce.x > sample_irradiance_probes(open, {0, .2F, 0}, {0, 1, 0}).x);
    scene.triangles.push_back({{-20, 0, -20}, {-20, 0, 20}, {20, 0, 20}, {0, 0, 0}});
    scene.triangles.push_back({{-20, 0, -20}, {20, 0, 20}, {20, 0, -20}, {0, 0, 0}});
    CHECK(sample_irradiance_probes(bake_irradiance_probes(scene, settings), {0, .2F, 0}, {0, -1, 0}).x == 0);
    CHECK(open.source_signature != irradiance_source_signature(scene, settings));
    CHECK_FALSE(irradiance_inputs_match(open, scene, settings));
    scene.lights[0].radius = 0;
    CHECK_THROWS_WITH_AS(
        static_cast<void>(bake_irradiance_probes(scene, settings)),
        "irradiance light requires positive finite radius and nonnegative radiance",
        std::runtime_error
    );
}

TEST_CASE("irradiance bake reports a grid inside geometry without terminating")
{
    IrradianceBakeScene scene;
    const auto box = make_color_box_mesh_data();
    for (std::size_t i = 0; i < box.indices.size(); i += 3)
    {
        const auto vertex = [&](std::size_t offset) {
            return box.vertices.at(box.indices.at(i + offset)).position * 8.0F;
        };
        scene.triangles.push_back({vertex(0), vertex(1), vertex(2), glm::vec3{.5F}});
    }
    const IrradianceProbeSettings settings{{-1, -1, -1}, {1, 1, 1}, {3, 2, 4}, 256};
    CHECK_THROWS_WITH_AS(
        static_cast<void>(bake_irradiance_probes(scene, settings)),
        "irradiance probe is inside geometry; move grid bounds/dimensions",
        std::runtime_error
    );
}

TEST_CASE("irradiance products are deterministic versioned and reject malformed data")
{
    RelayCore::test::ScopedTempDirectory temp;
    IrradianceProbeVolume volume{{{-1, -1, -1}, {1, 1, 1}, {2, 2, 2}, 64}, 0x123456789abcdef0ULL, {}};
    volume.probes.resize(8);
    volume.probes[7][8] = {1, 2, 3};
    const auto path = temp.path() / "test.rcprobe";
    write_irradiance_probes(path, volume);
    const auto loaded = read_irradiance_probes(path);
    CHECK(loaded.source_signature == volume.source_signature);
    CHECK_FALSE(loaded.input_signature.has_value());
    CHECK(loaded.probes == volume.probes);
    const auto bytes = [](const auto& file) {
        std::ifstream input{file, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
    };
    const auto first = bytes(path);
    write_irradiance_probes(path, loaded);
    CHECK(first == bytes(path));
    {
        std::fstream output{path, std::ios::binary | std::ios::in | std::ios::out};
        output.seekp(4);
        output.put(3);
    }
    CHECK_THROWS_WITH(static_cast<void>(read_irradiance_probes(path)), "unsupported irradiance product version");
    volume.input_signature = 0xff0123456789abcdULL;
    write_irradiance_probes(path, volume);
    CHECK(read_irradiance_probes(path).input_signature == volume.input_signature);
    std::filesystem::resize_file(path, std::filesystem::file_size(path) - 1);
    CHECK_THROWS_WITH(static_cast<void>(read_irradiance_probes(path)), "truncated irradiance product");
    volume.probes[0][0].x = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS_WITH(write_irradiance_probes(path, volume), "irradiance SH coefficients must be finite");
    volume.settings.dimensions = {4, 4, 5};
    CHECK_THROWS_WITH(validate_irradiance_settings(volume.settings), "irradiance grid exceeds 64 probes");
}

TEST_CASE("probe preparation retains indexed geometry after releasing render-only meshlets")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "mesh.rcmodel";
    ModelAssetData model;
    auto& mesh = model.meshes.emplace_back().geometry;
    mesh.vertices = {
        {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}, 0, {0, 0}},
        {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 0, {1, 0}},
        {{0, 1, 0}, {0, 0, 1}, {0, 0, 1}, 0, {0, 1}}
    };
    mesh.indices = {0, 1, 2};
    model.materials.push_back({{1, 1, {255, 255, 255, 255}}});
    model.parts.push_back({0, 0, glm::mat4{1}});
    write_model_asset(path, model);
    REQUIRE_FALSE(read_lighting_model_asset(path).meshes[0].geometry.meshlets.clusters.empty());

    RelayGame::PreparedWorldSceneData scene;
    scene.color_pipeline_mode = ColorPipelineMode::hardware_srgb;
    RelayGame::StaticProp first;
    first.model = path;
    scene.props.push_back(first);
    first.transform[3] = {2, 3, 4, 1};
    scene.props.push_back(first);
    const auto baked = RelayGame::build_world_irradiance_scene(scene, RenderAuthoringConfig{});
    REQUIRE(baked.triangles.size() == 2);
    CHECK(baked.triangles[0].a == glm::vec3{0, 0, 0});
    CHECK(baked.triangles[0].b == glm::vec3{1, 0, 0});
    CHECK(baked.triangles[0].c == glm::vec3{0, 1, 0});
    CHECK(baked.triangles[0].diffuse == glm::vec3{1.F / 3.F});
    CHECK(baked.triangles[1].a == glm::vec3{2, 3, 4});
    CHECK(baked.triangles[1].b == glm::vec3{3, 3, 4});
    CHECK(baked.triangles[1].c == glm::vec3{2, 4, 4});
    CHECK(baked.triangles[1].diffuse == baked.triangles[0].diffuse);

    const RelayCore::BlockoutLevel level;
    const RenderAuthoringConfig authoring;
    const auto signature = RelayGame::world_probe_input_signatures(level, scene.props, authoring);
    const auto original_size = std::filesystem::file_size(path);
    const auto original_timestamp = std::filesystem::last_write_time(path);
    model.materials[0].base_color.pixels[0] = 128;
    write_model_asset(path, model);
    std::filesystem::last_write_time(path, original_timestamp);
    REQUIRE(std::filesystem::file_size(path) == original_size);
    const auto changed = RelayGame::world_probe_input_signatures(level, scene.props, authoring);
    CHECK(changed.irradiance != signature.irradiance);
    CHECK(changed.reflection != signature.reflection);
}

TEST_CASE("irradiance model failures follow authored prop order")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayGame::PreparedWorldSceneData scene;
    scene.props.resize(5);
    scene.props[0].model = temp.path() / "first.rcmodel";
    scene.props[1].model = temp.path() / "second.rcmodel";
    scene.props[2].model = scene.props[0].model;
    scene.props[3].model = temp.path() / "third.rcmodel";
    scene.props[4].model = temp.path() / "fourth.rcmodel";
    std::ofstream(scene.props[1].model, std::ios::binary) << "invalid";
    const auto authoring = load_default_render_authoring_config();
    CHECK_THROWS_WITH(
        static_cast<void>(RelayGame::build_world_irradiance_scene(scene, authoring)),
        doctest::Contains("first.rcmodel")
    );
    std::swap(scene.props[0], scene.props[1]);
    CHECK_THROWS_WITH(
        static_cast<void>(RelayGame::build_world_irradiance_scene(scene, authoring)),
        doctest::Contains("second.rcmodel")
    );
}

TEST_CASE("native irradiance products reject stale geometry lights and settings in either display mode")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto original = RelayCore::load_blockout_level(RelayCore::core::asset_path("levels/native_lab.toml"));
    const auto authoring = load_default_render_authoring_config();
    for (const auto mode : {ColorPipelineMode::legacy_gamma, ColorPipelineMode::hardware_srgb})
    {
        const auto prepared = RelayGame::build_prepared_world_scene_data(original, authoring, mode);
        REQUIRE(prepared.irradiance);
        CHECK(prepared.irradiance->probes.size() == 48);
    }
    SUBCASE("geometry")
    {
        auto level = original;
        level.solids[0].maxs.y += .02F;
        CHECK_THROWS_WITH(
            static_cast<void>(
                RelayGame::build_prepared_world_scene_data(level, authoring, ColorPipelineMode::hardware_srgb)
            ),
            doctest::Contains("stale irradiance product")
        );
    }
    SUBCASE("static light")
    {
        auto level = original;
        for (auto& entity : level.entities)
            if (entity.classname == "render_light" && !entity.properties.contains("required_target"))
                entity.origin.x += .1F;
        CHECK_THROWS_WITH(
            static_cast<void>(
                RelayGame::build_prepared_world_scene_data(level, authoring, ColorPipelineMode::hardware_srgb)
            ),
            doctest::Contains("stale irradiance product")
        );
    }
    SUBCASE("prop")
    {
        auto level = original;
        for (auto& entity : level.entities)
            if (entity.classname == "prop_static")
                entity.origin.x += .01F;
        CHECK_THROWS_WITH(
            static_cast<void>(
                RelayGame::build_prepared_world_scene_data(level, authoring, ColorPipelineMode::hardware_srgb)
            ),
            doctest::Contains("stale irradiance product")
        );
    }
    SUBCASE("grid settings")
    {
        auto level = original;
        level.entities[0].properties["rays"] = "512";
        CHECK_THROWS_WITH(
            static_cast<void>(
                RelayGame::build_prepared_world_scene_data(level, authoring, ColorPipelineMode::hardware_srgb)
            ),
            doctest::Contains("stale irradiance product")
        );
    }
    SUBCASE("dynamic light remains excluded")
    {
        auto level = original;
        for (auto& entity : level.entities)
            if (entity.classname == "render_light" && entity.properties.contains("required_target"))
                entity.origin.x += 1;
        CHECK_NOTHROW(static_cast<void>(
            RelayGame::build_prepared_world_scene_data(level, authoring, ColorPipelineMode::hardware_srgb)
        ));
    }
}

TEST_CASE("irradiance visibility keeps the first triangle on equal distance hits")
{
    IrradianceBakeScene scene;
    scene.triangles = {
        {{-20, -1, -20}, {-20, -1, 20}, {20, -1, 20}, {.8F, 0, 0}},
        {{-20, -1, -20}, {20, -1, 20}, {20, -1, -20}, {.8F, 0, 0}}
    };
    scene.lights.push_back({{0, 1, 0}, {8, 8, 8}, 12});
    const IrradianceProbeSettings settings{{-1, 0, -1}, {1, 2, 1}, {2, 2, 2}, 64};
    const auto reference = bake_irradiance_probes(scene, settings);
    auto duplicate = scene.triangles;
    for (auto& triangle : duplicate)
        triangle.diffuse = {0, 0, .8F};
    scene.triangles.insert(scene.triangles.end(), duplicate.begin(), duplicate.end());
    CHECK(bake_irradiance_probes(scene, settings).probes == reference.probes);
    std::swap(scene.triangles[0], scene.triangles[2]);
    std::swap(scene.triangles[1], scene.triangles[3]);
    CHECK_FALSE(bake_irradiance_probes(scene, settings).probes == reference.probes);
}

TEST_CASE("irradiance traversal respects grazing and capped hits for mixed and parallel directions")
{
    const std::vector<IrradianceTriangle> triangles{{{-2, -2, 1}, {2, -2, 1}, {-2, 2, 1}, {.8F, 0, 0}}};
    const detail::BakeTriangles<detail::ProbeBake::irradiance> visibility{triangles};
    for (const auto direction : {glm::vec3{1, -1, 1}, glm::vec3{-0.F, 0, 1}})
    {
        const auto origin = triangles[0].a - direction;
        float distance = std::numeric_limits<float>::infinity();
        CHECK(visibility.hit(origin, direction, distance) == &triangles[0]);
        CHECK(distance == 1.F);
        CHECK(visibility.hit(origin, direction, distance) == nullptr);
        CHECK(distance == 1.F);
    }
}

TEST_CASE("irradiance visibility preserves authored hit order across spatial leaves")
{
    IrradianceBakeScene scene;
    // The right-centred floor is authored first. Its overlapping left-centred
    // counterpart sorts into the first BVH leaf, with four distant triangles
    // on either side forcing the two floor triangles into separate leaves.
    scene.triangles.push_back({{-64, -1, -64}, {-64, -1, 64}, {256, -1, 0}, {.8F, 0, 0}});
    scene.triangles.push_back({{-256, -1, 0}, {64, -1, 64}, {64, -1, -64}, {.8F, 0, 0}});
    for (const float side : {-1.F, 1.F})
        for (int i = 0; i < 4; ++i)
        {
            const float x = side * (1024.F + 16.F * static_cast<float>(i));
            scene.triangles.push_back({{x, -1, 0}, {x, -1, 1}, {x + 1, -1, 0}, {.8F, 0, 0}});
        }
    scene.lights.push_back({{0, 1, 0}, {8, 8, 8}, 12});
    const IrradianceProbeSettings settings{{-1, 0, -1}, {1, 2, 1}, {2, 2, 2}, 64};
    const auto reference = bake_irradiance_probes(scene, settings);
    CHECK(sample_irradiance_probes(reference, {0, .2F, 0}, {0, -1, 0}).x > 0);
    // All lit floor points lie within the overlap. Equal-distance hits must
    // therefore retain the red authored triangle despite visiting blue first.
    scene.triangles[1].diffuse = {0, 0, .8F};
    CHECK(bake_irradiance_probes(scene, settings).probes == reference.probes);
    std::swap(scene.triangles[0], scene.triangles[1]);
    CHECK_FALSE(bake_irradiance_probes(scene, settings).probes == reference.probes);
}

TEST_CASE("irradiance batches match scalar triangles across short leaves and depth caps")
{
    // Odd counts exercise the final partial group. Coplanar duplicates test authored
    // order, and degenerate and nearly parallel faces must never mask a later hit.
    for (std::size_t count = 1; count <= 23; ++count)
    {
        std::vector<IrradianceTriangle> triangles;
        for (std::size_t i = 0; i < count; ++i)
        {
            const float z = 1.F + static_cast<float>(i % 3);
            IrradianceTriangle t{{-2, -2, z}, {2, -2, z}, {-2, 2, z}, {}};
            if (i % 5 == 0)
                t.c = t.b;
            triangles.push_back(t);
        }
        const detail::BakeTriangles<detail::ProbeBake::irradiance> visibility{triangles};
        const detail::BakeTriangles<detail::ProbeBake::irradiance> sparse{triangles, 0};
        for (const auto origin : {glm::vec3{-.5F, -.5F, 0.F}, glm::vec3{-2.F, -2.F, 0.F}, glm::vec3{4, 5, 0}})
            for (const auto d :
                 {glm::vec3{.25F, -.25F, 1},
                  glm::vec3{-.125F, .5F, 1},
                  glm::vec3{-0.F, 0, 1},
                  glm::vec3{1, 1, 1.e-12F},
                  glm::vec3{.25F, .25F, -1}})
                for (const float bound : {1.F, std::nextafter(1.F, 2.F), 3.F, std::numeric_limits<float>::infinity()})
                {
                    float expected = bound, distance = bound;
                    const IrradianceTriangle* first = nullptr;
                    for (const auto& t : triangles)
                        if (const float hit = detail::intersect(origin, d, t); hit < expected)
                        {
                            first = &t;
                            expected = hit;
                        }
                    REQUIRE(visibility.hit(origin, d, distance) == first);
                    REQUIRE(distance == expected);
                    distance = bound;
                    REQUIRE(sparse.hit(origin, d, distance) == first);
                    REQUIRE(distance == expected);
                }
    }
}
