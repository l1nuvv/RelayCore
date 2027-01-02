#pragma once

#include "relaycore/physics/collision.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace RelayCore
{
    enum class SurfaceMaterial : std::uint8_t;
}

namespace RelayCore::physics
{
    enum class WorldObjectKind : std::uint8_t {
        Solid,
        PropCollider,
        Door,
        Player,
        Enemy,
        CollisionMesh,
        GlassPane,
    };

    struct WorldObjectId {
        WorldObjectKind kind = WorldObjectKind::Solid;
        std::size_t index = 0;
        int authored_entity_index = -1;
        auto operator==(const WorldObjectId&) const -> bool = default;
    };

    struct WorldCollider {
        Aabb bounds{};
        SurfaceMaterial surface{};
        WorldObjectId object{};
    };

    enum class WorldQueryMask : std::uint8_t {
        Static = 1,
        Doors = 2,
        Actors = 4,
        World = 3,
        All = 7,
    };

    [[nodiscard]] constexpr auto query_layer(const WorldObjectKind kind) -> WorldQueryMask
    {
        switch (kind)
        {
            case WorldObjectKind::Door:
            case WorldObjectKind::GlassPane:
                return WorldQueryMask::Doors;
            case WorldObjectKind::Player:
            case WorldObjectKind::Enemy:
                return WorldQueryMask::Actors;
            default:
                return WorldQueryMask::Static;
        }
    }

    class PhysicsWorld;

    struct WorldQueryHit {
        float distance = 0;
        float fraction = 0;
        glm::vec3 position{};
        glm::vec3 normal{};
        SurfaceMaterial surface{};
        WorldObjectId object{};
    };

    // Views borrow level-owned static data and refreshed blockers for the duration of a query.
    class WorldQuery {
    public:
        WorldQuery(
            std::span<const WorldCollider> static_colliders = {},
            std::span<const WorldCollider> doors = {},
            std::span<const WorldCollider> actors = {}
        ) noexcept;
        WorldQuery(
            const PhysicsWorld& physics,
            std::span<const WorldCollider> doors = {},
            std::span<const WorldCollider> actors = {}
        ) noexcept;
        [[nodiscard]] auto with_actors(std::span<const WorldCollider> actors) const noexcept -> WorldQuery;
        [[nodiscard]] auto static_only() const noexcept -> WorldQuery;
        [[nodiscard]] auto overlaps_volume(const Aabb& bounds) const -> bool;
        [[nodiscard]] auto dynamic_overlap(const Aabb& bounds) const -> bool;
        [[nodiscard]] auto overlaps_box(const Aabb& bounds, float epsilon) const -> bool;
        // Borrows candidates and optional containment result; native meshes and dynamic blockers remain live.
        [[nodiscard]] auto
        local_static(const Aabb& bounds, std::vector<WorldCollider>& candidates, bool* remained_in_bounds = nullptr)
            const -> WorldQuery;

        // Direction is unit length; distance and position use world units. Inside hits have a zero normal.
        [[nodiscard]] auto raycast(
            const glm::vec3& origin,
            const glm::vec3& direction,
            float max_distance,
            WorldQueryMask mask = WorldQueryMask::World
        ) const -> std::optional<WorldQueryHit>;
        // Feet-origin, world-aligned box; the caller owns step/ground/velocity policy.
        [[nodiscard]] auto
        move_axis(const glm::vec3& start_position, const CollisionConfig& config, int axis, float delta) const
            -> AxisMoveResult;

    private:
        std::array<std::span<const WorldCollider>, 3> colliders_;
        const PhysicsWorld* physics_ = nullptr;
        std::span<const WorldCollider> local_static_colliders_;
        std::optional<Aabb> local_static_bounds_;
        bool* remained_in_local_bounds_ = nullptr;
    };
} // namespace RelayCore::physics
