#include "relaygame/world_hydraulics.h"

#include "relaycore/gameplay/interaction_descriptors.h"
#include "relaycore/gameplay/interaction_runtime.h"
#include "relaygame/world_environment.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace RelayGame
{
    namespace
    {
        struct Obstacle {
            double x0, x1, y0, y1, z0, z1;
        };

        // Exact union of the axis-aligned x/z rectangles in a vertical interval.
        auto occupied_area(std::span<const Obstacle> obstacles, double low, double high) -> double
        {
            std::vector<double> xs;
            for (const auto& obstacle : obstacles)
                if (obstacle.y0 < high && obstacle.y1 > low)
                {
                    xs.push_back(obstacle.x0);
                    xs.push_back(obstacle.x1);
                }
            std::ranges::sort(xs);
            xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
            double area = 0;
            std::vector<std::pair<double, double>> intervals;
            for (std::size_t i = 1; i < xs.size(); ++i)
            {
                intervals.clear();
                for (const auto& obstacle : obstacles)
                    if (obstacle.y0 < high && obstacle.y1 > low && obstacle.x0 < xs[i] && obstacle.x1 > xs[i - 1])
                        intervals.emplace_back(obstacle.z0, obstacle.z1);
                std::ranges::sort(intervals);
                double covered = 0, end = -std::numeric_limits<double>::infinity();
                for (const auto& [z0, z1] : intervals)
                    if (z1 > end)
                    {
                        covered += z1 - std::max(z0, end);
                        end = z1;
                    }
                area += (xs[i] - xs[i - 1]) * covered;
            }
            return area;
        }

        using RelayCore::gameplay::DoorState;
        using RelayCore::gameplay::RuntimeDoor;

        auto find_door(std::span<const RuntimeDoor> doors, int entity) noexcept -> const RuntimeDoor*
        {
            const auto found = std::ranges::find(doors, entity, &RuntimeDoor::authored_entity_index);
            return found == doors.end() ? nullptr : &*found;
        }

        auto selected_receiver(const WaterHydraulics& transfer, std::span<const RuntimeDoor> doors) noexcept
            -> const WaterTransferReceiver*
        {
            const WaterTransferReceiver* selected = nullptr;
            for (const auto& receiver : transfer.receivers)
            {
                const auto* drive = find_door(doors, receiver.drive);
                if (drive && (drive->state == DoorState::Opening || drive->state == DoorState::Open))
                {
                    if (selected)
                        return nullptr; // Invalid competing drives must not create water.
                    selected = &receiver;
                }
            }
            return selected;
        }

        auto receiving_height(const WaterTransferReceiver& receiver, const RuntimeDoor& drive) noexcept -> double
        {
            return receiver.low + std::clamp(double(drive.open_fraction), 0., 1.) * (receiver.high - receiver.low);
        }
    } // namespace

    auto WaterVolumeCurve::volume_at(double height) const noexcept -> double
    {
        if (slices.empty() || height <= slices.front().lower)
            return 0;
        for (const auto& slice : slices)
            if (height <= slice.upper)
                return std::clamp(slice.before + (height - slice.lower) * slice.area, 0., capacity);
        return capacity;
    }

    auto WaterVolumeCurve::height_at(double volume) const noexcept -> double
    {
        if (slices.empty())
            return 0;
        if (volume <= 0)
            return slices.front().lower;
        if (volume >= capacity)
            return slices.back().upper;
        for (const auto& slice : slices)
            if (slice.area > 0 && volume <= slice.before + (slice.upper - slice.lower) * slice.area)
                return slice.lower + (volume - slice.before) / slice.area;
        return slices.back().upper;
    }

    auto build_water_volume_curve(
        std::span<const RelayCore::BlockoutSolid> solids,
        glm::vec3 center,
        double width,
        double length,
        double low,
        double high
    ) -> WaterVolumeCurve
    {
        if (!(width > 0 && length > 0 && high > low) || !std::isfinite(width * length * (high - low)))
            throw std::runtime_error("Invalid hydraulic basin footprint or depth");
        const double x0 = center.x - width * .5, x1 = center.x + width * .5;
        const double z0 = center.z - length * .5, z1 = center.z + length * .5;
        std::vector<Obstacle> clipped;
        std::vector<double> ys{low, high};
        for (const auto& solid : solids)
        {
            const Obstacle box{
                std::max(x0, double(solid.mins.x)),
                std::min(x1, double(solid.maxs.x)),
                std::max(low, double(solid.mins.y)),
                std::min(high, double(solid.maxs.y)),
                std::max(z0, double(solid.mins.z)),
                std::min(z1, double(solid.maxs.z))
            };
            if (box.x0 < box.x1 && box.y0 < box.y1 && box.z0 < box.z1)
            {
                clipped.push_back(box);
                ys.push_back(box.y0);
                ys.push_back(box.y1);
            }
        }
        std::ranges::sort(ys);
        ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
        WaterVolumeCurve curve;
        for (std::size_t i = 1; i < ys.size(); ++i)
        {
            const double area = std::max(0., width * length - occupied_area(clipped, ys[i - 1], ys[i]));
            curve.slices.push_back({ys[i - 1], ys[i], area, curve.capacity});
            curve.capacity += area * (ys[i] - ys[i - 1]);
        }
        if (!(curve.capacity > 0) || !std::isfinite(curve.capacity))
            throw std::runtime_error("Hydraulic basin has no free water volume");
        return curve;
    }

    void configure_water_transfers(
        std::span<EnvironmentEffect> effects,
        const RelayCore::BlockoutLevel& level,
        std::span<const RelayCore::gameplay::DoorDesc> doors
    )
    {
        bool configured = false;
        for (auto& source : effects)
        {
            if (!source.hydraulic)
                continue;
            auto& transfer = *source.hydraulic;
            // The authored controller owns two mutually exclusive receivers, with one access shutter.
            // Avoid silent unsupported interactions between multiple independent hydraulic controllers.
            if (configured || source.water_transfer_drives.size() != 2 || transfer.valves.size() != 2
                || transfer.valves[0] == transfer.valves[1] || transfer.pump_head <= 0 || transfer.discharge <= 0
                || transfer.discharge > 1 || transfer.time_scale <= 0 || transfer.release_speed <= 0)
                throw std::runtime_error("Invalid exclusive hydraulic transfer controller");
            configured = true;
            transfer.donor = build_water_volume_curve(
                level.solids,
                source.origin,
                source.water_width,
                source.water_depth,
                source.water_bottom,
                transfer.ceiling
            );
            transfer.total_volume = transfer.donor.capacity;
            for (std::size_t i = 0; i < source.water_transfer_drives.size(); ++i)
            {
                const auto drive = source.water_transfer_drives[i];
                auto receiver = std::ranges::find_if(effects, [&](const auto& e) {
                    return e.kind == EnvironmentKind::WaterSurface && e.door_entity == drive
                           && e.water_transfer_drives.empty();
                });
                const auto valve =
                    std::ranges::find(doors, transfer.valves[i], &RelayCore::gameplay::DoorDesc::authored_entity_index);
                if (receiver == effects.end() || valve == doors.end() || valve->open_offset.y <= 0
                    || valve->moving_platform || valve->blocks_when_closed || receiver->water_travel <= 0
                    || std::abs(receiver->origin.y - receiver->water_bottom) > .001F)
                    throw std::runtime_error(
                        "Hydraulic receiver needs a dry starting basin and a vertically opening sluice"
                    );
                const auto extent = valve->closed_bounds.maxs - valve->closed_bounds.mins;
                const auto center = (valve->closed_bounds.mins + valve->closed_bounds.maxs) * .5F;
                const auto inward = receiver->origin - center;
                receiver->water_inlet = WaterInlet{
                    {center.x, center.z},
                    extent.x < extent.z ? glm::vec2{inward.x < 0 ? -1.F : 1.F, 0.F}
                                        : glm::vec2{0.F, inward.z < 0 ? -1.F : 1.F}
                };
                const double area = std::min(extent.y, valve->open_offset.y) * std::max(extent.x, extent.z);
                WaterTransferReceiver destination{
                    .drive = drive,
                    .valve = transfer.valves[i],
                    .low = receiver->water_bottom,
                    .high = receiver->origin.y + receiver->water_travel,
                    .opening_area = area,
                    .curve = build_water_volume_curve(
                        level.solids,
                        receiver->origin,
                        receiver->water_width,
                        receiver->water_depth,
                        receiver->water_bottom,
                        receiver->origin.y + receiver->water_travel
                    )
                };
                if (!(destination.opening_area > 0) || transfer.pump_head <= destination.high - source.water_bottom)
                    throw std::runtime_error("Hydraulic pump head or sluice opening is insufficient");
                transfer.total_volume = std::min(transfer.total_volume, destination.curve.capacity);
                transfer.receivers.push_back(std::move(destination));
            }
            for (auto& receiver : transfer.receivers)
            {
                receiver.high = receiver.curve.height_at(transfer.total_volume);
                auto effect = std::ranges::find_if(effects, [&](const auto& e) {
                    return e.kind == EnvironmentKind::WaterSurface && e.door_entity == receiver.drive;
                });
                effect->water_travel = static_cast<float>(receiver.high - receiver.low);
            }
        }
    }

    auto read_water_transfer(const WaterHydraulics& transfer, std::span<const RuntimeDoor> doors) noexcept
        -> WaterTransferReading
    {
        WaterTransferReading reading;
        for (const auto& receiver : transfer.receivers)
            if (const auto* drive = find_door(doors, receiver.drive))
                reading.received_volume += receiver.curve.volume_at(receiving_height(receiver, *drive));
        reading.received_volume = std::clamp(reading.received_volume, 0., transfer.total_volume);
        reading.donor_volume = transfer.total_volume - reading.received_volume;
        reading.donor_height = static_cast<float>(transfer.donor.height_at(reading.donor_volume));
        const auto* receiver = selected_receiver(transfer, doors);
        if (!receiver || reading.donor_volume <= 0)
            return reading;
        const auto* drive = find_door(doors, receiver->drive);
        const auto* valve = find_door(doors, receiver->valve);
        if (!drive || !valve || drive->state != DoorState::Opening)
            return reading;
        // A powered transfer is required: the receiving well ends above the donor.
        // Energy head and actual open sluice area set the physical discharge.
        const double head = transfer.pump_head + reading.donor_height - receiving_height(*receiver, *drive);
        const double suction =
            std::sqrt(std::clamp((reading.donor_height - transfer.donor.slices.front().lower) / .35, 0., 1.));
        reading.flow = transfer.discharge * receiver->opening_area * std::clamp(double(valve->open_fraction), 0., 1.)
                       * std::sqrt(2 * 9.81 * std::max(0., head)) * suction;
        return reading;
    }

    auto update_hydraulic_doors(
        float dt,
        const RelayCore::physics::Aabb& actor,
        std::span<EnvironmentEffect> effects,
        std::vector<RuntimeDoor>& doors
    ) -> std::uint32_t
    {
        using RelayCore::gameplay::DoorDriveOverride;
        const auto configured = std::ranges::find_if(effects, [](const auto& e) {
            return e.hydraulic.has_value();
        });
        if (configured == effects.end() || !(dt > 0))
            return RelayCore::gameplay::update_doors(dt, actor, doors);
        const auto& transfer = *configured->hydraulic;
        const auto reading = read_water_transfer(transfer, doors);
        const auto* selected = selected_receiver(transfer, doors);
        // No per-tick allocation. Two receivers and one access shutter are authored and validated.
        std::array<DoorDriveOverride, 3> overrides{};
        std::size_t count = 0;
        for (const auto& receiver : transfer.receivers)
        {
            const auto* drive = find_door(doors, receiver.drive);
            if (!drive || drive->state != DoorState::Opening)
                continue;
            float fraction = drive->open_fraction;
            if (&receiver == selected && reading.flow > 0)
            {
                const double current = receiver.curve.volume_at(receiving_height(receiver, *drive));
                const double moved = std::min(reading.donor_volume, reading.flow * transfer.time_scale * dt);
                const double target = std::min(transfer.total_volume, current + moved);
                fraction = target >= transfer.total_volume - 1e-5
                               ? 1.F
                               : static_cast<float>(
                                     (receiver.curve.height_at(target) - receiver.low) / (receiver.high - receiver.low)
                                 );
            }
            overrides[count++] = {receiver.drive, std::clamp(fraction, drive->open_fraction, 1.F)};
        }
        if (const auto* access = find_door(doors, configured->door_entity);
            access && access->state == DoorState::Opening)
        {
            const bool drained = reading.donor_volume <= .005;
            // Leave no crouch-sized opening while the lower stair is submerged.
            // A prior save which is already farther open will never be forced backwards.
            const float cap = drained ? 1.F : std::max(.25F, access->open_fraction);
            const float speed = drained ? std::max(transfer.release_speed, access->move_speed) : access->move_speed;
            overrides[count++] = {configured->door_entity, std::min(cap, access->open_fraction + speed * dt)};
        }
        const auto active = RelayCore::gameplay::update_doors(dt, actor, doors, std::span{overrides}.first(count));
        // Use delivered volume so a stalled float cannot stir either surface.
        const double delivered = selected && reading.flow > 0
                                     ? read_water_transfer(transfer, doors).received_volume - reading.received_volume
                                     : 0;
        constexpr double full_agitation_flow = 5.0; // Cubic metres per hydraulic second.
        const float agitation =
            static_cast<float>(std::clamp(delivered / (dt * transfer.time_scale * full_agitation_flow), 0., 1.));
        constexpr float response_per_second = 6.F;
        const float blend = -std::expm1(-response_per_second * dt);
        for (auto& effect : effects)
            if (effect.kind == EnvironmentKind::WaterSurface)
            {
                const bool on_transfer = &effect == &*configured || (selected && effect.door_entity == selected->drive);
                effect.water_agitation = std::lerp(effect.water_agitation, on_transfer ? agitation : 0.F, blend);
            }
        return active;
    }
} // namespace RelayGame
