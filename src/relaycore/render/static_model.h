#pragma once

#include "relaycore/render/mesh.h"
#include "relaycore/render/model_asset.h"
#include "relaycore/render/texture2d.h"

#include <filesystem>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace RelayCore::render
{
    // Triangulated OBJ with explicit v/vt/vn; the scene selects its single diffuse material.
    [[nodiscard]] auto load_obj_mesh(const std::filesystem::path& path) -> CpuColorMeshData;

    struct StaticModel {
        StaticColorMesh mesh;
        Texture2D texture;
        glm::vec3 mins{};
        glm::vec3 maxs{};
    };

    // Scenes retain immutable CPU resources; the renderer owns their GPU uploads.
    class StaticModelCache {
    public:
        [[nodiscard]] auto
        load(const std::filesystem::path& mesh, const std::filesystem::path& texture, TextureEncoding encoding)
            -> std::shared_ptr<const StaticModel>;

        // A group shares a fresh decode only across misses in this call. Earlier cache hits do not seed it.
        [[nodiscard]] auto load_obj_group(
            std::span<const std::filesystem::path> meshes,
            const std::filesystem::path& texture,
            TextureEncoding encoding
        ) -> std::vector<std::shared_ptr<const StaticModel>>;
        [[nodiscard]] auto load(const std::filesystem::path& product, TextureEncoding encoding)
            -> std::shared_ptr<const ModelAsset>;

    private:
        struct Entry {
            std::filesystem::file_time_type mesh_time{}, texture_time{};
            std::uintmax_t mesh_size = 0, texture_size = 0;
            std::shared_ptr<const StaticModel> resource;
        };
        std::unordered_map<std::string, Entry> entries_;
        struct ObjTextureBatch {
            std::filesystem::path path;
            std::filesystem::file_time_type time{};
            std::uintmax_t size = 0;
            std::shared_ptr<const CpuRgbaTextureData> data;
        };
        [[nodiscard]] auto load_obj(
            const std::filesystem::path& mesh,
            const std::filesystem::path& texture,
            TextureEncoding encoding,
            ObjTextureBatch* batch
        ) -> std::shared_ptr<const StaticModel>;
        struct ProductEntry {
            std::filesystem::file_time_type time;
            std::uintmax_t size;
            std::shared_ptr<const ModelAsset> resource;
        };
        std::unordered_map<std::string, ProductEntry> products_;
    };
} // namespace RelayCore::render
