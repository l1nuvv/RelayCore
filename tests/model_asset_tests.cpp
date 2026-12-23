#include "relaycore/core/paths.h"
#include "relaycore/render/authored_color.h"
#include "relaycore/render/model_asset.h"
#include "relaycore/render/render_authoring_config.h"
#include "relaycore/render/static_model.h"
#include "relaycore/render/shared_texture_images.h"
#include "relaygame/level_editor_document.h"
#include "relaygame/static_props.h"
#include "relaygame/world_irradiance.h"
#include "relaygame/world_scene_renderer.h"

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <fstream>
#include <glm/ext/matrix_transform.hpp>
#include <limits>

#include "scoped_temp_directory.h"

namespace
{
    using namespace RelayCore::render;
    auto triangle_model() -> ModelAssetData
    {
        ModelAssetData model;
        model.meshes.push_back(
            {{{{{0, 0, 0}, {1, 1, 1}, {0, 0, 1}, 0, {0, 0}},
               {{1, 0, 0}, {1, 1, 1}, {0, 0, 1}, 0, {1, 0}},
               {{0, 1, 0}, {1, 1, 1}, {0, 0, 1}, 0, {0, 1}}},
              {0, 1, 2}}}
        );
        model.materials.push_back({{1, 1, {40, 80, 160, 255}}});
        model.parts.push_back({0, 0, glm::translate(glm::mat4{1}, {3, 2, 1})});
        return model;
    }

    auto read_bytes(const std::filesystem::path& path) -> std::string
    {
        std::ifstream input(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(input), {}};
    }
} // namespace

TEST_CASE("native model product is deterministic and preserves geometry/material/transform")
{
    RelayCore::test::ScopedTempDirectory temporary;
    const auto path = temporary.path() / "model.rcmodel";
    auto source = triangle_model();
    source.meshes[0].has_tangents = true;
    for (auto& vertex : source.meshes[0].geometry.vertices)
        vertex.tangent = {1, 0, 0, -1};
    source.materials[0].normal = CpuRgbaTextureData{1, 1, {128, 190, 240, 42}};
    source.materials[0].normal_scale = .4F;
    source.materials[0].metallic_roughness = MetallicRoughness{.3F, .8F};
    source.materials[0].metallic_roughness_map = CpuRgbaTextureData{1, 1, {7, 80, 190, 42}};
    source.materials[0].occlusion = CpuRgbaTextureData{1, 1, {100, 3, 9, 2}};
    source.materials[0].occlusion_strength = .6F;
    source.materials[0].emissive = CpuRgbaTextureData{1, 1, {128, 192, 240, 7}};
    source.materials[0].emissive_factor = {.2F, .6F, .4F};
    write_model_asset(path, source);
    const auto first = read_bytes(path);
    const auto model = read_model_asset(path);
    CHECK(model.meshes[0].geometry.indices == source.meshes[0].geometry.indices);
    CHECK(model.meshes[0].geometry.vertices[1].uv == glm::vec2{1, 0});
    CHECK(model.materials[0].base_color.pixels == source.materials[0].base_color.pixels);
    CHECK(model.meshes[0].has_tangents);
    CHECK(model.meshes[0].geometry.vertices[1].tangent == glm::vec4{1, 0, 0, -1});
    CHECK(model.materials[0].normal->pixels == source.materials[0].normal->pixels);
    CHECK(model.materials[0].normal_scale == .4F);
    CHECK(model.materials[0].metallic_roughness == source.materials[0].metallic_roughness);
    CHECK(model.materials[0].metallic_roughness_map->pixels == source.materials[0].metallic_roughness_map->pixels);
    CHECK(model.materials[0].occlusion->pixels == source.materials[0].occlusion->pixels);
    CHECK(model.materials[0].occlusion_strength == .6F);
    CHECK(model.materials[0].emissive->pixels == source.materials[0].emissive->pixels);
    CHECK(model.materials[0].emissive_factor == source.materials[0].emissive_factor);
    CHECK(model.parts[0].transform[3] == glm::vec4{3, 2, 1, 1});

    const auto lighting = read_lighting_model_asset(path);
    REQUIRE(lighting.materials[0].metallic_roughness_map);
    CHECK(lighting.meshes[0].geometry.indices == source.meshes[0].geometry.indices);
    CHECK(lighting.parts[0].transform == source.parts[0].transform);
    CHECK(lighting.materials[0].base_color.pixels == source.materials[0].base_color.pixels);
    CHECK(lighting.materials[0].metallic_roughness == source.materials[0].metallic_roughness);
    CHECK(lighting.materials[0].metallic_roughness_map->pixels == source.materials[0].metallic_roughness_map->pixels);
    CHECK_FALSE(lighting.materials[0].normal);
    CHECK_FALSE(lighting.materials[0].occlusion);
    CHECK_FALSE(lighting.materials[0].emissive);
    write_model_asset(path, model);
    CHECK(read_bytes(path) == first);
    for (const auto length : {std::size_t{0}, std::size_t{19}, first.size() - 1})
    {
        std::ofstream(path, std::ios::binary).write(first.data(), static_cast<std::streamsize>(length));
        CHECK_THROWS_WITH_AS(
            static_cast<void>(read_model_asset(path)),
            doctest::Contains("model.rcmodel"),
            std::runtime_error
        );
    }
    auto changed = first;
    changed[4] = 7;
    std::ofstream(path, std::ios::binary).write(changed.data(), static_cast<std::streamsize>(changed.size()));
    CHECK_THROWS_WITH_AS(static_cast<void>(read_model_asset(path)), doctest::Contains("version"), std::runtime_error);
    std::ofstream(path, std::ios::binary).write((first + "x").data(), static_cast<std::streamsize>(first.size() + 1));
    CHECK_THROWS_WITH_AS(
        static_cast<void>(read_model_asset(path)),
        doctest::Contains("unexpected bytes"),
        std::runtime_error
    );
}

