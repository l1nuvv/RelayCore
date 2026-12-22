#include "relaycore/core/paths.h"
#include "relaycore/render/static_model.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/player_feedback.h"
#include "relaygame/static_props.h"

#include <SDL3/SDL.h>
#include <array>
#include <bit>
#include <cfenv>
#include <chrono>
#include <doctest/doctest.h>
#include <fstream>
#include <glm/common.hpp>
#include <locale>
#include <sstream>

#include "scoped_temp_directory.h"

TEST_CASE("OBJ preserves separate UV/normal indices and rejects malformed geometry")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "triangle.obj";
    const std::string prefix = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 2\n";
    const auto write = [&](const std::string& face) {
        std::ofstream(path) << prefix << face;
    };
    write("f -3/3/1 -2/2/1 -1/1/1\n");
    const auto mesh = RelayCore::render::load_obj_mesh(path);
    REQUIRE(mesh.indices.size() == 3);
    CHECK(mesh.vertices[0].uv.y == 1);
    CHECK(mesh.vertices[0].normal.z == 1);
    for (const char* face :
         {"f 0/1/1 2/2/1 3/3/1",
          "f 1//1 2//1 3//1",
          "f 1/1/1 2/2/1 7/3/1",
          "f 1/1/1 1/1/1 3/3/1",
          "f 1/1/1 2/2/1 3/3/1 1/1/1"})
    {
        write(face);
        CHECK_THROWS_WITH_AS(
            static_cast<void>(RelayCore::render::load_obj_mesh(path)),
            doctest::Contains("triangle.obj:"),
            std::runtime_error
        );
    }
    CHECK_THROWS_WITH_AS(
        static_cast<void>(RelayCore::render::load_obj_mesh(directory.path() / "missing.obj")),
        doctest::Contains("missing.obj"),
        std::runtime_error
    );
}

TEST_CASE("OBJ corner identity includes UV and normal after resolving relative indices")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "corner-seams.obj";
    std::ofstream(path) << "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 1\nvn 0 0 1\nvn 0 1 0\n"
                           "f 1/1/1 2/1/1 3/1/1\n"
                           "f 1/2/1 2/1/2 -1/-2/-2\n";
    const auto mesh = RelayCore::render::load_obj_mesh(path);
    REQUIRE(mesh.vertices.size() == 5);
    CHECK(mesh.indices == std::vector<std::uint32_t>{0, 1, 2, 3, 4, 2});
    CHECK(mesh.vertices[3].uv == glm::vec2{1, 1});
    CHECK(mesh.vertices[4].normal == glm::vec3{0, 1, 0});
}

TEST_CASE("shotgun body and pump preserve a shared metre scale and material UVs")
{
    glm::vec3 mins{100}, maxs{-100};
    std::size_t triangles = 0;
    for (const auto* path : {"models/shotgun_body.obj", "models/shotgun_pump.obj"})
    {
        const auto mesh = RelayCore::render::load_obj_mesh(RelayCore::core::asset_path(path));
        REQUIRE_FALSE(mesh.vertices.empty());
        triangles += mesh.indices.size() / 3;
        for (const auto& vertex : mesh.vertices)
        {
            mins = glm::min(mins, vertex.position);
            maxs = glm::max(maxs, vertex.position);
            CHECK(vertex.uv.x > 0);
            CHECK(vertex.uv.x < 1);
            CHECK(vertex.uv.y > 0);
            CHECK(vertex.uv.y < 1);
        }
    }
    CHECK(maxs.z - mins.z == doctest::Approx(1.02).epsilon(.001));
    CHECK(maxs.x - mins.x < .08F);
    CHECK(maxs.y - mins.y < .25F);
    CHECK(triangles > 1000);
    CHECK(triangles < 2000);
}

