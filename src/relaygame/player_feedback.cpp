#include "relaygame/player_feedback.h"

#include "relaycore/gameplay/combat_runtime.h"
#include "relaycore/physics/physics_world.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <limits>
#include <utility>

namespace RelayGame
{
    void remember_instruction(std::vector<InstructionEntry>& journal, InstructionEntry entry)
    {
        if (entry.id.empty() || entry.id.size() > 192 || entry.label.size() > 256
            || entry.text.empty() || entry.text.size() > 1024)
            return;
        const auto found = std::ranges::find(journal, entry.id, &InstructionEntry::id);
        if (found != journal.end())
        {
            *found = std::move(entry);
            return;
        }
        if (journal.size() < max_instruction_entries)
            journal.push_back(std::move(entry));
    }

    auto instruction_read_seconds(const std::string_view text) noexcept -> float
    {
        // UTF-8 Cyrillic uses multiple bytes; count visible code point starts.
        const auto characters = std::ranges::count_if(text, [](const unsigned char c) {
            return (c & 0xc0U) != 0x80U;
        });
        return std::clamp(4.F + static_cast<float>(characters)/24.F, 4.F, 8.F);
    }

    auto weapon_impact_is_metal(const RelayCore::SurfaceMaterial surface) -> bool
    {
        using M = RelayCore::SurfaceMaterial;
        switch (surface)
        {
            case M::Metal:
            case M::Corridor:
            case M::Platform:
            case M::PlatformTop:
            case M::PlatformTop2:
            case M::Hazard:
            case M::Beam:
            case M::Trim:
            case M::WallPanel:
            case M::Post:
                return true;
            default:
                return false;
        }
    }
    auto weapon_impact_feedback(const std::span<const RelayCore::gameplay::CombatFireResult> rays)
        -> WeaponImpactFeedback
    {
        WeaponImpactFeedback result;
        for (const auto& ray : rays)
        {
            if (!ray.fired || !ray.world_impact)
                continue;
            const auto& hit = *ray.world_impact;
            auto* selected = hit.surface == RelayCore::SurfaceMaterial::Glass   ? &result.glass
                             : hit.surface == RelayCore::SurfaceMaterial::Crate ? &result.crate
                             : weapon_impact_is_metal(hit.surface)              ? &result.metal
                                                                                : &result.hard;
            // One nearest cue per surface family keeps a shotgun discharge bounded.
            if (!*selected || hit.distance < (*selected)->distance)
                *selected = hit;
        }
        return result;
    }

    namespace
    {
        [[nodiscard]] auto footstep_material(RelayCore::SurfaceMaterial material) -> FootstepSurface
        {
            using M = RelayCore::SurfaceMaterial;
            switch (material)
            {
                case M::Metal:
                case M::ServiceFloor:
                case M::Corridor:
                case M::Platform:
                case M::PlatformTop:
                case M::PlatformTop2:
                case M::Hazard:
                case M::Beam:
                case M::Trim:
                case M::WallPanel:
                case M::Post:
                    return FootstepSurface::Metal;
                case M::Tile:
                case M::Floor:
                    return FootstepSurface::Tile;
                default:
                    return FootstepSurface::Concrete;
            }
        }
    } // namespace

    auto footstep_surface(const RelayCore::BlockoutLevel& level, glm::vec3 feet) -> FootstepSurface
    {
        auto material = RelayCore::SurfaceMaterial::Concrete;
        float nearest = std::numeric_limits<float>::max();
        for (const auto* solids : {&level.solids, &level.prop_colliders})
            for (const auto& solid : *solids)
            {
                const float distance = feet.y - solid.maxs.y;
                if (feet.x < solid.mins.x || feet.x > solid.maxs.x || feet.z < solid.mins.z || feet.z > solid.maxs.z
                    || distance < -0.02F || distance > 0.15F || distance >= nearest)
                    continue;
                material = solid.material;
                nearest = distance;
            }
        return footstep_material(material);
    }

