#include "relaycore/core/log.h"
#include "relaycore/render/render_authoring_config.h"
#include "relaycore/world/blockout_loader.h"
#include "relaygame/world_irradiance.h"
#include "relaygame/world_scene_data.h"

#include <algorithm>
#include <chrono>
#include <iostream>

#include "bake_cached_product.h"
#include "bake_depfile.h"

int main(int argc, char** argv)
{
    const bool repair_cache = RelayCore::tools::repair_generated_probe_cache(argc, argv);
    if (argc != 4 && argc != 5 && !repair_cache)
    {
        std::cerr << "usage: relaycore_irradiance_bake level.toml render_authoring.toml output.rcprobe "
                     "[depfile [--repair-generated-cache]]\n";
        return 1;
    }
    using Clock = std::chrono::steady_clock;
    const char* stage = "load-level";
    auto stage_start = Clock::now();
    const auto finish_stage = [&](const char* next) {
        const auto now = Clock::now();
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(now - stage_start);
        std::cout << "irradiance stage " << stage << ": " << elapsed.count() << " us\n" << std::flush;
        stage = next;
        stage_start = Clock::now();
    };
    try
    {
        RelayCore::log::init({.enable_timestamped_log = false, .enable_latest_log = false});
        auto level = RelayCore::load_blockout_level(argv[1]);
        const auto source = RelayGame::world_irradiance_source(level);
        if (!source)
            throw std::runtime_error("level requires an irradiance_volume");
        std::erase_if(level.entities, [](const auto& e) {
            return e.classname == "irradiance_volume" || e.classname == "reflection_probe";
        });
        finish_stage("prepare-scene");
        const auto authoring = RelayCore::render::load_render_authoring_config(argv[2]);
        const auto props = RelayGame::build_static_props(level);
        const auto signature = RelayGame::world_probe_input_signatures(level, props, authoring).irradiance;
        if (argc >= 5)
            RelayCore::tools::write_bake_depfile(argv[4], argv[3], props);
        finish_stage("check-product");
        auto existing =
            RelayCore::tools::read_bake_cache(argv[3], repair_cache, RelayCore::render::read_irradiance_probes);
        if (existing && existing->settings == source->settings && existing->input_signature == signature)
        {
            finish_stage("shutdown");
            std::cout << "reused " << existing->probes.size() << " probes; signature=" << existing->source_signature
                      << '\n';
            RelayCore::log::shutdown();
            return 0;
        }
        finish_stage("build-triangles");
        const auto prepared = RelayGame::build_prepared_world_scene_data(
            level,
            authoring,
            RelayCore::render::ColorPipelineMode::hardware_srgb
        );
        const auto inputs = RelayGame::build_world_irradiance_scene(prepared, authoring);
        const bool reuse = existing && RelayCore::render::irradiance_inputs_match(*existing, inputs, source->settings);
        finish_stage("trace-probes");
        auto volume =
            reuse ? std::move(*existing) : RelayCore::render::bake_irradiance_probes(inputs, source->settings);
        if (RelayGame::world_probe_input_signatures(level, props, authoring).irradiance != signature)
            throw std::runtime_error("probe models changed during bake; retry with stable inputs");
        volume.input_signature = signature;
        finish_stage("write-product");
        std::filesystem::create_directories(std::filesystem::path{argv[3]}.parent_path());
        RelayCore::render::write_irradiance_probes(argv[3], volume);
        finish_stage("shutdown");
        std::cout << (reuse ? "refreshed inputs for " : "baked ") << volume.probes.size() << " probes, "
                  << inputs.triangles.size() << " triangles, " << inputs.lights.size()
                  << " static lights; signature=" << volume.source_signature << '\n';
    } catch (const std::exception& error)
    {
        std::cerr << "irradiance bake: [" << stage << "] " << error.what() << '\n';
        RelayCore::log::shutdown();
        return 1;
    }
    RelayCore::log::shutdown();
}