TEST_CASE("native writer preserves little-endian geometry and ordered meshlet records")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "packed.rcmodel";
    auto model = triangle_model();
    auto& geometry = model.meshes[0].geometry;
    geometry.vertices[0] = {{-2, 3, -4}, {.25F, .5F, .75F}, {0, 0, 1}, 0, {-.5F, 2}, {1, 0, 0, -1}};
    geometry.indices = {2, 0, 1};
    write_model_asset(path, model);
    const auto bytes = read_bytes(path);
    const auto word = [&](std::size_t offset) {
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < 4; ++i)
            value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes.at(offset + i))) << (8 * i);
        return value;
    };
    constexpr std::size_t vertices = 20 + 12;
    constexpr float first_vertex[]{-2, 3, -4, .25F, .5F, .75F, 0, 0, 1, 0, -.5F, 2, 1, 0, 0, -1};
    for (std::size_t i = 0; i < 16; ++i)
        CHECK(word(vertices + i * 4) == std::bit_cast<std::uint32_t>(first_vertex[i]));
    for (std::size_t i = 0; i < 3; ++i)
        CHECK(word(vertices + 3 * 64 + i * 4) == geometry.indices[i]);

    // Three counts, one cluster (range/mins/maxs), global vertex references and packed local corners.
    constexpr std::uint32_t meshlet_words
        []{1, 3, 1, 0, 0, 3, 1, 0xc0000000U, 0, 0xc0800000U, 0, 0x3f800000U, 0x40400000U, 0, 0, 2, 0, 1, 0x020100U};
    REQUIRE(bytes.size() >= sizeof(meshlet_words));
    for (std::size_t i = 0; i < std::size(meshlet_words); ++i)
        CHECK(word(bytes.size() - sizeof(meshlet_words) + i * 4) == meshlet_words[i]);
}

TEST_CASE("native writer protects prior products on validation and publication failure")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "kept.rcmodel";
    auto model = triangle_model();
    // Cross the scalar buffer size with an already-populated authored texture.
    auto& texture = model.materials[0].base_color;
    texture = {257, 65, std::vector<std::uint8_t>(257 * 65 * 4, 255)};
    for (std::size_t i = 0; i < texture.pixels.size(); i += 4)
        texture.pixels[i] = static_cast<std::uint8_t>((i / 4) % 251);
    write_model_asset(path, model);
    const auto original = read_bytes(path);
    REQUIRE(!original.empty());
    CHECK(read_model_asset(path).materials[0].base_color.pixels == texture.pixels);
    texture.pixels.back() = 0;
    CHECK_THROWS_WITH_AS(write_model_asset(path, model), doctest::Contains("must be opaque"), std::runtime_error);
    CHECK(read_bytes(path) == original);
    CHECK_FALSE(std::filesystem::exists(temp.path() / "kept.rcmodel.tmp"));

    texture.pixels.back() = 255;
    const auto occupied = temp.path() / "occupied.rcmodel";
    std::filesystem::create_directory(occupied);
    const auto marker = occupied / "previous";
    std::ofstream(marker) << "original";
    CHECK_THROWS_AS(write_model_asset(occupied, model), std::filesystem::filesystem_error);
    CHECK(read_bytes(marker) == "original");
    CHECK_FALSE(std::filesystem::exists(temp.path() / "occupied.rcmodel.tmp"));
}

TEST_CASE("lighting model reader validates normal maps even when throwing their pixels away")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "lighting.rcmodel";
    auto model = triangle_model();
    model.meshes[0].has_tangents = true;
    for (auto& vertex : model.meshes[0].geometry.vertices)
        vertex.tangent = {1, 0, 0, 1};
    CpuRgbaTextureData normal{257, 65, std::vector<std::uint8_t>(257 * 65 * 4, 255)};
    for (std::size_t i = 0; i < normal.pixels.size(); i += 4)
    {
        normal.pixels[i] = 128;
        normal.pixels[i + 1] = 128;
    }
    model.materials[0].normal = std::move(normal);
    write_model_asset(path, model);
    CHECK_FALSE(read_lighting_model_asset(path).materials[0].normal);

    auto bytes = read_bytes(path);
    const auto write = [&](const std::size_t length) {
        std::ofstream(path, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(length));
    };
    constexpr std::size_t normal_payload = 20 + 12 + 3 * 64 + 3 * 4 + 8 + 4 + 12;
    constexpr std::size_t second_chunk_blue = normal_payload + 64 * 1024 + 2;
    REQUIRE(bytes.size() > second_chunk_blue);
    bytes[second_chunk_blue] = 127;
    write(bytes.size());
    CHECK_THROWS_WITH_AS(
        static_cast<void>(read_lighting_model_asset(path)),
        doctest::Contains("normal-map texel"),
        std::runtime_error
    );
    CHECK_THROWS_WITH_AS(
        static_cast<void>(read_model_asset(path)),
        doctest::Contains("normal-map texel"),
        std::runtime_error
    );
    CHECK_THROWS_WITH_AS(
        static_cast<void>(read_model_bounds(path)),
        doctest::Contains("normal-map texel"),
        std::runtime_error
    );

    bytes[second_chunk_blue] = static_cast<char>(255);
    write(second_chunk_blue);
    CHECK_THROWS_WITH_AS(
        static_cast<void>(read_lighting_model_asset(path)),
        doctest::Contains("truncated"),
        std::runtime_error
    );

    CHECK_THROWS_WITH_AS(
        static_cast<void>(read_model_bounds(path)),
        doctest::Contains("truncated"),
        std::runtime_error
    );

    bytes[20] = 0; // The material still requires tangents even though its normal pixels were discarded.
    write(bytes.size());
    CHECK_THROWS_WITH_AS(
        static_cast<void>(read_lighting_model_asset(path)),
        doctest::Contains("requires tangents"),
        std::runtime_error
    );
    CHECK_THROWS_WITH_AS(
        static_cast<void>(read_model_bounds(path)),
        doctest::Contains("requires tangents"),
        std::runtime_error
    );
}