    auto native_footstep_surface(
        const RelayCore::physics::PhysicsWorld& native_world, const RelayCore::physics::Aabb& player_bounds
    ) -> std::optional<FootstepSurface>
    {
        const glm::vec3 centre = (player_bounds.mins + player_bounds.maxs) * 0.5F;
        const glm::vec3 feet{centre.x, player_bounds.mins.y, centre.z};
        const glm::vec3 half = (player_bounds.maxs - player_bounds.mins) * 0.5F;
        // A narrow sweep of the grounded player's sole can see support even if the centre hangs over
        // an edge. Don't select a lower mesh, a side contact, or something above the feet.
        const auto support = native_world.cast_box(
            feet + glm::vec3{0, 0.03F, 0},
            {half.x - 0.001F, 0.01F, half.z - 0.001F},
            {0, -0.04F, 0},
            RelayCore::physics::WorldQueryMask::Static
        );
        if (support && support->object.kind == RelayCore::physics::WorldObjectKind::CollisionMesh
            && support->fraction > 0.0F && support->normal.y > 0.5F
            && std::abs(support->position.y - feet.y) <= 0.02F)
            return footstep_material(support->surface);

        return std::nullopt;
    }

    void PlayerFeedback::reset() noexcept
    {
        *this = {};
    }

    auto PlayerFeedback::update(
        float dt,
        glm::vec3 displacement,
        float previous_vertical_speed,
        bool was_grounded,
        bool grounded,
        bool noclip
    ) -> LocomotionFeedback
    {
        LocomotionFeedback result;
        if (noclip)
        {
            reset();
            return result;
        }
        if (dt <= 0.0F)
            return result;
        landing_ *= std::exp(-dt * 12.0F);
        if (!grounded)
            airborne_time_ += dt;
        if (grounded && !was_grounded)
        {
            if (airborne_time_ > 0.12F && previous_vertical_speed < -2.0F)
            {
                result.landed = std::clamp((-previous_vertical_speed - 2.0F) / 8.0F, 0.15F, 1.0F);
                landing_ = result.landed;
                step_progress_ = 0;
            }
            airborne_time_ = 0;
        }
        result.jumped = was_grounded && !grounded && displacement.y > 0.01F;
        const float distance = glm::length(glm::vec2{displacement.x, displacement.z});
        // Teleports and snapshot restores must not produce a burst of steps.
        if (distance > 1.0F)
        {
            reset();
            return {};
        }
        const float speed = distance / dt;
        const bool walking = grounded && speed > 0.15F;
        const float target = walking ? std::min(speed / 3.5F, 1.0F) : 0.0F;
        stride_ += (target - stride_) * (1.0F - std::exp(-dt * 12.0F));
        if (walking)
        {
            travel_direction_ = glm::vec3{displacement.x, 0, displacement.z} / distance;
            const float step_length = 0.85F + std::min(speed, 10.0F) * 0.055F;
            phase_ = std::fmod(phase_ + distance * 3.14159265F / step_length, 6.2831853F);
            // The stock walk covers 1.68 m per cue (3.5 m/s for 0.48 s).
            // Preserve partial ground travel through stops, but cap the cadence for faster profiles.
            constexpr float metres_per_step = 1.68F;
            constexpr float minimum_step_interval = 0.32F;
            step_progress_ += std::min(distance / metres_per_step, dt / minimum_step_interval);
            if (step_progress_ >= 1.0F)
            {
                step_progress_ = std::fmod(step_progress_, 1.0F);
                result.step = result.landed == 0.0F;
            }
        }
        return result;
    }

    auto PlayerFeedback::eye_offset(float amount) const noexcept -> float
    {
        return amount * (std::cos(phase_ * 2.0F) * 0.018F * stride_ - landing_ * 0.09F);
    }
} // namespace RelayGame
