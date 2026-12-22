#include "relaycore/core/profiling.h"
#include "relaycore/physics/physics_world.h"
#include "relaycore/physics/player_motion.h"
#include "relaycore/world/blockout_level.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <doctest/doctest.h>
#include <glm/common.hpp>
#include <vector>

#include "world_query_fixture.h"

namespace
{
    using RelayCore::physics::Aabb;
    using RelayCore::physics::GroundedMoveDiagnostics;
    using RelayCore::physics::MoveInput;
    using RelayCore::physics::MoveResult;
    using RelayCore::physics::PlayerMotionConfig;
    using RelayCore::physics::PlayerMotionState;
    using RelayCore::test::WorldQueryFixture;

    [[nodiscard]] auto make_config() -> PlayerMotionConfig
    {
        PlayerMotionConfig config{};
        config.max_speed = 4.0F;
        config.ground_accelerate = 10.0F;
        config.air_accelerate = 10.0F;
        config.ground_friction = 4.0F;
        config.stop_speed = 1.5F;
        config.gravity = 20.0F;
        config.jump_speed = 6.5F;
        config.air_wishspeed_cap = 1.0F;
        config.collision.radius = 0.30F;
        config.collision.height = 1.80F;
        config.collision.step_height = 0.35F;
        config.collision.ground_probe_distance = 0.08F;
        config.collision.max_ground_snap_distance = 0.10F;
        return config;
    }

    [[nodiscard]] auto make_floor_world() -> std::vector<Aabb>
    {
        return {
            Aabb{
                .mins = {-20.0F, -1.0F, -20.0F},
                .maxs = {20.0F, 0.0F, 20.0F},
            },
        };
    }
} // namespace

TEST_CASE("small thresholds are walkable at the 120 Hz game simulation rate")
{
    auto world = make_floor_world();
    world.push_back({{-1.5F, 0, 0.5F}, {1.5F, 0.022F, 0.88F}});
    for (const float speed : {1.0F, 3.5F, 10.5F})
    {
        glm::vec3 position{0, 0.001F, 0};
        for (int tick = 0; tick < 240; ++tick)
            position = RelayCore::physics::move_and_collide(
                           RelayCore::test::WorldQueryFixture{world},
                           position,
                           {0, -0.1F, speed},
                           1.0F / 120.0F,
                           make_config().collision,
                           true
            )
                           .position;
        CAPTURE(speed);
        CHECK(position.z > 1.5F);
    }
}

TEST_CASE("player falls onto floor and becomes grounded")
{
    const PlayerMotionConfig config = make_config();
    const std::vector<Aabb> world = make_floor_world();

    PlayerMotionState state{};
    state.position = {0.0F, 1.0F, 0.0F};
    state.velocity = {0.0F, 0.0F, 0.0F};
    state.grounded = false;

    for (int i = 0; i < 120 && !state.grounded; ++i)
    {
        RelayCore::physics::update_grounded(state, MoveInput{}, 0.0F, 1.0F / 60.0F, WorldQueryFixture{world}, config);
    }

    CHECK(state.grounded);
    CHECK(state.position.y == doctest::Approx(0.0F).epsilon(0.01));
    CHECK(state.velocity.y == doctest::Approx(0.0F).epsilon(0.01));
}

TEST_CASE("jump gives positive Y velocity and leaves grounded state")
{
    const PlayerMotionConfig config = make_config();
    const std::vector<Aabb> world = make_floor_world();

    PlayerMotionState state{};
    state.position = {0.0F, 0.0F, 0.0F};
    state.grounded = true;

    MoveInput input{};
    input.jump_pressed = true;

    RelayCore::physics::update_grounded(state, input, 0.0F, 1.0F / 60.0F, WorldQueryFixture{world}, config);

    CHECK_FALSE(state.grounded);
    CHECK(state.velocity.y > 0.0F);
    CHECK(state.position.y > 0.0F);
}

