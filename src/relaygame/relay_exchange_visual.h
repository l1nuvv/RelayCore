#pragma once

#include "relaycore/render/mesh.h"
#include "relaycore/world/surface_material_utils.h"
#include "relaygame/relay_exchange_feedback.h"

#include <array>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace RelayGame
{
    // Two opposite contact bands, not a continuous ring or a beam between floors.
    // Immutable geometry: the core is brighter than the edges and ends taper.
    [[nodiscard]] inline auto make_relay_exchange_mesh() -> RelayCore::render::CpuColorMeshData
    {
        RelayCore::render::CpuColorMeshData mesh;
        const float luminous = static_cast<float>(RelayCore::surface_material_count() + 2);
        constexpr glm::vec3 edge{.10F, .36F, .29F}, core{.44F, 1.25F, .88F};
        constexpr int segments = 10;
        for (int contact = 0; contact < 2; ++contact)
        {
            const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
            for (int segment = 0; segment <= segments; ++segment)
            {
                const float u = float(segment) / segments;
                const float angle = contact * glm::pi<float>() + (u - .5F) * 1.60F;
                const glm::vec3 radial{std::cos(angle), 0, std::sin(angle)};
                const float taper = .25F + .75F * std::sin(glm::pi<float>() * u);
                for (int row = 0; row < 3; ++row)
                {
                    const float y = (row - 1) * .5F * taper;
                    mesh.vertices.push_back({radial + glm::vec3{0, y, 0}, row == 1 ? core : edge, radial, luminous});
                }
                if (segment == 0)
                    continue;
                const auto a = first + (segment - 1) * 3;
                const auto b = a + 3;
                for (std::uint32_t row = 0; row < 2; ++row)
                    mesh.indices.insert(mesh.indices.end(), {a + row, b + row, a + row + 1,
                                                             a + row + 1, b + row, b + row + 1});
            }
        }
        return mesh;
    }

    [[nodiscard]] inline auto relay_exchange_models(const RelayExchangeFeedback& event) -> std::array<glm::mat4, 2>
    {
        const float u = std::clamp(event.age / RelayExchangeFeedback::duration, 0.F, 1.F);
        const float ease = u * (2.F - u);
        // The departure opens and rises; the arrival closes downward.
        // Only local contact geometry, no full-screen overlay or added light.
        // Stronger remote trace, thinner near the new player camera.
        const float departure_band = .002F + .145F * std::pow(1.F - u, 1.15F);
        const float arrival_band = .002F + .080F * std::pow(1.F - u, 1.7F);
        const auto model = [&](glm::vec3 feet, float height, float radius, float angle, float band) {
            return glm::scale(glm::rotate(glm::translate(glm::mat4{1}, feet + glm::vec3{0, height, 0}),
                                          angle, glm::vec3{0, 1, 0}),
                              glm::vec3{radius, band, radius});
        };
        return {model(event.departure, .09F + .94F * ease, .47F + .41F * ease, .36F + .65F * ease, departure_band),
                model(event.arrival, 1.20F - 1.12F * ease, .94F - .48F * ease, .36F - .65F * ease, arrival_band)};
    }
} // namespace RelayGame