TEST_CASE("editor model bounds include all transformed parts and validate streamed base color")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "bounds.rcmodel";
    auto model = triangle_model();
    model.parts.push_back({0, 0, glm::translate(glm::mat4{1}, {-4, 8, 2})});
    auto& texture = model.materials[0].base_color;
    texture = {257, 65, std::vector<std::uint8_t>(257 * 65 * 4, 255)};
    write_model_asset(path, model);
    const auto bounds = read_model_bounds(path);
    CHECK((bounds.mins == glm::vec3{-4, 2, 1}));
    CHECK((bounds.maxs == glm::vec3{4, 9, 2}));

    // The last texel is in the tail after the first 64 KiB read.
    constexpr std::size_t base_offset = 20 + 12 + 3 * 64 + 3 * 4 + 8;
    auto bytes = read_bytes(path);
    bytes.at(base_offset + texture.pixels.size() - 1) = 0;
    std::ofstream(path, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    CHECK_THROWS_WITH_AS(static_cast<void>(read_model_bounds(path)), doctest::Contains("opaque"), std::runtime_error);
}

TEST_CASE("native model reader rejects truncated arrays and invalid decoded data")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "read arrays.rcmodel";
    write_model_asset(path, triangle_model());
    auto bytes = read_bytes(path);
    // V6 fixture: file header, mesh header, three vertices, three indices and base-color dimensions.
    constexpr std::size_t vertices = 20 + 12;
    constexpr std::size_t indices = vertices + 3 * 64;
    constexpr std::size_t rgba = indices + 3 * 4 + 8;
    REQUIRE(bytes.size() > rgba + 4);
    const auto write_prefix = [&](std::size_t length) {
        std::ofstream(path, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(length));
    };
    for (auto length : {indices - 1, indices + 11, rgba + 3, bytes.size() - 1})
    {
        CAPTURE(length);
        write_prefix(length);
        CHECK_THROWS_WITH_AS(
            static_cast<void>(read_model_asset(path)),
            doctest::Contains("truncated"),
            std::runtime_error
        );
    }
    bytes[rgba + 3] = 0;
    write_prefix(bytes.size());
    CHECK_THROWS_WITH_AS(static_cast<void>(read_model_asset(path)), doctest::Contains("opaque"), std::runtime_error);
    bytes[rgba + 3] = static_cast<char>(255);
    // Set the first position component to positive infinity in little-endian binary32.
    bytes[vertices + 2] = static_cast<char>(128);
    bytes[vertices + 3] = 127;
    write_prefix(bytes.size());
    CHECK_THROWS_WITH_AS(
        static_cast<void>(read_model_asset(path)),
        doctest::Contains("finite position"),
        std::runtime_error
    );
}

TEST_CASE("native model validation rejects invalid geometry/material/part before writing")
{
    const auto source = triangle_model();
    auto centimetres = source;
    centimetres.parts[0].transform = glm::scale(glm::mat4{1}, glm::vec3{.01F});
    CHECK_NOTHROW(validate_model_asset(centimetres));
    auto normal_mapped = source;
    normal_mapped.materials[0].normal = CpuRgbaTextureData{1, 1, {128, 128, 255, 255}};
    CHECK_THROWS_WITH_AS(
        validate_model_asset(normal_mapped),
        doctest::Contains("requires tangents"),
        std::runtime_error
    );
    normal_mapped.meshes[0].has_tangents = true;
    for (auto& vertex : normal_mapped.meshes[0].geometry.vertices)
        vertex.tangent = {1, 0, 0, 1};
    CHECK_NOTHROW(validate_model_asset(normal_mapped));
    normal_mapped.meshes[0].geometry.vertices[0].tangent.w = -1;
    CHECK_THROWS_WITH_AS(validate_model_asset(normal_mapped), doctest::Contains("handedness"), std::runtime_error);
    normal_mapped.meshes[0].geometry.vertices[0].tangent = {0, 0, 1, 1};
    CHECK_THROWS_WITH_AS(validate_model_asset(normal_mapped), doctest::Contains("perpendicular"), std::runtime_error);
    for (const auto value : {-1.0F, 1.01F, std::numeric_limits<float>::quiet_NaN()})
    {
        auto material = source;
        material.materials[0].metallic_roughness = MetallicRoughness{value, 0};
        CHECK_THROWS_WITH_AS(validate_model_asset(material), doctest::Contains("factors"), std::runtime_error);
        material.materials[0].metallic_roughness = MetallicRoughness{.5F, value};
        CHECK_THROWS_WITH_AS(validate_model_asset(material), doctest::Contains("factors"), std::runtime_error);
    }
    auto check = [&](const auto& corrupt) {
        auto model = source;
        corrupt(model);
        CHECK_THROWS_AS(validate_model_asset(model), std::runtime_error);
    };
    check([](auto& model) {
        model.meshes[0].geometry.indices[2] = 3;
    });
    check([](auto& model) {
        model.meshes[0].geometry.indices[2] = 1;
    });
    check([](auto& model) {
        model.meshes[0].geometry.vertices[0].position.x = std::numeric_limits<float>::quiet_NaN();
    });
    check([](auto& model) {
        model.meshes[0].geometry.vertices[0].normal = glm::vec3{0};
    });
    check([](auto& model) {
        model.materials[0].base_color.pixels.pop_back();
    });
    check([](auto& model) {
        model.materials[0].base_color.pixels[3] = 0;
    });
    check([](auto& model) {
        model.parts[0].mesh = 1;
    });
    check([](auto& model) {
        model.parts[0].material = 1;
    });
    check([](auto& model) {
        model.parts[0].transform[0][0] = 0;
    });
}