TEST_CASE("wall collision blocks forward movement")
{
    const PlayerMotionConfig config = make_config();
    std::vector<Aabb> world = make_floor_world();
    world.push_back(Aabb{
        .mins = {0.8F, 0.0F, -1.0F},
        .maxs = {1.0F, 2.0F, 1.0F},
    });

    PlayerMotionState state{};
    state.position = {0.0F, 0.0F, 0.0F};
    state.grounded = true;

    MoveInput input{};
    input.forward_axis = 1.0F;

    for (int i = 0; i < 60; ++i)
    {
        RelayCore::physics::update_grounded(state, input, 0.0F, 1.0F / 60.0F, WorldQueryFixture{world}, config);
    }

    CHECK(state.position.x <= doctest::Approx(0.50F).epsilon(0.05));
}

TEST_CASE("diagonal move into wall slides along free axis")
{
    const PlayerMotionConfig config = make_config();
    std::vector<Aabb> world = make_floor_world();
    world.push_back(Aabb{
        .mins = {0.8F, 0.0F, -4.0F},
        .maxs = {1.0F, 2.0F, 4.0F},
    });

    PlayerMotionState state{};
    state.position = {0.0F, 0.0F, 0.0F};
    state.grounded = true;

    MoveInput input{};
    input.forward_axis = 1.0F;
    input.right_axis = 1.0F;

    for (int i = 0; i < 60; ++i)
    {
        RelayCore::physics::update_grounded(state, input, 0.0F, 1.0F / 60.0F, WorldQueryFixture{world}, config);
    }

    CHECK(state.position.x <= doctest::Approx(0.50F).epsilon(0.05));
    CHECK(state.position.z > 0.25F);
}

TEST_CASE("noclip ignores solids")
{
    const PlayerMotionConfig config = make_config();

    PlayerMotionState state{};
    state.position = {0.0F, 0.0F, 0.0F};
    state.grounded = true;

    MoveInput input{};
    input.forward_axis = 1.0F;
    input.sprint = true;

    for (int i = 0; i < 30; ++i)
    {
        RelayCore::physics::update_noclip(state, input, -1.5707963268F, 0.0F, 1.0F / 60.0F, config);
    }

    CHECK_FALSE(state.grounded);
    CHECK(state.position.z < -2.0F);
}

TEST_CASE("precision walking blends out of a sprint and releases back to normal speed")
{
    auto config = make_config();
    config.sprint_multiplier = 1.5F;
    const auto floor = make_floor_world();
    const WorldQueryFixture world{floor};
    PlayerMotionState player{.grounded = true};
    auto move = [&](bool precision, bool sprint, int ticks) {
        for (int i = 0; i < ticks; ++i)
            RelayCore::physics::update_grounded(
                player,
                {.forward_axis = 1.F, .sprint = sprint, .slow = precision},
                0,
                1.F / 120,
                world,
                config
            );
    };
    move(false, true, 60);
    REQUIRE(player.velocity.x == doctest::Approx(6.F));
    move(true, true, 1);
    CHECK(player.velocity.x < 6.F);
    CHECK(player.velocity.x > 1.6F); // Existing momentum is not abruptly discarded.
    move(true, true, 60);
    CHECK(player.velocity.x == doctest::Approx(1.6F));
    move(false, false, 60);
    CHECK(player.velocity.x == doctest::Approx(4.F));
}

TEST_CASE("step-up climbs small obstacle")
{
    const PlayerMotionConfig config = make_config();
    std::vector<Aabb> world = make_floor_world();
    world.push_back(Aabb{
        .mins = {0.6F, 0.0F, -4.0F},
        .maxs = {1.4F, 0.25F, 4.0F},
    });

    PlayerMotionState state{};
    state.position = {0.0F, 0.0F, 0.0F};
    state.grounded = true;

    MoveInput input{};
    input.forward_axis = 1.0F;

    // Observe the climb while the player is still on the tread, not after walking off it.
    for (int i = 0; i < 30 && state.position.x < 1.0F; ++i)
    {
        RelayCore::physics::update_grounded(state, input, 0.0F, 1.0F / 60.0F, WorldQueryFixture{world}, config);
    }

    CHECK(state.position.x >= 1.0F);
    CHECK(state.position.y >= doctest::Approx(0.24F).epsilon(0.06));
}

