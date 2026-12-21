#include "relaycore/render/mesh.h"

#include <doctest/doctest.h>
#include <limits>
#include <stdexcept>
#include <utility>

using namespace RelayCore::render;

TEST_CASE("meshlets preserve ordered triangles across vertex and primitive limits")
{
    auto mesh = make_color_box_mesh_data();
    const auto vertices = mesh.vertices;
    const auto indices = mesh.indices;
    for (uint32_t copy = 1; copy < 20; ++copy)
    {
        for (auto vertex : vertices)
        {
            vertex.position.x += float(copy) * 2;
            mesh.vertices.push_back(vertex);
        }
        for (auto index : indices)
            mesh.indices.push_back(index + copy * uint32_t(vertices.size()));
    }
    auto packed = build_meshlets(mesh);
    REQUIRE(packed.clusters.size() > 1);
    CHECK_NOTHROW(validate_meshlets(mesh, packed));
    const auto repeat = build_meshlets(mesh);
    CHECK(repeat.vertices == packed.vertices);
    CHECK(repeat.triangles == packed.triangles);
    REQUIRE(repeat.clusters.size() == packed.clusters.size());
    for (size_t i = 0; i < packed.clusters.size(); ++i)
    {
        CHECK(repeat.clusters[i].range == packed.clusters[i].range);
        CHECK(repeat.clusters[i].mins == packed.clusters[i].mins);
        CHECK(repeat.clusters[i].maxs == packed.clusters[i].maxs);
    }
    mesh.indices.clear();
    for (int i = 0; i < 250; ++i)
        mesh.indices.insert(mesh.indices.end(), {0, 1, 2});
    packed = build_meshlets(mesh);
    REQUIRE(packed.clusters.size() == 3);
    CHECK(packed.clusters[0].range.w == kMeshletTriangles);
    CHECK(packed.clusters[2].range.w == 2);
    CHECK_NOTHROW(validate_meshlets(mesh, packed));
}

TEST_CASE("meshlets count repeated triangle corners once near the vertex limit")
{
    static_assert(kMeshletVertices == 64);
    CpuColorMeshData mesh;
    mesh.vertices.resize(kMeshletVertices + 1);
    // 21 triangles use 63 distinct vertices and leave room for one more.
    for (uint32_t index = 0; index < kMeshletVertices - 1; ++index)
        mesh.indices.push_back(index);
    mesh.indices.insert(mesh.indices.end(), {63, 63, 0, 62, 63, 63, 63, 64, 64});

    const auto data = build_meshlets(mesh);
    REQUIRE(data.clusters.size() == 2);
    CHECK((data.clusters[0].range == glm::uvec4{0, 0, 64, 23}));
    CHECK((data.clusters[1].range == glm::uvec4{64, 23, 2, 1}));
    REQUIRE(data.triangles.size() == 24);
    CHECK(data.triangles[21] == 0x003f3f);
    CHECK(data.triangles[22] == 0x3f3f3e);
    CHECK(data.triangles[23] == 0x010100);
    CHECK_NOTHROW(validate_meshlets(mesh, data));
}

