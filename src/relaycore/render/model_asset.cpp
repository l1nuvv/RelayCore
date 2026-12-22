#include "relaycore/render/model_asset.h"

#include "relaycore/core/profiling.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <glm/geometric.hpp>
#include <glm/matrix.hpp>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>

#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace RelayCore::render
{
    namespace
    {
        constexpr std::uint32_t kMagic = 0x4c444d52; // RMDL, little endian.
        constexpr std::uint32_t kVersion = 6;
        constexpr std::size_t kMaxBytes = 256 * 1024 * 1024;

        // A direct read/write is safe only when every byte matches the little-endian wire record.
        constexpr bool kPackedVertices =
            std::endian::native == std::endian::little
            && std::is_trivially_copyable_v<ColorVertex> && sizeof(ColorVertex) == 64
            && offsetof(ColorVertex, position) == 0 && offsetof(ColorVertex, color) == 12
            && offsetof(ColorVertex, normal) == 24 && offsetof(ColorVertex, material_kind) == 36
            && offsetof(ColorVertex, uv) == 40 && offsetof(ColorVertex, tangent) == 48;
        constexpr bool kPackedMeshlets =
            std::endian::native == std::endian::little && std::is_trivially_copyable_v<Meshlet> && sizeof(Meshlet) == 48
            && offsetof(Meshlet, range) == 0 && offsetof(Meshlet, mins) == 16 && offsetof(Meshlet, maxs) == 32;

        void require(const bool condition, const char* message)
        {
            if (!condition)
                throw std::runtime_error(message);
        }

        // A mask match proves all 16 texels valid. Check mixed blocks and the tail individually.
        auto valid_texels(std::span<const std::uint8_t> pixels, std::uint32_t sufficient_bits, const auto& valid) -> bool
        {
            const auto* pixel = pixels.data();
            const auto* end = pixel + pixels.size();
#if defined(_M_X64) || defined(__SSE2__)
            const auto mask = _mm_set1_epi32(std::bit_cast<int>(sufficient_bits));
#else
            static_cast<void>(sufficient_bits);
#endif
            while (pixel < end)
            {
                constexpr std::ptrdiff_t block_bytes = 64;
#if defined(_M_X64) || defined(__SSE2__)
                if (end - pixel >= block_bytes)
                {
                    const auto load = [pixel](std::ptrdiff_t offset) {
                        return _mm_loadu_si128(reinterpret_cast<const __m128i*>(pixel + offset));
                    };
                    const auto first = _mm_and_si128(load(0), load(16));
                    const auto second = _mm_and_si128(load(32), load(48));
                    const auto common = _mm_and_si128(first, second);
                    if (_mm_movemask_epi8(_mm_cmpeq_epi32(_mm_and_si128(common, mask), mask)) == 0xffff)
                    {
                        pixel += block_bytes;
                        continue;
                    }
                }
#endif
                const auto* block_end = pixel + std::min(end - pixel, block_bytes);
                for (; pixel < block_end; pixel += 4)
                    if (!valid(pixel))
                        return false;
            }
            return true;
        }

        constexpr auto kInvalidNormalTexel = "normal-map texel must encode a nonzero +Z tangent-space normal";

        constexpr auto kInvalidBaseColor = "model base-color must be opaque";

        auto opaque_texels(std::span<const std::uint8_t> pixels) -> bool
        {
            return valid_texels(pixels, 0xff000000U, [](const auto* pixel) { return pixel[3] == 255; });
        }

        enum class ProductUse { Render, Lighting, Bounds };

        auto valid_normal_texels(std::span<const std::uint8_t> pixels) -> bool
        {
            // B >= 192 implies decoded Z >= 129/255, sufficient for both tests.
            return valid_texels(pixels, 0x00c00000U, [](const auto* pixel) {
                const int x = 2 * pixel[0] - 255, y = 2 * pixel[1] - 255, z = 2 * pixel[2] - 255;
                return z > 0 && 4 * (x * x + y * y + z * z) > 255 * 255;
            });
        }

        auto finite(const glm::vec3 value) -> bool
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        class ProductWriter {
        public:
            ProductWriter(std::ofstream& output, const std::filesystem::path& path) : output_{output}, path_{path} {}

            void append(std::uint32_t value)
            {
                if (buffered_ == buffer_.size())
                    flush();
                for (int shift = 0; shift < 32; shift += 8)
                    buffer_[buffered_++] = static_cast<std::uint8_t>(value >> shift);
            }

            void append_float(float value)
            {
                append(std::bit_cast<std::uint32_t>(value));
            }

            template<typename T>
            void append_array(const std::vector<T>& values)
            {
                static_assert(std::is_trivially_copyable_v<T>);
                flush();
                write(std::as_bytes(std::span{values}));
            }

            void finish()
            {
                flush();
                output_.close();
                check_output();
            }

        private:
            void flush()
            {
                write(std::as_bytes(std::span{buffer_.data(), buffered_}));
                buffered_ = 0;
            }

            void write(std::span<const std::byte> bytes)
            {
                if (bytes.empty())
                    return;
                require(bytes.size() <= remaining_, "model product exceeds 256 MiB including meshlets");
                output_.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                check_output();
                remaining_ -= bytes.size();
            }

            void check_output() const
            {
                if (!output_)
                    throw std::runtime_error("Cannot write model product: " + path_.string());
            }

            // Scalars use a fixed buffer. Wire-compatible arrays go straight to the stream.
            std::array<std::uint8_t, 64 * 1024> buffer_;
            std::ofstream& output_;
            const std::filesystem::path& path_;
            std::size_t buffered_ = 0;
            std::size_t remaining_ = kMaxBytes;
        };

        class ProductReader {
        public:
            explicit ProductReader(const std::filesystem::path& path)
            {
                RELAYCORE_PROFILE_ZONE_N("Native model open");
#if defined(_WIN32)
                std::FILE* file = nullptr;
                _wfopen_s(&file, path.c_str(), L"rb");
                file_.reset(file);
#else
                file_.reset(std::fopen(path.c_str(), "rb"));
#endif
                require(file_ != nullptr, "cannot open model product");
                require(std::fseek(file_.get(), 0, SEEK_END) == 0, "cannot read model product");
#if defined(_WIN32)
                const auto length = _ftelli64(file_.get());
#else
                const auto length = std::ftell(file_.get());
#endif
                require(length >= 20 && static_cast<std::uint64_t>(length) <= kMaxBytes, "invalid model product size");
                require(std::fseek(file_.get(), 0, SEEK_SET) == 0, "cannot read model product");
                remaining_ = static_cast<std::size_t>(length);
            }

            void check_size(std::size_t size) const
            {
                require(size <= remaining_, "truncated model product");
            }

            template<typename T>
            void read_array(std::vector<T>& values, std::size_t count)
            {
                RELAYCORE_PROFILE_ZONE_N("Native model array read");
                static_assert(std::is_trivially_copyable_v<T>);
                require(count <= remaining_ / sizeof(T), "truncated model product");
                values.resize(count);
                read(values.data(), count * sizeof(T));
            }

            enum class TexturePayload { Keep, Discard, ValidateNormalsAndDiscard, ValidateAlphaAndDiscard };

            auto texture(
                std::uint32_t width,
                std::uint32_t height,
                TexturePayload payload = TexturePayload::Keep
            ) -> CpuRgbaTextureData
            {
                CpuRgbaTextureData image{static_cast<int>(width), static_cast<int>(height), {}};
                auto bytes = static_cast<std::size_t>(width) * height * 4;
                if (payload == TexturePayload::Keep)
                {
                    read_array(image.pixels, bytes);
                    return image;
                }

                // Preserve short-read detection and texel validation without retaining the pixels.
                // Keep chunks aligned to both a full RGBA texel and the SIMD block width.
                check_size(bytes);
                constexpr std::size_t chunk_bytes = 64 * 1024;
                if (!discard_buffer_)
                    discard_buffer_ = std::make_unique_for_overwrite<std::uint8_t[]>(chunk_bytes);
                auto* chunk = discard_buffer_.get();
                while (bytes != 0)
                {
                    const auto size = std::min(bytes, chunk_bytes);
                    read(chunk, size);
                    if (payload == TexturePayload::ValidateNormalsAndDiscard)
                        require(valid_normal_texels({chunk, size}), kInvalidNormalTexel);
                    if (payload == TexturePayload::ValidateAlphaAndDiscard)
                        require(opaque_texels({chunk, size}), kInvalidBaseColor);
                    bytes -= size;
                }
                return image;
            }

            auto integer() -> std::uint32_t
            {
                std::uint8_t value[4];
                read(value, sizeof(value));
                return value[0] | (std::uint32_t{value[1]} << 8) | (std::uint32_t{value[2]} << 16)
                       | (std::uint32_t{value[3]} << 24);
            }

            auto number() -> float
            {
                return std::bit_cast<float>(integer());
            }
            auto vector() -> glm::vec3
            {
                return {number(), number(), number()};
            }
            auto empty() const -> bool
            {
                return remaining_ == 0;
            }

        private:
            void read(void* destination, std::size_t size)
            {
                check_size(size);
                require(std::fread(destination, 1, size, file_.get()) == size, "cannot read model product");
                remaining_ -= size;
            }

            std::unique_ptr<std::FILE, decltype(&std::fclose)> file_{nullptr, &std::fclose};
            std::unique_ptr<std::uint8_t[]> discard_buffer_;
            std::size_t remaining_;
        };
    } // namespace

    static void validate_model_asset_impl(const ModelAssetData& model, ProductUse use)
    {
        require(!model.meshes.empty() && model.meshes.size() <= 4096, "model requires 1..4096 meshes");
        require(!model.materials.empty() && model.materials.size() <= 4096, "model requires 1..4096 materials");
        require(!model.parts.empty() && model.parts.size() <= 65536, "model requires 1..65536 parts");
        std::size_t bytes = 20 + model.parts.size() * 72;
        for (const auto& mesh : model.meshes)
        {
            const auto& geometry = mesh.geometry;
            require(!geometry.vertices.empty() && geometry.vertices.size() <= 2000000, "invalid model vertex count");
            require(
                !geometry.indices.empty() && geometry.indices.size() <= 6000000 && geometry.indices.size() % 3 == 0,
                "model mesh requires triangle indices"
            );
            for (const auto& vertex : geometry.vertices)
            {
                require(
                    finite(vertex.position) && finite(vertex.color) && finite(vertex.normal)
                        && std::isfinite(glm::length(vertex.normal)) && glm::length(vertex.normal) > 0.00001F
                        && glm::all(glm::greaterThanEqual(vertex.color, glm::vec3{0}))
                        && glm::all(glm::lessThanEqual(vertex.color, glm::vec3{1})) && std::isfinite(vertex.uv.x)
                        && std::isfinite(vertex.uv.y) && vertex.material_kind == 0,
                    "model vertex requires finite position/color/UV, nonzero normal and material_kind 0"
                );
                require(
                    finite(glm::vec3{vertex.tangent}) && std::isfinite(vertex.tangent.w),
                    "nonfinite model tangent"
                );
                if (mesh.has_tangents)
                    require(
                        std::abs(glm::length(glm::vec3{vertex.tangent}) - 1) < .01F
                            && std::abs(glm::dot(glm::normalize(vertex.normal), glm::vec3{vertex.tangent})) < .01F
                            && (vertex.tangent.w == 1 || vertex.tangent.w == -1),
                        "model tangent must be unit, perpendicular to normal, with handedness +/-1"
                    );
            }
            for (std::size_t i = 0; i < geometry.indices.size(); i += 3)
            {
                const auto a = geometry.indices[i], b = geometry.indices[i + 1], c = geometry.indices[i + 2];
                require(
                    a < geometry.vertices.size() && b < geometry.vertices.size() && c < geometry.vertices.size(),
                    "model triangle index is outside its mesh"
                );
                if (mesh.has_tangents)
                    require(
                        geometry.vertices[a].tangent.w == geometry.vertices[b].tangent.w
                            && geometry.vertices[a].tangent.w == geometry.vertices[c].tangent.w,
                        "triangle tangent handedness must agree"
                    );
                require(
                    glm::length(glm::cross(
                        geometry.vertices[b].position - geometry.vertices[a].position,
                        geometry.vertices[c].position - geometry.vertices[a].position
                    )) > 0.0000001F,
                    "model contains a degenerate triangle"
                );
            }
            bytes += 12 + geometry.vertices.size() * 64 + geometry.indices.size() * 4;
        }
        for (const auto& material : model.materials)
        {
            const auto& image = material.base_color;
            require(
                image.width > 0 && image.width <= 4096 && image.height > 0 && image.height <= 4096,
                "model base-color dimensions must be 1..4096"
            );
            const auto image_bytes = static_cast<std::size_t>(image.width) * image.height * 4;
            if (use != ProductUse::Bounds)
            {
                require(image.pixels.size() == image_bytes, "model base-color RGBA byte count differs from dimensions");
                require(opaque_texels(image.pixels), kInvalidBaseColor);
            }
            bytes += 72 + image_bytes;
            for (const auto factor :
                 {material.emissive_factor.x, material.emissive_factor.y, material.emissive_factor.z})
                require(
                    std::isfinite(factor) && factor >= 0 && factor <= 1,
                    "emissive factor must be finite and in [0, 1]"
                );
            require(
                std::isfinite(material.occlusion_strength) && material.occlusion_strength >= 0
                    && material.occlusion_strength <= 1,
                "occlusion strength must be finite and in [0, 1]"
            );
            require(
                !material.metallic_roughness_map || material.metallic_roughness.has_value(),
                "metallic/roughness map requires metallic/roughness factors"
            );
            for (const auto* map : {&material.metallic_roughness_map, &material.occlusion, &material.emissive})
                if (*map)
                {
                    require(
                        (*map)->width > 0 && (*map)->width <= 4096 && (*map)->height > 0 && (*map)->height <= 4096,
                        "material map dimensions must be 1..4096"
                    );
                    const auto map_bytes = static_cast<std::size_t>((*map)->width) * (*map)->height * 4;
                    if (use == ProductUse::Render
                        || (use == ProductUse::Lighting && map == &material.metallic_roughness_map))
                        require(
                            (*map)->pixels.size() == map_bytes,
                            "material map RGBA byte count differs from dimensions"
                        );
                    bytes += map_bytes;
                }
            if (material.metallic_roughness)
            {
                const auto& factors = *material.metallic_roughness;
                require(
                    std::isfinite(factors.roughness) && factors.roughness >= 0 && factors.roughness <= 1
                        && std::isfinite(factors.metallic) && factors.metallic >= 0 && factors.metallic <= 1,
                    "metallic/roughness factors must be finite and in [0, 1]"
                );
            }
            require(std::isfinite(material.normal_scale), "normal scale must be finite");
            if (material.normal)
            {
                const auto& normal = *material.normal;
                require(
                    normal.width > 0 && normal.width <= 4096 && normal.height > 0 && normal.height <= 4096,
                    "model normal-map dimensions must be 1..4096"
                );
                const auto normal_bytes = static_cast<std::size_t>(normal.width) * normal.height * 4;
                if (use == ProductUse::Render)
                {
                    require(
                        normal.pixels.size() == normal_bytes,
                        "model normal-map RGBA byte count differs from dimensions"
                    );
                    require(valid_normal_texels(normal.pixels), kInvalidNormalTexel);
                }
                bytes += normal_bytes;
            }
        }
        require(bytes <= kMaxBytes, "model product exceeds 256 MiB");
        for (const auto& part : model.parts)
        {
            require(
                part.mesh < model.meshes.size() && part.material < model.materials.size(),
                "model part references a missing mesh/material"
            );
            require(
                !model.materials[part.material].normal || model.meshes[part.mesh].has_tangents,
                "normal-mapped part requires tangents"
            );
            for (int column = 0; column < 4; ++column)
                for (int row = 0; row < 4; ++row)
                    require(std::isfinite(part.transform[column][row]), "model part transform must be finite");
            require(
                part.transform[0][3] == 0 && part.transform[1][3] == 0 && part.transform[2][3] == 0
                    && part.transform[3][3] == 1 && std::isfinite(glm::determinant(glm::mat3{part.transform}))
                    && glm::determinant(glm::mat3{part.transform}) > 0,
                "model part requires an invertible affine transform with positive determinant"
            );
            for (const auto& vertex : model.meshes[part.mesh].geometry.vertices)
                require(
                    finite(glm::vec3{part.transform * glm::vec4{vertex.position, 1}}),
                    "model transformed position exceeds finite float range"
                );
        }
    }

    void validate_model_asset(const ModelAssetData& model)
    {
        validate_model_asset_impl(model, ProductUse::Render);
    }

    static void write_model_payload(ProductWriter& bytes, const ModelAssetData& model)
    {
        bytes.append(kMagic);
        bytes.append(kVersion);
        bytes.append(static_cast<std::uint32_t>(model.meshes.size()));
        bytes.append(static_cast<std::uint32_t>(model.materials.size()));
        bytes.append(static_cast<std::uint32_t>(model.parts.size()));
        for (const auto& mesh : model.meshes)
        {
            bytes.append(mesh.has_tangents ? 1u : 0u);
            bytes.append(static_cast<std::uint32_t>(mesh.geometry.vertices.size()));
            bytes.append(static_cast<std::uint32_t>(mesh.geometry.indices.size()));
            if constexpr (kPackedVertices)
            {
                bytes.append_array(mesh.geometry.vertices);
                bytes.append_array(mesh.geometry.indices);
                continue;
            }
            for (const auto& vertex : mesh.geometry.vertices)
            {
                for (const auto value :
                     {vertex.position.x,
                      vertex.position.y,
                      vertex.position.z,
                      vertex.color.x,
                      vertex.color.y,
                      vertex.color.z,
                      vertex.normal.x,
                      vertex.normal.y,
                      vertex.normal.z,
                      vertex.material_kind,
                      vertex.uv.x,
                      vertex.uv.y,
                      vertex.tangent.x,
                      vertex.tangent.y,
                      vertex.tangent.z,
                      vertex.tangent.w})
                    bytes.append_float(value);
            }
            for (const auto index : mesh.geometry.indices)
                bytes.append(index);
        }
        for (const auto& material : model.materials)
        {
            bytes.append(static_cast<std::uint32_t>(material.base_color.width));
            bytes.append(static_cast<std::uint32_t>(material.base_color.height));
            bytes.append_array(material.base_color.pixels);
            bytes.append(material.normal ? static_cast<std::uint32_t>(material.normal->width) : 0u);
            bytes.append(material.normal ? static_cast<std::uint32_t>(material.normal->height) : 0u);
            bytes.append_float(material.normal_scale);
            if (material.normal)
                bytes.append_array(material.normal->pixels);
            bytes.append(material.metallic_roughness ? 1u : 0u);
            bytes.append_float(material.metallic_roughness ? material.metallic_roughness->roughness : 1);
            bytes.append_float(material.metallic_roughness ? material.metallic_roughness->metallic : 0);
            for (const auto* map : {&material.metallic_roughness_map, &material.occlusion})
            {
                bytes.append(*map ? static_cast<std::uint32_t>((*map)->width) : 0u);
                bytes.append(*map ? static_cast<std::uint32_t>((*map)->height) : 0u);
                if (*map)
                    bytes.append_array((*map)->pixels);
            }
            bytes.append_float(material.occlusion_strength);
            bytes.append(material.emissive ? static_cast<std::uint32_t>(material.emissive->width) : 0u);
            bytes.append(material.emissive ? static_cast<std::uint32_t>(material.emissive->height) : 0u);
            if (material.emissive)
                bytes.append_array(material.emissive->pixels);
            for (const auto factor :
                 {material.emissive_factor.x, material.emissive_factor.y, material.emissive_factor.z})
                bytes.append_float(factor);
        }
        for (const auto& part : model.parts)
        {
            bytes.append(part.mesh);
            bytes.append(part.material);
            for (int column = 0; column < 4; ++column)
                for (int row = 0; row < 4; ++row)
                    bytes.append_float(part.transform[column][row]);
        }
        for (const auto& mesh : model.meshes)
        {
            const auto data = build_meshlets(mesh.geometry);
            bytes.append(uint32_t(data.clusters.size()));
            bytes.append(uint32_t(data.vertices.size()));
            bytes.append(uint32_t(data.triangles.size()));
            if constexpr (kPackedMeshlets)
            {
                bytes.append_array(data.clusters);
                bytes.append_array(data.vertices);
                bytes.append_array(data.triangles);
                continue;
            }
            for (const auto& cluster : data.clusters)
            {
                for (uint32_t i = 0; i < 4; ++i)
                    bytes.append(cluster.range[i]);
                for (uint32_t i = 0; i < 4; ++i)
                    bytes.append_float(cluster.mins[i]);
                for (uint32_t i = 0; i < 4; ++i)
                    bytes.append_float(cluster.maxs[i]);
            }
            for (auto index : data.vertices)
                bytes.append(index);
            for (auto triangle : data.triangles)
                bytes.append(triangle);
        }
    }

    void write_model_asset(const std::filesystem::path& path, const ModelAssetData& model)
    {
        validate_model_asset(model);
        auto temporary = path;
        temporary += ".tmp";
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output)
            throw std::runtime_error("Cannot write model product: " + path.string());
        try
        {
            ProductWriter writer{output, path};
            write_model_payload(writer, model);
            writer.finish();
            std::filesystem::rename(temporary, path);
        } catch (...)
        {
            if (output.is_open())
                output.close();
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw;
        }
    }

    static auto read_model_asset_impl(const std::filesystem::path& path, ProductUse use) -> ModelAssetData
    {
        try
        {
            RELAYCORE_PROFILE_ZONE_N("Native model load");
            ProductReader reader{path};
            using Payload = ProductReader::TexturePayload;
            const auto discarded = use == ProductUse::Render ? Payload::Keep : Payload::Discard;
            const auto base_payload = use == ProductUse::Bounds ? Payload::ValidateAlphaAndDiscard : Payload::Keep;
            const auto mr_payload = use == ProductUse::Bounds ? Payload::Discard : Payload::Keep;
            const auto normal_payload = use == ProductUse::Render ? Payload::Keep : Payload::ValidateNormalsAndDiscard;
            RELAYCORE_PROFILE_ZONE_N("Native model decode");
            require(reader.integer() == kMagic, "invalid model product magic");
            const auto version = reader.integer();
            require(version >= 1 && version <= kVersion, "unsupported model product version (supported: 1..6)");
            const auto meshes = reader.integer(), materials = reader.integer(), parts = reader.integer();
            require(
                meshes > 0 && meshes <= 4096 && materials > 0 && materials <= 4096 && parts > 0 && parts <= 65536,
                "invalid model product counts"
            );
            ModelAssetData result;
            for (std::uint32_t i = 0; i < meshes; ++i)
            {
                MeshAsset mesh;
                if (version >= 2)
                {
                    const auto flags = reader.integer();
                    require(flags <= 1, "unsupported mesh flags");
                    mesh.has_tangents = flags == 1;
                }
                const auto vertices = reader.integer(), indices = reader.integer();
                require(
                    vertices > 0 && vertices <= 2000000 && indices > 0 && indices <= 6000000 && indices % 3 == 0,
                    "invalid mesh counts"
                );
                // Prove the complete payload exists before allocating from authored counts.
                reader.check_size(
                    static_cast<std::size_t>(vertices) * (version == 1 ? 48 : 64)
                    + static_cast<std::size_t>(indices) * 4
                );
                // V1 omits tangents. Only read whole records when the host layout matches the wire format.
                if (version >= 2 && kPackedVertices)
                {
                    reader.read_array(mesh.geometry.vertices, vertices);
                    reader.read_array(mesh.geometry.indices, indices);
                } else
                {
                    mesh.geometry.vertices.reserve(vertices);
                    for (std::uint32_t j = 0; j < vertices; ++j)
                    {
                        ColorVertex vertex;
                        vertex.position = reader.vector();
                        vertex.color = reader.vector();
                        vertex.normal = reader.vector();
                        vertex.material_kind = reader.number();
                        vertex.uv = {reader.number(), reader.number()};
                        if (version >= 2)
                            vertex.tangent = {reader.number(), reader.number(), reader.number(), reader.number()};
                        mesh.geometry.vertices.push_back(vertex);
                    }
                    mesh.geometry.indices.reserve(indices);
                    for (std::uint32_t j = 0; j < indices; ++j)
                        mesh.geometry.indices.push_back(reader.integer());
                }
                result.meshes.push_back(std::move(mesh));
            }
            for (std::uint32_t i = 0; i < materials; ++i)
            {
                const auto width = reader.integer(), height = reader.integer();
                require(width > 0 && width <= 4096 && height > 0 && height <= 4096, "invalid base-color dimensions");
                ModelMaterial material{reader.texture(width, height, base_payload)};
                if (version >= 2)
                {
                    const auto normal_width = reader.integer(), normal_height = reader.integer();
                    material.normal_scale = reader.number();
                    require(
                        normal_width <= 4096 && normal_height <= 4096 && ((normal_width == 0) == (normal_height == 0)),
                        "invalid normal-map dimensions"
                    );
                    if (normal_width)
                        material.normal = reader.texture(normal_width, normal_height, normal_payload);
                }
                if (version >= 3)
                {
                    const auto flags = reader.integer();
                    require(flags <= 1, "unsupported material flags");
                    const MetallicRoughness factors{reader.number(), reader.number()};
                    if (flags == 1)
                        material.metallic_roughness = factors;
                    else
                        require(factors.roughness == 1 && factors.metallic == 0, "invalid legacy material factors");
                }
                if (version >= 4)
                {
                    for (auto* map : {&material.metallic_roughness_map, &material.occlusion})
                    {
                        const auto map_width = reader.integer(), map_height = reader.integer();
                        require(
                            map_width <= 4096 && map_height <= 4096 && ((map_width == 0) == (map_height == 0)),
                            "invalid material-map dimensions"
                        );
                        if (map_width)
                            *map = reader.texture(
                                map_width, map_height, map == &material.occlusion ? discarded : mr_payload
                            );
                    }
                    material.occlusion_strength = reader.number();
                }
                if (version >= 5)
                {
                    const auto emissive_width = reader.integer(), emissive_height = reader.integer();
                    require(
                        emissive_width <= 4096 && emissive_height <= 4096
                            && ((emissive_width == 0) == (emissive_height == 0)),
                        "invalid emissive-map dimensions"
                    );
                    if (emissive_width)
                        material.emissive = reader.texture(emissive_width, emissive_height, discarded);
                    material.emissive_factor = reader.vector();
                }
                result.materials.push_back(std::move(material));
            }
            for (std::uint32_t i = 0; i < parts; ++i)
            {
                ModelPart part;
                part.mesh = reader.integer();
                part.material = reader.integer();
                for (int column = 0; column < 4; ++column)
                    for (int row = 0; row < 4; ++row)
                        part.transform[column][row] = reader.number();
                result.parts.push_back(part);
            }
            if (version >= 6)
                for (auto& mesh : result.meshes)
                {
                    auto& data = mesh.geometry.meshlets;
                    const auto clusters = reader.integer(), vertices = reader.integer(), triangles = reader.integer();
                    require(
                        clusters > 0 && clusters <= mesh.geometry.indices.size() / 3 && vertices > 0
                            && vertices <= mesh.geometry.indices.size()
                            && triangles == mesh.geometry.indices.size() / 3,
                        "invalid meshlet product counts"
                    );
                    reader.check_size(size_t(clusters) * 48 + size_t(vertices) * 4 + size_t(triangles) * 4);
                    if constexpr (kPackedMeshlets)
                    {
                        reader.read_array(data.clusters, clusters);
                        reader.read_array(data.vertices, vertices);
                        reader.read_array(data.triangles, triangles);
                    } else
                    {
                        data.clusters.resize(clusters);
                        for (auto& cluster : data.clusters)
                        {
                            for (uint32_t i = 0; i < 4; ++i)
                                cluster.range[i] = reader.integer();
                            for (uint32_t i = 0; i < 4; ++i)
                                cluster.mins[i] = reader.number();
                            for (uint32_t i = 0; i < 4; ++i)
                                cluster.maxs[i] = reader.number();
                        }
                        for (uint32_t i = 0; i < vertices; ++i)
                            data.vertices.push_back(reader.integer());
                        for (uint32_t i = 0; i < triangles; ++i)
                            data.triangles.push_back(reader.integer());
                    }
                    validate_meshlets(mesh.geometry, data);
                }
            require(reader.empty(), "unexpected bytes after model product");
            RELAYCORE_PROFILE_ZONE_N("Native model validation");
            validate_model_asset_impl(result, use);
            if (use == ProductUse::Lighting)
                for (auto& material : result.materials)
                {
                    material.normal.reset();
                    material.occlusion.reset();
                    material.emissive.reset();
                }
            return result;
        } catch (const std::exception& error)
        {
            throw std::runtime_error(path.string() + ": " + error.what());
        }
    }

    auto read_model_asset(const std::filesystem::path& path) -> ModelAssetData
    {
        return read_model_asset_impl(path, ProductUse::Render);
    }

    auto read_model_bounds(const std::filesystem::path& path) -> ModelBounds
    {
        const auto model = read_model_asset_impl(path, ProductUse::Bounds);
        ModelBounds bounds{
            glm::vec3{std::numeric_limits<float>::max()}, glm::vec3{std::numeric_limits<float>::lowest()}
        };
        for (const auto& part : model.parts)
            for (const auto& vertex : model.meshes[part.mesh].geometry.vertices)
            {
                const auto position = glm::vec3{part.transform * glm::vec4{vertex.position, 1}};
                bounds.mins = glm::min(bounds.mins, position);
                bounds.maxs = glm::max(bounds.maxs, position);
            }
        return bounds;
    }

    auto read_lighting_model_asset(const std::filesystem::path& path) -> ModelAssetData
    {
        return read_model_asset_impl(path, ProductUse::Lighting);
    }
} // namespace RelayCore::render