TEST_CASE("move_and_collide reports successful step-up queries")
{
    RelayCore::physics::CollisionConfig collision = make_config().collision;
    std::vector<Aabb> world = make_floor_world();
    world.push_back(Aabb{
        .mins = {0.6F, 0.0F, -4.0F},
        .maxs = {1.4F, 0.25F, 4.0F},
    });

    const MoveResult result = RelayCore::physics::move_and_collide(
        WorldQueryFixture{world},
        {0.0F, 0.0F, 0.0F},
        {4.0F, 0.0F, 0.0F},
        0.25F,
        collision,
        true
    );

    CHECK(result.attempted_step);
    CHECK(result.used_step);
    CHECK_FALSE(result.hit_x);
    CHECK(result.position.x > 0.8F);
    CHECK(result.position.y >= doctest::Approx(0.24F).epsilon(0.06));
}

TEST_CASE("move_and_collide reports blocked step queries on tall obstacles")
{
    RelayCore::physics::CollisionConfig collision = make_config().collision;
    std::vector<Aabb> world = make_floor_world();
    world.push_back(Aabb{
        .mins = {0.6F, 0.0F, -4.0F},
        .maxs = {1.4F, 0.60F, 4.0F},
    });

    const MoveResult result = RelayCore::physics::move_and_collide(
        WorldQueryFixture{world},
        {0.0F, 0.0F, 0.0F},
        {4.0F, 0.0F, 0.0F},
        0.25F,
        collision,
        true
    );

    CHECK(result.attempted_step);
    CHECK_FALSE(result.used_step);
    CHECK(result.hit_x);
    CHECK(result.position.x < 0.55F);
}

TEST_CASE("move_and_collide blocks diagonal tunneling through a thin wall")
{
    RelayCore::physics::CollisionConfig collision = make_config().collision;
    std::vector<Aabb> world = make_floor_world();
    world.push_back(Aabb{
        .mins = {0.55F, 0.0F, 0.15F},
        .maxs = {0.67F, 2.0F, 1.20F},
    });

    const MoveResult result = RelayCore::physics::move_and_collide(
        WorldQueryFixture{world},
        {0.0F, 0.0F, 0.0F},
        {4.0F, 0.0F, 4.0F},
        0.25F,
        collision,
        true
    );

    CHECK(result.hit_x);
    CHECK(result.position.x < 0.30F);
    CHECK(result.position.z > 0.20F);
}

TEST_CASE("move_and_collide blocks vertical tunneling through a thin floor")
{
    const RelayCore::physics::CollisionConfig collision = make_config().collision;
    const std::vector<Aabb> world{
        Aabb{
            .mins = {-2.0F, 0.0F, -2.0F},
            .maxs = {2.0F, 0.05F, 2.0F},
        },
    };

    const MoveResult result = RelayCore::physics::move_and_collide(
        WorldQueryFixture{world},
        {0.0F, 2.0F, 0.0F},
        {0.0F, -20.0F, 0.0F},
        0.25F,
        collision,
        false
    );

    CHECK(result.hit_y);
    CHECK(result.grounded);
    CHECK(result.position.y == doctest::Approx(0.051F).epsilon(0.01));
}

TEST_CASE("move_and_collide blocks vertical tunneling through a thin ceiling")
{
    const RelayCore::physics::CollisionConfig collision = make_config().collision;
    const std::vector<Aabb> world{
        Aabb{
            .mins = {-2.0F, 3.0F, -2.0F},
            .maxs = {2.0F, 3.05F, 2.0F},
        },
    };

    const MoveResult result = RelayCore::physics::move_and_collide(
        WorldQueryFixture{world},
        {0.0F, 0.0F, 0.0F},
        {0.0F, 20.0F, 0.0F},
        0.25F,
        collision,
        false
    );

    CHECK(result.hit_y);
    CHECK_FALSE(result.grounded);
    CHECK(result.position.y == doctest::Approx(1.199F).epsilon(0.01));
}

TEST_CASE("grounded update diagnostics report probe and snap when landing")
{
    const PlayerMotionConfig config = make_config();
    const std::vector<Aabb> world = make_floor_world();

    PlayerMotionState state{};
    state.position = {0.0F, 0.05F, 0.0F};
    state.velocity = {0.0F, -0.1F, 0.0F};
    state.grounded = false;
    GroundedMoveDiagnostics diagnostics{};

    RelayCore::physics::update_grounded(
        state,
        MoveInput{},
        0.0F,
        1.0F / 60.0F,
        WorldQueryFixture{world},
        config,
        &diagnostics
    );

    CHECK(diagnostics.ground_probe_hit);
    CHECK(diagnostics.ground_snap_applied);
    CHECK_FALSE(diagnostics.started_grounded);
    CHECK(diagnostics.ended_grounded);
    CHECK(state.grounded);
    CHECK(state.position.y == doctest::Approx(0.0F).epsilon(0.01));
}