TEST_CASE("native cache keeps exact visual white and authored vertex colours")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "vertex-colours.rcmodel";
    auto model = triangle_model();
    auto& vertices = model.meshes[0].geometry.vertices;
    vertices[0].color = {1, 1, 1};
    vertices[1].color = {-0.0F, .0031308F, .36F};
    vertices[2].color = {1.0F, .0031309F, .9F};
    write_model_asset(path, model);
    StaticModelCache cache;
    const auto linear = cache.load(path, TextureEncoding::linear);
    const auto srgb = cache.load(path, TextureEncoding::srgb);
    REQUIRE(linear != srgb);
    CHECK(cache.load(path, TextureEncoding::linear) == linear);
    CHECK(cache.load(path, TextureEncoding::srgb) == srgb);
    const auto& legacy_vertices = linear->meshes[0].cpu_data()->vertices;
    const auto& hardware_vertices = srgb->meshes[0].cpu_data()->vertices;
    REQUIRE(legacy_vertices.size() == vertices.size());
    REQUIRE(hardware_vertices.size() == vertices.size());
    for (std::size_t i = 0; i < vertices.size(); ++i)
        for (int channel = 0; channel < 3; ++channel)
        {
            const auto v = vertices[i].color[channel];
            const float expected = v <= .0031308F ? v * 12.92F : 1.055F * std::pow(v, 1.0F / 2.4F) - .055F;
            const auto legacy_bits = std::bit_cast<std::uint32_t>(legacy_vertices[i].color[channel]);
            CHECK(legacy_bits == std::bit_cast<std::uint32_t>(expected));
            CHECK(std::bit_cast<std::uint32_t>(hardware_vertices[i].color[channel]) == std::bit_cast<std::uint32_t>(v));
        }
    CHECK(linear->mins == srgb->mins);
    CHECK(linear->maxs == srgb->maxs);
}

TEST_CASE("native model cache shares resources and keeps old owners through failed reload")
{
    RelayCore::test::ScopedTempDirectory temporary;
    const auto path = temporary.path() / "model.rcmodel";
    auto data = triangle_model();
    write_model_asset(path, data);
    StaticModelCache cache;
    const auto first = cache.load(path, TextureEncoding::srgb);
    CHECK(cache.load(path, TextureEncoding::srgb) == first);
    CHECK(first->mins == glm::vec3{3, 2, 1});
    CHECK(first->maxs == glm::vec3{4, 3, 1});
    CHECK(cache.load(path, TextureEncoding::linear) != first);
    RelayCore::BlockoutLevel level;
    RelayCore::EntitySpawnData entity;
    entity.classname = "prop_static";
    entity.properties = {{"model", path.generic_string()}};
    level.entities.push_back(entity);
    RelayGame::LevelEditorDocument editor;
    editor.reset(level);
    CHECK(editor.bounds({true, 0}).maxs.x == 4);
    data.parts.push_back({0, 0, glm::translate(glm::mat4{1}, {10, 0, 0})});
    write_model_asset(path, data);
    const auto second = cache.load(path, TextureEncoding::srgb);
    CHECK(second != first);
    CHECK(first->parts.size() == 1);
    CHECK(second->parts.size() == 2);
    editor.reset(level);
    CHECK(editor.bounds({true, 0}).maxs.x == 11);
    std::ofstream(path) << "broken";
    CHECK_THROWS(static_cast<void>(cache.load(path, TextureEncoding::srgb)));
    CHECK_THROWS(editor.reset(level));
    CHECK(editor.bounds({true, 0}).maxs.x == 11);
    CHECK(second->meshes[0].index_count() == 3);
    CHECK(first->materials[0].base_color.cpu_data()->pixels[2] == 160);
}

TEST_CASE("native static prop and editor use model bounds and embedded materials")
{
    RelayCore::BlockoutLevel level;
    RelayCore::EntitySpawnData entity;
    entity.classname = "prop_static";
    entity.properties = {{"model", "models/service_cylinder.rcmodel"}};
    level.entities.push_back(entity);
    const auto props = RelayGame::build_static_props(level);
    REQUIRE(props.size() == 1);
    CHECK(props[0].texture.empty());
    level.entities[0].properties["texture"] = "unused.bmp";
    CHECK_THROWS_WITH_AS(
        static_cast<void>(RelayGame::build_static_props(level)),
        doctest::Contains("remove texture"),
        std::runtime_error
    );
    RelayGame::LevelEditorDocument editor;
    editor.reset({});
    editor.add_model({3, 0, 5}, "models/service_cylinder.rcmodel", "");
    REQUIRE(editor.level().entities.size() == 1);
    CHECK_FALSE(editor.level().entities[0].properties.contains("texture"));
    editor.set_model_collision(true);
    const auto placed = RelayGame::build_static_props(editor.level());
    REQUIRE(placed[0].collider.has_value());
    CHECK(placed[0].collider->maxs.y == doctest::Approx(1.51).epsilon(.01));
}

TEST_CASE("native v3 product keeps scalar lighting without material maps")
{
    RelayCore::test::ScopedTempDirectory temporary;
    const auto path = temporary.path() / "v3.rcmodel";
    auto source = triangle_model();
    source.materials[0].metallic_roughness = MetallicRoughness{.3F, .8F};
    write_model_asset(path, source);
    auto bytes = read_bytes(path);
    bytes.resize(bytes.size() - 76); // v6 meshlet footer for one three-vertex triangle.
    bytes[4] = 3;
    // One material, no maps: v4 and v5 each add twenty bytes before the part.
    bytes.erase(bytes.size() - 72 - 40, 40);
    std::ofstream(path, std::ios::binary | std::ios::trunc)
        .write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const auto model = read_model_asset(path);
    CHECK(model.materials[0].metallic_roughness == source.materials[0].metallic_roughness);
    CHECK_FALSE(model.materials[0].metallic_roughness_map);
    CHECK_FALSE(model.materials[0].occlusion);
    CHECK_FALSE(model.materials[0].emissive);
    CHECK(model.materials[0].emissive_factor == glm::vec3{0});
}

