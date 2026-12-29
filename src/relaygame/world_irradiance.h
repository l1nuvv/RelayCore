#pragma once

#include "relaycore/render/irradiance_probes.h"
#include "relaycore/render/reflection_probe.h"
#include "relaygame/static_props.h"

#include <optional>
#include <span>

namespace RelayCore
{
    struct BlockoutLevel;
}

namespace RelayCore::render
{
    struct RenderAuthoringConfig;
}

namespace RelayGame
{
    struct PreparedWorldSceneData;
    struct WorldIrradianceSource {
        RelayCore::render::IrradianceProbeSettings settings;
        std::filesystem::path product;
    };
    struct WorldReflectionSource {
        RelayCore::render::ReflectionProbeSettings settings;
        std::filesystem::path product;
    };
    struct WorldProbeInputSignatures {
        std::uint64_t irradiance;
        std::uint64_t reflection;
    };
    [[nodiscard]] auto world_reflection_source(const RelayCore::BlockoutLevel& level)
        -> std::optional<WorldReflectionSource>;
    [[nodiscard]] auto world_irradiance_source(const RelayCore::BlockoutLevel& level)
        -> std::optional<WorldIrradianceSource>;
    [[nodiscard]] auto build_world_irradiance_scene(
        const PreparedWorldSceneData& scene,
        const RelayCore::render::RenderAuthoringConfig& authoring
    ) -> RelayCore::render::IrradianceBakeScene;
    [[nodiscard]] auto world_probe_input_signatures(
        const RelayCore::BlockoutLevel& level,
        std::span<const StaticProp> props,
        const RelayCore::render::RenderAuthoringConfig& authoring
    ) -> WorldProbeInputSignatures;
    void load_world_probes(
        const RelayCore::BlockoutLevel& level,
        PreparedWorldSceneData& scene,
        const RelayCore::render::RenderAuthoringConfig& authoring
    );
} // namespace RelayGame
