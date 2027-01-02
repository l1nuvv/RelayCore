#include "relaygame/world_environment.h"

#include "relaycore/gameplay/interaction_descriptors.h"
#include "relaycore/gameplay/interaction_runtime.h"
#include "relaycore/gameplay/entity_spawn_parsing.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <glm/trigonometric.hpp>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace RelayGame
{
    auto projection_strip_pose(const EnvironmentEffect& effect, std::span<const RelayCore::gameplay::RuntimeDoor> doors)
        -> ProjectionStripPose
    {
        const auto door =
            std::ranges::find(doors, effect.door_entity, &RelayCore::gameplay::RuntimeDoor::authored_entity_index);
        if (door == doors.end())
            return {};
        const float travel = door->open_fraction;
        if (effect.projection_turn == 0)
            return {0, travel}; // The blank withdraws across the middle of the slot.
        return {effect.projection_turn * (1 - travel), 1};
    }

    auto water_surface_height(
        const EnvironmentEffect& effect,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors
    ) noexcept -> float
    {
        if (effect.hydraulic)
            return read_water_transfer(*effect.hydraulic, doors).donor_height;
        const auto travel = [&](int entity) {
            const auto drive =
                std::ranges::find(doors, entity, &RelayCore::gameplay::RuntimeDoor::authored_entity_index);
            return drive == doors.end() ? 0.F : drive->open_fraction;
        };
        // The shared well follows the receiving drive, not the independent access shutter.
        float fraction = effect.water_transfer_drives.empty() ? travel(effect.door_entity) : 0.F;
        for (const int drive : effect.water_transfer_drives)
            fraction = std::max(fraction, travel(drive));
        return effect.origin.y + fraction * effect.water_travel;
    }

    auto build_world_environment(const RelayCore::BlockoutLevel& level) -> std::vector<EnvironmentEffect>
    {
        std::vector<EnvironmentEffect> result;
        int light_index = 0;
        std::optional<std::vector<RelayCore::gameplay::DoorDesc>> doors;
        for (const auto& entity : level.entities)
        {
            if (entity.classname != "world_effect" && entity.classname != "render_light")
                continue;
            const auto property = [&](const char* key, const char* fallback = "") {
                const auto found = entity.properties.find(key);
                return found == entity.properties.end() ? std::string{fallback} : found->second;
            };
            const auto number = [&](const char* key, float fallback) {
                if (!entity.properties.contains(key))
                    return fallback;
                const auto value = property(key);
                float parsed{};
                const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), parsed);
                if (error != std::errc{} || end != value.data() + value.size() || !std::isfinite(parsed))
                    throw std::runtime_error(entity.classname + "." + key + " must be finite numeric data");
                return parsed;
            };
            EnvironmentEffect effect;
            effect.origin = entity.origin;
            effect.angles = entity.angles;
            effect.required_target = property("required_target");
            effect.stop_target = property("stop_target");
            effect.delay = number("start_delay", 0);
            effect.scale = number("scale", 1);
            effect.fixture_offset = number("fixture_offset", 0.485F);
            if (effect.delay < 0 || effect.scale <= 0)
                throw std::runtime_error(entity.classname + ": start_delay must be >= 0 and scale > 0");
            if (entity.classname == "render_light")
            {
                effect.kind = EnvironmentKind::Lamp;
                effect.light_index = light_index++;
                effect.calibration_dim = std::clamp(number("calibration_dim",1.F),0.F,1.F);
                effect.dimmer = property("dimmer");
                const auto state = property("state", "working");
                if (state != "working" && state != "damaged")
                    throw std::runtime_error("render_light.state must be working or damaged");
                effect.damaged = state == "damaged";
                effect.fixture_width =
                    number("fixture_width", !effect.required_target.empty() || effect.damaged ? .56F : 0);
                effect.fixture_depth = number("fixture_depth", 0.18F);
                if (effect.fixture_width < 0 || effect.fixture_depth <= 0)
                    throw std::runtime_error("render_light: fixture_width must be >= 0 and fixture_depth > 0");
            } else
            {
                const auto kind = property("kind");
                if (kind == "breakable_glass")
                {
                    effect.kind = EnvironmentKind::BreakableGlass;
                    const auto id = property("glass_id");
                    const auto axis = property("axis", "x");
                    const float width = number("width", 0), height = number("height", 0);
                    const float thickness = number("thickness", .045F);
                    if (id.empty() || (axis != "x" && axis != "z") || width <= 0 || height <= 0
                        || thickness <= 0 || thickness >= std::min(width, height)
                        || std::ranges::any_of(result, [&](const auto& other) {
                            return other.glass_pane && other.glass_pane->id == id;
                        }))
                        throw std::runtime_error("Invalid breakable_glass geometry or identity");
                    const glm::vec3 size = axis == "x" ? glm::vec3{thickness,height,width}
                                                        : glm::vec3{width,height,thickness};
                    effect.glass_pane = GlassPane{id,{effect.origin - size * .5F,effect.origin + size * .5F},
                                                 axis == "x" ? 0 : 2};
                }
                else if (kind == "fan")
                    effect.kind = EnvironmentKind::Fan;
                else if (kind == "steam")
                    effect.kind = EnvironmentKind::Steam;
                else if (kind == "sparks")
                    effect.kind = EnvironmentKind::Sparks;
                else if (kind == "decal")
                    effect.kind = EnvironmentKind::Decal;
                else if (kind == "line_repeater")
                    effect.kind = EnvironmentKind::LineRepeater;
                else if (kind == "filter_vessel")
                    effect.kind = EnvironmentKind::FilterVessel;
                else if (kind == "float_indicator" || kind == "water_jet")
                {
                    if (effect.required_target.empty()
                        && !(kind == "float_indicator" && !effect.stop_target.empty()))
                        throw std::runtime_error("world_effect." + kind + " needs required_target");
                    effect.kind =
                        kind == "float_indicator" ? EnvironmentKind::FloatIndicator : EnvironmentKind::WaterJet;
                } else if (kind == "dial" || kind == "damper" || kind == "handwheel" || kind == "lever")
                {
                    if (effect.required_target.empty()
                        && !((kind == "handwheel" || kind == "dial") && !effect.stop_target.empty()))
                        throw std::runtime_error("world_effect." + kind + " needs required_target");
                    effect.kind = kind == "dial"     ? EnvironmentKind::Dial
                                  : kind == "damper" ? EnvironmentKind::Damper
                                  : kind == "lever"  ? EnvironmentKind::Lever
                                                     : EnvironmentKind::Handwheel;
                } else if (kind == "door_louvers" || kind == "projection_strip" || kind == "projection_fixture"
                           || kind == "water_surface")
                {
                    if (!doors)
                        doors = RelayCore::gameplay::InteractionDescriptorBuilder{level}.build().doors;
                    const auto name = property("door");
                    const auto linked = std::ranges::find(*doors, name, &RelayCore::gameplay::DoorDesc::name);
                    if (name.empty() || linked == doors->end())
                        throw std::runtime_error("world_effect." + kind + " needs an existing door: " + name);
                    effect.kind = kind == "door_louvers"       ? EnvironmentKind::DoorLouvers
                                  : kind == "projection_strip" ? EnvironmentKind::ProjectionStrip
                                  : kind == "projection_fixture" ? EnvironmentKind::ProjectionFixture
                                                                 : EnvironmentKind::WaterSurface;
                    effect.door_entity = linked->authored_entity_index;
                    if (effect.kind == EnvironmentKind::ProjectionStrip || effect.kind == EnvironmentKind::ProjectionFixture)
                        effect.projection_turn = number("turn_degrees", 0);
                    if (effect.kind == EnvironmentKind::ProjectionFixture)
                    {
                        const auto fixture = property("fixture");
                        if (fixture == "lamp") effect.projection_fixture = ProjectionFixture::Lamp;
                        else if (fixture == "stencil") effect.projection_fixture = ProjectionFixture::Stencil;
                        else if (fixture == "probe") effect.projection_fixture = ProjectionFixture::Probe;
                        else if (fixture == "parking_stop") effect.projection_fixture = ProjectionFixture::ParkingStop;
                        else if (fixture == "shadowgraph")
                        {
                            effect.projection_fixture = ProjectionFixture::Shadowgraph;
                            const auto lamp_name = property("lamp");
                            const auto lamp = std::ranges::find_if(level.entities,[&](const auto& candidate) {
                                const auto name=candidate.properties.find("targetname");
                                return candidate.classname=="render_light" && name!=candidate.properties.end() && name->second==lamp_name;
                            });
                            const auto screen=RelayCore::gameplay::detail::parse_vec3_property(entity,"receiver");
                            if(lamp==level.entities.end()||!screen||lamp->origin.z-effect.origin.z<.3F||effect.origin.z-screen->z<.25F)
                                throw std::runtime_error("shadowgraph needs an authored light, workpiece and receiver in that order");
                            effect.shadowgraph={lamp->origin,effect.origin,*screen};
                        }
                        else throw std::runtime_error("world_effect.projection_fixture needs lamp, stencil or probe");
                        effect.projection_control = property("control");
                        if (effect.projection_fixture == ProjectionFixture::Probe && effect.projection_control.empty())
                            throw std::runtime_error("world_effect.projection_fixture probe needs control");
                    }
                    if (effect.kind == EnvironmentKind::WaterSurface)
                    {
                        effect.water_width = number("width", 0);
                        effect.water_depth = number("depth", 0);
                        effect.water_travel = number("travel", 0);
                        effect.water_bottom =
                            number("bottom", std::min(effect.origin.y, effect.origin.y + effect.water_travel));
                        std::istringstream transfer{property("transfer_drives")};
                        for (std::string target; transfer >> target;)
                        {
                            const auto drive = std::ranges::find(*doors, target, &RelayCore::gameplay::DoorDesc::name);
                            if (drive == doors->end()
                                || std::ranges::find(effect.water_transfer_drives, drive->authored_entity_index)
                                       != effect.water_transfer_drives.end())
                                throw std::runtime_error(
                                    "world_effect.water_surface invalid transfer drive: " + target
                                );
                            effect.water_transfer_drives.push_back(drive->authored_entity_index);
                        }
                        std::istringstream valves{property("transfer_valves")};
                        for (std::string target; valves >> target;)
                        {
                            const auto valve = std::ranges::find(*doors, target, &RelayCore::gameplay::DoorDesc::name);
                            if (valve == doors->end())
                                throw std::runtime_error(
                                    "world_effect.water_surface invalid hydraulic valve: " + target
                                );
                            if (!effect.hydraulic)
                                effect.hydraulic.emplace();
                            effect.hydraulic->valves.push_back(valve->authored_entity_index);
                        }
                        if (effect.hydraulic)
                        {
                            effect.hydraulic->pump_head = number("pump_head", 0);
                            effect.hydraulic->discharge = number("discharge_coefficient", .68F);
                            effect.hydraulic->time_scale = number("hydraulic_time_scale", 1);
                            effect.hydraulic->ceiling = number("water_ceiling", effect.origin.y);
                            effect.hydraulic->release_speed = number("access_release_speed", .55F);
                        }
                        if (effect.water_bottom >= std::max(effect.origin.y, effect.origin.y + effect.water_travel)
                            || effect.water_width <= 0 || effect.water_depth <= 0 || effect.water_travel == 0)
                            throw std::runtime_error(
                                "world_effect.water_surface needs a positive footprint, depth and nonzero travel"
                            );
                    }
                } else
                    throw std::runtime_error(
                        "world_effect.kind must be fan, steam, sparks, decal, line_repeater, dial, damper, lever, "
                        "handwheel, "
                        "filter_vessel, door_louvers, projection_strip, float_indicator, water_jet, water_surface or breakable_glass: "
                        + kind
                    );
                if (entity.properties.contains("audio_forward_offset"))
                {
                    effect.audio_forward_offset = number("audio_forward_offset", 0);
                    if (effect.audio_forward_offset < 0 || environment_sound(effect.kind)[0] == '\0')
                        throw std::runtime_error(
                            "world_effect.audio_forward_offset needs a sound and a nonnegative distance"
                        );
                    const auto position = environment_sound_origin(effect);
                    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
                        throw std::runtime_error("world_effect.audio_forward_offset exceeds finite coordinates");
                }
                effect.mark = property("mark", "arrow");
                if (effect.kind == EnvironmentKind::LineRepeater
                    && (effect.required_target.empty() || (effect.mark != "01" && effect.mark != "02")))
                    throw std::runtime_error("world_effect.line_repeater needs required_target and mark 01 or 02");
                if (effect.kind == EnvironmentKind::Decal)
                {
                    const auto mark = std::ranges::find(decal_marks, effect.mark);
                    if (mark == decal_marks.end())
                        throw std::runtime_error("Unknown world_effect.mark: " + effect.mark);
                    effect.decal_index = static_cast<std::size_t>(mark - decal_marks.begin());
                }
            }
            if (entity.classname == "render_light" && entity.properties.contains("status_target"))
            {
                const auto target = property("status_target");
                if (target.empty() || effect.fixture_width <= 0)
                    throw std::runtime_error("render_light.status_target needs a target and a visible fixture");
                result.push_back(effect);
                // The indicator has its own power supply, not a second local light or a gameplay trigger.
                effect.kind = EnvironmentKind::StatusStrip;
                effect.light_index = -1;
                effect.required_target = target;
                effect.stop_target.clear();
                effect.delay = 0;
            }
            result.push_back(std::move(effect));
        }
        update_world_environment(result, {}, 0);
        if (doors)
            configure_water_transfers(result, level, *doors);
        return result;
    }

    void update_world_environment(std::span<EnvironmentEffect> effects, std::span<const std::string> targets, float dt)
    {
        const auto triggered = [&](const std::string& target) {
            return !target.empty() && std::ranges::find(targets, target) != targets.end();
        };
        for (auto& effect : effects)
        {
            effect.age += dt;
            const bool active =
                (effect.required_target.empty() || triggered(effect.required_target)) && !triggered(effect.stop_target);
            effect.elapsed = active ? (effect.active ? effect.elapsed + dt : 0) : 0;
            effect.active = active;
            const float running = effect.elapsed - effect.delay;
            float target = active && running >= 0 ? 1.0F : 0.0F;
            if (effect.kind == EnvironmentKind::Lamp)
            {
                if (target > 0 && (!effect.required_target.empty() && running < 0.8F))
                    target = std::fmod(running, 0.23F) < 0.08F ? 0.08F : 0.65F;
                if (effect.damaged && std::fmod(effect.age, 2.7F) < 0.20F)
                    target *= 0.08F;
                effect.strength = target;
            } else if (effect.kind == EnvironmentKind::StatusStrip)
            {
                // A slow breathing length rather than blinking the room illumination.
                effect.phase = .50F - .25F * std::cos(effect.age * 2.0943951F);
                effect.strength = std::clamp(effect.strength + (active ? dt : -dt), 0.F, 1.F);
            } else if (effect.kind == EnvironmentKind::LineRepeater || effect.kind == EnvironmentKind::Damper
                       || effect.kind == EnvironmentKind::Dial || effect.kind == EnvironmentKind::Handwheel
                       || effect.kind == EnvironmentKind::Lever || effect.kind == EnvironmentKind::FloatIndicator)
            {
                effect.strength = std::clamp(effect.strength + (target > 0 ? dt : -dt) * 1.5F, 0.F, 1.F);
            } else if (effect.kind == EnvironmentKind::Fan || effect.kind == EnvironmentKind::Steam)
            {
                // Exponential response keeps startup and coast-down independent of frame rate.
                const float rate = effect.kind == EnvironmentKind::Fan ? 0.75F : 2.0F;
                effect.strength += (target - effect.strength) * (1.0F - std::exp(-dt * rate));
                effect.phase = std::fmod(effect.phase + effect.strength * dt * 8.0F, 6.2831853F);
            } else
                effect.strength = target;
        }
    }

    void settle_restored_world_environment(std::span<EnvironmentEffect> effects, std::span<const std::string> targets)
    {
        update_world_environment(effects, targets, 0);
        update_world_environment(effects, targets, 30);
        // The new spatial voices have not started yet. Keep spark flashes on the electrical WAV's
        // first burst, not on the artificial 30-second warmup used for machinery and delayed targets.
        for (auto& effect : effects)
            if (effect.kind == EnvironmentKind::Sparks)
                effect.age = 0;
            else if (effect.kind == EnvironmentKind::WaterSurface)
                effect.water_agitation = 0;
    }

    auto fan_motor_pitch(const EnvironmentEffect& fan) noexcept -> float
    {
        // Start one octave below the recorded motor; the turning blades and the sound
        // reach running speed together. Strength still controls when the fan is audible.
        return std::lerp(0.5F, 1.0F, fan.strength);
    }

    auto environment_sound_origin(const EnvironmentEffect& effect) noexcept -> glm::vec3
    {
        if (effect.audio_forward_offset == 0)
            return effect.origin;

        // Transform local +Z by the same yaw and pitch used by the rendered effect.
        const float yaw = glm::radians(effect.angles.x), pitch = glm::radians(effect.angles.y);
        const float horizontal = std::cos(pitch);
        const glm::vec3 forward{std::sin(yaw) * horizontal, -std::sin(pitch), std::cos(yaw) * horizontal};
        return effect.origin + forward * effect.audio_forward_offset;
    }

    void append_glass_blockers(std::span<const EnvironmentEffect> effects,
                               std::vector<RelayCore::physics::WorldCollider>& blockers)
    {
        using namespace RelayCore::physics;
        for (std::size_t i = 0; i < effects.size(); ++i)
            if (const auto& pane = effects[i].glass_pane; pane && !pane->broken())
                blockers.push_back({pane->bounds, RelayCore::SurfaceMaterial::Glass,
                                    {WorldObjectKind::GlassPane, i, -1}});
    }

    auto glass_surface_mark(std::span<const EnvironmentEffect> effects,
                           std::span<const RelayCore::physics::WorldCollider> solids,
                           RelayCore::physics::WorldQueryHit hit, float radius) -> std::optional<BulletImpactMark>
    {
        using namespace RelayCore::physics;
        if (hit.surface != RelayCore::SurfaceMaterial::Glass)
            return std::nullopt;
        const Aabb* bounds = nullptr;
        if (hit.object.kind == WorldObjectKind::GlassPane)
        {
            if (hit.object.index < effects.size())
                if (const auto& pane = effects[hit.object.index].glass_pane; pane && !pane->broken())
                    bounds = &pane->bounds;
        }
        else
            for (const auto& collider : solids)
                if (collider.object == hit.object && collider.surface == RelayCore::SurfaceMaterial::Glass)
                {
                    bounds = &collider.bounds;
                    break;
                }
        if (!bounds)
            return std::nullopt;
        const auto size = bounds->maxs - bounds->mins;
        int axis = size.x <= size.y && size.x <= size.z ? 0 : size.y <= size.z ? 1 : 2;
        if (std::abs(hit.normal[axis]) < .5F)
            return std::nullopt;
        for (int i = 0; i < 3; ++i)
            if (i != axis)
            {
                if (hit.position[i] < bounds->mins[i] - .001F || hit.position[i] > bounds->maxs[i] + .001F)
                    return std::nullopt;
                // Correct only numerical boundary error. The crack root remains at the measured hit.
                hit.position[i] = std::clamp(hit.position[i],bounds->mins[i],bounds->maxs[i]);
            }
        if (!std::isfinite(radius) || radius < .012F || radius > .145F
            || std::abs(hit.position[axis] - (bounds->mins[axis] + bounds->maxs[axis]) * .5F)
                                  > size[axis] * .5F + .005F)
            return std::nullopt;
        hit.position[axis] = (bounds->mins[axis] + bounds->maxs[axis]) * .5F;
        const float side = hit.normal[axis] < 0 ? -1.F : 1.F;
        hit.normal = {};
        hit.normal[axis] = side;
        return BulletImpactMark{hit,radius,*bounds};
    }

    void append_impact_mark(std::vector<BulletImpactMark>& marks, BulletImpactMark mark)
    {
        const auto is_glass = [](const auto& entry) { return entry.hit.surface == RelayCore::SurfaceMaterial::Glass; };
        if (is_glass(mark) && std::ranges::count_if(marks, is_glass) >= glass_mark_limit)
        {
            // Keep the two contacts of a weakening pane until it breaks, including after Continue.
            const auto ordinary = std::ranges::find_if(marks,[&](const auto& entry) {
                return is_glass(entry) && entry.hit.object.kind != RelayCore::physics::WorldObjectKind::GlassPane;
            });
            marks.erase(ordinary != marks.end() ? ordinary : std::ranges::find_if(marks,is_glass));
        }
        if (marks.size() >= 256)
        {
            const auto oldest_non_glass = std::ranges::find_if_not(marks, is_glass);
            marks.erase(oldest_non_glass != marks.end() ? oldest_non_glass : marks.begin());
        }
        marks.push_back(mark);
    }

    void apply_glass_impact(std::span<EnvironmentEffect> effects,
                           std::span<const RelayCore::physics::WorldCollider> solids,
                           RelayCore::physics::WorldQueryHit hit, std::vector<BulletImpactMark>& marks)
    {
        using RelayCore::physics::WorldObjectKind;
        const auto mark = glass_surface_mark(effects, solids, hit, .145F);
        if (!mark)
            return;
        if (hit.object.kind == WorldObjectKind::GlassPane)
        {
            auto& pane = *effects[hit.object.index].glass_pane;
            if (++pane.hits >= glass_break_hits)
            {
                fracture_glass(pane, mark->hit.position);
                std::erase_if(marks, [&](const auto& old) { return old.hit.object == hit.object; });
                return;
            }
        }
        append_impact_mark(marks, *mark);
    }

    auto environment_sound(EnvironmentKind kind) -> const char*
    {
        switch (kind)
        {
            case EnvironmentKind::Fan:
                return "audio/environment/ventilation.wav";
            case EnvironmentKind::Steam:
                return "audio/environment/steam.wav";
            case EnvironmentKind::Sparks:
                return "audio/environment/electrical.wav";
            default:
                return "";
        }
    }
} // namespace RelayGame
