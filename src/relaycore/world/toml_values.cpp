#include "relaycore/world/toml_values.h"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

namespace RelayCore::detail
{
    const toml::node& get_required_node(const toml::table& table, std::string_view key, std::string_view table_name)
    {
        const toml::node* node = table.get(key);
        if (node == nullptr)
        {
            throw std::runtime_error(
                "Missing required field '" + std::string(table_name) + "." + std::string(key) + "'"
            );
        }

        return *node;
    }

    glm::vec3 parse_vec3(const toml::node& node, std::string_view field_name)
    {
        const auto* array = node.as_array();
        if (array == nullptr || array->size() != 3)
        {
            throw std::runtime_error("Field '" + std::string(field_name) + "' must be an array of 3 numbers");
        }

        glm::vec3 result{};
        for (glm::length_t i = 0; i < 3; ++i)
        {
            const auto value = (*array)[i].value<double>();
            if (!value.has_value())
            {
                throw std::runtime_error("Field '" + std::string(field_name) + "' must contain only numbers");
            }
            if (!std::isfinite(*value) || std::abs(*value) > std::numeric_limits<float>::max())
            {
                throw std::runtime_error(
                    "Field '" + std::string(field_name) + "' must contain only finite values representable as float"
                );
            }

            result[i] = static_cast<float>(*value);
        }

        return result;
    }
} // namespace RelayCore::detail
