#pragma once

#include "relaycore/physics/world_query.h"
#include "relaycore/world/blockout_level.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace RelayCore::gameplay
{
    struct CombatFireResult;
}

namespace RelayGame
{
    // A discovered instruction belongs to a stable authored interaction, not a UI string or entity index.
    struct InstructionEntry {
        std::string id;
        std::string label;
        std::string text;
    };
    inline constexpr std::size_t max_instruction_entries = 128;
    void remember_instruction(std::vector<InstructionEntry>& journal, InstructionEntry entry);
    [[nodiscard]] auto instruction_read_seconds(std::string_view text) noexcept -> float;

    struct BulletImpactMark {
        RelayCore::physics::WorldQueryHit hit;
        float radius = 0.032F;
        // Derived from the current pane, not serialized. Glass triangles are clipped in its plane.
        std::optional<RelayCore::physics::Aabb> glass_bounds{};
    };

    struct WeaponImpactFeedback {
        std::optional<RelayCore::physics::WorldQueryHit> glass{};
        std::optional<RelayCore::physics::WorldQueryHit> crate{};
        std::optional<RelayCore::physics::WorldQueryHit> hard{};
        std::optional<RelayCore::physics::WorldQueryHit> metal{};
    };

    [[nodiscard]] auto weapon_impact_feedback(std::span<const RelayCore::gameplay::CombatFireResult> rays)
        -> WeaponImpactFeedback;
    [[nodiscard]] auto weapon_impact_is_metal(RelayCore::SurfaceMaterial surface) -> bool;

    enum class FootstepSurface {
        Concrete,
        Metal,
        Tile
    };

    [[nodiscard]] auto footstep_surface(const RelayCore::BlockoutLevel& level, glm::vec3 feet) -> FootstepSurface;
    [[nodiscard]] auto native_footstep_surface(
        const RelayCore::physics::PhysicsWorld& native_world, const RelayCore::physics::Aabb& player_bounds
    ) -> std::optional<FootstepSurface>;

    struct LocomotionFeedback {
        bool step = false;
        bool jumped = false;
        float landed = 0.0F;

        [[nodiscard]] auto contact_volume() const noexcept -> float
        {
            return landed > 0.0F ? landed : 1.0F;
        }
    };

    class PlayerFeedback {
    public:
        void reset() noexcept;
        [[nodiscard]] auto update(
            float dt,
            glm::vec3 displacement,
            float previous_vertical_speed,
            bool was_grounded,
            bool grounded,
            bool noclip
        ) -> LocomotionFeedback;
        [[nodiscard]] auto eye_offset(float amount) const noexcept -> float;
        [[nodiscard]] auto phase() const noexcept -> float
        {
            return phase_;
        }
        [[nodiscard]] auto stride() const noexcept -> float
        {
            return stride_;
        }
        [[nodiscard]] auto landing() const noexcept -> float
        {
            return landing_;
        }
        [[nodiscard]] auto travel_direction() const noexcept -> glm::vec3
        {
            return travel_direction_;
        }

    private:
        float phase_ = 0.0F;
        float stride_ = 0.0F;
        float step_progress_ = 0.0F;
        float landing_ = 0.0F;
        float airborne_time_ = 0.0F;
        glm::vec3 travel_direction_{0.0F, 0.0F, 1.0F};
    };
} // namespace RelayGame