TEST_CASE("meshlet validation rejects false bounds ranges and remapped topology")
{
    auto mesh = make_color_box_mesh_data();
    const auto packed = build_meshlets(mesh);
    auto bad = packed;
    bad.clusters[0].mins.x += 1;
    CHECK_THROWS(validate_meshlets(mesh, bad));
    bad = packed;
    bad.clusters[0].range.x = UINT32_MAX;
    CHECK_THROWS(validate_meshlets(mesh, bad));
    bad = packed;
    bad.clusters[0].range.z = kMeshletVertices + 1;
    CHECK_THROWS(validate_meshlets(mesh, bad));
    bad = packed;
    bad.triangles[0] = UINT32_MAX;
    CHECK_THROWS(validate_meshlets(mesh, bad));
    bad = packed;
    bad.vertices[0] = uint32_t(mesh.vertices.size());
    CHECK_THROWS(validate_meshlets(mesh, bad));
    bad = packed;
    bad.vertices[0] = bad.vertices[1];
    CHECK_THROWS(validate_meshlets(mesh, bad));
    bad = packed;
    bad.triangles.push_back(0);
    CHECK_THROWS(validate_meshlets(mesh, bad));
    mesh.indices[0] = UINT32_MAX;
    CHECK_THROWS(static_cast<void>(build_meshlets(mesh)));
    mesh.indices[0] = 0;
    mesh.vertices[0].position.x = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS(static_cast<void>(build_meshlets(mesh)));
}
TEST_CASE("meshlet validation keeps the first packed triangle error in corner order")
{
    CpuColorMeshData mesh;
    mesh.vertices.resize(3);
    mesh.indices = {0, 1, 2};
    auto data = build_meshlets(mesh);
    REQUIRE(data.triangles.size() == 1);
    CHECK(data.triangles[0] == 0x020100u);
    // Reserved high bits take precedence over local vertex errors.
    data.triangles[0] = 0xff0201ffu;
    CHECK_THROWS_WITH_AS(
        validate_meshlets(mesh, data), doctest::Contains("Invalid packed meshlet triangle"), std::runtime_error
    );
    // Corner 0 changes the topology before corner 1's invalid local index.
    data.triangles[0] = 0x02ff01u;
    CHECK_THROWS_WITH_AS(
        validate_meshlets(mesh, data), doctest::Contains("Meshlets changed triangle order/winding"), std::runtime_error
    );
    // An invalid corner 0 beats later winding errors.
    data.triangles[0] = 0x0200ffu;
    CHECK_THROWS_WITH_AS(
        validate_meshlets(mesh, data),
        doctest::Contains("Meshlet triangle references an invalid local vertex"),
        std::runtime_error
    );
}

TEST_CASE("static mesh adopts owned geometry without copying CPU buffers")
{
    auto geometry = make_color_box_mesh_data();
    geometry.meshlets = build_meshlets(geometry);
    const auto* vertices = geometry.vertices.data();
    const auto* indices = geometry.indices.data();
    const auto* clusters = geometry.meshlets.clusters.data();
    const auto* meshlet_vertices = geometry.meshlets.vertices.data();
    const auto* meshlet_triangles = geometry.meshlets.triangles.data();

    StaticColorMesh resource;
    resource.initialize(std::move(geometry));

    REQUIRE(resource.cpu_data());
    CHECK(resource.cpu_data()->vertices.data() == vertices);
    CHECK(resource.cpu_data()->indices.data() == indices);
    CHECK(resource.cpu_data()->meshlets.clusters.data() == clusters);
    CHECK(resource.cpu_data()->meshlets.vertices.data() == meshlet_vertices);
    CHECK(resource.cpu_data()->meshlets.triangles.data() == meshlet_triangles);
    CHECK(resource.index_count() == 36);
    CHECK((resource.bounds_min() == glm::vec3{-0.5F}));
    CHECK((resource.bounds_max() == glm::vec3{0.5F}));
}

TEST_CASE("static mesh still copies borrowed geometry and rejects invalid replacements")
{
    auto geometry = make_color_box_mesh_data();
    StaticColorMesh resource;
    resource.initialize(geometry);
    REQUIRE(resource.cpu_data());
    CHECK(resource.cpu_data()->vertices.data() != geometry.vertices.data());
    CHECK(resource.cpu_data()->indices == geometry.indices);

    resource.initialize(*resource.cpu_data());
    CHECK(resource.cpu_data()->indices == geometry.indices);

    geometry.indices[0] = UINT32_MAX;
    CHECK_THROWS(resource.initialize(std::move(geometry)));
    REQUIRE(resource.cpu_data());
    CHECK(resource.cpu_data()->indices[0] != UINT32_MAX);
    CHECK(resource.index_count() == 36);
}
