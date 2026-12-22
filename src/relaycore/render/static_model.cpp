#include "relaycore/render/static_model.h"

#include <SDL3/SDL.h>
#include <array>
#include <bit>
#include <cfenv>
#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <limits>
#include <istream>
#include <locale>
#include <streambuf>
#include <stdexcept>
#include <utility>

namespace RelayCore::render
{
    namespace
    {
        // The OBJ loader owns the current line until the next getline.
        class ObjLineBuffer final : public std::streambuf {
        public:
            void reset(std::string& text) noexcept
            {
                setg(text.data(), text.data(), text.data() + text.size());
            }

            // Only fast-path complete, ordinary decimal fields. Leave the stream untouched
            // on a mismatch so its locale, range errors and OBJ diagnostics stay authoritative.
            template<glm::length_t N>
            bool try_read_coordinates(glm::vec<N, float>& value)
            {
                const char* p = gptr();
                const char* const end = egptr();
                for (int i = 0; i < N; ++i)
                {
                    if (p == end || (*p != ' ' && *p != '\t'))
                        return false;
                    do {
                        ++p;
                    } while (p != end && (*p == ' ' || *p == '\t'));
                    const auto [next, ec] = std::from_chars(p, end, value[i], std::chars_format::fixed);
                    if (ec != std::errc{} || !std::isfinite(value[i]))
                        return false;
                    p = next;
                }
                // getline removes LF; exported files may still end in CR on non-Windows hosts.
                if (p != end && !(end - p == 1 && *p == '\r'))
                    return false;
                setg(eback(), egptr(), egptr());
                return true;
            }
        };
    } // namespace