TEST_CASE("Static props keep transformed collision separate from visible geometry")
{
    RelayCore::BlockoutLevel level;
    RelayCore::EntitySpawnData entity;
    entity.classname = "prop_static";
    entity.origin = {3, 0, 5};
    entity.angles = {90, 0, 0};
    entity.properties = {
        {"model", "models/service_cylinder.obj"},
        {"texture", "models/service_cylinder.bmp"},
        {"scale", "2 1 1"},
        {"collision_mins", "-1 0 -0.5"},
        {"collision_maxs", "1 2 0.5"},
        {"collision_material", "Metal"}
    };
    level.entities.push_back(entity);
    const auto session = RelayGame::LevelSessionBuilder{RelayCore::core::GameplayConfig{}}.build(level, "props.toml");
    CHECK(session.level.solids.empty());
    REQUIRE(session.level.prop_colliders.size() == 1);
    REQUIRE(session.world_colliders.size() == 1);
    const auto hit = RelayCore::physics::WorldQuery{session.world_colliders}.raycast({3, 1, 0}, {0, 0, 1}, 10);
    REQUIRE(hit);
    CHECK(hit->surface == RelayCore::SurfaceMaterial::Metal);
    CHECK(hit->object.kind == RelayCore::physics::WorldObjectKind::PropCollider);
    CHECK(hit->object.authored_entity_index == 0);
    const auto& bounds = session.level.prop_colliders.front();
    CHECK(bounds.mins.x == doctest::Approx(2.5));
    CHECK(bounds.maxs.z == doctest::Approx(7));
    CHECK(RelayGame::footstep_surface(session.level, {3, 2, 5}) == RelayGame::FootstepSurface::Metal);
    level.entities[0].properties["scale"] = "0 1 1";
    CHECK_THROWS(static_cast<void>(RelayGame::build_static_props(level)));
    level.entities[0].properties["scale"] = "1 1 1 trailing";
    CHECK_THROWS(static_cast<void>(RelayGame::build_static_props(level)));
    level.entities[0].properties.erase("scale");
    level.entities[0].properties.erase("collision_maxs");
    CHECK_THROWS(static_cast<void>(RelayGame::build_static_props(level)));
}

TEST_CASE("OBJ cache shares unchanged RGBA only within one encoding and invalidates changed files")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto mesh_a = directory.path() / "a.obj";
    const auto mesh_b = directory.path() / "b.obj";
    const auto texture = directory.path() / "shared.bmp";
    const char* triangle = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n";
    std::ofstream(mesh_a) << triangle;
    std::ofstream(mesh_b) << triangle;
    const auto write_color = [&](Uint8 red) {
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image{
            SDL_CreateSurface(2, 2, SDL_PIXELFORMAT_RGBA32),
            SDL_DestroySurface
        };
        REQUIRE(image);
        REQUIRE(SDL_FillSurfaceRect(image.get(), nullptr, SDL_MapSurfaceRGBA(image.get(), red, 20, 30, 255)));
        REQUIRE(SDL_SaveBMP(image.get(), texture.string().c_str()));
    };
    write_color(10);
    const auto start_time = std::filesystem::last_write_time(texture);
    const auto start_size = std::filesystem::file_size(texture);

    using namespace RelayCore::render;
    StaticModelCache cache;
    const std::array meshes{mesh_a, mesh_b};
    const auto resources = cache.load_obj_group(meshes, texture, TextureEncoding::srgb);
    REQUIRE(resources.size() == 2);
    const auto& first = resources[0];
    const auto& second = resources[1];
    const auto linear = cache.load(mesh_a, texture, TextureEncoding::linear);
    CHECK(first->texture.cpu_data().get() == second->texture.cpu_data().get());
    CHECK(first->mesh.cpu_data().get() != second->mesh.cpu_data().get());
    CHECK(first->texture.cpu_data().get() != linear->texture.cpu_data().get());
    CHECK(first->texture.cpu_data()->pixels == linear->texture.cpu_data()->pixels);
    CHECK(first->texture.cpu_data()->pixels.front() == 10);
    CHECK(first->texture.encoding() == TextureEncoding::srgb);
    CHECK(linear->texture.encoding() == TextureEncoding::linear);

    write_color(40);
    REQUIRE(std::filesystem::file_size(texture) == start_size);
    std::filesystem::last_write_time(texture, start_time + std::chrono::seconds{2});
    const auto edited = cache.load_obj_group(meshes, texture, TextureEncoding::srgb);
    REQUIRE(edited.size() == 2);
    REQUIRE(edited[0]->texture.cpu_data().get() != first->texture.cpu_data().get());
    CHECK(edited[0]->texture.cpu_data().get() == edited[1]->texture.cpu_data().get());
    CHECK(edited[0]->texture.cpu_data()->pixels.front() == 40);
    CHECK(first->texture.cpu_data()->pixels.front() == 10);

    // Earlier mesh hits must not suppress a fresh decode on a miss.
    const auto same_timestamp = std::filesystem::last_write_time(texture);
    write_color(70);
    REQUIRE(std::filesystem::file_size(texture) == start_size);
    std::filesystem::last_write_time(texture, same_timestamp);
    const auto mesh_c = directory.path() / "c.obj";
    std::ofstream(mesh_c) << triangle;
    const auto mixed = cache.load_obj_group(std::array{mesh_a, mesh_c}, texture, TextureEncoding::srgb);
    REQUIRE(mixed.size() == 2);
    CHECK(mixed[0]->texture.cpu_data().get() == edited[0]->texture.cpu_data().get());
    CHECK(mixed[0]->texture.cpu_data()->pixels.front() == 40);
    CHECK(mixed[1]->texture.cpu_data()->pixels.front() == 70);
}

