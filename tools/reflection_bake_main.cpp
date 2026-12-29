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
        std::cerr << "usage: relaycore_reflection_bake level.toml render_authoring.toml output.rcreflection "
                     "[depfile [--repair-generated-cache]]\n";
        return 1;
    }
    using Clock = std::chrono::steady_clock;
    const char* stage = "load-level";
    auto stage_start = Clock::now();
    const auto finish_stage = [&](const char* next) {
        const auto now = Clock::now();
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(now - stage_start);
        std::cout << "reflection stage " << stage << ": " << elapsed.count() << " us\n" << std::flush;
        stage = next;
        stage_start = now;
    };
    try
    {
        RelayCore::log::init({.enable_timestamped_log = false, .enable_latest_log = false});
        auto level = RelayCore::load_blockout_level(argv[1]);
        const auto source = RelayGame::world_reflection_source(level);
        if (!source)
            throw std::runtime_error("level requires a reflection_probe");
        std::erase_if(level.entities, [](const auto& e) {
            return e.classname == "reflection_probe" || e.classname == "irradiance_volume";
        });
        finish_stage("prepare-scene");
        const auto authoring = RelayCore::render::load_render_authoring_config(argv[2]);
        const auto props = RelayGame::build_static_props(level);
        const auto signature = RelayGame::world_probe_input_signatures(level, props, authoring).reflection;
        if (argc >= 5)
        {
            finish_stage("write-depfile");
            RelayCore::tools::write_bake_depfile(argv[4], argv[3], props);
        }
        const auto ambient = glm::vec3{authoring.lighting.ambient_floor};
        finish_stage("check-product");
        auto existing =
            RelayCore::tools::read_bake_cache(argv[3], repair_cache, RelayCore::render::read_reflection_probe);
        if (existing && existing->settings == source->settings && existing->input_signature == signature)
        {
            finish_stage("shutdown");
            std::cout << "reused reflection cube; signature=" << existing->source_signature << '\n';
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
        const bool reuse = existing && existing->settings == source->settings
                           && existing->source_signature
                                  == RelayCore::render::reflection_source_signature(inputs, source->settings, ambient);
        finish_stage("bake-cube");
        auto probe =
            reuse ? std::move(*existing) : RelayCore::render::bake_reflection_probe(inputs, source->settings, ambient);
        if (RelayGame::world_probe_input_signatures(level, props, authoring).reflection != signature)
            throw std::runtime_error("probe models changed during bake; retry with stable inputs");
        probe.input_signature = signature;
        finish_stage("write-product");
        std::filesystem::create_directories(std::filesystem::path{argv[3]}.parent_path());
        auto temporary = std::filesystem::path{argv[3]};
        temporary += ".tmp";
        RelayCore::render::write_reflection_probe(temporary, probe);
        std::filesystem::rename(temporary, argv[3]);
        finish_stage("shutdown");
        std::cout << (reuse ? "refreshed inputs for reflection cube " : "baked reflection cube ")
                  << probe.settings.resolution << ", " << probe.mips.size() << " GGX mips, " << inputs.triangles.size()
                  << " static triangles; signature=" << probe.source_signature << '\n';
    } catch (const std::exception& error)
    {
        std::cerr << "reflection bake: [" << stage << "] " << error.what() << '\n';
        RelayCore::log::shutdown();
        return 1;
    }
    RelayCore::log::shutdown();
}
