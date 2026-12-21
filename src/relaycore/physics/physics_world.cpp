#include "relaycore/physics/physics_world.h"

#include "relaycore/core/profiling.h"

// Jolt's umbrella header must precede its other headers.
// clang-format off
#include <Jolt/Jolt.h>
// clang-format on

#include <Jolt/Core/Factory.h>
#include <Jolt/Geometry/RayAABox.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>
#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace RelayCore::physics
{
    namespace
    {
        struct JoltRuntime {
            JoltRuntime()
            {
                if (JPH::Factory::sInstance)
                    throw std::logic_error("RelayCore must own Jolt type registration");
                JPH::RegisterDefaultAllocator();
                JPH::Factory::sInstance = new JPH::Factory;
                JPH::RegisterTypes();
            }
            ~JoltRuntime()
            {
                JPH::UnregisterTypes();
                delete JPH::Factory::sInstance;
                JPH::Factory::sInstance = nullptr;
            }
        };

        // Registration outlives every world, including simultaneously staged and active sessions.
        void initialize_jolt()
        {
            static const JoltRuntime runtime;
        }

        class StaticBroadPhase final : public JPH::BroadPhaseLayerInterface {
            auto GetNumBroadPhaseLayers() const -> JPH::uint override
            {
                return 1;
            }
            auto GetBroadPhaseLayer(JPH::ObjectLayer) const -> JPH::BroadPhaseLayer override
            {
                return JPH::BroadPhaseLayer{0};
            }
        };

        class StaticPairFilter final : public JPH::ObjectLayerPairFilter {
            auto ShouldCollide(JPH::ObjectLayer, JPH::ObjectLayer) const -> bool override
            {
                return false;
            }
        };

        class QueryLayers final : public JPH::ObjectLayerFilter {
        public:
            explicit QueryLayers(WorldQueryMask mask) : mask_(static_cast<JPH::ObjectLayer>(mask)) {}
            auto ShouldCollide(JPH::ObjectLayer layer) const -> bool override
            {
                return (mask_ & layer) != 0;
            }

        private:
            JPH::ObjectLayer mask_;
        };

        class MeshBodies final : public JPH::BodyFilter {
        public:
            explicit MeshBodies(std::size_t box_count) : box_count_(box_count) {}
            auto ShouldCollideLocked(const JPH::Body& body) const -> bool override
            {
                return body.GetUserData() >= box_count_;
            }

        private:
            std::size_t box_count_;
        };

        class SeparatingMeshContacts final : public JPH::CollideShapeCollector {
        public:
            SeparatingMeshContacts(JPH::Vec3Arg displacement, float skin) : displacement_(displacement), skin_(skin) {}

            void AddHit(const JPH::CollideShapeResult& contact) override
            {
                found_ = true;
                // Contact reports the axis that would move the world shape out of the player.
                if (!(std::abs(contact.mPenetrationDepth) <= skin_)
                    || !(contact.mPenetrationAxis.Dot(displacement_) < 0))
                {
                    separating_ = false;
                    ForceEarlyOut();
                }
            }

            [[nodiscard]] auto can_leave() const noexcept -> bool { return found_ && separating_; }

        private:
            JPH::Vec3 displacement_;
            float skin_;
            bool found_ = false;
            bool separating_ = true;
        };

        auto to_jolt(const glm::vec3& value) -> JPH::Vec3
        {
            return {value.x, value.y, value.z};
        }
        auto from_jolt(JPH::Vec3Arg value) -> glm::vec3
        {
            return {value.GetX(), value.GetY(), value.GetZ()};
        }

        void validate_vector(const glm::vec3& value, const char* field)
        {
            if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z))
                throw std::invalid_argument(std::string{"PhysicsWorld: non-finite "} + field);
        }

        void validate_box(const glm::vec3& centre, const glm::vec3& half_extents)
        {
            validate_vector(centre, "box centre");
            validate_vector(half_extents, "box half extents");
            if (half_extents.x <= 0 || half_extents.y <= 0 || half_extents.z <= 0)
                throw std::invalid_argument("PhysicsWorld: box half extents must be positive");
        }
    } // namespace

    struct PhysicsWorld::Impl {
        struct Metadata {
            WorldObjectId object;
            Aabb bounds;
            SurfaceMaterial surface{};
            std::vector<SurfaceMaterial> triangle_surfaces;
        };
        StaticBroadPhase broad_phase;
        JPH::ObjectVsBroadPhaseLayerFilter broad_phase_filter;
        StaticPairFilter pair_filter;
        JPH::PhysicsSystem system;
        std::vector<JPH::BodyID> bodies;
        std::vector<Metadata> metadata;
        std::vector<WorldCollider> boxes;
        std::optional<JPH::AABox> mesh_bounds;
        bool added = false;

        explicit Impl(std::size_t count)
        {
            if (count > JPH::BodyID::cMaxBodyIndex)
                throw std::invalid_argument("PhysicsWorld: too many fixture bodies");
            system.Init(
                static_cast<JPH::uint>(std::max<std::size_t>(1, count)),
                0,
                1,
                1,
                broad_phase,
                broad_phase_filter,
                pair_filter
            );
            bodies.reserve(count);
            metadata.reserve(count);
        }

        ~Impl()
        {
            auto& interface = system.GetBodyInterface();
            if (added)
                interface.RemoveBodies(bodies.data(), static_cast<int>(bodies.size()));
            interface.DestroyBodies(bodies.data(), static_cast<int>(bodies.size()));
        }

        auto add(const JPH::Shape* shape, const glm::vec3& position, Metadata data) -> const JPH::Body&
        {
            const auto bounds = shape->GetLocalBounds();
            data.bounds = {from_jolt(bounds.mMin) + position, from_jolt(bounds.mMax) + position};
            JPH::BodyCreationSettings settings{
                shape,
                to_jolt(position),
                JPH::Quat::sIdentity(),
                JPH::EMotionType::Static,
                static_cast<JPH::ObjectLayer>(query_layer(data.object.kind))
            };
            settings.mUserData = metadata.size();
            metadata.push_back(std::move(data));
            auto* body = system.GetBodyInterface().CreateBody(settings);
            if (!body)
                throw std::runtime_error("PhysicsWorld: failed to create static fixture body");
            bodies.push_back(body->GetID());
            return *body;
        }

        void activate()
        {
            if (bodies.empty())
                return;
            auto& interface = system.GetBodyInterface();
            const auto count = static_cast<int>(bodies.size());
            auto state = interface.AddBodiesPrepare(bodies.data(), count);
            interface.AddBodiesFinalize(bodies.data(), count, state, JPH::EActivation::DontActivate);
            added = true;
        }

        // All bodies are published together at construction and stay immutable until destruction.
        auto queries() const -> const JPH::NarrowPhaseQuery&
        {
            return system.GetNarrowPhaseQueryNoLock();
        }

        auto body_for_hit(const JPH::BodyID& id) const -> const JPH::Body&
        {
            const auto* body = system.GetBodyLockInterfaceNoLock().TryGetBody(id);
            if (!body)
                throw std::logic_error("PhysicsWorld: static query body disappeared");
            return *body;
        }

        [[nodiscard]] static auto hit_surface(
            const Metadata& data, const JPH::Body& body, const JPH::SubShapeID& sub_shape
        ) -> SurfaceMaterial
        {
            if (data.triangle_surfaces.empty())
                return data.surface;
            const auto& mesh = static_cast<const JPH::MeshShape&>(*body.GetShape());
            return data.triangle_surfaces.at(mesh.GetTriangleUserData(sub_shape));
        }

        auto
        hit(const JPH::Body& body,
            const JPH::SubShapeID& sub_shape,
            float distance,
            float fraction,
            const glm::vec3& position,
            const glm::vec3& normal) const -> WorldQueryHit
        {
            const auto& data = metadata.at(static_cast<std::size_t>(body.GetUserData()));
            return {distance, fraction, position, normal, hit_surface(data, body, sub_shape), data.object};
        }
    };

    PhysicsWorld::PhysicsWorld(const std::span<const WorldCollider> boxes, const std::span<const PhysicsMesh> meshes)
    {
        initialize_jolt();
        impl_ = std::make_unique<Impl>(boxes.size() + meshes.size());
        impl_->boxes.assign(boxes.begin(), boxes.end());
        for (const auto& box : boxes)
        {
            const auto half_extents = (box.bounds.maxs - box.bounds.mins) * .5F;
            const auto centre = (box.bounds.maxs + box.bounds.mins) * .5F;
            validate_box(centre, half_extents);
            JPH::BoxShapeSettings settings{to_jolt(half_extents), 0};
            const auto shape = settings.Create();
            if (shape.HasError())
                throw std::invalid_argument("PhysicsWorld: box shape: " + std::string{shape.GetError()});
            impl_->add(shape.Get(), centre, {.object = box.object, .surface = box.surface});
        }
        for (const auto& mesh : meshes)
        {
            if (mesh.triangles.empty())
                throw std::invalid_argument("PhysicsWorld: mesh has no triangles");
            if (mesh.triangles.size() > std::numeric_limits<JPH::uint32>::max())
                throw std::invalid_argument("PhysicsWorld: too many mesh triangles");
            JPH::TriangleList triangles;
            Impl::Metadata data{.object = mesh.object};
            triangles.reserve(mesh.triangles.size());
            data.triangle_surfaces.reserve(mesh.triangles.size());
            for (const auto& triangle : mesh.triangles)
            {
                validate_vector(triangle.a, "triangle vertex");
                validate_vector(triangle.b, "triangle vertex");
                validate_vector(triangle.c, "triangle vertex");
                const auto area = glm::cross(triangle.b - triangle.a, triangle.c - triangle.a);
                if (!std::isfinite(glm::dot(area, area)) || glm::dot(area, area) <= 1e-12F)
                    throw std::invalid_argument("PhysicsWorld: degenerate mesh triangle");
                triangles.emplace_back(
                    to_jolt(triangle.a),
                    to_jolt(triangle.b),
                    to_jolt(triangle.c),
                    0,
                    static_cast<JPH::uint32>(data.triangle_surfaces.size())
                );
                data.triangle_surfaces.push_back(triangle.surface);
            }
            JPH::MeshShapeSettings settings{triangles};
            settings.mPerTriangleUserData = true;
            const auto shape = settings.Create();
            if (shape.HasError())
                throw std::invalid_argument("PhysicsWorld: mesh shape: " + std::string{shape.GetError()});
            const auto& bounds = impl_->add(shape.Get(), {}, std::move(data)).GetWorldSpaceBounds();
            if (impl_->mesh_bounds)
                impl_->mesh_bounds->Encapsulate(bounds);
            else
                impl_->mesh_bounds = bounds;
        }
        impl_->activate();
    }

    PhysicsWorld::~PhysicsWorld() = default;

    auto PhysicsWorld::object_bounds(WorldObjectId object) const -> std::optional<Aabb>
    {
        for (const auto& data : impl_->metadata)
            if (data.object == object)
                return data.bounds;
        return {};
    }

    auto PhysicsWorld::box_colliders() const noexcept -> std::span<const WorldCollider>
    {
        return impl_->boxes;
    }

    auto PhysicsWorld::raycast(
        const glm::vec3& origin,
        const glm::vec3& direction,
        const float max_distance,
        const WorldQueryMask mask
    ) const -> std::optional<WorldQueryHit>
    {
        RELAYCORE_PROFILE_FUNCTION();
        validate_vector(origin, "ray origin");
        validate_vector(direction, "ray direction");
        if (!std::isfinite(max_distance) || std::abs(glm::dot(direction, direction) - 1) > .0001F)
            throw std::invalid_argument("PhysicsWorld: ray requires a unit direction and finite distance");
        if (max_distance < 0)
            return {};
        const JPH::RRayCast ray{to_jolt(origin), to_jolt(direction * max_distance)};
        JPH::RayCastResult result;
        if (!impl_->queries().CastRay(ray, result, {}, QueryLayers{mask}))
            return {};
        const auto& body = impl_->body_for_hit(result.mBodyID);
        const auto point = ray.GetPointOnRay(result.mFraction);
        const auto normal = result.mFraction == 0
                                ? glm::vec3{}
                                : from_jolt(body.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
        return impl_->hit(
            body,
            result.mSubShapeID2,
            result.mFraction * max_distance,
            result.mFraction,
            from_jolt(point),
            normal
        );
    }

    auto PhysicsWorld::ray_hits_mesh_excluding(
        const glm::vec3& origin, const glm::vec3& displacement, const SurfaceMaterial transparent
    ) const -> bool
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (!impl_->mesh_bounds || displacement == glm::vec3{})
            return false;
        validate_vector(origin, "audio ray origin");
        validate_vector(displacement, "audio ray displacement");

        class OpaqueHit final : public JPH::CastRayCollector {
        public:
            OpaqueHit(const Impl& world, SurfaceMaterial transparent) : world_(world), transparent_(transparent) {}

            void AddHit(const JPH::RayCastResult& hit) override
            {
                const auto& body = world_.body_for_hit(hit.mBodyID);
                const auto& data = world_.metadata.at(static_cast<std::size_t>(body.GetUserData()));
                // Keep looking beyond transparent triangles, including triangles in the same mesh.
                if (Impl::hit_surface(data, body, hit.mSubShapeID2) != transparent_)
                    ForceEarlyOut();
            }

        private:
            const Impl& world_;
            SurfaceMaterial transparent_;
        };

        OpaqueHit collector{*impl_, transparent};
        JPH::RayCastSettings settings;
        settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
        impl_->queries().CastRay(
            {to_jolt(origin), to_jolt(displacement)},
            settings,
            collector,
            {},
            QueryLayers{WorldQueryMask::Static},
            MeshBodies{impl_->boxes.size()}
        );
        return collector.ShouldEarlyOut();
    }

    auto PhysicsWorld::cast_box(
        const glm::vec3& centre,
        const glm::vec3& half_extents,
        const glm::vec3& displacement,
        const WorldQueryMask mask
    ) const -> std::optional<WorldQueryHit>
    {
        return cast_box(centre, half_extents, displacement, mask, false);
    }

    auto PhysicsWorld::cast_box(
        const glm::vec3& centre,
        const glm::vec3& half_extents,
        const glm::vec3& displacement,
        const WorldQueryMask mask,
        const bool meshes_only
    ) const -> std::optional<WorldQueryHit>
    {
        RELAYCORE_PROFILE_FUNCTION();
        validate_box(centre, half_extents);
        validate_vector(displacement, "box displacement");
        if (displacement == glm::vec3{})
            return overlap_box(centre, half_extents, mask);
        if (meshes_only && !impl_->mesh_bounds)
            return {};
        const JPH::BoxShape shape{to_jolt(half_extents), 0};
        const JPH::RShapeCast
            cast{&shape, JPH::Vec3::sReplicate(1), JPH::RMat44::sTranslation(to_jolt(centre)), to_jolt(displacement)};
        JPH::ShapeCastSettings settings;
        settings.SetBackFaceMode(JPH::EBackFaceMode::CollideWithBackFaces);
        settings.mReturnDeepestPoint = true;
        if (meshes_only)
        {
            // Mirror Jolt's broad-phase cast against an enclosing bound. A possible hit still uses the
            // original collector and body order; authored AABBs are handled separately by WorldQuery.
            auto start_bounds = cast.mShapeWorldBounds;
            start_bounds.ExpandBy(JPH::Vec3::sReplicate(settings.mExtraConvexRadius));
            const auto extent = start_bounds.GetExtent();
            if (JPH::RayAABox(
                    start_bounds.GetCenter(),
                    JPH::RayInvDirection{cast.mDirection},
                    impl_->mesh_bounds->mMin - extent,
                    impl_->mesh_bounds->mMax + extent
                ) > JPH::CollisionCollectorTraitsCastShape::InitialEarlyOutFraction)
                return {};
        }
        JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
        const MeshBodies mesh_filter{impl_->boxes.size()};
        const JPH::BodyFilter all_bodies;
        impl_->queries().CastShape(
            cast,
            settings,
            JPH::RVec3::sZero(),
            collector,
            {},
            QueryLayers{mask},
            meshes_only ? mesh_filter : all_bodies
        );
        if (!collector.HadHit())
            return {};
        const auto& result = collector.mHit;
        return impl_->hit(
            impl_->body_for_hit(result.mBodyID2),
            result.mSubShapeID2,
            result.mFraction * glm::length(displacement),
            result.mFraction,
            from_jolt(result.mContactPointOn2),
            from_jolt(-result.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero()))
        );
    }

    auto PhysicsWorld::separating_from_shallow_mesh_contact(
        const glm::vec3& centre, const glm::vec3& half_extents, const glm::vec3& displacement, const float skin
    ) const -> bool
    {
        const JPH::BoxShape shape{to_jolt(half_extents), 0};
        JPH::CollideShapeSettings settings;
        settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
        settings.mMaxSeparationDistance = skin;
        SeparatingMeshContacts contacts{to_jolt(displacement), skin};
        impl_->queries().CollideShape(
            &shape,
            JPH::Vec3::sReplicate(1),
            JPH::RMat44::sTranslation(to_jolt(centre)),
            settings,
            JPH::RVec3::sZero(),
            contacts,
            {},
            QueryLayers{WorldQueryMask::World},
            MeshBodies{impl_->boxes.size()}
        );
        return contacts.can_leave();
    }

    auto
    PhysicsWorld::overlap_box(const glm::vec3& centre, const glm::vec3& half_extents, const WorldQueryMask mask) const
        -> std::optional<WorldQueryHit>
    {
        RELAYCORE_PROFILE_FUNCTION();
        validate_box(centre, half_extents);
        const JPH::BoxShape shape{to_jolt(half_extents), 0};
        JPH::CollideShapeSettings settings;
        settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
        JPH::ClosestHitCollisionCollector<JPH::CollideShapeCollector> collector;
        impl_->queries().CollideShape(
            &shape,
            JPH::Vec3::sReplicate(1),
            JPH::RMat44::sTranslation(to_jolt(centre)),
            settings,
            JPH::RVec3::sZero(),
            collector,
            {},
            QueryLayers{mask}
        );
        if (!collector.HadHit())
            return {};
        const auto& result = collector.mHit;
        return impl_->hit(
            impl_->body_for_hit(result.mBodyID2),
            result.mSubShapeID2,
            0,
            0,
            from_jolt(result.mContactPointOn2),
            from_jolt(-result.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero()))
        );
    }
} // namespace RelayCore::physics
