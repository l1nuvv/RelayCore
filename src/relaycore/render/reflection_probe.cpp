#include "relaycore/render/reflection_probe.h"

#include "relaycore/render/bake_triangles.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <execution>
#include <fstream>
#include <glm/geometric.hpp>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace RelayCore::render
{
    namespace
    {
        constexpr float pi = std::numbers::pi_v<float>;
        constexpr std::uint32_t magic = 0x46455252; // RREF.
        constexpr std::uint32_t legacy_version = 1;
        constexpr std::uint32_t version = 2;
        constexpr std::size_t texel_bytes = 16;
        constexpr std::size_t block_texels = 1024;

        auto read_word(const unsigned char* bytes) -> std::uint32_t
        {
            return static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8)
                   | (static_cast<std::uint32_t>(bytes[2]) << 16) | (static_cast<std::uint32_t>(bytes[3]) << 24);
        }

        void write_word(unsigned char* bytes, std::uint32_t word)
        {
            for (std::size_t i = 0; i < 4; ++i)
                bytes[i] = static_cast<unsigned char>(word >> (8 * i));
        }
        auto finite(glm::vec3 v) -> bool
        {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        }
        void require(bool condition, const char* message)
        {
            if (!condition)
                throw std::runtime_error(message);
        }
        auto face_uv(glm::vec3 d) -> std::pair<std::uint32_t, glm::vec2>
        {
            const auto a = glm::abs(d);
            std::uint32_t face;
            glm::vec2 uv;
            if (a.x >= a.y && a.x >= a.z)
            {
                face = d.x > 0 ? 0 : 1;
                uv = {d.x > 0 ? -d.z : d.z, -d.y};
                uv /= a.x;
            } else if (a.y >= a.z)
            {
                face = d.y > 0 ? 2 : 3;
                uv = {d.x, d.y > 0 ? d.z : -d.z};
                uv /= a.y;
            } else
            {
                face = d.z > 0 ? 4 : 5;
                uv = {d.z > 0 ? d.x : -d.x, -d.y};
                uv /= a.z;
            }
            return {face, uv * .5F + .5F};
        }
        auto sample_mip(const ReflectionProbe& p, glm::vec3 d, std::size_t mip) -> glm::vec3
        {
            const auto [face, uv] = face_uv(d);
            const auto size = p.settings.resolution >> mip;
            const auto xy = uv * static_cast<float>(size) - .5F;
            const auto cell = glm::ivec2{glm::floor(xy)};
            const auto fraction = xy - glm::vec2{cell};
            glm::vec3 color{};
            for (int y = 0; y < 2; ++y)
                for (int x = 0; x < 2; ++x)
                {
                    const auto q = cell + glm::ivec2{x, y};
                    const float weight = (x ? fraction.x : 1 - fraction.x) * (y ? fraction.y : 1 - fraction.y);
                    if (static_cast<unsigned>(q.x) < size && static_cast<unsigned>(q.y) < size)
                    {
                        color += glm::vec3{p.mips[mip][face * size * size + q.y * size + q.x]} * weight;
                        continue;
                    }
                    // Cross-face taps keep the prefilter continuous at cube edges.
                    const auto [tap_face, tap_uv] =
                        face_uv(reflection_face_direction(face, (glm::vec2{q} + .5F) / static_cast<float>(size)));
                    const auto tap = glm::clamp(
                        glm::ivec2{tap_uv * static_cast<float>(size)},
                        glm::ivec2{0},
                        glm::ivec2{static_cast<int>(size) - 1}
                    );
                    color += glm::vec3{p.mips[mip][tap_face * size * size + tap.y * size + tap.x]} * weight;
                }
            return color;
        }
    } // namespace

    void validate_reflection_settings(const ReflectionProbeSettings& s)
    {
        require(
            finite(s.position) && finite(s.mins) && finite(s.maxs) && finite(s.maxs - s.mins)
                && glm::all(glm::greaterThan(s.maxs - s.mins, glm::vec3{.3F}))
                && glm::all(glm::greaterThan(s.position, s.mins)) && glm::all(glm::lessThan(s.position, s.maxs)),
            "reflection probe position must be inside finite bounds"
        );
        require(
            s.resolution >= 8 && s.resolution <= 256 && std::has_single_bit(s.resolution),
            "reflection resolution must be a power of two in [8,256]"
        );
        require(s.samples >= 32 && s.samples <= 1024, "reflection samples must be in [32,1024]");
    }
    void validate_reflection_probe(const ReflectionProbe& p)
    {
        validate_reflection_settings(p.settings);
        require(
            p.mips.size() == std::bit_width(p.settings.resolution),
            "reflection probe requires a complete mip chain"
        );
        for (std::size_t mip = 0; mip < p.mips.size(); ++mip)
        {
            const auto size = p.settings.resolution >> mip;
            require(p.mips[mip].size() == 6 * size * size, "reflection cube mip requires six complete faces");
            for (const auto texel : p.mips[mip])
                require(
                    finite(glm::vec3{texel}) && glm::all(glm::greaterThanEqual(glm::vec3{texel}, glm::vec3{0}))
                        && texel.w == 1,
                    "reflection texels require finite nonnegative radiance and alpha 1"
                );
        }
    }
    auto
    reflection_source_signature(const IrradianceBakeScene& scene, const ReflectionProbeSettings& s, glm::vec3 ambient)
        -> std::uint64_t
    {
        validate_reflection_settings(s);
        require(
            finite(ambient) && glm::all(glm::greaterThanEqual(ambient, glm::vec3{0})),
            "reflection ambient must be finite and nonnegative"
        );
        auto hash = irradiance_source_signature(scene, {s.mins, s.maxs, {2, 2, 2}, std::max(64u, s.samples)});
        const auto integer = [&](std::uint32_t value) {
            for (int shift = 0; shift < 32; shift += 8)
                hash = (hash ^ static_cast<std::uint8_t>(value >> shift)) * 1099511628211ULL;
        };
        integer(reflection_bake_revision);
        integer(s.resolution);
        integer(s.samples);
        for (int axis = 0; axis < 3; ++axis)
        {
            integer(std::bit_cast<std::uint32_t>(s.position[axis]));
            integer(std::bit_cast<std::uint32_t>(ambient[axis]));
        }
        return hash;
    }
    auto reflection_face_direction(std::uint32_t face, glm::vec2 uv) -> glm::vec3
    {
        const auto q = uv * 2.F - 1.F;
        const std::array directions{
            glm::vec3{1, -q.y, -q.x},
            glm::vec3{-1, -q.y, q.x},
            glm::vec3{q.x, 1, q.y},
            glm::vec3{q.x, -1, -q.y},
            glm::vec3{q.x, -q.y, 1},
            glm::vec3{-q.x, -q.y, -1}
        };
        return glm::normalize(directions.at(face));
    }
    auto sample_reflection_probe(const ReflectionProbe& p, glm::vec3 d, float roughness) -> glm::vec3
    {
        require(
            finite(d) && glm::dot(d, d) > 1.e-8F && std::isfinite(roughness) && roughness >= 0 && roughness <= 1,
            "reflection sample requires nonzero finite direction and roughness in [0,1]"
        );
        const float lod = roughness * static_cast<float>(p.mips.size() - 1);
        const auto first = static_cast<std::size_t>(lod), second = std::min(first + 1, p.mips.size() - 1);
        return glm::mix(sample_mip(p, d, first), sample_mip(p, d, second), lod - static_cast<float>(first));
    }
    auto bake_reflection_probe(const IrradianceBakeScene& scene, const ReflectionProbeSettings& s, glm::vec3 ambient)
        -> ReflectionProbe
    {
        ReflectionProbe p{s, reflection_source_signature(scene, s, ambient), {}};
        const detail::BakeTriangles<detail::ProbeBake::reflection> triangles{scene.triangles};
        p.mips.resize(std::bit_width(s.resolution));
        p.mips[0].resize(6 * s.resolution * s.resolution);
        constexpr std::array faces{0U, 1U, 2U, 3U, 4U, 5U};
        constexpr std::uint32_t rows_per_band = 8;
        const auto bands_per_face = (s.resolution + rows_per_band - 1) / rows_per_band;
        const auto band_count = 6 * bands_per_face;
        std::vector<std::uint32_t> bands(band_count);
        std::iota(bands.begin(), bands.end(), 0u);
        std::vector<std::size_t> backfaces(band_count);
        // Faces see different geometry. Split them into row bands so no one face holds up the other workers.
        const auto capture_band = [&](std::uint32_t band) {
            const auto face = band / bands_per_face;
            const auto first_row = (band % bands_per_face) * rows_per_band;
            const auto end_row = std::min(first_row + rows_per_band, s.resolution);
            std::size_t band_backfaces = 0;
            for (auto y = first_row; y < end_row; ++y)
                for (std::uint32_t x = 0; x < s.resolution; ++x)
                {
                    const auto direction =
                        reflection_face_direction(face, (glm::vec2{x, y} + .5F) / static_cast<float>(s.resolution));
                    float distance = std::numeric_limits<float>::infinity();
                    const auto* hit = triangles.hit(s.position, direction, distance);
                    glm::vec3 radiance{};
                    if (hit)
                    {
                        const auto normal = glm::normalize(glm::cross(hit->b - hit->a, hit->c - hit->a));
                        if (glm::dot(normal, direction) > 0)
                            ++band_backfaces;
                        else
                        {
                            radiance = hit->diffuse * ambient;
                            const auto point = s.position + direction * distance + normal * .002F;
                            for (const auto& light : scene.lights)
                            {
                                const auto delta = light.position - point;
                                const float length = glm::length(delta);
                                if (length <= .001F || length >= light.radius)
                                    continue;
                                const auto toward = delta / length;
                                const float cosine = std::max(0.F, glm::dot(normal, toward));
                                if (cosine == 0)
                                    continue;
                                float shadow_distance = length - .002F;
                                if (triangles.hit(point, toward, shadow_distance))
                                    continue;
                                const float a = 1 - length / light.radius;
                                radiance += hit->diffuse * light.color * (a * a * (3 - 2 * a) * cosine / pi);
                            }
                        }
                    }
                    p.mips[0][face * s.resolution * s.resolution + y * s.resolution + x] = {radiance, 1};
                }
            backfaces[band] = band_backfaces;
        };
        // Finish all six faces before filtering, since edge taps read neighbouring faces.
        std::for_each(std::execution::par, bands.begin(), bands.end(), capture_band);
        require(
            std::accumulate(backfaces.begin(), backfaces.end(), std::size_t{}) < p.mips[0].size() / 2,
            "reflection probe is inside geometry; move its position"
        );
        std::vector<glm::vec3> half_vectors(s.samples);
        for (std::size_t mip = 1; mip < p.mips.size(); ++mip)
        {
            const auto size = s.resolution >> mip;
            const float roughness = static_cast<float>(mip) / static_cast<float>(p.mips.size() - 1);
            const float alpha = roughness * roughness;
            for (std::uint32_t i = 0; i < s.samples; ++i)
            {
                const float u = (static_cast<float>(i) + .5F) / static_cast<float>(s.samples);
                const float phi = 2 * pi * std::fmod(static_cast<float>(i) * .61803398875F, 1.F);
                const float cosine = std::sqrt((1 - u) / (1 + (alpha * alpha - 1) * u));
                const float sine = std::sqrt(std::max(0.F, 1 - cosine * cosine));
                half_vectors[i] = {sine * std::cos(phi), sine * std::sin(phi), cosine};
            }
            auto& pixels = p.mips[mip];
            pixels.resize(6 * size * size);
            const auto filter_face = [&](std::uint32_t face) {
                for (std::uint32_t y = 0; y < size; ++y)
                    for (std::uint32_t x = 0; x < size; ++x)
                    {
                        const auto n =
                            reflection_face_direction(face, (glm::vec2{x, y} + .5F) / static_cast<float>(size));
                        const auto t =
                            glm::normalize(glm::cross(std::abs(n.y) < .99F ? glm::vec3{0, 1, 0} : glm::vec3{1, 0, 0}, n)
                            );
                        const auto b = glm::cross(n, t);
                        glm::vec3 sum{};
                        float weight = 0;
                        for (const auto& sample : half_vectors)
                        {
                            const auto h = t * sample.x + b * sample.y + n * sample.z;
                            const auto l = 2 * glm::dot(n, h) * h - n;
                            const float nl = std::max(0.F, glm::dot(n, l));
                            if (nl > 0)
                            {
                                sum += sample_mip(p, l, 0) * nl;
                                weight += nl;
                            }
                        }
                        pixels[face * size * size + y * size + x] = {sum / weight, 1};
                    }
            };
            std::for_each(std::execution::par, faces.begin(), faces.end(), filter_face);
        }
        validate_reflection_probe(p);
        return p;
    }
    void write_reflection_probe(const std::filesystem::path& path, const ReflectionProbe& p)
    {
        validate_reflection_probe(p);
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        const auto integer = [&](std::uint32_t v) {
            std::array<unsigned char, 4> bytes;
            write_word(bytes.data(), v);
            output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        };
        const auto vector = [&](glm::vec3 v) {
            for (int axis = 0; axis < 3; ++axis)
                integer(std::bit_cast<std::uint32_t>(v[axis]));
        };
        integer(magic);
        integer(p.input_signature ? version : legacy_version);
        vector(p.settings.position);
        vector(p.settings.mins);
        vector(p.settings.maxs);
        integer(p.settings.resolution);
        integer(p.settings.samples);
        integer(static_cast<std::uint32_t>(p.source_signature));
        integer(static_cast<std::uint32_t>(p.source_signature >> 32));
        // Encode bounded little-endian blocks without depending on GLM layout or native endianness.
        std::array<unsigned char, texel_bytes * block_texels> block;
        for (const auto& mip : p.mips)
            for (std::size_t first = 0; first < mip.size(); first += block_texels)
            {
                const auto count = std::min(block_texels, mip.size() - first);
                for (std::size_t i = 0; i < count; ++i)
                    for (int channel = 0; channel < 4; ++channel)
                        write_word(
                            block.data() + i * texel_bytes + channel * 4,
                            std::bit_cast<std::uint32_t>(mip[first + i][channel])
                        );
                output.write(
                    reinterpret_cast<const char*>(block.data()),
                    static_cast<std::streamsize>(count * texel_bytes)
                );
            }
        if (p.input_signature)
        {
            integer(static_cast<std::uint32_t>(*p.input_signature));
            integer(static_cast<std::uint32_t>(*p.input_signature >> 32));
        }
        output.close();
        require(static_cast<bool>(output), "cannot write reflection product");
    }
    auto read_reflection_probe(const std::filesystem::path& path) -> ReflectionProbe
    {
        try
        {
            std::ifstream input(path, std::ios::binary | std::ios::ate);
            const auto length = input.tellg();
            require(length >= 60 && length <= 9 * 1024 * 1024, "invalid reflection product size");
            input.seekg(0);
            const auto integer = [&]() -> std::uint32_t {
                std::array<unsigned char, 4> bytes;
                require(
                    static_cast<bool>(
                        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))
                    ),
                    "truncated reflection product"
                );
                return read_word(bytes.data());
            };
            const auto vector = [&]() -> glm::vec3 {
                return {
                    std::bit_cast<float>(integer()),
                    std::bit_cast<float>(integer()),
                    std::bit_cast<float>(integer())
                };
            };
            require(integer() == magic, "invalid reflection product magic");
            const auto product_version = integer();
            require(
                product_version == legacy_version || product_version == version,
                "unsupported reflection product version"
            );
            ReflectionProbe p;
            p.settings.position = vector();
            p.settings.mins = vector();
            p.settings.maxs = vector();
            p.settings.resolution = integer();
            p.settings.samples = integer();
            p.source_signature = integer();
            p.source_signature |= static_cast<std::uint64_t>(integer()) << 32;
            validate_reflection_settings(p.settings);
            std::size_t expected = product_version == version ? 68 : 60;
            for (auto size = p.settings.resolution; size; size >>= 1)
                expected += 6 * size * size * texel_bytes;
            require(
                length == static_cast<std::streamoff>(expected),
                "reflection product payload size differs from dimensions"
            );
            std::array<unsigned char, texel_bytes * block_texels> block;
            for (auto size = p.settings.resolution; size; size >>= 1)
            {
                auto& mip = p.mips.emplace_back(6 * size * size);
                for (std::size_t first = 0; first < mip.size(); first += block_texels)
                {
                    const auto count = std::min(block_texels, mip.size() - first);
                    require(
                        static_cast<bool>(input.read(
                            reinterpret_cast<char*>(block.data()),
                            static_cast<std::streamsize>(count * texel_bytes)
                        )),
                        "truncated reflection product"
                    );
                    for (std::size_t i = 0; i < count; ++i)
                        for (int channel = 0; channel < 4; ++channel)
                            mip[first + i][channel] =
                                std::bit_cast<float>(read_word(block.data() + i * texel_bytes + channel * 4));
                }
            }
            if (product_version == version)
            {
                const auto low = integer(), high = integer();
                p.input_signature = std::uint64_t{low} | (std::uint64_t{high} << 32);
            }
            validate_reflection_probe(p);
            return p;
        } catch (const std::exception& error)
        {
            throw std::runtime_error(path.string() + ": " + error.what());
        }
    }
} // namespace RelayCore::render
