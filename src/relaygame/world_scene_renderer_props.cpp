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
            constexpr glm::vec3 black{.095F, .10F, .095F}, steel{.38F, .41F, .4F}, brass{.72F, .49F, .22F},
                ivory{.88F, .8F, .63F}, ochre{.92F, .58F, .105F}, green{.18F, .30F, .24F};
            const auto roundPart =
                [](CpuColorMeshData& mesh, glm::vec3 center, float radius, float depth, glm::vec3 tint) {
                    const auto first = mesh.vertices.size();
                    disk(mesh, center, radius, depth, tint);
                    for (auto i = first; i < mesh.vertices.size(); ++i)
                    {
                        auto& v = mesh.vertices[i];
                        v.position.y = center.y + (v.position.y - center.y) / .74F;
                        v.normal.y *= .74F;
                        v.normal = glm::normalize(v.normal);
                    }
                };
            for (auto style : panel_presentations_)
            {
                if (style < P::Rotary)
                    continue;
                auto& control = controls_[static_cast<std::size_t>(style)];
                if (control.body.cpu_data())
                    continue;
                CpuColorMeshData body, handle;
                const float w = style == P::Rocker ? .46F : style == P::Starter ? .76F : 1.F;
                const float h = style == P::Rotary ? .85F : 1.22F;
                box(body, {0, 0, -.04F}, {w, h, .28F}, style == P::Breaker ? green : steel);
                for (float sign : {-1.F, 1.F})
                    for (float y : {-1.F, 1.F})
                        roundPart(body, {sign * (w * .5F - .062F), y * (h * .5F - .062F), .1F}, .033F, .025F, black);
                box(body, {0, .30F, .132F}, {.31F, .12F, .066F}, black);
                if (style == P::Rotary)
                {
                    control.pivot = {0, -.075F, .211F};
                    roundPart(body, {0, -.075F, .1F}, .326F, .065F, brass);
                    roundPart(body, {0, -.075F, .165F}, .30F, .05F, black);
                    for (int j = -3; j <= 3; ++j)
                    {
                        const float a = j * .36F;
                        roundPart(body, {.266F * std::sin(a), -.075F + .266F * std::cos(a), .215F}, .016F, .01F, ivory);
                    }
                    roundPart(handle, {}, .207F, .13F, {.19F, .16F, .14F});
                    box(handle, {0, .015F, .16F}, {.095F, .39F, .11F}, ivory);
                    box(handle, {0, .15F, .22F}, {.032F, .08F, .012F}, black);
                    for (float x : {-.40F, .40F})
                        for (int j = 0; j < 5; ++j)
                            box(body, {x, j * .093F - .21F, .115F}, {.12F, .035F, .035F}, black);
                } else if (style == P::Bridge)
                {
                    control.pivot = {0, -.10F, .28F};
                    for (float x : {-.24F, .24F})
                    {
                        box(body, {x, -.1F, .195F}, {.085F, .84F, .19F}, black);
                        for (int j = -5; j <= 5; ++j)
                        {
                            const float y = j * .072F;
                            box(body, {x, y - .1F, .29F}, {.08F, .065F, .32F - 1.7F * y * y}, steel);
                        }
                        box(body, {x, -.1F, .46F}, {.105F, .11F, .065F}, brass);
                    }
                    box(body, control.pivot, {.55F, .12F, .12F}, steel);
                    box(handle, {0, 0, .36F}, {.095F, .095F, .74F}, steel);
                    box(handle, {0, 0, .72F}, {.75F, .145F, .14F}, ochre);
                    for (float x : {-.39F, .39F})
                        box(handle, {x, 0, .72F}, {.04F, .15F, .15F}, black);
                } else if (style == P::Breaker)
                {
                    control.pivot = {0, -.32F, .285F};
                    box(body, {0, -.12F, .121F}, {.85F, .69F, .05F}, black);
                    for (float x : {-.265F, 0.F, .265F})
                    {
                        for (float y : {-.32F, .122F})
                        {
                            roundPart(body, {x, y, .145F}, .087F, .09F, ivory);
                            roundPart(body, {x, y, .235F}, .062F, .057F, brass);
                        }
                        box(handle, {x, .22F, 0}, {.065F, .48F, .05F}, {.75F, .38F, .17F});
                        box(handle, {x, .43F, .08F}, {.05F, .05F, .16F}, steel);
                    }
                    box(handle, {0, .43F, .18F}, {.78F, .094F, .093F}, black);
                } else if (style == P::Valve)
                {
                    roundPart(body, {}, .27F, .25F, green);
                    roundPart(body, {0, 0, .25F}, .17F, .10F, brass);
                    // The rotating rim and spindle are driven by the bypass handwheel effect.
                    control.pivot = {0, 0, .35F};
                    roundPart(handle, {}, .075F, .066F, steel);
                } else if (style == P::Emergency)
                {
                    box(body, {0, -.115F, .16F}, {.81F, .72F, .13F}, ochre);
                    control.pivot = {0, -.115F, .22F};
                    roundPart(handle, {}, .125F, .14F, black);
                    roundPart(handle, {0, 0, .14F}, .29F, .17F, {.81F, .085F, .04F});
                } else
                {
                    const bool narrow = style == P::Rocker;
                    control.pivot = {0, -.122F, .20F};
                    box(body, {0, -.122F, .14F}, {narrow ? .33F : .62F, .66F, .09F}, black);
                    for (float side : {-1.F, 1.F})
                        box(body,
                            {side * (narrow ? .15F : .29F), -.122F, .222F},
                            {.045F, .64F, .215F},
                            narrow ? steel : ochre);
                    box(handle,
                        {0, 0, .055F},
                        {narrow ? .22F : .47F, narrow ? .55F : .30F, .14F},
                        narrow ? ivory : green);
                    if (!narrow)
                        for (int j = -1; j <= 1; ++j)
                            box(handle, {0, j * .061F, .131F}, {.34F, .022F, .014F}, ivory);
                }
                upload(control.body, std::move(body));
                upload(control.handle, std::move(handle));
            }
            if (std::ranges::any_of(panel_presentations_, [](P style) {
                    return style >= P::Rotary;
                }))
            {
                constexpr glm::vec3 colors[] =
                    {{.86F, .5F, .08F}, {.49F, .1F, .045F}, {1.F, .8F, .31F}, {.22F, .83F, .38F}, {1.F, .16F, .04F}};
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