    auto load_obj_mesh(const std::filesystem::path& path) -> CpuColorMeshData
    {
        std::ifstream input(path);
        if (!input)
            throw std::runtime_error("Cannot open static model: " + path.string());
        std::vector<glm::vec3> positions, normals;
        std::vector<glm::vec2> uvs;
        CpuColorMeshData result;
        using Corner = std::array<std::size_t, 3>;
        struct CornerHash {
            auto operator()(const Corner& corner) const noexcept -> std::size_t
            {
                constexpr std::size_t prime = 16777619;
                return ((corner[0] * prime) ^ corner[1]) * prime ^ corner[2];
            }
        };
        std::unordered_map<Corner, std::uint32_t, CornerHash> vertices;
        std::size_t line_number = 0;
        const auto fail = [&](const std::string& reason) {
            throw std::runtime_error(path.string() + ":" + std::to_string(line_number) + ": " + reason);
        };
        const auto index = [&](std::string_view value, std::size_t count) -> std::size_t {
            int parsed = 0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), parsed);
            const auto resolved =
                parsed > 0 ? static_cast<std::int64_t>(parsed) - 1 : static_cast<std::int64_t>(count) + parsed;
            if (error != std::errc{} || end != value.data() + value.size() || parsed == 0 || resolved < 0
                || resolved >= static_cast<std::int64_t>(count))
                fail("invalid OBJ index '" + std::string(value) + "'");
            return static_cast<std::size_t>(resolved);
        };
        std::string line;
        ObjLineBuffer line_buffer;
        std::istream row{&line_buffer};
        auto locale = row.getloc();
        const bool round_nearest = std::fegetround() == FE_TONEAREST;
        bool plain_decimal = round_nearest && locale == std::locale::classic();
        while (std::getline(input, line))
        {
            ++line_number;
            if (const auto comment = line.find('#'); comment != std::string::npos)
                line.resize(comment);
            if (const std::locale current; current != locale)
            {
                locale = current;
                row.imbue(locale);
                plain_decimal = round_nearest && locale == std::locale::classic();
            }
            line_buffer.reset(line);
            row.clear();
            std::string kind;
            if (!(row >> kind))
                continue;
            if (kind == "v" || kind == "vn")
            {
                glm::vec3 value;
                const bool parsed = plain_decimal && line_buffer.try_read_coordinates(value);
                if ((!parsed && !(row >> value.x >> value.y >> value.z))
                    || !std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z))
                    fail("expected finite xyz");
                if (kind == "vn")
                {
                    if (glm::length(value) < 0.00001F)
                        fail("zero normal");
                    normals.push_back(glm::normalize(value));
                } else
                    positions.push_back(value);
                std::string extra;
                if (row >> extra)
                    fail("only xyz positions/normals are supported");
            } else if (kind == "vt")
            {
                glm::vec2 value;
                const bool parsed = plain_decimal && line_buffer.try_read_coordinates(value);
                if ((!parsed && !(row >> value.x >> value.y))
                    || !std::isfinite(value.x) || !std::isfinite(value.y))
                    fail("expected finite UV");
                uvs.push_back(value);
                std::string extra;
                if (row >> extra)
                    fail("only two-component UVs are supported");
            } else if (kind == "f")
            {
                std::array<std::uint32_t, 3> face{};
                for (auto& vertex_index : face)
                {
                    std::string token;
                    if (!(row >> token))
                        fail("faces must contain three v/vt/vn vertices; triangulate on export");
                    const auto first = token.find('/'), last = token.rfind('/');
                    if (first == std::string::npos || first == last)
                        fail("face requires UVs and normals (v/vt/vn)");
                    const auto p = index(std::string_view(token).substr(0, first), positions.size());
                    const auto t = index(std::string_view(token).substr(first + 1, last - first - 1), uvs.size());
                    const auto n = index(std::string_view(token).substr(last + 1), normals.size());
                    const Corner key{p, t, n};
                    const auto [found, inserted] =
                        vertices.try_emplace(key, static_cast<std::uint32_t>(result.vertices.size()));
                    if (inserted)
                        result.vertices.push_back({positions[p], glm::vec3{1}, normals[n], 0, uvs[t]});
                    vertex_index = found->second;
                }
                std::string extra;
                if (row >> extra)
                    fail("triangulate OBJ faces on export");
                const auto a = result.vertices[face[1]].position - result.vertices[face[0]].position;
                const auto b = result.vertices[face[2]].position - result.vertices[face[0]].position;
                if (glm::length(glm::cross(a, b)) < 0.0000001F)
                    fail("degenerate triangle");
                result.indices.insert(result.indices.end(), face.begin(), face.end());
            } else if (kind != "o" && kind != "g" && kind != "s" && kind != "mtllib" && kind != "usemtl")
                fail("unsupported OBJ statement: " + kind);
        }
        if (input.bad())
            fail("error reading model");
        if (result.indices.empty())
            fail("model contains no triangles");
        return result;
    }

    auto StaticModelCache::load(
        const std::filesystem::path& mesh,
        const std::filesystem::path& texture,
        const TextureEncoding encoding
    ) -> std::shared_ptr<const StaticModel>
    {
        return load_obj(mesh, texture, encoding, nullptr);
    }

    auto StaticModelCache::load_obj_group(
        const std::span<const std::filesystem::path> meshes,
        const std::filesystem::path& texture,
        const TextureEncoding encoding
    ) -> std::vector<std::shared_ptr<const StaticModel>>
    {
        ObjTextureBatch batch;
        std::vector<std::shared_ptr<const StaticModel>> results;
        results.reserve(meshes.size());
        for (const auto& mesh : meshes)
            results.push_back(load_obj(mesh, texture, encoding, &batch));
        return results;
    }

    auto StaticModelCache::load_obj(
        const std::filesystem::path& mesh,
        const std::filesystem::path& texture,
        const TextureEncoding encoding,
        ObjTextureBatch* batch
    ) -> std::shared_ptr<const StaticModel>
    {
        const auto mesh_path = std::filesystem::canonical(mesh);
        const auto texture_path = std::filesystem::canonical(texture);
        const auto key = mesh_path.generic_string() + '\n' + texture_path.generic_string()
                         + (encoding == TextureEncoding::srgb ? "\nsrgb" : "\nlinear");
        Entry staged{
            std::filesystem::last_write_time(mesh_path),
            std::filesystem::last_write_time(texture_path),
            std::filesystem::file_size(mesh_path),
            std::filesystem::file_size(texture_path),
            {}
        };
        const auto found = entries_.find(key);
        if (found != entries_.end() && found->second.mesh_time == staged.mesh_time
            && found->second.texture_time == staged.texture_time && found->second.mesh_size == staged.mesh_size
            && found->second.texture_size == staged.texture_size)
            return found->second.resource;
        auto data = load_obj_mesh(mesh_path);
        const bool reuse = batch && batch->data && batch->path == texture_path && batch->time == staged.texture_time
                           && batch->size == staged.texture_size;
        auto resource = std::make_shared<StaticModel>();
        if (!reuse)
        {
            using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
            Surface source(SDL_LoadBMP(texture_path.string().c_str()), SDL_DestroySurface);
            if (!source)
                throw std::runtime_error("Cannot load model texture " + texture_path.string() + ": " + SDL_GetError());
            Surface rgba(SDL_ConvertSurface(source.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
            if (!rgba)
                throw std::runtime_error("Cannot convert model texture " + texture_path.string() + ": " + SDL_GetError());
            const auto row_size = static_cast<std::size_t>(rgba->w) * 4;
            std::vector<std::uint8_t> pixels(row_size * rgba->h);
            // OBJ's UV origin is bottom-left; SDL image rows start at the top.
            for (int y = 0; y < rgba->h; ++y)
                std::memcpy(
                    pixels.data() + y * row_size,
                    static_cast<const std::uint8_t*>(rgba->pixels) + (rgba->h - 1 - y) * rgba->pitch,
                    row_size
                );
            resource->texture.initialize_rgba(CpuRgbaTextureData{rgba->w, rgba->h, std::move(pixels)}, encoding);
        } else
        {
            resource->texture.cpu_data_ = batch->data;
            resource->texture.encoding_ = encoding;
        }
        resource->mesh.initialize(std::move(data));
        resource->mins = resource->mesh.bounds_min();
        resource->maxs = resource->mesh.bounds_max();
        if (batch && !reuse)
            *batch = {texture_path, staged.texture_time, staged.texture_size, resource->texture.cpu_data()};
        staged.resource = resource;
        entries_.insert_or_assign(key, std::move(staged));
        return resource;
    }
    auto StaticModelCache::load(
        const std::filesystem::path& product, const TextureEncoding encoding, NativeTextureBatch* batch
    ) -> std::shared_ptr<const ModelAsset>
    {
        const auto path = std::filesystem::canonical(product);
        const auto key = path.generic_string() + (encoding == TextureEncoding::srgb ? "\nsrgb" : "\nlinear");
        ProductEntry staged{std::filesystem::last_write_time(path), std::filesystem::file_size(path), {}};
        const auto found = products_.find(key);
        if (found != products_.end() && found->second.time == staged.time && found->second.size == staged.size)
            return found->second.resource;
        auto data = read_model_asset(path);
        auto resource = std::make_shared<ModelAsset>();
        resource->mins = glm::vec3{std::numeric_limits<float>::max()};
        resource->maxs = -resource->mins;
        for (const auto& part : data.parts)
            for (const auto& vertex : data.meshes[part.mesh].geometry.vertices)
            {
                const auto position = glm::vec3{part.transform * glm::vec4{vertex.position, 1}};
                resource->mins = glm::min(resource->mins, position);
                resource->maxs = glm::max(resource->maxs, position);
            }
        enum class TextureKind {
            Color,
            Normal,
            Data,
        };
        struct TextureCandidate {
            std::uint64_t sample = 0;
            TextureEncoding encoding{};
            TextureKind kind{};
            std::shared_ptr<const CpuRgbaTextureData> image;
            std::shared_ptr<const std::byte> identity;
        };
        // Scoped to one decoded product. The sample only rejects candidates; complete RGBA
        // equality is required before sharing immutable pixels, never across encodings.
        std::array<TextureCandidate, 32> candidates;
        std::size_t candidate_count = 0;
        const auto adopt = [&](
            Texture2D& destination, CpuRgbaTextureData image, const TextureEncoding color, const TextureKind kind
        ) {
            constexpr std::size_t large_image_bytes = 256 * 1024;
            if (image.pixels.size() < large_image_bytes)
            {
                destination.initialize_rgba(std::move(image), color);
                return;
            }

            std::uint64_t sample = 0;
            constexpr std::size_t intervals = 7;
            for (std::size_t i = 0; i <= intervals; ++i)
            {
                std::uint64_t word;
                const auto offset = (image.pixels.size() - sizeof(word)) * i / intervals;
                std::memcpy(&word, image.pixels.data() + offset, sizeof(word));
                sample = std::rotl(sample, 7) ^ word;
            }

            unsigned comparisons = 0;
            for (std::size_t i = 0; i < candidate_count; ++i)
            {
                const auto& candidate = candidates[i];
                if (candidate.sample != sample || candidate.encoding != color || candidate.kind != kind
                    || candidate.image->width != image.width || candidate.image->height != image.height)
                    continue;
                if (candidate.image->pixels == image.pixels)
                {
                    destination.cpu_data_ = candidate.image;
                    destination.separate_identity_ = candidate.identity;
                    destination.encoding_ = color;
                    return;
                }
                if (++comparisons == 4)
                    break;
            }

            if (batch)
            {
                unsigned compared = 0;
                for (const auto& candidate : batch->candidates_)
                {
                    if (candidate.sample != sample || candidate.image->width != image.width
                        || candidate.image->height != image.height)
                        continue;
                    if (candidate.image->pixels == image.pixels)
                    {
                        destination.cpu_data_ = candidate.image;
                        destination.separate_identity_ = std::make_shared<const std::byte>();
                        destination.encoding_ = color;
                        break;
                    }
                    if (++compared == 4)
                        break;
                }
            }
            if (!destination.cpu_data_)
            {
                destination.initialize_rgba(std::move(image), color);
                if (batch && batch->candidates_.size() < 256)
                {
                    // Keeping shared pixels alive must not keep the original Vulkan material alive.
                    destination.separate_identity_ = std::make_shared<const std::byte>();
                    batch->candidates_.push_back({sample, destination.cpu_data()});
                }
            }
            if (candidate_count < candidates.size())
                candidates[candidate_count++] =
                    {sample, color, kind, destination.cpu_data(), destination.separate_identity_};
        };
        for (auto& material : data.materials)
        {
            resource->materials.emplace_back();
            auto& surface = resource->materials.back();
            adopt(surface.base_color, std::move(material.base_color), encoding, TextureKind::Color);
            if (material.normal)
                adopt(surface.normal, std::move(*material.normal), TextureEncoding::linear, TextureKind::Normal);
            surface.normal_scale = material.normal_scale;
            surface.metallic_roughness = material.metallic_roughness;
            if (material.metallic_roughness_map)
                adopt(
                    surface.metallic_roughness_map,
                    std::move(*material.metallic_roughness_map),
                    TextureEncoding::linear,
                    TextureKind::Data
                );
            if (material.occlusion)
                adopt(surface.occlusion, std::move(*material.occlusion), TextureEncoding::linear, TextureKind::Data);
            surface.occlusion_strength = material.occlusion_strength;
            if (material.emissive)
                adopt(surface.emissive, std::move(*material.emissive), TextureEncoding::srgb, TextureKind::Color);
            surface.emissive_factor = material.emissive_factor;
        }
        for (auto& mesh : data.meshes)
        {
            // Product vertex colours are linear; legacy rendering works in visual sRGB.
            if (encoding == TextureEncoding::linear)
            {
                const auto to_visual = [](float value) {
                    return value <= .0031308F ? value * 12.92F : 1.055F * std::pow(value, 1.0F / 2.4F) - .055F;
                };
                const glm::vec3 linear_white{1.0F};
                // Models without authored vertex colours commonly use white for every vertex.
                // Reuse the same formula's result, not a separately rounded endpoint.
                const glm::vec3 visual_white{to_visual(linear_white.x)};
                for (auto& vertex : mesh.geometry.vertices)
                {
                    if (vertex.color == linear_white)
                    {
                        vertex.color = visual_white;
                        continue;
                    }
                    for (int channel = 0; channel < 3; ++channel)
                        vertex.color[channel] = to_visual(vertex.color[channel]);
                }
            }
            resource->meshes.emplace_back();
            // The product reader validated the geometry; the conversion above only changes colours.
            resource->meshes.back().initialize_native_geometry(std::move(mesh.geometry));
        }
        resource->parts = std::move(data.parts);
        staged.resource = resource;
        products_.insert_or_assign(key, std::move(staged));
        return resource;
    }
} // namespace RelayCore::render