TEST_CASE("walking off a high ledge does not snap to the ground below")
{
    auto boxes = make_floor_world();
    boxes.push_back({{-2, 0, -1}, {0, 0.4F, 1}});
    const WorldQueryFixture world{boxes};
    const auto config = make_config();
    PlayerMotionState player{.position = {0.29F, 0.401F, 0}, .velocity = {4, 0, 0}, .grounded = true};
    RelayCore::physics::update_grounded(player, {.forward_axis = 1}, 0, 1.F / 120, world, config);
    CHECK_FALSE(player.grounded);
    CHECK(player.position.y > 0.39F);
    CHECK(player.velocity.y < 0);
}

TEST_CASE("obstacle higher than step height blocks movement")
{
    const PlayerMotionConfig config = make_config();
    std::vector<Aabb> world = make_floor_world();
    world.push_back(Aabb{
        .mins = {0.6F, 0.0F, -4.0F},
        .maxs = {1.4F, 0.60F, 4.0F},
    });

    PlayerMotionState state{};
    state.position = {0.0F, 0.0F, 0.0F};
    state.grounded = true;

    MoveInput input{};
    input.forward_axis = 1.0F;

    for (int i = 0; i < 120; ++i)
    {
        RelayCore::physics::update_grounded(state, input, 0.0F, 1.0F / 60.0F, WorldQueryFixture{world}, config);
    }

    CHECK(state.position.x < 0.55F);
    CHECK(state.position.y == doctest::Approx(0.0F).epsilon(0.05));
}

TEST_CASE("local grounded query keeps native stair contacts and the current door")
{
    using namespace RelayCore;
    using namespace RelayCore::physics;
    std::vector<PhysicsTriangle> triangles;
    const auto quad = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) {
        triangles.push_back({a, b, c, SurfaceMaterial::Floor});
        triangles.push_back({a, c, d, SurfaceMaterial::Floor});
    };
    quad({-8, 0, -3}, {-8, 0, 3}, {-.6F, 0, 3}, {-.6F, 0, -3});
    quad({-.6F, 0, -3}, {-.6F, .2F, -3}, {-.6F, .2F, 3}, {-.6F, 0, 3});
    quad({-.6F, .2F, -3}, {-.6F, .2F, 3}, {7, .2F, 3}, {7, .2F, -3});
    const std::array meshes{PhysicsMesh{triangles, {WorldObjectKind::CollisionMesh, 0, 2}}};
    std::vector<WorldCollider> boxes;
    for (std::size_t i = 0; i < 40; ++i)
    {
        const auto z = 5.0F + float(i) * 2.0F;
        boxes.push_back({{{-1, 0, z}, {1, 1, z + 1}}, SurfaceMaterial::Metal, {WorldObjectKind::Solid, i}});
    }
    const PhysicsWorld physics{boxes, meshes};
    const std::array doors{
        WorldCollider{{{3.4F, .2F, -1}, {3.55F, 2.2F, 1}}, SurfaceMaterial::Metal, {WorldObjectKind::Door, 0, 8}}
    };
    std::vector<WorldCollider> scratch;
    PlayerMotionState full{.position = {-2, .01F, 0}, .grounded = true};
    auto localized = full;
    const auto config = make_config();
    bool stepped = false;
    bool stopped_at_door = false;
    for (int tick = 0; tick < 310; ++tick)
    {
        const auto live_doors = tick < 220 ? std::span<const WorldCollider>{doors} : std::span<const WorldCollider>{};
        const WorldQuery world{physics, live_doors};
        const auto local_query = make_local_grounded_query(world, localized.position, config.collision, scratch);
        GroundedMoveDiagnostics full_diagnostics;
        GroundedMoveDiagnostics local_diagnostics;
        const MoveInput input{.forward_axis = 1};
        update_grounded(full, input, 0, 1.F / 120, world, config, &full_diagnostics);
        update_grounded(localized, input, 0, 1.F / 120, local_query, config, &local_diagnostics);
        REQUIRE(localized.position == full.position);
        REQUIRE(localized.velocity == full.velocity);
        REQUIRE(localized.grounded == full.grounded);
        REQUIRE(local_diagnostics.hit_x == full_diagnostics.hit_x);
        REQUIRE(local_diagnostics.hit_y == full_diagnostics.hit_y);
        REQUIRE(local_diagnostics.used_step_move == full_diagnostics.used_step_move);
        stepped |= local_diagnostics.used_step_move;
        stopped_at_door |= tick < 220 && localized.position.x > 3 && local_diagnostics.hit_x;
    }
    CHECK(stepped);
    CHECK(stopped_at_door);
    CHECK(localized.position.x > 4);
}