TEST_CASE("native v4 product defaults to non-emissive materials")
{
    RelayCore::test::ScopedTempDirectory temporary;
    const auto path = temporary.path() / "v4.rcmodel";
    auto source = triangle_model();
    source.materials[0].occlusion = CpuRgbaTextureData{1, 1, {70, 0, 0, 255}};
    write_model_asset(path, source);
    auto bytes = read_bytes(path);
    bytes.resize(bytes.size() - 76);
    bytes[4] = 4;
    bytes.erase(bytes.size() - 72 - 20, 20);
    std::ofstream(path, std::ios::binary | std::ios::trunc)
        .write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const auto model = read_model_asset(path);
    CHECK(model.materials[0].occlusion->pixels == source.materials[0].occlusion->pixels);
    CHECK_FALSE(model.materials[0].emissive);
    CHECK(model.materials[0].emissive_factor == glm::vec3{0});
}

TEST_CASE("native emissive materials reject invalid factors and image payloads")
{
    auto model = triangle_model();
    for (const auto factor : {-1.F, 1.1F, std::numeric_limits<float>::quiet_NaN()})
    {
        model.materials[0].emissive_factor = {0, factor, 0};
        CHECK_THROWS_WITH_AS(validate_model_asset(model), doctest::Contains("emissive factor"), std::runtime_error);
    }
    model.materials[0].emissive_factor = {0, 1, 0};
    model.materials[0].emissive = CpuRgbaTextureData{1, 1, {0, 0, 0}};
    CHECK_THROWS_WITH_AS(validate_model_asset(model), doctest::Contains("byte count"), std::runtime_error);
}

TEST_CASE("native v4 material maps reject invalid dimensions, strengths and missing factors")
{
    auto model = triangle_model();
    auto& material = model.materials[0];
    material.metallic_roughness_map = CpuRgbaTextureData{1, 1, {1, 2, 3, 4}};
    CHECK_THROWS_WITH_AS(validate_model_asset(model), doctest::Contains("requires"), std::runtime_error);
    material.metallic_roughness = MetallicRoughness{.4F, .2F};
    CHECK_NOTHROW(validate_model_asset(model));
    material.metallic_roughness_map->height = 2;
    CHECK_THROWS_WITH_AS(validate_model_asset(model), doctest::Contains("byte count"), std::runtime_error);
    material.metallic_roughness_map->height = 1;
    material.occlusion = CpuRgbaTextureData{0, 1, {}};
    CHECK_THROWS_WITH_AS(validate_model_asset(model), doctest::Contains("dimensions"), std::runtime_error);
    material.occlusion = CpuRgbaTextureData{1, 1, {0, 3, 200, 11}};
    material.occlusion_strength = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS_WITH_AS(validate_model_asset(model), doctest::Contains("strength"), std::runtime_error);
}

TEST_CASE("native v1 product remains readable as a base-color-only model")
{
    constexpr std::string_view hex = "524d444c01000000010000000100000001000000030000000300000000000000"
                                     "00000000000000000000803f0000803f0000803f00000000000000000000803f"
                                     "0000000000000000000000000000803f00000000000000000000803f0000803f"
                                     "0000803f00000000000000000000803f000000000000803f0000000000000000"
                                     "0000803f000000000000803f0000803f0000803f00000000000000000000803f"
                                     "00000000000000000000803f0000000001000000020000000100000001000000"
                                     "2850a0ff00000000000000000000803f00000000000000000000000000000000"
                                     "0000803f000000000000000000000000000000000000803f0000000000004040"
                                     "000000400000803f0000803f";
    RelayCore::test::ScopedTempDirectory temporary;
    const auto path = temporary.path() / "v1.rcmodel";
    std::ofstream file(path, std::ios::binary);
    for (std::size_t i = 0; i < hex.size(); i += 2)
        file.put(static_cast<char>(std::stoi(std::string{hex.substr(i, 2)}, nullptr, 16)));
    file.close();
    const auto model = read_model_asset(path);
    CHECK_FALSE(model.meshes[0].has_tangents);
    CHECK_FALSE(model.materials[0].normal);
    CHECK(model.meshes[0].geometry.vertices[1].position == glm::vec3{1, 0, 0});
    CHECK(model.materials[0].base_color.pixels == std::vector<std::uint8_t>{40, 80, 160, 255});
    CHECK(model.parts[0].transform[3] == glm::vec4{3, 2, 1, 1});
}

TEST_CASE("native v2 normal product keeps its original lighting contract")
{
    constexpr std::string_view hex = "524d444c02000000010000000100000001000000010000000300000003000000"
                                     "0000000000000000000000000000803f0000803f0000803f0000000000000000"
                                     "0000803f0000000000000000000000000000803f00000000000000000000803f"
                                     "0000803f00000000000000000000803f0000803f0000803f0000000000000000"
                                     "0000803f000000000000803f000000000000803f00000000000000000000803f"
                                     "000000000000803f000000000000803f0000803f0000803f0000000000000000"
                                     "0000803f00000000000000000000803f0000803f00000000000000000000803f"
                                     "00000000010000000200000001000000010000002850a0ff0100000001000000"
                                     "cdcccc3e80bef0ff00000000000000000000803f000000000000000000000000"
                                     "000000000000803f000000000000000000000000000000000000803f00000000"
                                     "00004040000000400000803f0000803f";
    RelayCore::test::ScopedTempDirectory temporary;
    const auto path = temporary.path() / "v2.rcmodel";
    std::ofstream file(path, std::ios::binary);
    for (std::size_t i = 0; i < hex.size(); i += 2)
        file.put(static_cast<char>(std::stoi(std::string{hex.substr(i, 2)}, nullptr, 16)));
    file.close();
    const auto model = read_model_asset(path);
    CHECK_FALSE(model.materials[0].metallic_roughness);
    CHECK(model.meshes[0].has_tangents);
    CHECK(model.materials[0].normal->pixels == std::vector<std::uint8_t>{128, 190, 240, 255});
    CHECK(model.materials[0].normal_scale == .4F);
    write_model_asset(path, model);
    CHECK_FALSE(read_model_asset(path).materials[0].metallic_roughness);
}

