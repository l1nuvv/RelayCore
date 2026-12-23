#include "relaycore/render/light_tiles.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace RelayCore::render
{
    auto light_tile_masks(const glm::mat4& view_projection, const std::span<const glm::vec4> spheres) -> LightTileMasks
    {
        if (spheres.size() > 32)
            throw std::invalid_argument("Light tiles support at most 32 selected lights");
        LightTileMasks masks{};
        uint32_t full_screen_mask = 0;
        for (uint32_t light = 0; light < spheres.size(); ++light)
        {
            const auto sphere = spheres[light];
            glm::vec2 lower{1}, upper{0};
            bool full = false;
            // A projected enclosing box bounds the complete sphere, including every volume sample.
            for (uint32_t corner = 0; corner < 8; ++corner)
            {
                const glm::vec3 sign{corner & 1 ? 1 : -1, corner & 2 ? 1 : -1, corner & 4 ? 1 : -1};
                const auto clip =
                    view_projection * glm::vec4{glm::vec3(sphere) + sign * (std::max(sphere.w, .001F) + .001F), 1};
                if (!std::isfinite(clip.w) || clip.w <= .05F)
                {
                    full = true;
                    break;
                }
                const auto uv = glm::vec2{clip} / clip.w * glm::vec2{.5F, -.5F} + .5F;
                lower = glm::min(lower, uv);
                upper = glm::max(upper, uv);
            }
            if (full)
            {
                full_screen_mask |= uint32_t{1} << light;
                continue;
            }
            if (upper.x < 0 || upper.y < 0 || lower.x > 1 || lower.y > 1)
                continue;
            const auto first = glm::ivec2{
                glm::floor(glm::clamp(lower - .00001F, 0.0F, 1.0F) * glm::vec2{light_tile_columns, light_tile_rows})
            };
            const auto last = glm::ivec2{
                glm::floor(glm::clamp(upper + .00001F, 0.0F, 1.0F) * glm::vec2{light_tile_columns, light_tile_rows})
            };
            static_assert(light_tile_columns % 4 == 0);
            const int x_begin = std::min(first.x, int(light_tile_columns) - 1);
            const int x_end = std::min(last.x, int(light_tile_columns) - 1) + 1;
            const int y_begin = std::min(first.y, int(light_tile_rows) - 1);
            const int y_end = std::min(last.y, int(light_tile_rows) - 1) + 1;
            const auto bit = uint32_t{1} << light;
            for (int y = y_begin; y < y_end; ++y)
            {
                // A packed vector holds four adjacent tiles of this row. Only
                // the two partial ends need scalar updates.
                auto* row = masks.data() + uint32_t(y) * (light_tile_columns / 4);
                int x = x_begin;
                for (; x < x_end && x % 4 != 0; ++x)
                    row[x / 4][x % 4] |= bit;
                for (; x + 4 <= x_end; x += 4)
                    static_cast<void>(row[x / 4] |= bit);
                for (; x < x_end; ++x)
                    row[x / 4][x % 4] |= bit;
            }
        }
        // Near-plane lights cover every tile; apply their bits in a single pass.
        if (full_screen_mask != 0)
            for (auto& mask : masks)
                static_cast<void>(mask |= full_screen_mask);
        return masks;
    }
} // namespace RelayCore::render