TEST_CASE("local grounded query falls back when a contact cascade leaves its window")
{
    using namespace RelayCore;
    using namespace RelayCore::physics;
    const std::array floor{PhysicsTriangle{{-8, 0, -8}, {-8, 0, 8}, {8, 0, 8}, SurfaceMaterial::Floor}};
    const std::array meshes{PhysicsMesh{floor, {WorldObjectKind::CollisionMesh, 0, 0}}};
    const std::array boxes{
        WorldCollider{{{-2, 0, -1}, {1, 2, 1}}, SurfaceMaterial::Metal, {WorldObjectKind::Solid, 0}},
        WorldCollider{{{-4, 0, -1}, {-2, 2, 1}}, SurfaceMaterial::Metal, {WorldObjectKind::Solid, 1}},
    };
    const PhysicsWorld physics{boxes, meshes};
    const WorldQuery world{physics};
    const auto config = make_config().collision;
    const glm::vec3 start{0, .01F, 0};
    std::vector<WorldCollider> scratch;
    const auto local = make_local_grounded_query(world, start, config, scratch);
    REQUIRE(scratch.size() == 1);

    const auto full = world.move_axis(start, config, 0, .1F);
    const auto filtered = local.move_axis(start, config, 0, .1F);
    CHECK(full.hit);
    CHECK(full.position_axis < -4);
    CHECK(filtered.hit == full.hit);
    CHECK(filtered.position_axis == full.position_axis);
}

TEST_CASE("native axis moves preserve hits at mesh bounds and still resolve authored AABBs")
{
    using namespace RelayCore;
    using namespace RelayCore::physics;
    const std::array first_wall{PhysicsTriangle{{-2, 0, 3}, {2, 0, 3}, {0, 3, 3}, SurfaceMaterial::Metal}};
    const std::array second_wall{PhysicsTriangle{{-2, 0, 8}, {2, 0, 8}, {0, 3, 8}, SurfaceMaterial::Metal}};
    const std::array meshes{
        PhysicsMesh{first_wall, {WorldObjectKind::CollisionMesh, 0}},
        PhysicsMesh{second_wall, {WorldObjectKind::CollisionMesh, 1}},
    };
    const PhysicsWorld mesh_world{{}, meshes};
    const WorldQuery world{mesh_world};
    const auto config = make_config().collision;
    const glm::vec3 half{config.radius - config.epsilon, config.height * .5F - config.epsilon, config.radius};
    struct Sweep {
        float x, z, delta;
    };
    const float endpoint = 3.0F - config.radius;
    const std::array sweeps{
        Sweep{0, 0, 3.0F}, // Enters the first mesh bound from outside.
        // Preserve the native result at the boundary, including the adjacent float on each side.
        Sweep{0, 0, std::nextafter(endpoint, 0.0F)},
        Sweep{0, 0, endpoint},
        Sweep{0, 0, std::nextafter(endpoint, 3.0F)},
        Sweep{0, 3, .15F},     // Starts in the mesh bound.
        Sweep{0, 9.0F, -2.0F}, // Enters the second mesh bound from the other side.
        Sweep{0, 4.0F, 2.0F},  // The enclosing bound can overlap without a mesh hit.
        Sweep{10, 0, 20.0F},   // Misses the enclosing bound in a transverse axis.
    };
    for (const auto& sweep : sweeps)
    {
        const glm::vec3 start{sweep.x, 0, sweep.z};
        const auto unfiltered =
            mesh_world.cast_box(start + glm::vec3{0, config.height * .5F, 0}, half, {0, 0, sweep.delta});
        const float expected =
            unfiltered ? start.z
                             + std::copysign(
                                 std::max(0.0F, std::abs(sweep.delta) * unfiltered->fraction - config.epsilon),
                                 sweep.delta
                             )
                       : start.z + sweep.delta;
        CAPTURE(sweep.x);
        CAPTURE(sweep.z);
        CAPTURE(sweep.delta);
        const auto filtered = world.move_axis(start, config, 2, sweep.delta);
        CHECK(filtered.hit == unfiltered.has_value());
        CHECK(filtered.position_axis == expected);
    }
    REQUIRE(world.move_axis({0, 0, 0}, config, 2, 3).hit);
    REQUIRE(world.move_axis({0, 0, 9}, config, 2, -2).hit);
    const std::array boxes{WorldCollider{{{9, 0, 3}, {11, 3, 4}}, SurfaceMaterial::Concrete}};
    const PhysicsWorld mixed{boxes, meshes};
    const PhysicsWorld aabbs{boxes};
    const auto hit = WorldQuery{mixed}.move_axis({10, 0, 0}, config, 2, 3);
    const auto expected = WorldQuery{aabbs}.move_axis({10, 0, 0}, config, 2, 3);
    CHECK(hit.hit);
    CHECK(expected.hit);
    CHECK(hit.position_axis == expected.position_axis);
}

