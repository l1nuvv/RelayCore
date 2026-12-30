#include "relaycore/render/authored_color.h"
#include "relaycore/world/surface_material_utils.h"
#include "relaygame/world_scene_renderer.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <optional>
#include <random>

namespace RelayGame
{
    namespace
    {
        using RelayCore::render::CpuColorMeshData;
        struct Ring {
            float height;
            glm::vec2 radius;
            float offset_z = 0.0F;
        };

        void triangle(CpuColorMeshData& mesh, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 color, float material)
        {
            const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
            const auto normal = glm::normalize(glm::cross(b - a, c - a));
            for (const auto position : {a, b, c})
            {
                mesh.vertices.push_back({position, color, normal, material});
            }
            mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2});
        }

        void loft(
            CpuColorMeshData& mesh,
            std::initializer_list<Ring> rings,
            glm::vec3 color,
            float material = static_cast<float>(RelayCore::SurfaceMaterial::Matte),
            bool open_coat = false,
            int sides = 12
        )
        {
            const auto point = [open_coat, sides](const Ring& ring, float side) {
                const float gap =
                    open_coat ? glm::mix(0.86F, 0.04F, glm::clamp((ring.height - 0.64F) / 0.62F, 0.0F, 1.0F)) : 0.0F;
                const float angle = gap + (glm::two_pi<float>() - gap * 2.0F) * side / sides;
                return glm::vec3{
                    std::sin(angle) * ring.radius.x,
                    ring.height,
                    std::cos(angle) * ring.radius.y + ring.offset_z
                };
            };
            const auto inner = [](Ring ring) {
                ring.radius -= glm::vec2{.003F};
                return ring;
            };
            const auto strip = [&](const Ring& lower, const Ring& upper, int side, bool inside) {
                const auto a = point(lower, float(side)), b = point(lower, float(side + 1));
                const auto c = point(upper, float(side + 1)), d = point(upper, float(side));
                const auto first = mesh.vertices.size();
                const auto tint = inside ? color * .94F : color;
                if (inside)
                {
                    triangle(mesh, c, b, a, tint, material);
                    triangle(mesh, d, c, a, tint, material);
                } else
                {
                    triangle(mesh, a, b, c, tint, material);
                    triangle(mesh, a, c, d, tint, material);
                }
                if (sides > 12)
                    for (auto index = first; index < mesh.vertices.size(); ++index)
                    {
                        auto& vertex = mesh.vertices[index];
                        const bool at_top = vertex.position.y == upper.height;
                        const bool at_right = vertex.position == (at_top ? c : b);
                        const auto& ring = at_top ? upper : lower;
                        const float s = float(side + (at_right ? 1 : 0));
                        const auto tangent = point(ring, s + .01F) - point(ring, s - .01F);
                        const auto vertical = point(upper, s) - point(lower, s);
                        vertex.normal = glm::normalize(glm::cross(tangent, vertical)) * (inside ? -1.F : 1.F);
                    }
            };
            for (auto lower = rings.begin(); lower + 1 != rings.end(); ++lower)
            {
                for (int side = 0; side < sides; ++side)
                {
                    strip(*lower, *(lower + 1), side, false);
                    if (open_coat)
                        strip(inner(*lower), inner(*(lower + 1)), side, true);
                }
                if (open_coat)
                    for (const int side : {0, sides})
                    {
                        const auto a = point(*lower, float(side)), b = point(*(lower + 1), float(side));
                        const auto c = point(inner(*(lower + 1)), float(side)), d = point(inner(*lower), float(side));
                        if (side == 0)
                        {
                            triangle(mesh, a, b, c, color * .9F, material);
                            triangle(mesh, a, c, d, color * .9F, material);
                        } else
                        {
                            triangle(mesh, c, b, a, color * .9F, material);
                            triangle(mesh, d, c, a, color * .9F, material);
                        }
                    }
            }
            if (open_coat)
            {
                for (const auto* ring : {rings.begin(), rings.end() - 1})
                    for (int side = 0; side < sides; ++side)
                    {
                        const auto a = point(*ring, float(side)), b = point(*ring, float(side + 1));
                        const auto c = point(inner(*ring), float(side + 1)), d = point(inner(*ring), float(side));
                        if (ring == rings.begin())
                        {
                            triangle(mesh, c, b, a, color * .9F, material);
                            triangle(mesh, d, c, a, color * .9F, material);
                        } else
                        {
                            triangle(mesh, a, b, c, color * .9F, material);
                            triangle(mesh, a, c, d, color * .9F, material);
                        }
                    }
            } else
            {
                const auto& bottom = *rings.begin();
                const auto& top = *(rings.end() - 1);
                // A closed profile already wraps around the bore of the guard ring.
                if (bottom.height == top.height && bottom.radius == top.radius && bottom.offset_z == top.offset_z)
                    return;
                for (int side = 0; side < sides; ++side)
                {
                    triangle(
                        mesh,
                        {0.0F, bottom.height, bottom.offset_z},
                        point(bottom, side + 1),
                        point(bottom, side),
                        color,
                        material
                    );
                    triangle(
                        mesh,
                        {0.0F, top.height, top.offset_z},
                        point(top, side),
                        point(top, side + 1),
                        color,
                        material
                    );
                }
            }
        }

        void
        box(CpuColorMeshData& mesh,
            glm::vec3 center,
            glm::vec3 size,
            glm::vec3 color,
            RelayCore::SurfaceMaterial material = RelayCore::SurfaceMaterial::Metal)
        {
            auto part = RelayCore::render::make_color_box_mesh_data();
            const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
            for (auto vertex : part.vertices)
            {
                vertex.position = center + vertex.position * size;
                vertex.color = color;
                vertex.material_kind = static_cast<float>(material);
                mesh.vertices.push_back(vertex);
            }
            for (const auto index : part.indices)
            {
                mesh.indices.push_back(first + index);
            }
        }

        // Parts use the mounting plate width as their unit. The operator faces local +Z.
        using Finish = RelayCore::SurfaceMaterial;
        constexpr glm::vec3 exposed{.62F, .57F, .46F};
        void quad(
            CpuColorMeshData& mesh,
            glm::vec3 a,
            glm::vec3 b,
            glm::vec3 c,
            glm::vec3 d,
            glm::vec3 tint,
            Finish finish = Finish::Metal
        )
        {
            triangle(mesh, a, b, c, tint, static_cast<float>(finish));
            triangle(mesh, a, c, d, tint, static_cast<float>(finish));
        }

        // A rolled rim catches light around the enamel cover. Chips follow the lip, not the centre.
        void casting(
            CpuColorMeshData& mesh,
            glm::vec3 center,
            glm::vec3 size,
            float r,
            glm::vec3 paint,
            Finish finish = Finish::Metal
        )
        {
            const auto half = size * .5F;
            const float bevel = std::min({.022F, r * .55F, half.z * .7F});
            const auto edge = [&](int i, float z, float inset) {
                i %= 20;
                const int q = i / 5;
                const float a = glm::half_pi<float>() * (q + (i % 5) * .25F);
                return center
                       + glm::vec3{
                           (q == 0 || q == 3 ? 1.F : -1.F) * (half.x - r) + (r - inset) * std::cos(a),
                           (q < 2 ? 1.F : -1.F) * (half.y - r) + (r - inset) * std::sin(a),
                           z
                       };
            };
            for (int i = 0; i < 20; ++i)
            {
                const auto a = edge(i, -half.z, 0), b = edge(i + 1, -half.z, 0);
                const auto c = edge(i, half.z - bevel, 0), d = edge(i + 1, half.z - bevel, 0);
                const auto e = edge(i, half.z, bevel), f = edge(i + 1, half.z, bevel);
                quad(mesh, a, b, d, c, paint * .78F, finish);
                quad(mesh, c, d, f, e, paint * 1.16F, finish);
                triangle(mesh, center + glm::vec3{0, 0, half.z}, e, f, paint, static_cast<float>(finish));
                triangle(mesh, center - glm::vec3{0, 0, half.z}, b, a, paint * .72F, static_cast<float>(finish));
                if (finish != Finish::Metal)
                    continue;
                const auto outward = .0015F * glm::normalize(glm::cross(d - c, e - c));
                const int count = static_cast<int>(glm::length(d - c) * 12.F);
                for (int n = 0; n < count; ++n)
                {
                    const float wear = std::abs(std::sin(17.13F * n + 4.95F * i + size.y * 43.2F));
                    if (wear < .56F)
                        continue;
                    const float t = (n + .57F * wear) / count;
                    const auto p = glm::mix(c, d, t) + outward;
                    const auto width = (d - c) * ((wear - .5F) * .52F / count);
                    triangle(
                        mesh,
                        p,
                        p + width,
                        glm::mix(p, glm::mix(e, f, t) + outward, wear * .72F),
                        exposed,
                        static_cast<float>(finish)
                    );
                }
            }
        }

        // Chamfered turned stock, including hex nuts and cross shafts.
        void stock(
            CpuColorMeshData& mesh,
            glm::vec3 base,
            float radius,
            float length,
            glm::vec3 tint,
            glm::vec3 axis = {0, 0, 1},
            int sides = 16,
            Finish finish = Finish::Metal
        )
        {
            const auto u = axis.z == 1.F ? glm::vec3{1, 0, 0} : glm::vec3{0, 0, 1};
            const auto v = glm::cross(axis, u);
            const auto ray = [&](int i) {
                const float a = glm::two_pi<float>() * i / sides;
                return u * std::cos(a) + v * std::sin(a);
            };
            const auto end = base + axis * length;
            const auto shoulder = end - axis * std::min(length * .34F, radius * .16F);
            for (int j = 0; j < sides; ++j)
            {
                const auto a = radius * ray(j), b = radius * ray(j + 1);
                quad(mesh, base + a, base + b, shoulder + b, shoulder + a, tint, finish);
                quad(mesh, shoulder + a, shoulder + b, end + b * .87F, end + a * .87F, tint * 1.18F, finish);
                triangle(mesh, end, end + a * .87F, end + b * .87F, tint, static_cast<float>(finish));
                triangle(mesh, base, base + b, base + a, tint * .8F, static_cast<float>(finish));
            }
        }

        void disk(CpuColorMeshData& mesh, glm::vec3 center, float radius, float depth, glm::vec3 color)
        {
            CpuColorMeshData part;
            loft(
                part,
                {{0.0F, {radius, radius}}, {depth * 0.7F, {radius, radius}}, {depth, {radius * 0.88F, radius * 0.88F}}},
                color,
                1.0F
            );
            const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
            for (auto vertex : part.vertices)
            {
                vertex.position = center + glm::vec3{vertex.position.x, -vertex.position.z * 0.74F, vertex.position.y};
                vertex.normal = glm::normalize(glm::vec3{vertex.normal.x, -vertex.normal.z / 0.74F, vertex.normal.y});
                mesh.vertices.push_back(vertex);
            }
            for (const auto index : part.indices)
            {
                mesh.indices.push_back(first + index);
            }
        }
    } // namespace

    void WorldSceneRenderer::initialize_discharge(const RelayCore::render::ColorPipelineMode pipeline)
    {
        using RelayCore::SurfaceMaterial;
        constexpr auto metal = static_cast<float>(SurfaceMaterial::Metal);
        const auto luminous = static_cast<float>(RelayCore::surface_material_count() + 2);
        const glm::vec3 iron{.19F, .23F, .25F}, brass{.72F, .44F, .2F}, enamel{.72F, .76F, .69F},
            paint{.12F, .27F, .3F};
        CpuColorMeshData head;
        // The mounting flange, porcelain sheds and copper terminal share a vertical axis.
        const auto turned = [&](glm::vec3 origin,
                                float r,
                                float h,
                                glm::vec3 color,
                                float material = static_cast<float>(SurfaceMaterial::Metal)) {
            auto first = head.vertices.size();
            loft(
                head,
                {{0, {r * .85F, r * .85F}}, {h * .16F, {r, r}}, {h * .86F, {r, r}}, {h, {r * .85F, r * .85F}}},
                color,
                material,
                false,
                24
            );
            for (; first < head.vertices.size(); ++first)
                head.vertices[first].position += origin;
        };
        // Twin bus bars run from the HV wall to the contactor above the terminal.
        box(head, {0, 1.91F, 0}, {.63F, .69F, .57F}, paint);
        for (float z : {-.16F, .16F})
        {
            box(head, {2.81F, 2.12F, z}, {5.08F, .072F, .083F}, brass);
            for (float x : {1.F, 2.5F, 4.F, 5.16F})
            {
                turned({x, 2.15F, z}, .056F, .43F, iron);
                for (int i = 0; i < 3; ++i)
                    turned({x, 2.2F + .096F * i, z}, .102F, .055F, enamel, static_cast<float>(SurfaceMaterial::Tile));
                box(head, {x, 2.59F, z}, {.24F, .18F, .32F}, iron);
            }
        }
        for (float x : {-.52F, .52F})
        {
            box(head, {x, 2.57F, 0}, {.16F, .22F, 2.2F}, iron);
            for (float z : {-.42F, .42F})
            {
                glm::vec3 post{x, 0, z};
                turned(post + glm::vec3{0, 1.52F, 0}, .056F, .98F, brass);
                for (int i = 0; i < 6; ++i)
                    turned(
                        post + glm::vec3{0, 1.67F + .117F * i, 0},
                        .135F,
                        .076F,
                        enamel,
                        static_cast<float>(SurfaceMaterial::Tile)
                    );
                for (float y : {1.56F, 2.36F})
                    turned(post + glm::vec3{0, y, 0}, .14F, .11F, iron);
            }
        }
        turned({0, 1.44F, 0}, .84F, .15F, iron);
        turned({0, 1.08F, 0}, .72F, .38F, paint);
        turned({0, 1.31F, 0}, .735F, .052F, brass);
        turned({0, 1, 0}, .78F, .12F, iron);
        for (int i = 0; i < 24; ++i)
        {
            const auto a = glm::two_pi<float>() * i / 24;
            const glm::vec3 axis{std::cos(a), 0, std::sin(a)};
            turned(axis * .678F + glm::vec3{0, .96F, 0}, .035F, .068F, brass);
            if (i % 3 == 0)
                turned(axis * .47F + glm::vec3{0, .92F, 0}, .058F, .088F, {1.6F, .55F, .08F}, luminous);
        }
        // Graded guard ring and lower electrode supports.
        for (int i = 0; i < 3; ++i)
        {
            const float angle = glm::two_pi<float>() * i / 3;
            const glm::vec3 axis{std::cos(angle), 0, std::sin(angle)};
            turned(axis * .59F + glm::vec3{0, .52F, 0}, .034F, .49F, brass);
            turned(axis * .59F + glm::vec3{0, .78F, 0}, .071F, .22F, iron);
        }
        loft(
            head,
            {{.48F, {.59F, .59F}},
             {.506F, {.635F, .635F}},
             {.56F, {.635F, .635F}},
             {.586F, {.59F, .59F}},
             {.56F, {.55F, .55F}},
             {.506F, {.55F, .55F}},
             {.48F, {.59F, .59F}}},
            brass,
            metal,
            false,
            36
        );
        turned({0, .18F, 0}, .145F, .84F, iron);
        for (int i = 0; i < 7; ++i)
            turned(
                {0, .28F + .099F * i, 0},
                .245F + .016F * i,
                .056F,
                enamel,
                static_cast<float>(SurfaceMaterial::Tile)
            );
        loft(
            head,
            {{0, {.034F, .034F}}, {.13F, {.105F, .105F}}, {.16F, {.19F, .19F}}, {.26F, {.19F, .19F}}},
            brass,
            metal,
            false,
            24
        );
        for (auto& v : head.vertices)
        {
            if (v.material_kind != luminous)
            {
                v.color = RelayCore::render::visual_rgb_for_pipeline(v.color, pipeline);
            }
        }
        emitter_.initialize(std::move(head));

        // Soft-edged, camera-facing ribbons use the existing radial opacity falloff.
        const auto ribbon = [&](auto& mesh, glm::vec3 color) {
            CpuColorMeshData data;
            const auto soft = luminous - 1;
            const glm::vec3 a{-.5F, -.5F, 0}, b{.5F, -.5F, 0}, c{.5F, .5F, 0}, e{-.5F, .5F, 0};
            triangle(data, a, b, c, color, soft);
            triangle(data, a, c, e, color, soft);
            mesh.initialize(std::move(data));
        };
        ribbon(sweep_, {2.F, 1.15F, .24F});
        ribbon(focus_, {2.6F, .27F, .08F});
        ribbon(halo_, {.38F, .87F, 2.35F});

        // Projector reticle. Only the outer edge denotes the damage boundary.
        const auto radial = [](float angle) {
            return glm::vec3{std::cos(angle), 0, std::sin(angle)};
        };
        CpuColorMeshData scan, lock, burn;
        const auto sector = [&](CpuColorMeshData& mesh,
                                float angle,
                                float span,
                                float outside,
                                float width,
                                glm::vec3 color,
                                float shader) {
            const auto a = radial(angle), b = radial(angle + span);
            triangle(mesh, a * outside, a * (outside - width), b * outside, color, shader);
            triangle(mesh, b * outside, a * (outside - width), b * (outside - width), color, shader);
        };
        constexpr float pitch = glm::two_pi<float>() / 144;
        for (int i = 0; i < 144; ++i)
        {
            const auto angle = i * pitch;
            if (i % 12 < 7)
                sector(scan, angle, pitch, Discharge::radius, .029F, {2.1F, 1.08F, .28F}, luminous);
            sector(lock, angle, pitch, Discharge::radius, .035F, {2.2F, .19F, .035F}, luminous);
            if (i % 3 == 0)
                sector(
                    lock,
                    angle,
                    pitch * .48F,
                    Discharge::radius - .058F,
                    i % 12 == 0 ? .17F : .054F,
                    {1.8F, .48F, .14F},
                    luminous
                );
            const auto ash = [&](float a) {
                return radial(a) * (.19F + .026F * std::sin(9 * a) + .017F * std::sin(15 * a));
            };
            triangle(burn, {}, ash(angle + pitch), ash(angle), {.11F, .09F, .075F}, metal);
            burn.vertices.back().color = {.29F, .26F, .21F};
            burn.vertices[burn.vertices.size() - 2].color = burn.vertices.back().color;
            if (i % 4 == 0)
                sector(burn, angle, pitch, .27F + .09F * std::sin(41 * angle), .024F, {.17F, .16F, .15F}, metal);
        }
        tracking_.initialize(std::move(scan));
        locked_.initialize(std::move(lock));
        scorch_.initialize(std::move(burn));

        // Each immutable channel runs from y=0 to y=1. Distort in metres across its axis.
        std::minstd_rand rng{29};
        const auto noise = [&]() {
            return float(rng()) / float(rng.max()) * 2 - 1;
        };
        for (auto& mesh : arcs_)
        {
            CpuColorMeshData arc;
            const auto filament = [&](glm::vec3 a, glm::vec3 b, float width, glm::vec3 color) {
                for (int axis : {0, 2})
                {
                    glm::vec3 w{};
                    w[axis] = width;
                    triangle(arc, a - w, a + w, b + w, color, luminous);
                    triangle(arc, a - w, b + w, b - w, color, luminous);
                    triangle(arc, a - w, b + w, a + w, color, luminous);
                    triangle(arc, a - w, b - w, b + w, color, luminous);
                }
            };
            std::array<glm::vec3, 65> points{};
            points.back().y = 1;
            for (int stride = 32; stride; stride /= 2)
                for (int i = stride; i < 64; i += stride * 2)
                    points[i] = (points[i - stride] + points[i + stride]) * .5F
                                + glm::vec3{noise(), 0, noise()} * (.021F * std::pow(float(stride), .76F));
            for (int i = 1; i <= 64; ++i)
            {
                auto a = points[i - 1], b = points[i];
                filament(a, b, .017F + .006F * noise(), {2.65F, 3.05F, 4.5F});
                if (i % 6 != 2)
                    continue;
                auto direction = radial(3.14F * noise()) * .084F;
                for (int j = 0; j < 11 && a.y > .018F; ++j)
                {
                    const auto end = a + direction + glm::vec3{noise() * .08F, -.014F, noise() * .08F};
                    filament(a, end, .009F - .00068F * j, {.56F, 1.06F, 2.6F});
                    if (j == 3)
                        filament(
                            end,
                            end + glm::vec3{noise() * .22F, -.024F, noise() * .22F},
                            .003F,
                            {.48F, .77F, 1.8F}
                        );
                    a = end;
                }
            }
            mesh.initialize(std::move(arc));
        }
    }

    void WorldSceneRenderer::EquipmentFinish::submit(
        RelayCore::render::RenderQueue& queue,
        const RelayCore::render::StaticColorMesh& mesh,
        const glm::mat4& model
    ) const
    {
        queue.push(
            mesh,
            model,
            RelayCore::render::RenderPass::Opaque,
            &albedo,
            true,
            nullptr,
            1,
            RelayCore::render::MetallicRoughness{},
            &surface
        );
    }

    // Bake only the fitted parts, once per shared mesh. A moving part keeps its own wear in local space.
    void WorldSceneRenderer::EquipmentFinish::bake(
        CpuColorMeshData& mesh,
        PanelPresentation style,
        EquipmentPart part,
        RelayCore::render::ColorPipelineMode pipeline
    )
    {
        using P = PanelPresentation;
        const bool housing = part == EquipmentPart::Housing;
        const bool gauge = part == EquipmentPart::Gauge;
        const bool wheel = part == EquipmentPart::Wheel;
        const bool grip = part == EquipmentPart::Handle;
        const bool linear = pipeline == RelayCore::render::ColorPipelineMode::hardware_srgb;
        const auto project = [&](const auto& vertex) {
            const auto p = vertex.position;
            // Unfold the bridge shaft along the length of the lever, retaining the front of its grip.
            if (grip && style == P::Bridge)
                return glm::vec2{p.x, p.y + p.z * .62F};
            const auto n = glm::abs(vertex.normal);
            if (n.x > n.z && n.x > n.y)
                return glm::vec2{p.x + .31F * p.z, p.y};
            if (n.y > n.z)
                return glm::vec2{p.x, p.y + .31F * p.z};
            return glm::vec2{p.x, p.y};
        };
        auto lo = project(mesh.vertices.front()), hi = lo;
        for (const auto& v : mesh.vertices)
        {
            lo = glm::min(lo, project(v));
            hi = glm::max(hi, project(v));
        }
        lo -= .012F;
        hi += .012F;
        // Reserve a little headroom for bright burnishing and fine scratch highlights.
        for (auto& v : mesh.vertices)
        {
            v.uv = (project(v) - lo) / (hi - lo);
            v.color *= linear ? 1.38F : 1.17F;
            // Controls still carry authored sRGB here. The uploader decodes them after baking.
            if (linear && (housing || grip))
                v.color = glm::min(v.color, glm::vec3{1.F});
        }
        constexpr int side = 256;
        RelayCore::render::CpuRgbaTextureData base{side, side}, mr{side, side};
        base.pixels.resize(side * side * 4, 255);
        mr.pixels.resize(side * side * 4, 255);
        std::minstd_rand rng(7919U + static_cast<unsigned>(style) * 131U + static_cast<unsigned>(part) * 43U);
        const auto random = [&]() {
            return float(rng()) / float(rng.max());
        };
        std::array<float, 64 * 64> grain{};
        for (auto& sample : grain)
            sample = random();
        const auto noise = [&](int x, int y, int step) {
            const int col = x / step, row = y / step;
            const auto at = [&](int u, int v) {
                return grain[(u % 64) + 64 * (v % 64)];
            };
            const float t = float(x % step) / step;
            return std::lerp(
                std::lerp(at(col, row), at(col + 1, row), t),
                std::lerp(at(col, row + 1), at(col + 1, row + 1), t),
                float(y % step) / step
            );
        };
        const auto byte = [](float f) {
            return static_cast<std::uint8_t>(std::clamp(f, 0.F, 1.F) * 255.F + .5F);
        };
        const float w = style == P::Rotary ? 1.68F : style == P::Rocker ? .46F : style == P::Starter ? .78F : 1.F;
        const float h = style == P::Rotary ? .88F : 1.22F;
        for (int y = 0; y < side; ++y)
        {
            const float brush = (random() - .5F) * (style == P::Rocker && !grip ? .135F : .022F);
            for (int x = 0; x < side; ++x)
            {
                const auto offset = 4 * (x + y * side);
                const float u = lo.x + (hi.x - lo.x) * (x + .5F) / side;
                const float v = lo.y + (hi.y - lo.y) * (y + .5F) / side;
                const float radius = std::sqrt(u * u + v * v);
                const float fine = random(), pits = noise(x, y, 4), cloud = noise(x, y, 24);
                const float fleck = .42F * fine + .34F * pits + .24F * cloud;
                float grime = 0, polish = 0, edge = 0, metal = .08F, rough = .59F;
                if (gauge)
                {
                    // Yellowed paper under the bezel, polished nickel on its exposed rim.
                    grime = std::clamp((radius - .31F) * 2.6F, 0.F, .26F);
                    if (radius > .412F)
                    {
                        metal = .64F;
                        rough = .32F;
                        polish = .6F;
                    }
                } else if (wheel)
                {
                    edge = std::abs(radius - .36F) > .026F && radius > .31F ? 1.F : 0.F;
                    polish = radius > .33F ? .74F : 0.F;
                    grime = radius < .135F ? .26F : .08F;
                } else if (housing)
                {
                    const float dx = std::abs(u) - w * .5F, dy = std::abs(v) - h * .5F;
                    const float gap = std::abs(std::max(dx, dy));
                    edge = std::max(0.F, 1.F - gap * 18.F);
                    const float inset = style == P::Rotary ? .128F : .072F;
                    const float bx = dx + inset, by = dy + inset;
                    const float bolt = std::sqrt(bx * bx + by * by);
                    grime = .30F * std::max(0.F, 1.F - std::abs(bolt - .051F) * 21.F);
                    if (std::abs(bx) < .043F && v > 0 && by < 0)
                        grime += .22F * cloud * (1.F - std::abs(bx) * 23.F);
                    if (style == P::Bridge)
                    {
                        const float track = std::abs(std::abs(u) - .26F);
                        if (track < .047F)
                        {
                            metal = .54F;
                            polish = .76F;
                        } else if (track < .094F)
                            grime += .26F;
                    } else if (style == P::Valve)
                    {
                        grime = .11F + .25F * cloud;
                        edge = std::abs(std::abs(u) - .58F) < .065F ? 1.F : 0.F;
                    } else if (style == P::Breaker && std::abs(v + .12F) < .34F)
                        grime += .18F * cloud;
                    else if (style == P::Rocker)
                    {
                        metal = .51F;
                        rough = .41F;
                    }
                } else
                {
                    // Finger contact smooths the paddle; the pivot collects oil.
                    polish = std::max(0.F, 1.F - std::abs(u) * 3.F);
                    if (style == P::Bridge)
                    {
                        edge = v > .53F || std::abs(u) > .34F ? 1.F : 0.F;
                        polish = v > .42F ? .95F : .12F;
                        grime = v < .14F ? .29F : .04F;
                    } else if (style == P::Breaker)
                    {
                        metal = v < .38F ? .56F : .06F;
                        grime = .26F * cloud;
                    }
                }
                const bool chip =
                    (!gauge && (fleck + .18F * edge > .965F || (edge > .42F && pits > .82F && fine > .35F)));
                const float variation = gauge ? .16F : grip && style == P::Rocker ? .125F : .44F;
                float tone = .82F + brush + variation * (fleck - .5F) + .075F * polish - grime;
                float rust = std::max(0.F, cloud - .59F) * (grime + edge * .35F);
                if (chip)
                {
                    tone = fine > .58F ? 1.F : .38F;
                    metal = .68F;
                    rough = .36F;
                    rust += .20F;
                }
                const auto channel = [&](float value) {
                    return byte(linear ? value * value : value);
                };
                base.pixels[offset] = channel(tone + rust * .26F);
                base.pixels[offset + 1] = channel(tone - rust * .32F);
                base.pixels[offset + 2] = channel(tone - rust * .67F);
                mr.pixels[offset + 1] = byte(rough + .22F * (pits - .5F) - .21F * polish + .29F * grime);
                mr.pixels[offset + 2] = byte(metal);
            }
        }
        // Shallow tool marks: a dark cut beside a narrow exposed lip.
        for (int mark = 0; mark < (gauge ? 8 : grip ? 32 : 74); ++mark)
        {
            const int start = 2 + int(random() * 227), row = 18 + int(random() * 214);
            const float slope = (random() - .5F) * 1.25F;
            const int length = 3 + int(random() * 21);
            for (int step = 0; step < length; ++step)
            {
                if (random() < .22F)
                    continue;
                const auto index = 4 * (start + step + side * (row + int(slope * step)));
                for (int c = 0; c < 3; ++c)
                {
                    auto& pixel = base.pixels[index + c];
                    pixel = static_cast<std::uint8_t>(pixel * (gauge ? .94F : .73F));
                    auto& lip = base.pixels[index + c + 4 * side];
                    lip = static_cast<std::uint8_t>(std::min(255, int(lip) + (gauge ? 5 : 26)));
                }
                mr.pixels[index + 1] = 78;
            }
        }
        albedo.initialize_rgba(std::move(base), RelayCore::render::TextureEncoding::linear);
        surface.initialize_rgba(std::move(mr), RelayCore::render::TextureEncoding::linear);
    }

    void WorldSceneRenderer::initialize_prop_meshes(const RelayCore::render::ColorPipelineMode pipeline)
    {
        const auto upload = [this, pipeline](RelayCore::render::StaticColorMesh& mesh, CpuColorMeshData data) {
            if (pipeline == RelayCore::render::ColorPipelineMode::hardware_srgb)
            {
                // Procedural patches emit runs of the same authored color.
                std::optional<glm::vec3> previous;
                glm::vec3 linear{};
                for (auto& vertex : data.vertices)
                {
                    if (previous != vertex.color)
                    {
                        previous = vertex.color;
                        linear = RelayCore::render::srgb_visual_rgb_to_linear(vertex.color);
                    }
                    vertex.color = linear;
                }
            }
            mesh.initialize(std::move(data));
        };
        const auto actuator =
            [&](RelayCore::render::StaticColorMesh& mesh, glm::vec3 color, int lamp, bool pressed = false) {
                CpuColorMeshData data;
                disk(data, {0, -0.11F, pressed ? 0.069F : 0.086F}, 0.22F, 0.033F, color);
                for (auto& vertex : data.vertices)
                    vertex.material_kind = static_cast<float>(RelayCore::SurfaceMaterial::Matte);
                // Fixed left/centre/right positions also distinguish blocked, ready and operated states.
                for (int slot = 0; slot < 3; ++slot)
                {
                    const auto first = data.vertices.size();
                    const bool lit = slot == lamp;
                    box(data,
                        {(slot - 1) * .115F, .30F, .066F},
                        {.095F, .055F, .009F},
                        lit ? color : glm::vec3{.055F, .065F, .06F});
                    for (auto i = first; i < data.vertices.size(); ++i)
                        data.vertices[i].material_kind = static_cast<float>(
                            lit ? RelayCore::SurfaceMaterial::LightStrip : RelayCore::SurfaceMaterial::Matte
                        );
                }
                upload(mesh, std::move(data));
            };
        actuator(panel_mesh_, {0.78F, 0.49F, 0.13F}, 1);
        actuator(panel_blocked_mesh_, {0.46F, 0.14F, 0.09F}, 0);
        actuator(panel_highlight_mesh_, {0.98F, 0.67F, 0.22F}, 1);
        actuator(panel_success_mesh_, {0.26F, 0.70F, 0.38F}, 2, true);
        actuator(panel_warning_mesh_, {0.86F, 0.22F, 0.10F}, 0);
        {
            // One local unit is the width of the mounting plate. +Z faces the operator.
            using P = PanelPresentation;
            constexpr glm::vec3 iron{.19F, .20F, .19F}, black{.095F, .10F, .095F}, steel{.38F, .41F, .4F},
                brass{.72F, .49F, .22F}, ivory{.88F, .8F, .63F}, ochre{.92F, .58F, .105F}, green{.18F, .30F, .24F};
            for (auto style : panel_presentations_)
            {
                if (style < P::Rotary)
                    continue;
                auto& control = controls_[static_cast<std::size_t>(style)];
                if (control.body.cpu_data())
                    continue;
                CpuColorMeshData body, handle;
                constexpr glm::vec3 xAxis{1, 0, 0}, yAxis{0, 1, 0}, zAxis{0, 0, 1}, copper{.78F, .42F, .21F};
                const bool rotary = style == P::Rotary;
                const float w = rotary ? 1.68F : style == P::Rocker ? .46F : style == P::Starter ? .78F : 1.F;
                const float h = rotary ? .88F : 1.22F;
                const auto paint = rotary                ? glm::vec3{.35F, .44F, .47F}
                                   : style == P::Breaker ? glm::vec3{.28F, .32F, .21F}
                                                         : steel;
                const auto bolt = [&](glm::vec3 at) {
                    stock(body, at, .047F, .012F, iron, zAxis, 10);
                    stock(body, at + .011F * zAxis, .034F, .026F, exposed, zAxis, 6);
                };
                if (style != P::Valve)
                {
                    casting(body, {0, 0, -.107F}, {w + .045F, h + .045F, .19F}, .058F, iron);
                    casting(body, {0, 0, .036F}, {w, h, .128F}, rotary ? .22F : .062F, paint);
                    for (float side : {-1.F, 1.F})
                    {
                        for (float y : {-1.F, 1.F})
                            bolt(
                                {side * (w * .5F - (rotary ? .128F : .072F)),
                                 y * (h * .5F - (rotary ? .119F : .073F)),
                                 .10F}
                            );
                        const float x = side * w * .28F;
                        stock(body, {x, -h * .5F - .12F, -.026F}, .047F, .17F, iron, yAxis, 12, Finish::Rubber);
                        stock(body, {x, -h * .5F - .12F, -.192F}, .047F, .17F, iron, zAxis, 12, Finish::Rubber);
                        stock(body, {x, -h * .5F - .07F, -.026F}, .068F, .076F, brass, yAxis, 6);
                    }
                }
                casting(body, {0, style == P::Bridge ? .51F : .30F, .132F}, {.31F, .12F, .066F}, .024F, black);
                if (rotary)
                {
                    control.pivot = {.399F, -.056F, .21F};
                    stock(body, {-.389F, 0, .098F}, .368F, .057F, iron, zAxis, 32);
                    stock(body, {.399F, -.056F, .10F}, .28F, .072F, brass, zAxis, 32);
                    stock(body, {.399F, -.056F, .17F}, .249F, .057F, black, zAxis, 32);
                    for (int j = -3; j <= 3; ++j)
                    {
                        const float a = j * .395F;
                        stock(
                            body,
                            {.399F + .315F * std::sin(a), -.056F + .315F * std::cos(a), .1F},
                            j == 0 ? .027F : .018F,
                            .009F,
                            ivory,
                            zAxis,
                            10,
                            Finish::Matte
                        );
                    }
                    stock(handle, {}, .21F, .137F, {.18F, .134F, .11F}, zAxis, 28, Finish::Rubber);
                    casting(handle, {0, .015F, .152F}, {.113F, .403F, .139F}, .048F, ivory, Finish::Matte);
                    casting(handle, {0, .152F, .222F}, {.028F, .076F, .009F}, .009F, black);
                } else if (style == P::Bridge)
                {
                    control.pivot = {0, -.088F, .234F};
                    for (float x : {-.26F, .26F})
                    {
                        casting(body, {x, -.09F, .14F}, {.136F, .94F, .088F}, .038F, iron);
                        const auto arc = [&](int step, float r, float dx) {
                            const float a = glm::radians((step - 18) * 4.F);
                            return glm::vec3{x + dx, -.09F + r * std::sin(a), .155F + r * std::cos(a)};
                        };
                        for (int i = 0; i < 36; ++i)
                        {
                            const float r = i % 4 == 1 ? .38F : .43F;
                            for (float dx : {-.037F, .037F})
                            {
                                const auto a = arc(i, .30F, dx), b = arc(i + 1, .30F, dx), c = arc(i + 1, r, dx),
                                           d = arc(i, r, dx);
                                if (dx < 0)
                                    quad(body, a, d, c, b, steel);
                                else
                                    quad(body, a, b, c, d, steel);
                            }
                            const auto band = [&](int l, float r1, int k, float r2, glm::vec3 tint) {
                                quad(
                                    body,
                                    arc(l, r1, -.037F),
                                    arc(l, r1, .037F),
                                    arc(k, r2, .037F),
                                    arc(k, r2, -.037F),
                                    tint
                                );
                            };
                            band(i, r, i + 1, r, exposed);
                            band(i + 1, .30F, i, .30F, iron);
                            const float next = i == 35 ? .30F : i % 4 == 0 ? .38F : .43F;
                            if (next != r)
                                band(i + 1, r, i + 1, next, steel);
                            if (i == 0)
                                band(0, .30F, 0, r, steel);
                        }
                        for (float y : {-.442F, .262F})
                            casting(body, {x, y, .228F}, {.078F, .090F, .137F}, .013F, steel);
                        for (float y : {-.512F, .332F})
                            bolt({x, y, .184F});
                        stock(body, {x - .055F, -.088F, .234F}, .123F, .11F, iron, xAxis);
                    }
                    stock(body, {-.383F, -.088F, .234F}, .062F, .766F, exposed, xAxis);
                    stock(handle, {-.105F, 0, 0}, .115F, .21F, brass, xAxis);
                    casting(handle, {0, 0, .441F}, {.105F, .088F, .772F}, .021F, steel);
                    stock(handle, {-.398F, 0, .815F}, .096F, .796F, ochre, xAxis, 24);
                    for (float x : {-.427F, .397F})
                        stock(handle, {x, 0, .815F}, .098F, .03F, iron, xAxis);
                } else if (style == P::Breaker)
                {
                    control.pivot = {0, -.32F, .347F};
                    casting(body, {0, -.12F, .118F}, {.86F, .715F, .047F}, .04F, black);
                    for (float x : {-.444F, .444F})
                        casting(body, {x, -.113F, .21F}, {.048F, .784F, .232F}, .019F, green);
                    for (float x : {-.265F, 0.F, .265F})
                    {
                        for (float y : {-.32F, .122F})
                        {
                            stock(body, {x, y, .139F}, .074F, .16F, ivory, zAxis, 16, Finish::Tile);
                            for (int i = 0; i < 3; ++i)
                                stock(body, {x, y, .154F + i * .046F}, .103F, .032F, ivory, zAxis, 20, Finish::Tile);
                            stock(body, {x, y, .294F}, .073F, .038F, brass, zAxis, 8);
                            for (float s : {-.054F, .054F})
                                box(body, {x + s, y, .352F}, {.022F, .094F, .086F}, copper);
                        }
                        casting(handle, {x, .22F, 0}, {.078F, .501F, .055F}, .018F, copper);
                        stock(handle, {x, 0, .027F}, .048F, .03F, brass, zAxis, 6);
                        stock(handle, {x, .43F, 0}, .031F, .174F, steel);
                    }
                    stock(handle, {-.406F, .43F, .176F}, .063F, .812F, {.16F, .122F, .107F}, xAxis, 20, Finish::Rubber);
                } else if (style == P::Valve)
                {
                    stock(body, {0, 0, -.18F}, .271F, .429F, green, zAxis, 24);
                    stock(body, {0, 0, .206F}, .20F, .125F, brass, zAxis, 8);
                    for (float x : {-.94F, .18F})
                    {
                        stock(body, {x, 0, -.01F}, .133F, .76F, green, xAxis, 20);
                        const float f = x + .334F;
                        stock(body, {f, 0, -.01F}, .239F, .132F, green, xAxis, 24);
                        stock(body, {f + .058F, 0, -.01F}, .242F, .015F, iron, xAxis, 24);
                        for (int j = 0; j < 8; ++j)
                        {
                            const float a = j * (glm::pi<float>() * .25F);
                            stock(
                                body,
                                {f - .025F, .195F * std::cos(a), .195F * std::sin(a) - .01F},
                                .032F,
                                .18F,
                                exposed,
                                xAxis,
                                6
                            );
                        }
                    }
                    stock(body, {0, .20F, 0}, .049F, .6F, brass, yAxis);
                    stock(body, {0, .55F, 0}, .081F, .109F, brass, yAxis, 6);
                    control.pivot = {0, 0, .326F};
                    stock(handle, {}, .087F, .089F, steel);
                } else if (style == P::Emergency)
                {
                    casting(body, {0, -.115F, .16F}, {.81F, .72F, .13F}, .12F, ochre);
                    control.pivot = {0, -.115F, .22F};
                    stock(handle, {}, .125F, .14F, black);
                    stock(handle, {0, 0, .14F}, .29F, .17F, {.81F, .085F, .04F});
                } else
                {
                    const bool narrow = style == P::Rocker;
                    control.pivot = {0, -.122F, narrow ? .266F : .20F};
                    box(body, {0, -.122F, .14F}, {narrow ? .33F : .62F, .66F, .09F}, black);
                    for (float side : {-1.F, 1.F})
                        casting(
                            body,
                            {side * (narrow ? .15F : .29F), -.122F, narrow ? .18F : .222F},
                            {.045F, .64F, narrow ? .13F : .215F},
                            .018F,
                            narrow ? steel : ochre
                        );
                    casting(
                        handle,
                        {0, 0, .055F},
                        {narrow ? .22F : .47F, narrow ? .55F : .30F, narrow ? .22F : .14F},
                        narrow ? .043F : .054F,
                        narrow ? ivory : green,
                        Finish::Matte
                    );
                    if (!narrow)
                        for (int j = -1; j <= 1; ++j)
                            box(handle, {0, j * .061F, .131F}, {.34F, .022F, .014F}, ivory);
                }
                control.housing_finish.bake(body, style, EquipmentPart::Housing, pipeline);
                control.handle_finish.bake(handle, style, EquipmentPart::Handle, pipeline);
                upload(control.body, std::move(body));
                upload(control.handle, std::move(handle));
            }
            if (std::ranges::any_of(panel_presentations_, [](P style) {
                    return style >= P::Rotary;
                }))
            {
                constexpr glm::vec3 colors[] =
                    {{.86F, .5F, .08F}, {.72F, .17F, .055F}, {1.F, .8F, .31F}, {.22F, .83F, .38F}, {1.F, .16F, .04F}};
                for (std::size_t i = 0; i < pilot_lights_.size(); ++i)
                {
                    CpuColorMeshData lens;
                    for (int slot = 0; slot < 3; ++slot)
                    {
                        const bool lit = slot == (i == 3 ? 2 : i == 1 || i == 4 ? 0 : 1);
                        box(lens,
                            {(slot - 1) * .089F, .30F, .172F},
                            {.072F, .062F, .024F},
                            lit ? colors[i] : black,
                            lit ? RelayCore::SurfaceMaterial::LightStrip : RelayCore::SurfaceMaterial::Matte);
                    }
                    upload(pilot_lights_[i], std::move(lens));
                }
            }
        }
        CpuColorMeshData turret_warning;
        // Cover the existing sensor lens, keeping the warning attached to the housing.
        disk(turret_warning, {-0.25F, 0.24F, 0.396F}, 0.058F, 0.002F, {1.0F, 0.82F, 0.24F});
        for (auto& vertex : turret_warning.vertices)
            vertex.material_kind = static_cast<float>(RelayCore::SurfaceMaterial::LightStrip);
        upload(turret_warning_mesh_, std::move(turret_warning));
        for (std::size_t index = 0; index < rover_signal_meshes_.size(); ++index)
        {
            CpuColorMeshData signal;
            for (const float x : {-.092F, .092F})
                disk(
                    signal,
                    {x, .83F, .215F},
                    .041F,
                    .002F,
                    index == 0 ? glm::vec3{.90F, .16F, .07F} : glm::vec3{1.0F, .65F, .12F}
                );
            for (auto& vertex : signal.vertices)
                vertex.material_kind = static_cast<float>(RelayCore::SurfaceMaterial::LightStrip);
            upload(rover_signal_meshes_[index], std::move(signal));
        }
        CpuColorMeshData thigh;
        loft(
            thigh,
            {{-.43F, {.045F, .049F}},
             {-.40F, {.070F, .075F}},
             {-.35F, {.078F, .084F}},
             {-.20F, {.088F, .096F}},
             {-.02F, {.096F, .104F}},
             {.075F, {.091F, .095F}}},
            {1.0F, 1.0F, 1.0F},
            static_cast<float>(RelayCore::SurfaceMaterial::Twill),
            false,
            24
        );
        upload(scientist_thigh_mesh_, std::move(thigh));
        CpuColorMeshData shin;
        loft(
            shin,
            {{-.35F, {.064F, .068F}},
             {-.33F, {.069F, .073F}},
             {-.20F, {.074F, .084F}, -.008F},
             {-.06F, {.070F, .076F}},
             {.035F, {.062F, .066F}}},
            {1.0F, 1.0F, 1.0F},
            static_cast<float>(RelayCore::SurfaceMaterial::Twill),
            false,
            24
        );
        upload(scientist_shin_mesh_, std::move(shin));
        CpuColorMeshData shoe;
        loft(
            shoe,
            {{-.10F, {.074F, .141F}, .052F}, {-.089F, {.082F, .151F}, .052F}, {-.065F, {.081F, .150F}, .052F}},
            {.65F, .65F, .65F},
            static_cast<float>(RelayCore::SurfaceMaterial::Rubber),
            false,
            24
        );
        loft(
            shoe,
            {{-.064F, {.078F, .145F}, .052F},
             {-.015F, {.076F, .140F}, .048F},
             {.025F, {.071F, .117F}, .031F},
             {.075F, {.064F, .078F}, -.003F},
             {.12F, {.063F, .070F}, -.010F}},
            {.70F, .70F, .70F},
            static_cast<float>(RelayCore::SurfaceMaterial::Leather),
            false,
            24
        );
        for (const float z : {.07F, .09F, .11F, .13F})
        {
            box(shoe,
                {0, .083F - (z - .07F) * .68F, z},
                {.05F, .004F, .006F},
                {0.2F, 0.2F, 0.2F},
                RelayCore::SurfaceMaterial::Cotton);
        }
        upload(scientist_shoe_mesh_, std::move(shoe));
        CpuColorMeshData coat;

        loft(
            coat,
            {{.64F, {.29F, .24F}, -.04F},
             {.657F, {.289F, .239F}, -.04F},
             {.84F, {.264F, .211F}, -.04F},
             {1.06F, {.232F, .174F}, -.045F},
             {1.38F, {.205F, .15F}, -.055F},
             {1.56F, {.205F, .15F}, -.055F}},
            {1.0F, 1.0F, 1.0F},
            static_cast<float>(RelayCore::SurfaceMaterial::Cotton),
            true,
            24
        );
        for (auto& vertex : coat.vertices)
            if (vertex.position.y <= .657F)
                vertex.color *= .88F;
        loft(
            coat,
            {{.84F, {.207F, .14F}, -.09F}, {.96F, {.211F, .13F}, -.09F}, {1.56F, {.19F, .12F}, -.09F}},
            {1, 1, 1},
            static_cast<float>(RelayCore::SurfaceMaterial::Twill),
            false,
            24
        );
        upload(scientist_coat_mesh_, std::move(coat));
    }

    void WorldSceneRenderer::render_scientist(const ScientistPose& pose)
    {
        if (!pose.visible)
        {
            return;
        }
        const auto draw = [&](const RelayCore::render::StaticColorMesh& mesh, const glm::mat4& model) {
            record_render_draw(
                RelayCore::render::RenderPass::Opaque,
                static_cast<std::uint32_t>(mesh.index_count() / 3)
            );
            render_queue_.push(mesh, model, RelayCore::render::RenderPass::Opaque);
        };
        const auto body = build_scientist_body_transforms(pose);
        for (std::size_t leg = 0; leg < 2; ++leg)
        {
            draw(scientist_thigh_mesh_, body.thighs[leg]);
            draw(scientist_shin_mesh_, body.shins[leg]);
            draw(scientist_shoe_mesh_, body.shoes[leg]);
        }

        draw(scientist_coat_mesh_, body.coat);
    }
} // namespace RelayGame