TEST_CASE("OBJ lines preserve relative indices after comments and mixed line endings")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "line-buffer.obj";
    {
        std::ofstream input(path, std::ios::binary);
        input << "# leading comment\r\n"
                 " v 0 0 0 # origin\r\n"
                 " \t\r\n"
                 "v 1e0 0 0\t\r\n"
                 "v 0 +1.0 0\r\n"
                 "vt .25 .75\r\n"
                 "vn 0 0 2\r\n"
                 "# face data\r\n"
                 "f -3/1/1 -2/1/1 -1/1/1 # triangle\r\n"
                 "f 1/1/1 2/1/1 3/1/1";
    }

    const auto mesh = RelayCore::render::load_obj_mesh(path);
    REQUIRE(mesh.vertices.size() == 3);
    CHECK(mesh.indices == std::vector<std::uint32_t>{0, 1, 2, 0, 1, 2});
    CHECK(mesh.vertices[1].position.x == 1);
    CHECK(mesh.vertices[0].uv == glm::vec2{0.25F, 0.75F});
    CHECK(mesh.vertices[0].normal == glm::vec3{0, 0, 1});

    std::ofstream(path, std::ios::binary | std::ios::app) << "\r\nf 1/1/1 2/1/1";
    CHECK_THROWS_WITH_AS(
        static_cast<void>(RelayCore::render::load_obj_mesh(path)),
        doctest::Contains("line-buffer.obj:11: faces must contain three v/vt/vn vertices"),
        std::runtime_error
    );
}

TEST_CASE("OBJ decimal coordinates keep stream precision, range errors and locale-specific input")
{
    RelayCore::test::ScopedTempDirectory directory;
    const auto path = directory.path() / "coordinates.obj";
    const auto geometry = [&](std::string_view origin) {
        std::ofstream(path) << "v " << origin << "\nv 2 0 0\nv 0 2 0\nvt 0 0\nvn 0 0 1\nf 1/1/1 2/1/1 3/1/1\n";
        return RelayCore::render::load_obj_mesh(path);
    };
    struct RestoreParsingState {
        std::locale locale = std::locale{};
        int rounding = std::fegetround();
        ~RestoreParsingState()
        {
            std::locale::global(locale);
            std::fesetround(rounding);
        }
    } restore;
    std::locale::global(std::locale::classic());
    for (const int mode : {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO})
    {
        REQUIRE(std::fesetround(mode) == 0);
        for (const char* text : {"-0", ".125", "0.49999999999999999", "1.000000059604644775390625", "+1e-2"})
        {
            std::istringstream input{text};
            float expected;
            REQUIRE(static_cast<bool>(input >> expected));
            const auto mesh = geometry(std::string{text} + " 0 0");
            CHECK(
                std::bit_cast<std::uint32_t>(mesh.vertices.at(0).position.x) == std::bit_cast<std::uint32_t>(expected)
            );
        }
    }
    REQUIRE(std::fesetround(FE_TONEAREST) == 0);
    CHECK_THROWS_WITH_AS(
        geometry("0 1e999 0"),
        doctest::Contains("coordinates.obj:1: expected finite xyz"),
        std::runtime_error
    );
    CHECK_THROWS_WITH_AS(
        geometry("0 0 0 trailing"),
        doctest::Contains("coordinates.obj:1: only xyz"),
        std::runtime_error
    );
    struct CommaPoint : std::numpunct<char> {
        char do_decimal_point() const override
        {
            return ',';
        }
    };
    std::locale::global(std::locale{std::locale::classic(), new CommaPoint});
    CHECK(geometry("0,25 0 0").vertices.at(0).position.x == 0.25F);
}