TEST_CASE("ladder grip only acts within authored feet bounds and keeps collision active")
{
    const WorldQueryFixture floor(make_floor_world());
    const std::array volumes{Aabb{{-0.5F, 0, -0.5F}, {0.5F, 3, 0.5F}}};
    const auto config = make_config();
    constexpr float dt = 1.0F / 120.0F;
    PlayerMotionState state{{0, 0.001F, 0}, {}, true};
    MoveInput input{.forward_axis = 1};
    const auto tick = [&](const WorldQueryFixture& world, int count) {
        while (count-- > 0)
            RelayCore::physics::update_grounded(state, input, 0, dt, world, config, nullptr, volumes);
    };
    SUBCASE("holding still, reversing and recovery on the floor")
    {
        tick(floor, 60);
        CHECK(state.position.y == doctest::Approx(0.901));
        input.forward_axis = 0;
        const float held_y = state.position.y;
        tick(floor, 90);
        CHECK(state.position.y == held_y);
        input.forward_axis = -1;
        tick(floor, 10);
        CHECK(state.position.y == doctest::Approx(held_y - 0.15F));
        tick(floor, 120);
        CHECK(state.grounded);
    }
    SUBCASE("head stops against a low beam; side exit lets gravity take over")
    {
        auto boxes = make_floor_world();
        boxes.push_back({{-0.7F, 2.4F, -0.7F}, {0.7F, 2.7F, 0.7F}});
        WorldQueryFixture ceiling(boxes);
        tick(ceiling, 120);
        CHECK(state.position.y == doctest::Approx(0.599).epsilon(0.002));
        input.forward_axis = 0;
        input.right_axis = 1;
        tick(ceiling, 90);
        CHECK(state.position.z > 0.5F);
        CHECK(state.grounded);
    }
    SUBCASE("both landings and the lower threshold are traversable without teleporting")
    {
        auto boxes = make_floor_world();
        boxes.push_back({{0.25F, 2.8F, -1}, {3, 3, 1}});         // Upper platform at +X.
        boxes.push_back({{-0.57F, 0, -1}, {-0.43F, 0.012F, 1}}); // Painted sill at lower exit.
        const WorldQueryFixture landings(boxes);
        state.position.x = -0.3F;
        tick(landings, 275);
        REQUIRE(state.position.x > 0.55F);
        REQUIRE(state.position.y == doctest::Approx(3.001).epsilon(0.002));
        CHECK(state.grounded);
        input.forward_axis = -1;
        tick(landings, 350);
        CHECK(state.position.x < -0.6F);
        CHECK(state.position.y < 0.02F);
        CHECK(state.grounded);
    }
    SUBCASE("grabbing outside the lateral bounds does not suppress walking or gravity")
    {
        state.position.z = 0.51F;
        tick(floor, 60);
        CHECK(state.position.x > 1);
        CHECK(state.position.y < 0.02F);
        CHECK(state.grounded);
    }
}