TEST_CASE("native v6 meshlets round trip and retain v5 indexed products")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "meshlets.rcmodel";
    auto source = triangle_model();
    write_model_asset(path, source);
    const auto current = read_model_asset(path);
    StaticModelCache cache;
    const auto owner = cache.load(path, TextureEncoding::srgb);
    CHECK(owner->meshes.front().index_count() == 3);
    CHECK((owner->mins == glm::vec3{3, 2, 1}));
    CHECK((owner->maxs == glm::vec3{4, 3, 1}));
    REQUIRE(current.meshes[0].geometry.meshlets.clusters.size() == 1);
    CHECK_NOTHROW(validate_meshlets(current.meshes[0].geometry, current.meshes[0].geometry.meshlets));
    auto bytes = read_bytes(path);
    auto broken = bytes;
    broken[broken.size() - 1] = char(-1);
    std::ofstream(path, std::ios::binary | std::ios::trunc)
        .write(broken.data(), static_cast<std::streamsize>(broken.size()));
    CHECK_THROWS_WITH_AS(static_cast<void>(read_model_asset(path)), doctest::Contains("meshlet"), std::runtime_error);
    CHECK_THROWS_WITH_AS(static_cast<void>(read_model_bounds(path)), doctest::Contains("meshlet"), std::runtime_error);
    const auto invalid_v6 = temp.path() / "invalid-v6.rcmodel";
    std::ofstream(invalid_v6, std::ios::binary).write(broken.data(), static_cast<std::streamsize>(broken.size()));
    CHECK_THROWS_WITH_AS(
        static_cast<void>(cache.load(invalid_v6, TextureEncoding::linear)),
        doctest::Contains("meshlet"),
        std::runtime_error
    );
    bytes.resize(bytes.size() - 76);
    bytes[4] = 5;
    std::ofstream(path, std::ios::binary | std::ios::trunc)
        .write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const auto legacy = read_model_asset(path);
    CHECK(legacy.meshes[0].geometry.meshlets.clusters.empty());
    CHECK(legacy.meshes[0].geometry.indices == source.meshes[0].geometry.indices);
    CHECK_NOTHROW(validate_meshlets(legacy.meshes[0].geometry, build_meshlets(legacy.meshes[0].geometry)));
    const auto legacy_owner = cache.load(path, TextureEncoding::linear);
    CHECK(legacy_owner->meshes.front().cpu_data()->meshlets.clusters.empty());
    CHECK(legacy_owner->meshes.front().index_count() == 3);

    // V5 fixture: 20-byte file header, 12-byte mesh header and three 64-byte vertices.
    bytes[20 + 12 + 3 * 64] = 3;
    const auto invalid_v5 = temp.path() / "invalid-v5.rcmodel";
    std::ofstream(invalid_v5, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    CHECK_THROWS_WITH_AS(
        static_cast<void>(cache.load(invalid_v5, TextureEncoding::srgb)),
        doctest::Contains("index is outside"),
        std::runtime_error
    );
    CHECK(owner->meshes.front().index_count() == 3);
}

TEST_CASE("native normal map validation preserves decoded length and positive Z boundaries")
{
    auto model = triangle_model();
    model.meshes[0].has_tangents = true;
    for (auto& vertex : model.meshes[0].geometry.vertices)
        vertex.tangent = {1, 0, 0, 1};
    model.materials[0].normal = CpuRgbaTextureData{1, 1, {128, 128, 255, 0}};
    for (const int r : {0, 63, 64, 127, 128, 191, 192, 255})
        for (const int g : {0, 63, 64, 127, 128, 191, 192, 255})
            for (const int b : {0, 63, 64, 127, 128, 191, 192, 255})
            {
                CAPTURE(r);
                CAPTURE(g);
                CAPTURE(b);
                model.materials[0]
                    .normal->pixels = {static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b), 0};
                const auto decoded = glm::vec3{r, g, b} / 127.5F - 1.0F;
                if (glm::length(decoded) > .5F && decoded.z > 0)
                    CHECK_NOTHROW(validate_model_asset(model));
                else
                    CHECK_THROWS_WITH_AS(
                        validate_model_asset(model),
                        doctest::Contains("normal-map texel"),
                        std::runtime_error
                    );
            }
    model.materials[0].normal = CpuRgbaTextureData{2, 1, {128, 128, 255, 0, 128, 128, 128, 255}};
    CHECK_THROWS_WITH_AS(validate_model_asset(model), doctest::Contains("normal-map texel"), std::runtime_error);
}

TEST_CASE("native base color validation checks opacity through the final texel")
{
    auto model = triangle_model();
    model.materials[0].base_color = CpuRgbaTextureData{2, 1, {40, 80, 160, 255, 40, 80, 160, 255}};
    CHECK_NOTHROW(validate_model_asset(model));
    model.materials[0].base_color.pixels.back() = 254;
    CHECK_THROWS_WITH_AS(validate_model_asset(model), doctest::Contains("must be opaque"), std::runtime_error);
}

