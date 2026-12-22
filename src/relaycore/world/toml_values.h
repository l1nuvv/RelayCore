#pragma once

#include <glm/vec3.hpp>
#include <string_view>
#include <toml++/toml.hpp>

namespace RelayCore::detail
{
    [[nodiscard]] const toml::node&
    get_required_node(const toml::table& table, std::string_view key, std::string_view table_name);

    [[nodiscard]] glm::vec3 parse_vec3(const toml::node& node, std::string_view field_name);
} // namespace RelayCore::detail
