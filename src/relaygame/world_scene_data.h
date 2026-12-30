#pragma once

#include "relaycore/render/blockout_mesh_builder.h"
#include "relaycore/render/render_authoring_config.h"
#include "relaycore/render/render_diagnostics.h"
#include "relaycore/render/render_queue.h"
#include "relaygame/static_props.h"
#include "relaygame/world_environment.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace RelayCore
{
    struct BlockoutLevel;
}
namespace RelayCore::render
{
    struct IrradianceProbeVolume;
    struct ReflectionProbe;
} // namespace RelayCore::render
namespace RelayGame
{
    enum class PanelPresentation : std::uint8_t {
        Door,
        Isolator,
        Start,
        Instrument,
        Rotary,
        Bridge,
        Starter,
        Breaker,
        Rocker,
        Valve,
        Emergency,
        Count
    };

    struct WorldLocalLight {
        RelayCore::render::LocalLight light{};
        std::string required_target{};
    };

    struct PreparedWorldSceneData {
        std::shared_ptr<const RelayCore::render::IrradianceProbeVolume> irradiance;
        std::shared_ptr<const RelayCore::render::ReflectionProbe> reflection;
        std::vector<StaticProp> props;
        std::vector<PanelPresentation> panel_presentations;
        std::vector<std::optional<float>> pickup_surfaces;
        bool has_enemies = false;
        bool has_containment = false;
        bool has_shooters = false;
        RelayCore::render::BlockoutRenderData blockout{};
        std::vector<WorldLocalLight> local_lights{};
        RelayCore::render::AmbientVolume ambient_volume{};
        std::string ambient_volume_stop_target{};
        std::vector<EnvironmentEffect> environment{};
        std::vector<RelayCore::render::AuthoringWarningDiagnostics> authoring_warnings{};
        std::uint32_t total_solids = 0;
        RelayCore::render::ColorPipelineMode color_pipeline_mode = RelayCore::render::ColorPipelineMode::legacy_gamma;
    };

    [[nodiscard]] auto build_prepared_world_scene_data(
        const RelayCore::BlockoutLevel& level,
        const RelayCore::render::RenderAuthoringConfig& authoring_config,
        RelayCore::render::ColorPipelineMode color_pipeline_mode
    ) -> PreparedWorldSceneData;

} // namespace RelayGame
