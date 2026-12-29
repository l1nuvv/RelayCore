#include "relaygame/world_irradiance.h"

#include "relaycore/core/paths.h"
#include "relaycore/core/profiling.h"
#include "relaycore/render/authored_color.h"
#include "relaycore/render/model_asset.h"
#include "relaygame/world_scene_data.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <execution>
#include <fstream>
#include <glm/geometric.hpp>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace RelayGame
{
    namespace
    {
        struct ProbeInputHash {
            std::uint64_t value = 14695981039346656037ULL;

            void integer(std::uint64_t input)
            {
                for (int shift = 0; shift < 64; shift += 8)
                    value = (value ^ static_cast<std::uint8_t>(input >> shift)) * 1099511628211ULL;
            }

            void scalar(float input)
            {
                integer(std::bit_cast<std::uint32_t>(input));
            }

            void vector(glm::vec3 input)
            {
                scalar(input.x);
                scalar(input.y);
                scalar(input.z);
            }

            void text(std::string_view input)
            {
                integer(input.size());
                for (const auto byte : input)
                    value = (value ^ static_cast<std::uint8_t>(byte)) * 1099511628211ULL;
            }
        };

        auto probe_model_signature(const std::filesystem::path& path) -> std::uint64_t
        {
            if (path.extension() != ".rcmodel")
                throw std::runtime_error("probe inputs require a compiled .rcmodel: " + path.string());
            std::ifstream input(path, std::ios::binary | std::ios::ate);
            if (!input)
                throw std::runtime_error("cannot open probe input model: " + path.string());

            const auto length = input.tellg();
            if (length < 0 || !input.seekg(0))
                throw std::runtime_error("cannot read probe input model size: " + path.string());

            // MurmurHash64A processes little-endian words in a single pass.
            static_assert(std::endian::native == std::endian::little);
            constexpr std::uint64_t multiplier = 0xc6a4a7935bd1e995ULL;
            constexpr int shift = 47;
            std::uint64_t remaining = static_cast<std::uint64_t>(length);
            std::uint64_t hash = remaining * multiplier;
            std::array<char, 256 * 1024> block;
            while (remaining)
            {
                const auto size = static_cast<std::size_t>(std::min<std::uint64_t>(remaining, block.size()));
                if (!input.read(block.data(), static_cast<std::streamsize>(size)))
                    throw std::runtime_error("cannot read probe input model: " + path.string());
                std::size_t offset = 0;
                for (; offset + sizeof(std::uint64_t) <= size; offset += sizeof(std::uint64_t))
                {
                    std::uint64_t word;
                    std::memcpy(&word, block.data() + offset, sizeof(word));
                    word *= multiplier;
                    word ^= word >> shift;
                    word *= multiplier;
                    hash = (hash ^ word) * multiplier;
                }
                if (offset != size)
                {
                    std::uint64_t tail = 0;
                    std::memcpy(&tail, block.data() + offset, size - offset);
                    hash = (hash ^ tail) * multiplier;
                }
                remaining -= size;
            }
            if (input.peek() != std::char_traits<char>::eof() || input.bad())
                throw std::runtime_error("probe input model changed while reading: " + path.string());
            hash ^= hash >> shift;
            hash *= multiplier;
            return hash ^ (hash >> shift);
        }
    } // namespace

    auto world_reflection_source(const RelayCore::BlockoutLevel& level) -> std::optional<WorldReflectionSource>
    {
        std::optional<WorldReflectionSource> source;
        for (const auto& entity : level.entities)
        {
            if (entity.classname != "reflection_probe")
                continue;
            if (source)
                throw std::runtime_error("only one reflection_probe is supported per scene");
            const auto property = [&](const char* key) -> const std::string& {
                const auto found = entity.properties.find(key);
                if (found == entity.properties.end() || found->second.empty())
                    throw std::runtime_error(std::string{"reflection_probe requires "} + key);
                return found->second;
            };
            const auto vector = [&](const char* key) {
                auto text = property(key);
                std::replace(text.begin(), text.end(), ',', ' ');
                std::istringstream input{text};
                glm::vec3 value;
                std::string extra;
                if (!(input >> value.x >> value.y >> value.z) || (input >> extra))
                    throw std::runtime_error(std::string{"reflection_probe."} + key + " requires three numbers");
                return value;
            };
            const auto integer = [&](const char* key) {
                std::istringstream input{property(key)};
                std::uint32_t value;
                std::string extra;
                if (!(input >> value) || (input >> extra))
                    throw std::runtime_error(std::string{"reflection_probe."} + key + " requires an integer");
                return value;
            };
            WorldReflectionSource result;
            result.settings.position = entity.origin;
            result.settings.mins = vector("mins");
            result.settings.maxs = vector("maxs");
            result.settings.resolution = integer("resolution");
            result.settings.samples = integer("samples");
            RelayCore::render::validate_reflection_settings(result.settings);
            const std::filesystem::path path{property("product")};
            if (path.is_absolute() || path.extension() != ".rcreflection"
                || std::ranges::any_of(path, [](const auto& part) {
                       return part == "..";
                   }))
                throw std::runtime_error("reflection_probe.product requires a relative .rcreflection path without '..'"
                );
            result.product = RelayCore::core::asset_path(path.generic_string());
            source = std::move(result);
        }
        return source;
    }

    auto world_irradiance_source(const RelayCore::BlockoutLevel& level) -> std::optional<WorldIrradianceSource>
    {
        std::optional<WorldIrradianceSource> source;
        for (const auto& entity : level.entities)
        {
            if (entity.classname != "irradiance_volume")
                continue;
            if (source)
                throw std::runtime_error("only one irradiance_volume is supported per native scene");
            const auto property = [&](const char* key) {
                const auto found = entity.properties.find(key);
                if (found == entity.properties.end() || found->second.empty())
                    throw std::runtime_error(std::string{"irradiance_volume requires "} + key);
                return found->second;
            };
            const auto vector = [&](const char* key) {
                auto text = property(key);
                std::replace(text.begin(), text.end(), ',', ' ');
                std::istringstream input{text};
                glm::vec3 value;
                std::string extra;
                if (!(input >> value.x >> value.y >> value.z) || (input >> extra))
                    throw std::runtime_error(std::string{"irradiance_volume."} + key + " requires three numbers");
                return value;
            };
            WorldIrradianceSource result;
            result.settings.mins = vector("mins");
            result.settings.maxs = vector("maxs");
            const auto dimensions = vector("dimensions");
            for (int axis = 0; axis < 3; ++axis)
            {
                if (!std::isfinite(dimensions[axis]) || dimensions[axis] < 2 || dimensions[axis] > 32
                    || std::floor(dimensions[axis]) != dimensions[axis])
                    throw std::runtime_error("irradiance_volume.dimensions requires integers in [2,32]");
                result.settings.dimensions[axis] = static_cast<std::uint32_t>(dimensions[axis]);
            }
            std::istringstream rays{property("rays")};
            std::string extra;
            if (!(rays >> result.settings.rays) || (rays >> extra))
                throw std::runtime_error("irradiance_volume.rays requires an integer");
            RelayCore::render::validate_irradiance_settings(result.settings);
            const std::filesystem::path path{property("product")};
            if (path.extension() != ".rcprobe" || std::ranges::any_of(path, [](const auto& part) {
                    return part == "..";
                }))
                throw std::runtime_error("irradiance_volume.product requires a .rcprobe path without '..'");
            result.product = RelayCore::core::asset_path(path.generic_string());
            source = std::move(result);
        }
        return source;
    }

    auto build_world_irradiance_scene(
        const PreparedWorldSceneData& scene,
        const RelayCore::render::RenderAuthoringConfig& authoring
    ) -> RelayCore::render::IrradianceBakeScene
    {
        using namespace RelayCore::render;
        RELAYCORE_PROFILE_ZONE_N("Prepare probe scene");
        IrradianceBakeScene result;
        std::vector<glm::vec3> transformed_positions;
        const auto append = [&](const CpuColorMeshData& mesh, const glm::mat4& transform, glm::vec3 factor) {
            const auto transform_vertex = [&](const ColorVertex& vertex) {
                return glm::vec3{transform * glm::vec4{vertex.position, 1}};
            };
            const auto emit_triangles = [&](const auto& position) {
                for (std::size_t i = 0; i < mesh.indices.size(); i += 3)
                {
                    const auto ai = mesh.indices.at(i), bi = mesh.indices.at(i + 1), ci = mesh.indices.at(i + 2);
                    const auto& a = mesh.vertices.at(ai);
                    const auto& b = mesh.vertices.at(bi);
                    const auto& c = mesh.vertices.at(ci);
                    const auto to_linear = [&](glm::vec3 color) {
                        return scene.color_pipeline_mode == ColorPipelineMode::hardware_srgb
                                   ? color
                                   : srgb_visual_rgb_to_linear(color);
                    };
                    // Area-independent diffuse approximation; fine texture detail stays at runtime.
                    const auto diffuse = (to_linear(a.color) + to_linear(b.color) + to_linear(c.color)) / 3.F * factor;
                    result.triangles.push_back(
                        {position(ai, a),
                         position(bi, b),
                         position(ci, c),
                         glm::clamp(diffuse, glm::vec3{0}, glm::vec3{1})}
                    );
                }
            };
            if (mesh.indices.size() > mesh.vertices.size())
            {
                transformed_positions.clear();
                transformed_positions.reserve(mesh.vertices.size());
                for (const auto& vertex : mesh.vertices)
                    transformed_positions.push_back(transform_vertex(vertex));
                emit_triangles([&](std::uint32_t index, const ColorVertex&) {
                    return transformed_positions[index];
                });
            } else
            {
                emit_triangles([&](std::uint32_t, const ColorVertex& vertex) {
                    return transform_vertex(vertex);
                });
            }
        };
        const auto srgb_bytes = [] {
            std::array<float, 256> values{};
            for (std::size_t i = 0; i < values.size(); ++i)
                values[i] = srgb_channel_to_linear(static_cast<float>(i) / 255.F);
            return values;
        }();
        struct BakeModel {
            std::vector<MeshAsset> meshes;
            std::vector<ModelPart> parts;
            std::vector<glm::vec3> reflectance;
            std::exception_ptr error;
        };
        // One preparation owns this cache; every new load rereads assets and validates their current signature.
        std::unordered_map<std::filesystem::path, BakeModel> models;
        // Parallel backends may process forward-only hash-map iterators serially.
        // Hash-map insertions may invalidate iterators, but not pointers to model entries.
        std::vector<decltype(models)::value_type*> model_jobs;
        model_jobs.reserve(scene.props.size());
        for (const auto& prop : scene.props)
        {
            const auto [entry, inserted] = models.try_emplace(prop.model);
            if (inserted)
                model_jobs.push_back(&*entry);
        }
        const auto prepare_model = [&](auto* entry) {
            auto& [path, model] = *entry;
            try
            {
                if (path.extension() != ".rcmodel")
                    throw std::runtime_error("irradiance bake supports compiled .rcmodel static props only");
                auto asset = read_lighting_model_asset(path);
                RELAYCORE_PROFILE_ZONE_N("Probe material reflectance");
                model.reflectance.resize(asset.materials.size());
                const auto reflectance = [&](const ModelMaterial& material) {
                    float red = 0, green = 0, blue = 0;
                    const auto* lookup = srgb_bytes.data();
                    const auto* end = material.base_color.pixels.data() + material.base_color.pixels.size();
                    for (const auto* pixel = material.base_color.pixels.data(); pixel < end; pixel += 4)
                    {
                        red += lookup[pixel[0]];
                        green += lookup[pixel[1]];
                        blue += lookup[pixel[2]];
                    }
                    // Preserve each channel's float addition order: bake signatures include this mean.
                    glm::vec3 mean{red, green, blue};
                    mean /= static_cast<float>(material.base_color.pixels.size() / 4);
                    if (material.metallic_roughness)
                    {
                        float metallic = material.metallic_roughness->metallic;
                        if (material.metallic_roughness_map)
                        {
                            const auto& pixels = material.metallic_roughness_map->pixels;
                            double sum = 0;
                            for (std::size_t i = 2; i < pixels.size(); i += 4)
                                sum += pixels[i];
                            metallic *= static_cast<float>(sum / (255.0 * static_cast<double>(pixels.size() / 4)));
                        }
                        mean *= .96F * (1 - metallic);
                    }
                    return mean;
                };
                std::transform(
                    std::execution::par,
                    asset.materials.begin(),
                    asset.materials.end(),
                    model.reflectance.begin(),
                    reflectance
                );
                model.meshes = std::move(asset.meshes);
                // Meshlets have already been validated by the native reader.
                // Probe triangles use only the indexed geometry; do not retain
                // the three GPU culling arrays for every unique bake model.
                for (auto& mesh : model.meshes)
                    mesh.geometry.meshlets = {};
                model.parts = std::move(asset.parts);
            } catch (...)
            {
                model.error = std::current_exception();
            }
        };
        {
            RELAYCORE_PROFILE_ZONE_N("Prepare probe models");
            if (model_jobs.size() < 4)
            {
                std::for_each(model_jobs.begin(), model_jobs.end(), prepare_model);
            } else
            {
                // Limit simultaneous model decodes; material payloads can be large.
                constexpr std::array<std::size_t, 2> lanes{0, 1};
                std::for_each(std::execution::par, lanes.begin(), lanes.end(), [&](std::size_t lane) {
                    for (auto i = lane; i < model_jobs.size(); i += lanes.size())
                        prepare_model(model_jobs[i]);
                });
            }
        }

        // Report failures and emit triangles in authored order, regardless of worker completion order.
        std::size_t triangle_count = 0;
        for (const auto& chunk : scene.blockout.chunks)
            if (!chunk.transparent)
                triangle_count += chunk.mesh.indices.size() / 3;
        for (const auto& prop : scene.props)
        {
            const auto& model = models.at(prop.model);
            if (model.error)
                std::rethrow_exception(model.error);
            for (const auto& part : model.parts)
                triangle_count += model.meshes[part.mesh].geometry.indices.size() / 3;
        }
        result.triangles.reserve(triangle_count);
        for (const auto& chunk : scene.blockout.chunks)
            if (!chunk.transparent)
                append(chunk.mesh, glm::mat4{1}, glm::vec3{1});
        for (const auto& prop : scene.props)
        {
            const auto& model = models.at(prop.model);
            for (const auto& part : model.parts)
                append(
                    model.meshes[part.mesh].geometry,
                    prop.transform * part.transform,
                    model.reflectance[part.material]
                );
        }
        for (const auto& entry : scene.local_lights)
            if (entry.required_target.empty())
            {
                auto light = entry.light;
                if (scene.color_pipeline_mode == ColorPipelineMode::legacy_gamma)
                    throw std::runtime_error("irradiance bake scene must use hardware_srgb for linear light inputs");
                light.color *= authoring.lighting.local_light_gain;
                result.lights.push_back(light);
            }
        return result;
    }

    auto world_probe_input_signatures(
        const RelayCore::BlockoutLevel& level,
        const std::span<const StaticProp> props,
        const RelayCore::render::RenderAuthoringConfig& authoring
    ) -> WorldProbeInputSignatures
    {
        RELAYCORE_PROFILE_ZONE_N("Probe input signatures");
        using namespace RelayCore::render;
        ProbeInputHash hash;
        // Increment when the conversion of authored inputs to bake geometry or lights changes.
        hash.integer(1);
        hash.integer(level.solids.size());
        for (const auto& solid : level.solids)
        {
            hash.vector(solid.mins);
            hash.vector(solid.maxs);
            hash.integer(static_cast<std::uint8_t>(solid.material));
            hash.vector(solid.tint);
            hash.scalar(solid.brightness);
            const auto& material = material_authoring(authoring, solid.material);
            hash.vector(material.base_color);
            hash.integer(material.transparent);
            hash.integer(material.bevel_enabled);
        }

        hash.integer(props.size());
        struct ModelSignature {
            std::uint64_t value = 0;
            std::exception_ptr error;
        };
        std::unordered_map<std::filesystem::path, ModelSignature> models;
        std::vector<decltype(models)::value_type*> model_jobs;
        model_jobs.reserve(props.size());
        for (const auto& prop : props)
        {
            const auto [model, inserted] = models.try_emplace(prop.model);
            if (inserted)
                model_jobs.push_back(&*model);
        }
        std::for_each(std::execution::par, model_jobs.begin(), model_jobs.end(), [](auto* job) {
            auto& [path, model] = *job;
            try
            {
                model.value = probe_model_signature(path);
            } catch (...)
            {
                model.error = std::current_exception();
            }
        });
        for (const auto& prop : props)
        {
            const auto& model = models.at(prop.model);
            if (model.error)
                std::rethrow_exception(model.error);
            hash.integer(model.value);
            for (int column = 0; column < 4; ++column)
                for (int row = 0; row < 4; ++row)
                    hash.scalar(prop.transform[column][row]);
        }

        const auto& light = authoring.render_light;
        hash.vector(light.default_color);
        hash.scalar(light.default_intensity);
        hash.scalar(light.default_radius);
        hash.scalar(light.min_radius);
        hash.scalar(light.max_radius);
        hash.scalar(light.min_intensity);
        hash.scalar(light.max_intensity);
        hash.scalar(authoring.lighting.local_light_gain);
        for (const auto& entity : level.entities)
        {
            if (entity.classname != "render_light")
                continue;
            const auto required = entity.properties.find("required_target");
            if (required != entity.properties.end() && !required->second.empty())
                continue;
            hash.vector(entity.origin);
            for (const auto key : {"color", "intensity", "radius"})
            {
                const auto property = entity.properties.find(key);
                hash.integer(property != entity.properties.end());
                if (property != entity.properties.end())
                    hash.text(property->second);
            }
        }
        hash.integer(irradiance_bake_revision);
        const auto irradiance = hash.value;
        hash.integer(reflection_bake_revision);
        hash.scalar(authoring.lighting.ambient_floor);
        return {irradiance, hash.value};
    }

    void load_world_probes(
        const RelayCore::BlockoutLevel& level,
        PreparedWorldSceneData& scene,
        const RelayCore::render::RenderAuthoringConfig& authoring
    )
    {
        using namespace RelayCore::render;
        const auto irradiance_source = world_irradiance_source(level);
        const auto reflection_source = world_reflection_source(level);
        if (!irradiance_source && !reflection_source)
            return;

        const auto signatures = world_probe_input_signatures(level, scene.props, authoring);
        if (irradiance_source)
        {
            auto volume = read_irradiance_probes(irradiance_source->product);
            if (volume.settings != irradiance_source->settings || volume.input_signature != signatures.irradiance)
                throw std::runtime_error(
                    "stale irradiance product " + irradiance_source->product.string()
                    + "; rebuild relaycore_irradiance_assets to refresh the baked inputs"
                );
            scene.irradiance = std::make_shared<const IrradianceProbeVolume>(std::move(volume));
        }
        if (reflection_source)
        {
            auto probe = read_reflection_probe(reflection_source->product);
            if (probe.settings != reflection_source->settings || probe.input_signature != signatures.reflection)
                throw std::runtime_error(
                    "stale reflection product " + reflection_source->product.string()
                    + "; rebuild relaycore_reflection_assets to refresh the baked inputs"
                );
            scene.reflection = std::make_shared<const ReflectionProbe>(std::move(probe));
        }
    }
} // namespace RelayGame
