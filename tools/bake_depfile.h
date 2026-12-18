#pragma once

#include "relaygame/world_scene_renderer.h"

#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>

namespace RelayCore::tools
{
    inline auto depfile_path(const std::filesystem::path& path) -> std::string
    {
        std::string result;
        for (const auto c : std::filesystem::absolute(path).generic_string())
        {
            if (c == '$')
                result += '$';
            else if (c == ' ' || c == '\t' || c == '#' || c == ':' || c == '\\')
                result += '\\';
            result += c;
        }
        return result;
    }

    // Only compiled prop models are read by build_world_irradiance_scene.
    // Level and authoring inputs remain explicit dependencies in CMake.
    inline void write_bake_depfile(
        const std::filesystem::path& path,
        const std::filesystem::path& product,
        const RelayGame::PreparedWorldSceneData& scene
    )
    {
        std::set<std::filesystem::path> models;
        for (const auto& prop : scene.props)
            models.insert(prop.model);
        if (!path.parent_path().empty())
            std::filesystem::create_directories(path.parent_path());
        auto temporary = path;
        temporary += ".tmp";
        std::ofstream output{temporary, std::ios::binary | std::ios::trunc};
        output << depfile_path(product) << ':';
        for (const auto& model : models)
            output << ' ' << depfile_path(model);
        output << '\n';
        output.close();
        if (!output)
            throw std::runtime_error("failed to write bake dependencies");
        std::filesystem::rename(temporary, path);
    }
} // namespace RelayCore::tools
