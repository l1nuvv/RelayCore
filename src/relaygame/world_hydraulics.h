#pragma once

#include "relaycore/world/blockout_level.h"

#include <span>
#include <vector>

namespace RelayCore::gameplay
{
    struct DoorDesc;
    struct RuntimeDoor;
} // namespace RelayCore::gameplay
namespace RelayCore::physics
{
    struct Aabb;
}

namespace RelayGame
{
    struct EnvironmentEffect;

    // Cross-section of the authored water footprint minus the union of submerged static solids.
    // The volume curve is prepared once. Runtime integration only visits the resulting slices.
    struct WaterVolumeSlice {
        double lower = 0, upper = 0, area = 0, before = 0;
    };

    struct WaterVolumeCurve {
        std::vector<WaterVolumeSlice> slices;
        double capacity = 0;
        [[nodiscard]] auto volume_at(double height) const noexcept -> double;
        [[nodiscard]] auto height_at(double volume) const noexcept -> double;
    };

    struct WaterTransferReceiver {
        int drive = -1;
        int valve = -1;
        double low = 0, high = 0, opening_area = 0;
        WaterVolumeCurve curve;
    };

    struct WaterHydraulics {
        std::vector<int> valves;
        std::vector<WaterTransferReceiver> receivers;
        WaterVolumeCurve donor;
        double total_volume = 0;
        double pump_head = 0, discharge = .68, time_scale = 1;
        float ceiling = -.10F, release_speed = .55F;
    };

    struct WaterTransferReading {
        double donor_volume = 0, received_volume = 0, flow = 0;
        float donor_height = 0;
    };

    [[nodiscard]] auto build_water_volume_curve(
        std::span<const RelayCore::BlockoutSolid> solids,
        glm::vec3 center,
        double width,
        double length,
        double low,
        double high
    ) -> WaterVolumeCurve;

    void configure_water_transfers(
        std::span<EnvironmentEffect> effects,
        const RelayCore::BlockoutLevel& level,
        std::span<const RelayCore::gameplay::DoorDesc> doors
    );

    [[nodiscard]] auto read_water_transfer(
        const WaterHydraulics& hydraulics,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors
    ) noexcept -> WaterTransferReading;

    [[nodiscard]] auto update_hydraulic_doors(
        float dt,
        const RelayCore::physics::Aabb& actor,
        std::span<const EnvironmentEffect> effects,
        std::vector<RelayCore::gameplay::RuntimeDoor>& doors
    ) -> std::uint32_t;
} // namespace RelayGame
