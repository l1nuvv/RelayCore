#pragma once

#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace RelayCore::tools
{
    inline auto repair_generated_probe_cache(int argc, char* argv[]) noexcept -> bool
    {
        return argc == 6 && std::string_view{argv[5]} == "--repair-generated-cache";
    }

    template <typename Read>
    auto read_bake_cache(const std::filesystem::path& path, bool repair, Read read)
        -> std::optional<std::invoke_result_t<Read, const std::filesystem::path&>>
    {
        if (!std::filesystem::exists(path))
            return std::nullopt;
        try
        {
            return read(path);
        } catch (const std::runtime_error& error)
        {
            if (!repair || !std::filesystem::is_regular_file(std::filesystem::symlink_status(path))
                || !std::ifstream{path, std::ios::binary})
                throw;
            // Leave the old bytes in place until the new product is successfully published.
            std::cout << "rebuilding invalid generated probe cache: " << error.what() << '\n';
            return std::nullopt;
        }
    }
} // namespace RelayCore::tools
