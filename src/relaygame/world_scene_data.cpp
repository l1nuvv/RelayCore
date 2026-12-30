#include "relaygame/world_scene_data.h"

#include "relaycore/core/profiling.h"
#include "relaycore/render/authored_color.h"
#include "relaycore/world/blockout_level.h"
#include "relaygame/world_irradiance.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <glm/common.hpp>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace RelayGame
{
    namespace
    {
        constexpr std::size_t kMaxActiveLocalLights = RelayCore::render::kMaxLocalLights;

        [[nodiscard]] auto
        find_scene_renderer_entity_property(const RelayCore::EntitySpawnData& entity, const std::string_view key)
            -> const std::string*
        {
            RELAYCORE_PROFILE_FUNCTION();
            const auto found = entity.properties.find(std::string{key});
            if (found == entity.properties.end())
            {
                return nullptr;
            }

            return &found->second;
        }

        [[nodiscard]] auto
        parse_scene_renderer_float_property(const RelayCore::EntitySpawnData& entity, const std::string_view key)
            -> std::optional<float>
        {
            RELAYCORE_PROFILE_FUNCTION();
            const std::string* value = find_scene_renderer_entity_property(entity, key);
            if (value == nullptr)
            {
                return std::nullopt;
            }

            float parsed_value = 0.0F;
            const auto [ptr, ec] = std::from_chars(value->data(), value->data() + value->size(), parsed_value);
            if (ec != std::errc{} || ptr != value->data() + value->size())
            {
                throw std::runtime_error("render_light." + std::string(key) + " must be numeric");
            }

            return parsed_value;
        }

        [[nodiscard]] auto
        parse_scene_renderer_vec3_property(const RelayCore::EntitySpawnData& entity, const std::string_view key)
            -> std::optional<glm::vec3>
        {
            RELAYCORE_PROFILE_FUNCTION();
            const std::string* value = find_scene_renderer_entity_property(entity, key);
            if (value == nullptr)
            {
                return std::nullopt;
            }

            std::string normalized = *value;
            std::replace(normalized.begin(), normalized.end(), ',', ' ');

            std::istringstream stream(normalized);
            glm::vec3 parsed_value{};
            if (!(stream >> parsed_value.x >> parsed_value.y >> parsed_value.z))
            {
                throw std::runtime_error("render_light.color must be a 3-component vector string");
            }

            return parsed_value;
        }

        [[nodiscard]] auto format_entity_label(const RelayCore::EntitySpawnData& entity, const std::size_t entity_index)
            -> std::string
        {
            if (const std::string* targetname = find_scene_renderer_entity_property(entity, "targetname");
                targetname != nullptr && !targetname->empty())
            {
                return "render_light '" + *targetname + "' [entity " + std::to_string(entity_index) + "]";
            }

            return "render_light [entity " + std::to_string(entity_index) + "]";
        }

        void assign_warning_source(
            RelayCore::render::AuthoringWarningDiagnostics& warning,
            const std::string& label,
            const RelayCore::AuthoredSourceLocation* source
        )
        {
            warning.primary_label = label;
            if (source == nullptr || !source->valid())
            {
                return;
            }

            warning.primary_file_path = source->has_placement() ? source->placement_file_path : source->file_path;
            warning.primary_line = static_cast<int>(source->has_placement() ? source->placement_line : source->line);
            warning.primary_column =
                static_cast<int>(source->has_placement() ? source->placement_column : source->column);
        }

        [[nodiscard]] auto warning_source_bucket(const RelayCore::AuthoredSourceLocation* source) -> std::string
        {
            if (source == nullptr)
            {
                return "generated";
            }

            return source->has_placement() ? std::string{"instanced"} : std::string{"direct"};
        }

        [[nodiscard]] auto color_outside_unit_range(const glm::vec3& color) -> bool
        {
            return color.x < 0.0F || color.y < 0.0F || color.z < 0.0F || color.x > 1.0F || color.y > 1.0F
                   || color.z > 1.0F;
        }

        [[nodiscard]] auto format_light_color(const glm::vec3& color) -> std::string
        {
            return "[" + std::to_string(color.x) + ", " + std::to_string(color.y) + ", " + std::to_string(color.z)
                   + "]";
        }
    } // namespace

    auto build_prepared_world_scene_data(
        const RelayCore::BlockoutLevel& level,
        const RelayCore::render::RenderAuthoringConfig& authoring_config,
        const RelayCore::render::ColorPipelineMode color_pipeline_mode
    ) -> PreparedWorldSceneData
    {
        RELAYCORE_PROFILE_FUNCTION();
        PreparedWorldSceneData scene_data{};
        scene_data.color_pipeline_mode = color_pipeline_mode;
        scene_data.blockout =
            RelayCore::render::build_blockout_render_data(level, authoring_config, color_pipeline_mode);
        scene_data.total_solids = static_cast<std::uint32_t>(level.solids.size());
        scene_data.environment = build_world_environment(level);
        scene_data.props = build_static_props(level);
        scene_data.has_enemies = std::ranges::any_of(level.entities, [](const auto& e) {
            return e.classname == "enemy_rover" || e.classname == "enemy_shooter";
        });
        scene_data.has_shooters = std::ranges::any_of(level.entities, [](const auto& e) {
            return e.classname == "enemy_shooter";
        });
        scene_data.has_containment = std::ranges::any_of(level.entities, [](const auto& e) {
            return e.classname == "containment_apparatus";
        });
        scene_data.panel_presentations.resize(level.entities.size(), PanelPresentation::Door);
        scene_data.pickup_surfaces.resize(level.entities.size());
        for (std::size_t index = 0; index < level.entities.size(); ++index)
        {
            const auto& entity = level.entities[index];
            const auto* kind = find_scene_renderer_entity_property(entity, "kind");
            if (entity.classname == "gameplay_entity" && kind && *kind == "pickup")
                if (const auto* value = find_scene_renderer_entity_property(entity, "pickup_surface_y"))
                {
                    float height = 0;
                    const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), height);
                    if (error != std::errc{} || end != value->data() + value->size() || !std::isfinite(height))
                        throw std::runtime_error(
                            "gameplay_entity #" + std::to_string(index) + ": pickup_surface_y must be a finite height"
                        );
                    scene_data.pickup_surfaces[index] = height;
                }
            if (entity.classname != "gameplay_entity" || !kind
                || (*kind != "panel" && *kind != "button" && *kind != "terminal" && *kind != "console"))
                continue;
            auto& presentation = scene_data.panel_presentations[index];
            if (*kind == "terminal" || *kind == "console")
                presentation = PanelPresentation::Instrument;
            if (const auto* style = find_scene_renderer_entity_property(entity, "panel_style"))
            {
                if (*style == "door")
                    presentation = PanelPresentation::Door;
                else if (*style == "isolator")
                    presentation = PanelPresentation::Isolator;
                else if (*style == "start")
                    presentation = PanelPresentation::Start;
                else if (*style == "instrument")
                    presentation = PanelPresentation::Instrument;
                else if (*style == "rotary")
                    presentation = PanelPresentation::Rotary;
                else if (*style == "bridge")
                    presentation = PanelPresentation::Bridge;
                else if (*style == "starter")
                    presentation = PanelPresentation::Starter;
                else if (*style == "breaker")
                    presentation = PanelPresentation::Breaker;
                else if (*style == "rocker")
                    presentation = PanelPresentation::Rocker;
                else if (*style == "valve")
                    presentation = PanelPresentation::Valve;
                else if (*style == "emergency")
                    presentation = PanelPresentation::Emergency;
                else
                    throw std::runtime_error(
                        "gameplay_entity #" + std::to_string(index) + ": unknown panel_style; got '" + *style + "'"
                    );
            }
        }

        for (std::size_t entity_index = 0; entity_index < level.entities.size(); ++entity_index)
        {
            const RelayCore::EntitySpawnData& entity = level.entities[entity_index];
            if (entity.classname == "ambient_volume")
            {
                if (scene_data.ambient_volume.multiplier < 1.0F)
                    throw std::runtime_error("A level may define one ambient_volume");
                const auto size = parse_scene_renderer_vec3_property(entity, "size").value_or(glm::vec3{0});
                const float multiplier = parse_scene_renderer_float_property(entity, "multiplier").value_or(1.0F);
                if (glm::any(glm::lessThanEqual(size, glm::vec3{0})) || multiplier < 0 || multiplier >= 1)
                    throw std::runtime_error("ambient_volume requires a positive size and multiplier in [0, 1)");
                scene_data.ambient_volume = {entity.origin - size * .5F, entity.origin + size * .5F, multiplier};
                if (const auto* stop = find_scene_renderer_entity_property(entity, "stop_target"))
                    scene_data.ambient_volume_stop_target = *stop;
                continue;
            }
            if (entity.classname != "render_light")
            {
                continue;
            }

            const RelayCore::AuthoredSourceLocation* source =
                entity_index < level.entity_sources.size() ? &level.entity_sources[entity_index] : nullptr;
            const std::string entity_label = format_entity_label(entity, entity_index);
            RelayCore::render::LocalLight light{};
            light.position = entity.origin;

            const std::optional<glm::vec3> authored_color = parse_scene_renderer_vec3_property(entity, "color");
            const std::optional<float> authored_intensity = parse_scene_renderer_float_property(entity, "intensity");
            const std::optional<float> authored_radius = parse_scene_renderer_float_property(entity, "radius");

            auto push_warning = [&](const std::string& message) {
                RelayCore::render::AuthoringWarningDiagnostics warning{};
                warning.message = message;
                warning.source_bucket = warning_source_bucket(source);
                assign_warning_source(warning, entity_label, source);
                scene_data.authoring_warnings.push_back(std::move(warning));
            };

            glm::vec3 light_color = authored_color.value_or(authoring_config.render_light.default_color);
            const float intensity = std::clamp(
                authored_intensity.value_or(authoring_config.render_light.default_intensity),
                authoring_config.render_light.min_intensity,
                authoring_config.render_light.max_intensity
            );
            const float radius = std::clamp(
                authored_radius.value_or(authoring_config.render_light.default_radius),
                authoring_config.render_light.min_radius,
                authoring_config.render_light.max_radius
            );

            if (!authored_color.has_value())
            {
                push_warning(
                    entity_label + " omits color; using render_light.default_color from render_authoring.toml"
                );
            } else if (color_outside_unit_range(*authored_color))
            {
                push_warning(
                    entity_label + " color " + format_light_color(*authored_color)
                    + " is outside the supported [0, 1] range and will be clamped"
                );
                light_color = glm::clamp(light_color, glm::vec3{0.0F}, glm::vec3{1.0F});
            }
            if (!authored_intensity.has_value())
            {
                push_warning(
                    entity_label + " omits intensity; using render_light.default_intensity from render_authoring.toml"
                );
            } else if (*authored_intensity < authoring_config.render_light.min_intensity
                       || *authored_intensity > authoring_config.render_light.max_intensity)
            {
                push_warning(
                    entity_label + " intensity " + std::to_string(*authored_intensity)
                    + " is outside the supported range and will be clamped"
                );
            }
            if (!authored_radius.has_value())
            {
                push_warning(
                    entity_label + " omits radius; using render_light.default_radius from render_authoring.toml"
                );
            } else if (*authored_radius < authoring_config.render_light.min_radius
                       || *authored_radius > authoring_config.render_light.max_radius)
            {
                push_warning(
                    entity_label + " radius " + std::to_string(*authored_radius)
                    + " is outside the supported range and will be clamped"
                );
            }
            if (std::max({light_color.x, light_color.y, light_color.z}) <= 0.01F && intensity > 0.0F)
            {
                push_warning(
                    entity_label + " resolves to an almost black color and contributes little visible lighting"
                );
            }

            light.color = RelayCore::render::visual_rgb_for_pipeline(light_color, color_pipeline_mode) * intensity;
            light.radius = radius;
            if (const auto gameplay=entity.properties.find("gameplay_shadow"); gameplay!=entity.properties.end())
            {
                if(gameplay->second!="true"&&gameplay->second!="false")
                    throw std::runtime_error("render_light.gameplay_shadow must be boolean");
                light.gameplay_shadow=gameplay->second=="true";
            }
            const auto required_target = entity.properties.find("required_target");
            scene_data.local_lights.push_back({
                .light = light,
                .required_target = required_target == entity.properties.end() ? "" : required_target->second,
            });
        }

        if (scene_data.local_lights.size() > kMaxActiveLocalLights)
        {
            scene_data.authoring_warnings.push_back(RelayCore::render::AuthoringWarningDiagnostics{
                .message = "Map authors " + std::to_string(scene_data.local_lights.size())
                           + " render_light entities, but the renderer"
                             " only evaluates the nearest "
                           + std::to_string(kMaxActiveLocalLights) + " per frame",
                .source_bucket = "generated",
            });
        }

        load_world_probes(level, scene_data, authoring_config);
        return scene_data;
    }

} // namespace RelayGame
