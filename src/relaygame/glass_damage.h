#pragma once

#include "relaycore/physics/world_query.h"
#include "relaycore/world/blockout_level.h"
#include "relaygame/player_feedback.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace RelayGame
{
    // Bounded, cosmetic fragments of a real removable world blocker, not additional gameplay bodies.
    inline constexpr unsigned glass_break_hits = 3;
    inline constexpr std::size_t glass_cell_count = 30;
    inline constexpr std::size_t glass_mark_limit = 96;
    inline constexpr float glass_debris_lifetime = 5.F;

    struct GlassCell {
        std::vector<glm::vec2> polygon;
        glm::vec2 center{};
        bool retained = false;
    };

    // Deterministic irregular cells share exactly the original rectangular outline.
    inline auto glass_cells() -> const std::array<GlassCell, glass_cell_count>&
    {
        static const auto cells = [] {
            std::array<glm::vec2, glass_cell_count> seeds{};
            const auto jitter = [](std::size_t i, float phase) {
                return .5F + .5F * std::sin(static_cast<float>(i) * 13.17F + phase);
            };
            for (std::size_t i = 0; i < seeds.size(); ++i)
                seeds[i] = {(-.5F + (i % 6 + .2F + .6F * jitter(i, 2.F)) / 6.F),
                            (-.5F + (i / 6 + .2F + .6F * jitter(i, 4.F)) / 5.F)};
            std::array<GlassCell, glass_cell_count> result{};
            for (std::size_t i = 0; i < seeds.size(); ++i)
            {
                auto& cell = result[i];
                cell.polygon = {{-.5F,-.5F},{.5F,-.5F},{.5F,.5F},{-.5F,.5F}};
                for (std::size_t j = 0; j < seeds.size(); ++j)
                {
                    if (i == j)
                        continue;
                    const auto n = seeds[j] - seeds[i];
                    const auto mid = (seeds[i] + seeds[j]) * .5F;
                    std::vector<glm::vec2> clipped;
                    for (std::size_t k = 0; k < cell.polygon.size(); ++k)
                    {
                        const auto a = cell.polygon[k], b = cell.polygon[(k + 1) % cell.polygon.size()];
                        const float da = glm::dot(a - mid, n), db = glm::dot(b - mid, n);
                        if (da <= 0)
                            clipped.push_back(a);
                        if ((da < 0 && db > 0) || (da > 0 && db < 0))
                            clipped.push_back(a + (b - a) * (da / (da - db)));
                    }
                    cell.polygon = std::move(clipped);
                }
                for (const auto v : cell.polygon)
                    cell.center += v;
                cell.center /= static_cast<float>(cell.polygon.size());
                cell.retained = (i == 0 || i == 5 || i == 18 || i == 29);
            }
            return result;
        }();
        return cells;
    }

    struct GlassShard {
        glm::vec3 position{}, velocity{}, rotation{}, angular_velocity{};
        bool settled = false;
    };

    struct GlassPane {
        std::string id;
        RelayCore::physics::Aabb bounds{};
        int thin_axis = 0;
        unsigned hits = 0;
        float age = 0;
        std::array<GlassShard, glass_cell_count> shards{};
        [[nodiscard]] auto broken() const -> bool { return hits >= glass_break_hits; }
        [[nodiscard]] auto center() const -> glm::vec3 { return (bounds.mins + bounds.maxs) * .5F; }
        [[nodiscard]] auto width() const -> float {
            const int axis = thin_axis == 0 ? 2 : 0;
            return bounds.maxs[axis] - bounds.mins[axis];
        }
        [[nodiscard]] auto height() const -> float { return bounds.maxs.y - bounds.mins.y; }
        [[nodiscard]] auto across() const -> glm::vec3 {
            return thin_axis == 0 ? glm::vec3{0,0,1} : glm::vec3{1,0,0};
        }
        [[nodiscard]] auto normal() const -> glm::vec3 { return glm::cross(across(), glm::vec3{0,1,0}); }
    };

    inline void fracture_glass(GlassPane& pane, glm::vec3 hit)
    {
        pane.hits = glass_break_hits;
        pane.age = 0;
        const auto& cells = glass_cells();
        for (std::size_t i = 0; i < cells.size(); ++i)
        {
            const auto& cell = cells[i];
            auto& shard = pane.shards[i];
            shard = {};
            shard.position = pane.center() + pane.across() * (cell.center.x * pane.width())
                + glm::vec3{0,cell.center.y * pane.height(),0};
            if (cell.retained)
            {
                shard.settled = true;
                continue;
            }
            const float side = i % 3 == 0 ? -1.F : 1.F;
            const auto n = pane.normal() * side;
            const auto radial = shard.position - hit;
            // Both sides of the pane receive pieces; no physical projectile simulation is introduced.
            shard.position += n * .035F;
            shard.velocity = radial * .85F + n * (.75F + .55F * std::abs(std::sin(i * 2.1F)))
                + glm::vec3{0,.45F + .25F * std::cos(i * 1.7F),0};
            shard.angular_velocity = {5.F * std::sin(i * 5.2F), 7.F * std::cos(i * 2.4F), 4.F * std::sin(i * 3.2F)};
        }
    }

    template<typename Raycast>
    void advance_glass(GlassPane& pane, float dt, Raycast&& raycast)
    {
        if (!pane.broken() || pane.age >= glass_debris_lifetime)
            return;
        pane.age = std::min(pane.age + dt, glass_debris_lifetime);
        for (std::size_t i = 0; i < pane.shards.size(); ++i)
        {
            auto& shard = pane.shards[i];
            if (shard.settled)
                continue;
            shard.velocity.y -= 9.81F * dt;
            const auto displacement = shard.velocity * dt;
            const float distance = glm::length(displacement);
            if (distance > 1e-6F)
            {
                const auto hit = raycast(shard.position, displacement / distance, distance + .018F);
                if (hit && glm::dot(hit->normal, hit->normal) > .5F)
                {
                    shard.position = hit->position + hit->normal * .022F;
                    const float speed = glm::dot(shard.velocity, hit->normal);
                    shard.velocity = (shard.velocity - hit->normal * speed) * .56F
                        - hit->normal * std::min(speed, 0.F) * .22F;
                    shard.angular_velocity *= .5F;
                    if (hit->normal.y > .7F && glm::length(shard.velocity) < .8F)
                    {
                        shard.settled = true;
                        // Flat fragments retain varying in-plane rotations.
                        shard.rotation = {1.5707963F, 0, shard.rotation.z};
                    }
                }
                else
                    shard.position += displacement;
            }
            if (!shard.settled)
                shard.rotation += shard.angular_velocity * dt;
        }
    }

    struct GlassPaneSave {
        std::string id;
        unsigned hits = 0;
        float age = 0;
        std::array<GlassShard, glass_cell_count> shards{};
    };
}
