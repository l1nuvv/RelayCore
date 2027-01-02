#pragma once

#include "relaycore/world/blockout_level.h"
#include "relaygame/world_hydraulics.h"
#include "relaygame/shadowgraph.h"
#include "relaygame/glass_damage.h"

#include <array>
#include <glm/vec2.hpp>
#include <optional>
#include <span>
#include <string_view>

namespace RelayCore::gameplay
{
    struct RuntimeDoor;
}

namespace RelayGame
{
    inline constexpr std::array<std::string_view, 8>
        decal_marks{"arrow", "warning", "01", "02", "03", "exhaust", "bridge", "pump"};

    enum class EnvironmentKind {
        Fan,
        Steam,
        Sparks,
        Decal,
        Lamp,
        StatusStrip,
        LineRepeater,
        DoorLouvers,
        Damper,
        Dial,
        FilterVessel,
        Lever,
        Handwheel,
        ProjectionStrip,
        ProjectionFixture,
        FloatIndicator,
        WaterJet,
        WaterSurface,
        BreakableGlass
    };

    enum class ProjectionFixture { Lamp, Stencil, Probe, Shadowgraph, ParkingStop };

    struct WaterInlet {
        glm::vec2 position{};
        glm::vec2 direction{};
    };

    struct EnvironmentEffect {
        EnvironmentKind kind = EnvironmentKind::Fan;
        glm::vec3 origin{};
        glm::vec3 angles{};
        float scale = 1.0F;
        std::string required_target;
        std::string stop_target;
        std::string mark = "arrow";
        float delay = 0;
        float fixture_offset = 0.485F;
        float fixture_width = 0.56F;
        float fixture_depth = 0.18F;
        bool damaged = false;
        float calibration_dim = 1.F;
        std::string dimmer;
        int light_index = -1;
        float elapsed = 0;
        float age = 0;
        std::size_t decal_index = 0;
        float strength = 0;
        float phase = 0;
        float audible_gain = 0;
        bool active = false;
        float audio_forward_offset = 0; // Metres along the effect direction, audio only.
        int door_entity = -1;           // Linked effects read actual travel, not the command to move.
        float projection_turn = 0;
        ProjectionFixture projection_fixture = ProjectionFixture::Lamp;
        std::string projection_control;
        Shadowgraph::Station shadowgraph{};
        glm::vec2 shadowgraph_pose = Shadowgraph::initial_pose;
        bool shadowgraph_gripped = false;
        float water_width = 0;
        float water_depth = 0;
        float water_travel = 0;
        float water_bottom = 0;
        float water_agitation = 0;
        std::optional<WaterInlet> water_inlet{};
        std::vector<int> water_transfer_drives{};
        std::optional<WaterHydraulics> hydraulic{};
        std::optional<GlassPane> glass_pane{};
    };

    struct ProjectionStripPose {
        float turn_degrees = 0;
        float visible_fraction = 0;
    };

    [[nodiscard]] auto
    projection_strip_pose(const EnvironmentEffect& effect, std::span<const RelayCore::gameplay::RuntimeDoor> doors)
        -> ProjectionStripPose;
    [[nodiscard]] auto water_surface_height(
        const EnvironmentEffect& effect,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors
    ) noexcept -> float;
    void append_glass_blockers(std::span<const EnvironmentEffect> effects,
                               std::vector<RelayCore::physics::WorldCollider>& blockers);
    [[nodiscard]] auto glass_surface_mark(
        std::span<const EnvironmentEffect> effects,
        std::span<const RelayCore::physics::WorldCollider> solids,
        RelayCore::physics::WorldQueryHit hit, float radius
    ) -> std::optional<BulletImpactMark>;
    void apply_glass_impact(std::span<EnvironmentEffect> effects,
                           std::span<const RelayCore::physics::WorldCollider> solids,
                           RelayCore::physics::WorldQueryHit hit, std::vector<BulletImpactMark>& marks);
    void append_impact_mark(std::vector<BulletImpactMark>& marks, BulletImpactMark mark);
    [[nodiscard]] auto build_world_environment(const RelayCore::BlockoutLevel& level) -> std::vector<EnvironmentEffect>;
    void update_world_environment(
        std::span<EnvironmentEffect> effects,
        std::span<const std::string> activated_targets,
        float dt
    );
    void settle_restored_world_environment(
        std::span<EnvironmentEffect> effects,
        std::span<const std::string> activated_targets
    );
    [[nodiscard]] auto fan_motor_pitch(const EnvironmentEffect& fan) noexcept -> float;
    [[nodiscard]] auto environment_sound(EnvironmentKind kind) -> const char*;
    [[nodiscard]] auto environment_sound_origin(const EnvironmentEffect& effect) noexcept -> glm::vec3;
} // namespace RelayGame