TEST_CASE("native texture validation covers every lane, mixed blocks and partial tails")
{
    auto model = triangle_model();
    model.meshes[0].has_tangents = true;
    for (auto& vertex : model.meshes[0].geometry.vertices)
        vertex.tangent = {1, 0, 0, 1};
    auto& material = model.materials.front();
    material.base_color = {33, 1, std::vector<std::uint8_t>(33 * 4, 255)};
    material.normal = CpuRgbaTextureData{33, 1, std::vector<std::uint8_t>(33 * 4, 128)};
    auto& normals = material.normal->pixels;
    for (std::size_t i = 2; i < normals.size(); i += 4)
        normals[i] = 192;
    CHECK_NOTHROW(validate_model_asset(model));
    for (std::size_t i = 0; i < normals.size(); i += 4)
    {
        CAPTURE(i);
        material.base_color.pixels[i + 3] = 254;
        CHECK_THROWS_WITH(validate_model_asset(model), doctest::Contains("must be opaque"));
        material.base_color.pixels[i + 3] = 255;
        normals[i + 2] = 191;
        CHECK_THROWS_WITH(validate_model_asset(model), doctest::Contains("normal-map texel"));
        normals[i] = 255;
        CHECK_NOTHROW(validate_model_asset(model));
        normals[i + 2] = 127;
        CHECK_THROWS_WITH(validate_model_asset(model), doctest::Contains("normal-map texel"));
        normals[i] = 128;
        normals[i + 2] = 192;
    }
}

TEST_CASE("probe scene keeps transformed positions and order for reused indexed meshes")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "instanced.rcmodel";
    auto model = triangle_model();
    model.meshes[0].geometry = make_color_box_mesh_data();
    const auto& mesh = model.meshes.front().geometry;
    REQUIRE(mesh.indices.size() > mesh.vertices.size());
    write_model_asset(path, model);

    RelayGame::PreparedWorldSceneData scene;
    scene.color_pipeline_mode = ColorPipelineMode::hardware_srgb;
    scene.props.resize(2);
    scene.props[0].model = path;
    scene.props[1].model = path;
    scene.props[1].transform = glm::rotate(glm::translate(glm::mat4{1}, {-5.0F, 2.0F, 1.0F}), 0.6F, glm::vec3{0, 1, 0});
    const auto input = RelayGame::build_world_irradiance_scene(scene, RenderAuthoringConfig{});
    REQUIRE(input.triangles.size() == 2 * mesh.indices.size() / 3);
    std::size_t next = 0;
    for (const auto& prop : scene.props)
    {
        const auto matrix = prop.transform * model.parts.front().transform;
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3)
        {
            const auto& triangle = input.triangles[next++];
            const glm::vec3 positions[]{triangle.a, triangle.b, triangle.c};
            for (std::size_t j = 0; j < 3; ++j)
            {
                const auto& vertex = mesh.vertices.at(mesh.indices.at(i + j));
                const auto expected = glm::vec3{matrix * glm::vec4{vertex.position, 1}};
                for (int axis = 0; axis < 3; ++axis)
                    CHECK(
                        std::bit_cast<std::uint32_t>(positions[j][axis]) == std::bit_cast<std::uint32_t>(expected[axis])
                    );
            }
        }
    }
}

TEST_CASE("probe material reflectance matches ordered scalar sums and part bindings")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "materials.rcmodel";
    auto model = triangle_model();
    model.materials.clear();
    model.parts.clear();
    std::vector<glm::vec3> expected;
    for (int material = 0; material < 4; ++material)
    {
        ModelMaterial m;
        m.base_color = {257, 1, {}};
        glm::vec3 sum{};
        for (int i = 0; i < 257; ++i)
        {
            for (int channel = 0; channel < 3; ++channel)
            {
                const auto value = static_cast<std::uint8_t>(i * (channel + 1) + 37 * material);
                m.base_color.pixels.push_back(value);
                sum[channel] += srgb_channel_to_linear(static_cast<float>(value) / 255.F);
            }
            m.base_color.pixels.push_back(255);
        }
        auto mean = sum / 257.F;
        if (material == 2)
        {
            m.metallic_roughness = MetallicRoughness{.3F, .8F};
            m.metallic_roughness_map = CpuRgbaTextureData{2, 1, {0, 0, 31, 255, 0, 0, 224, 255}};
            mean *= .96F * (1 - .8F * .5F);
        }
        expected.push_back(mean);
        model.materials.push_back(std::move(m));
    }
    for (auto index : {2U, 0U, 3U, 1U})
        model.parts.push_back({0, index});
    write_model_asset(path, model);
    RelayGame::PreparedWorldSceneData scene;
    scene.color_pipeline_mode = ColorPipelineMode::hardware_srgb;
    scene.props.resize(1);
    scene.props.front().model = path;
    const auto inputs = RelayGame::build_world_irradiance_scene(scene, RenderAuthoringConfig{});
    REQUIRE(inputs.triangles.size() == model.parts.size());
    for (std::size_t i = 0; i < model.parts.size(); ++i)
        CHECK(inputs.triangles[i].diffuse == expected[model.parts[i].material]);
}

