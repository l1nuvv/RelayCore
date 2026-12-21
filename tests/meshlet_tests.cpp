#include "relaycore/render/mesh.h"

#include <doctest/doctest.h>
#include <limits>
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