TEST_CASE("native cache shares only equal large textures within one decoded model")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto path = temp.path() / "duplicate-textures.rcmodel";
    auto model = triangle_model();
    model.meshes[0].has_tangents = true;
    for (auto& vertex : model.meshes[0].geometry.vertices)
        vertex.tangent = {1, 0, 0, 1};
    CpuRgbaTextureData image{256, 256, std::vector<std::uint8_t>(256 * 256 * 4, 255)};
    for (std::size_t i = 0; i < image.pixels.size(); i += 4)
    {
        image.pixels[i] = 128;
        image.pixels[i + 1] = 128;
    }
    auto& material = model.materials[0];
    material.base_color = image;
    material.normal = image;
    material.emissive = image;
    material.metallic_roughness = MetallicRoughness{.4F, .7F};
    material.metallic_roughness_map = image;
    material.occlusion = image;
    model.materials.push_back(model.materials[0]);
    model.materials.push_back(model.materials[0]);
    // The sampler does not look at this byte; exact comparison still prevents sharing.
    model.materials[1].base_color.pixels[13] = 127;
    model.parts.push_back({0, 1});
    model.parts.push_back({0, 2});
    write_model_asset(path, model);

    StaticModelCache cache;
    const auto srgb = cache.load(path, TextureEncoding::srgb);
    const auto linear = cache.load(path, TextureEncoding::linear);
    REQUIRE(srgb->materials.size() == 3);
    REQUIRE(linear->materials.size() == 3);
    const auto& first = srgb->materials[0];
    const auto& changed = srgb->materials[1];
    const auto& same = srgb->materials[2];
    CHECK(first.base_color.cpu_data().get() == same.base_color.cpu_data().get());
    CHECK(first.base_color.cpu_data().get() != changed.base_color.cpu_data().get());
    CHECK(changed.base_color.cpu_data()->pixels[13] == 127);
    CHECK(first.normal.cpu_data().get() == changed.normal.cpu_data().get());
    CHECK(first.metallic_roughness_map.cpu_data().get() == first.occlusion.cpu_data().get());
    CHECK(first.occlusion.cpu_data().get() != first.normal.cpu_data().get());
    CHECK(first.base_color.cpu_data().get() == first.emissive.cpu_data().get());
    CHECK(first.base_color.cpu_data().get() != linear->materials[0].base_color.cpu_data().get());
    CHECK(linear->materials[0].base_color.cpu_data().get() != linear->materials[0].emissive.cpu_data().get());
    CHECK(linear->materials[0].base_color.cpu_data()->pixels == first.base_color.cpu_data()->pixels);
    CHECK(linear->materials[0].base_color.encoding() == TextureEncoding::linear);

    const auto stamp = std::filesystem::last_write_time(path);
    model.materials[0].base_color.pixels.front() = 126;
    write_model_asset(path, model);
    std::filesystem::last_write_time(path, stamp + std::chrono::seconds{2});
    const auto loaded = cache.load(path, TextureEncoding::srgb);
    CHECK(loaded->materials[0].base_color.cpu_data()->pixels.front() == 126);
    CHECK(first.base_color.cpu_data()->pixels.front() == 128);
    CHECK(loaded->materials[0].normal.cpu_data().get() != first.normal.cpu_data().get());

    std::ofstream(path, std::ios::binary | std::ios::trunc) << "truncated";
    CHECK_THROWS_WITH_AS(
        static_cast<void>(cache.load(path, TextureEncoding::srgb)),
        doctest::Contains("invalid model product size"),
        std::runtime_error
    );
    CHECK(loaded->materials[0].base_color.cpu_data()->pixels.front() == 126);
}

TEST_CASE("native scene batches share equal pixels without merging texture identities or lifetimes")
{
    RelayCore::test::ScopedTempDirectory temp;
    const auto a = temp.path() / "a.rcmodel", b = temp.path() / "b.rcmodel", c = temp.path() / "c.rcmodel";
    auto model = triangle_model();
    auto& image = model.materials[0].base_color;
    image = {256, 256, std::vector<std::uint8_t>(256 * 256 * 4, 255)};
    write_model_asset(a, model);
    write_model_asset(b, model);
    image.pixels[13] = 127; // None of the eight quick-rejection samples see this byte.
    write_model_asset(c, model);

    std::shared_ptr<const ModelAsset> survivor;
    std::weak_ptr<const void> retired_source;
    const void* survivor_key = nullptr;
    {
        StaticModelCache cache;
        StaticModelCache::NativeTextureBatch batch;
        const auto first = cache.load(a, TextureEncoding::srgb, &batch);
        survivor = cache.load(b, TextureEncoding::linear, &batch);
        const auto different = cache.load(c, TextureEncoding::srgb, &batch);
        const auto& original = first->materials[0].base_color;
        const auto& shared = survivor->materials[0].base_color;
        CHECK(original.cpu_data().get() == shared.cpu_data().get());
        CHECK(original.resource_key() != shared.resource_key());
        CHECK(original.encoding() == TextureEncoding::srgb);
        CHECK(shared.encoding() == TextureEncoding::linear);
        CHECK(different->materials[0].base_color.cpu_data().get() != shared.cpu_data().get());
        CHECK(different->materials[0].base_color.cpu_data()->pixels[13] == 127);

        // Share GPU images across distinct native resource identities only when
        // both immutable pixel ownership and the encoding agree.
        const auto same_encoding = cache.load(b, TextureEncoding::srgb, &batch);
        const auto& equivalent = same_encoding->materials[0].base_color;
        REQUIRE(equivalent.cpu_data() == original.cpu_data());
        REQUIRE(equivalent.resource_key() != original.resource_key());
        SharedTextureImages<unsigned> gpu_images;
        unsigned uploads = 0;
        const auto upload = [&](unsigned& image, const CpuRgbaTextureData&, TextureEncoding) {
            image = ++uploads;
        };
        const auto first_image = gpu_images.acquire(original, upload);
        const auto second_image = gpu_images.acquire(equivalent, upload);
        const auto linear_image = gpu_images.acquire(shared, upload);
        const auto different_image = gpu_images.acquire(different->materials[0].base_color, upload);
        CHECK(first_image == second_image);
        CHECK(first_image != linear_image);
        CHECK(first_image != different_image);
        CHECK(uploads == 3);

        retired_source = original.resource_lifetime();
        survivor_key = shared.resource_key();

        const auto stamp = std::filesystem::last_write_time(b);
        write_model_asset(b, model);
        std::filesystem::last_write_time(b, stamp + std::chrono::seconds{2});
        const auto replaced = cache.load(b, TextureEncoding::linear, &batch);
        CHECK(replaced->materials[0].base_color.resource_key() != survivor_key);
        CHECK(replaced->materials[0].base_color.cpu_data()->pixels[13] == 127);
    }
    CHECK(retired_source.expired());
    CHECK(survivor->materials[0].base_color.resource_lifetime().lock().get() == survivor_key);
    CHECK(survivor->materials[0].base_color.cpu_data()->pixels[13] == 255);
}
