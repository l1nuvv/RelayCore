#include "relaycore/render/authored_color.h"
#include "relaycore/render/camera.h"
#include "relaycore/world/surface_material_utils.h"
#include "relaygame/world_scene_renderer.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <utility>

namespace RelayGame
{
    namespace
    {
        using RelayCore::render::CpuColorMeshData;
        using RelayCore::render::RenderPass;

        void face(CpuColorMeshData& mesh, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 color, float material)
        {
            const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
            const auto normal = glm::normalize(glm::cross(b - a, c - a));
            for (const auto p : {a, b, c})
                mesh.vertices.push_back({p, color, normal, material});
            mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2, first + 2, first + 1, first});
        }
        void rect(
            CpuColorMeshData& mesh,
            float x,
            float y,
            float w,
            float h,
            glm::vec3 color,
            float material = 22,
            float z = 0
        )
        {
            face(
                mesh,
                {x - w / 2, y - h / 2, z},
                {x + w / 2, y - h / 2, z},
                {x + w / 2, y + h / 2, z},
                color,
                material
            );
            face(
                mesh,
                {x - w / 2, y - h / 2, z},
                {x + w / 2, y + h / 2, z},
                {x - w / 2, y + h / 2, z},
                color,
                material
            );
        }
        auto effect_model(const EnvironmentEffect& effect) -> glm::mat4
        {
            auto model = glm::translate(glm::mat4{1}, effect.origin);
            model = glm::rotate(model, glm::radians(effect.angles.x), {0, 1, 0});
            model = glm::rotate(model, glm::radians(effect.angles.y), {1, 0, 0});
            model = glm::rotate(model, glm::radians(effect.angles.z), {0, 0, 1});
            return glm::scale(model, glm::vec3{effect.scale});
        }
    } // namespace

    void WorldSceneRenderer::initialize_environment_meshes(RelayCore::render::ColorPipelineMode pipeline)
    {
        const auto color = [this, pipeline](glm::vec3 rgb) {
            return RelayCore::render::visual_rgb_for_pipeline(rgb, pipeline);
        };
        CpuColorMeshData frame, rotor;
        const auto metal = color({0.38F, 0.42F, 0.39F});
        constexpr int sides = 32;
        for (int i = 0; i < sides; ++i)
        {
            const float a = static_cast<float>(i) * 6.2831853F / sides,
                        b = static_cast<float>(i + 1) * 6.2831853F / sides;
            const auto point = [](float angle, float radius, float z) {
                return glm::vec3{std::cos(angle) * radius, std::sin(angle) * radius, z};
            };
            face(frame, point(a, 0.62F, 0.08F), point(b, 0.62F, 0.08F), point(b, 0.52F, 0.08F), metal, 1);
            face(frame, point(a, 0.62F, 0.08F), point(b, 0.52F, 0.08F), point(a, 0.52F, 0.08F), metal, 1);
            face(frame, point(a, 0.52F, 0.08F), point(b, 0.52F, 0.08F), point(b, 0.52F, -0.12F), metal * 0.65F, 1);
            face(frame, point(a, 0.52F, 0.08F), point(b, 0.52F, -0.12F), point(a, 0.52F, -0.12F), metal * 0.65F, 1);
            face(rotor, {0, 0, 0.015F}, point(a, 0.12F, 0.015F), point(b, 0.12F, 0.015F), metal, 1);
            face(frame, {0, 0, -0.115F}, point(a, 0.52F, -0.115F), point(b, 0.52F, -0.115F), metal * 0.65F, 1);
        }
        for (int blade = 0; blade < 5; ++blade)
        {
            const float angle = static_cast<float>(blade) * 6.2831853F / 5;
            const auto p = [angle](float x, float y, float z) {
                return glm::vec3{
                    x * std::cos(angle) - y * std::sin(angle),
                    x * std::sin(angle) + y * std::cos(angle),
                    z
                };
            };
            face(rotor, p(0.07F, -0.04F, 0), p(0.46F, -0.16F, -0.03F), p(0.49F, 0.09F, 0.04F), metal, 1);
            face(rotor, p(0.07F, -0.04F, 0), p(0.49F, 0.09F, 0.04F), p(0.09F, 0.10F, 0.03F), metal, 1);
        }
        const auto brace_start = frame.vertices.size();
        for (int wire = -5; wire <= 5; ++wire)
        {
            const float offset = wire * .085F;
            const float chord = 2 * std::sqrt(.515F * .515F - offset * offset);
            rect(frame, offset, 0, .012F, chord, metal, 1);
            rect(frame, 0, offset, chord, .012F, metal, 1);
        }
        for (auto i = brace_start; i < frame.vertices.size(); ++i)
            frame.vertices[i].position.z = 0.09F;
        for (const float x : {-.43F, .43F})
            for (const float y : {-.43F, .43F})
            {
                const auto mount_start = frame.vertices.size();
                rect(frame, x, y, .12F, .12F, metal, 1);
                for (auto i = mount_start; i < frame.vertices.size(); ++i)
                    frame.vertices[i].position.z = .075F;
                const auto bolt_start = frame.vertices.size();
                rect(frame, x, y, .025F, .025F, metal * .55F, 1);
                for (auto i = bolt_start; i < frame.vertices.size(); ++i)
                    frame.vertices[i].position.z = .08F;
            }
        fan_frame_mesh_.initialize(frame);
        fan_rotor_mesh_.initialize(rotor);
        if (std::ranges::find(environment_, EnvironmentKind::LineRepeater, &EnvironmentEffect::kind)
            != environment_.end())
        {
            // Enamel fascia: two engraved line numbers and a horizontal rest mark below the pivot.
            auto plate = RelayCore::render::make_color_box_mesh_data();
            const auto ink = color({.88F, .84F, .65F});
            for (auto& vertex : plate.vertices)
            {
                vertex.position *= glm::vec3{1.38F, .96F, .060F};
                vertex.color = color({.15F, .22F, .23F});
                vertex.material_kind = static_cast<float>(RelayCore::SurfaceMaterial::Metal);
            }
            for (const float x : {-.55F, .51F, .59F})
                rect(plate, x, 0, .036F, .22F, ink, 22, .033F);
            rect(plate, 0, -.435F, .15F, .032F, ink, 22, .033F);
            for (const float x : {-.62F, .62F})
                for (const float y : {-.40F, .40F})
                    rect(plate, x, y, .039F, .039F, metal, 1, .035F);
            line_repeater_plate_.initialize(std::move(plate));

            CpuColorMeshData arm;
            const auto ochre = color({.95F, .63F, .20F});
            rect(arm, .10F, 0, .37F, .088F, ochre, 22, .054F);
            face(arm, {.28F, -.095F, .054F}, {.42F, 0, .054F}, {.28F, .095F, .054F}, ink, 22);
            rect(arm, 0, 0, .080F, .080F, metal, 1, .062F);
            line_repeater_arm_.initialize(std::move(arm));
        } else
        {
            line_repeater_plate_ = {};
            line_repeater_arm_ = {};
        }
        const auto has_effect = [&](EnvironmentKind kind) {
            return std::ranges::find(environment_, kind, &EnvironmentEffect::kind) != environment_.end();
        };
        if (has_effect(EnvironmentKind::DoorLouvers) || has_effect(EnvironmentKind::Damper))
        {
            // Boxed vent with a recessed duct and spacing bars behind the moving blades.
            CpuColorMeshData housing, blade;
            const auto unit = RelayCore::render::make_color_box_mesh_data();
            const auto part = [&](CpuColorMeshData& mesh, glm::vec3 center, glm::vec3 size, glm::vec3 rgb) {
                const auto offset = static_cast<std::uint32_t>(mesh.vertices.size());
                for (auto vertex : unit.vertices)
                {
                    vertex.position = center + vertex.position * size;
                    vertex.color = color(rgb);
                    vertex.material_kind = static_cast<float>(RelayCore::SurfaceMaterial::Metal);
                    mesh.vertices.push_back(vertex);
                }
                for (const auto i : unit.indices)
                    mesh.indices.push_back(offset + i);
            };
            constexpr glm::vec3 rim{.36F, .39F, .37F};
            part(housing, {0, 0, .020F}, {1.08F, .74F, .040F}, {.085F, .105F, .105F});
            for (float x : {-.52F, .52F})
                part(housing, {x, 0, .11F}, {.060F, .78F, .22F}, rim);
            for (float y : {-.365F, .365F})
                part(housing, {0, y, .11F}, {.985F, .050F, .22F}, rim);
            for (float x : {-.32F, 0.F, .32F})
                part(housing, {x, 0, .054F}, {.024F, .68F, .025F}, {.45F, .36F, .21F});
            part(blade, {}, {.972F, .168F, .020F}, {.42F, .49F, .46F});
            part(blade, {0, -.076F, .012F}, {.972F, .016F, .016F}, {.78F, .70F, .49F});
            louver_housing_.initialize(std::move(housing));
            louver_blade_.initialize(std::move(blade));
        } else
        {
            louver_housing_ = {};
            louver_blade_ = {};
        }
        // Turn each profile around local Z. The sloped sections form rolled edges and shoulders.
        const auto turn = [&](CpuColorMeshData& mesh,
                              glm::vec3 center,
                              std::initializer_list<glm::vec2> profile,
                              glm::vec3 rgb,
                              int segments = 40) {
            constexpr float steel = static_cast<float>(RelayCore::SurfaceMaterial::Metal);
            const auto finish = color(rgb);
            for (int i = 0; i < segments; ++i)
            {
                const auto point = [&](glm::vec2 section, int step) {
                    const float angle = glm::radians(360.F * step / segments);
                    return center + glm::vec3{section.x * std::cos(angle), section.x * std::sin(angle), section.y};
                };
                for (auto section = profile.begin() + 1; section != profile.end(); ++section)
                {
                    const auto prev = section[-1];
                    const auto a = point(prev, i), b = point(prev, i + 1);
                    const auto c = point(*section, i + 1), d = point(*section, i);
                    if (prev.x > 0)
                        face(mesh, a, b, c, finish, steel);
                    if (section->x > 0)
                        face(mesh, a, c, d, finish, steel);
                }
            }
        };
        constexpr glm::vec3 graphite{.14F, .17F, .17F}, nickel{.56F, .57F, .51F}, brass{.68F, .48F, .24F};
        if (has_effect(EnvironmentKind::Dial))
        {
            CpuColorMeshData bezel, needle;
            turn(bezel, {}, {{.5F, 0}, {.5F, .13F}, {.47F, .16F}, {.418F, .16F}, {.418F, .105F}, {0, .105F}}, graphite);
            turn(bezel, {}, {{.49F, .133F}, {.466F, .165F}, {.445F, .165F}, {.431F, .148F}}, nickel);
            turn(bezel, {}, {{.411F, .112F}, {0, .112F}}, {.88F, .84F, .70F});
            for (int tick = 0; tick <= 40; ++tick)
            {
                const float angle = glm::radians(210.F - 6.F * tick);
                const glm::vec3 ray{std::cos(angle), std::sin(angle), 0};
                const glm::vec3 width = glm::vec3{-ray.y, ray.x, 0} * (tick % 5 ? .004F : .011F);
                const auto inner = ray * (tick % 5 ? .33F : .275F) + glm::vec3{0, 0, .116F};
                const auto outer = ray * .37F + glm::vec3{0, 0, .116F};
                const auto ink = color(tick >= 35 ? glm::vec3{.54F, .13F, .06F} : graphite);
                face(bezel, inner - width, outer - width, outer + width, ink, 22);
                face(bezel, inner - width, outer + width, inner + width, ink, 22);
            }
            face(needle, {-.1F, -.032F, .13F}, {.36F, 0, .13F}, {-.1F, .032F, .13F}, color({.48F, .06F, .04F}), 22);
            turn(needle, {}, {{.05F, .132F}, {.04F, .15F}, {0, .15F}}, brass, 16);
            dial_case_.initialize(std::move(bezel));
            dial_needle_.initialize(std::move(needle));
        }
        if (has_effect(EnvironmentKind::FilterVessel))
        {
            CpuColorMeshData vessel;
            turn(
                vessel,
                {},
                {{.42F, 0},
                 {.46F, .12F},
                 {.46F, 1.56F},
                 {.43F, 1.65F},
                 {.31F, 1.73F},
                 {.14F, 1.77F},
                 {.14F, 2.12F},
                 {0, 2.12F}},
                {.28F, .42F, .40F}
            );
            for (float height : {.16F, 1.49F})
            {
                turn(
                    vessel,
                    {0, 0, height},
                    {{.45F, -.09F}, {.54F, -.09F}, {.55F, -.07F}, {.55F, .06F}, {.53F, .08F}, {.45F, .08F}},
                    nickel
                );
                turn(vessel, {0, 0, height}, {{.551F, -.018F}, {.551F, .012F}}, graphite);
                for (int bolt = 0; bolt < 12; ++bolt)
                {
                    const float angle = glm::radians(30.F * bolt);
                    turn(
                        vessel,
                        {.5F * std::cos(angle), .5F * std::sin(angle), height},
                        {{.034F, .08F}, {.034F, .12F}, {0, .12F}},
                        graphite,
                        6
                    );
                }
            }
            for (float height : {.49F, 1.18F, 1.96F})
            {
                const float radius = height > 1.8F ? .15F : .47F;
                turn(vessel, {0, 0, height}, {{radius, -.026F}, {radius, .026F}}, brass);
            }
            filter_vessel_.initialize(std::move(vessel));
        }
        if (has_effect(EnvironmentKind::Lever))
        {
            CpuColorMeshData lever;
            turn(lever, {}, {{.075F, 0}, {.075F, .06F}, {.029F, .09F}, {.029F, .47F}}, nickel);
            turn(
                lever,
                {},
                {{.029F, .36F}, {.079F, .38F}, {.088F, .57F}, {.064F, .61F}, {0, .61F}},
                {.73F, .43F, .10F}
            );
            lever_.initialize(std::move(lever));
        }
        if (has_effect(EnvironmentKind::Handwheel))
        {
            CpuColorMeshData wheel;
            const glm::vec3 enamel{.60F, .21F, .09F};
            turn(wheel, {}, {{.08F, 0}, {.08F, .18F}, {.055F, .215F}, {0, .215F}}, nickel);
            turn(
                wheel,
                {},
                {{.32F, .13F},
                 {.35F, .105F},
                 {.39F, .12F},
                 {.40F, .16F},
                 {.38F, .193F},
                 {.34F, .193F},
                 {.32F, .16F},
                 {.32F, .13F}},
                enamel
            );
            rect(wheel, 0, 0, .68F, .046F, color(enamel), 1, .15F);
            rect(wheel, 0, 0, .046F, .68F, color(enamel), 1, .15F);
            turn(wheel, {0, .36F, .18F}, {{.031F, 0}, {.031F, .14F}, {0, .14F}}, brass, 12);
            handwheel_.initialize(std::move(wheel));
        }
        CpuColorMeshData steam;
        const float steam_material = static_cast<float>(RelayCore::surface_material_count() + 1);
        const float emissive_material = steam_material + 1;
        rect(steam, 0, 0, 1, 1, color({0.65F, 0.68F, 0.66F}), steam_material);
        steam_mesh_.initialize(steam);
        for (int i = 0; i < 16; ++i)
        {
            CpuColorMeshData lamp;
            const float value = 0.055F + static_cast<float>(i) / 15 * 0.88F;
            rect(lamp, 0, 0, 1, 1, color({value * 0.95F, value, value * 0.91F}), i == 0 ? 22 : emissive_material);
            lamp_meshes_[static_cast<std::size_t>(i)].initialize(lamp);
        }
        const auto paint = color({0.72F, 0.65F, 0.37F});
        for (std::size_t i = 0; i < decal_meshes_.size(); ++i)
        {
            CpuColorMeshData decal;
            if (i == 0)
            {
                rect(decal, -0.12F, 0, 0.64F, 0.14F, paint);
                face(decal, {0.16F, -0.29F, 0}, {0.49F, 0, 0}, {0.16F, 0.29F, 0}, paint, 22);
            } else if (i == 1)
            {
                const glm::vec3 a{-0.45F, -0.35F, 0}, b{0.45F, -0.35F, 0}, c{0, 0.43F, 0};
                for (const auto edge : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}})
                {
                    const auto inner_a = edge.first * 0.77F, inner_b = edge.second * 0.77F;
                    face(decal, edge.first, edge.second, inner_b, paint, 22);
                    face(decal, edge.first, inner_b, inner_a, paint, 22);
                }
                rect(decal, 0, 0.05F, 0.055F, 0.22F, paint);
                rect(decal, 0, -0.17F, 0.06F, 0.06F, paint);
            } else if (decal_marks[i] == "exhaust")
            {
                for (int blade = 0; blade < 5; ++blade)
                {
                    const float a = blade * 1.256637F;
                    const glm::vec3 u{std::cos(a), std::sin(a), 0}, v{-u.y, u.x, 0};
                    face(decal, {}, .39F * u, .23F * u + .27F * v, paint, 22);
                }
            } else if (decal_marks[i] == "bridge")
            {
                rect(decal, 0, 0, .86F, .09F, paint);
                for (float x : {-.29F, .29F})
                {
                    rect(decal, x, 0, .08F, .57F, paint);
                    rect(decal, x, -.29F, .19F, .06F, paint);
                }
            } else if (decal_marks[i] == "pump")
            {
                for (int j = 0; j < 24; ++j)
                {
                    const float a = j * .2617994F, b = a + .2617994F;
                    const glm::vec3 u{std::cos(a), std::sin(a), 0}, v{std::cos(b), std::sin(b), 0};
                    face(decal, .19F * u, .28F * u, .28F * v, paint, 22);
                    face(decal, .19F * u, .28F * v, .19F * v, paint, 22);
                }
                rect(decal, .22F, .23F, .44F, .10F, paint);
                rect(decal, 0, -.31F, .54F, .09F, paint);
                face(decal, {-.08F, -.12F, 0}, {.13F, 0, 0}, {-.08F, .12F, 0}, paint, 22);
            } else
            {
                // Seven-segment stencils keep sector numbers legible without an image/font dependency.
                const unsigned masks[]{0x3F, 0x06, 0x5B, 0x4F};
                for (int digit = 0; digit < 2; ++digit)
                {
                    const float x = digit == 0 ? -0.25F : 0.25F;
                    const auto mask = masks[digit == 0 ? 0 : i - 1];
                    const float ys[]{0.32F, 0.16F, -0.16F, -0.32F, -0.16F, 0.16F, 0};
                    const float xs[]{0, 0.14F, 0.14F, 0, -0.14F, -0.14F, 0};
                    for (int segment = 0; segment < 7; ++segment)
                        if ((mask & (1U << segment)) != 0)
                            rect(
                                decal,
                                x + xs[segment],
                                ys[segment],
                                segment % 3 == 0 ? 0.24F : 0.055F,
                                segment % 3 == 0 ? 0.055F : 0.25F,
                                paint
                            );
                }
            }
            decal_meshes_[i].initialize(decal);
        }
    }

    void WorldSceneRenderer::render_environment(
        const RelayCore::render::PerspectiveCamera& camera,
        std::span<const EnvironmentEffect> effects,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors
    )
    {
        const auto draw = [&](const auto& mesh, const glm::mat4& model, RenderPass pass = RenderPass::Opaque) {
            render_queue_.push(mesh, model, pass);
            record_render_draw(pass, static_cast<std::uint32_t>(mesh.index_count() / 3));
        };
        auto& puffs = environment_puffs_;
        puffs.clear();
        for (const auto& effect : effects)
        {
            if (glm::distance(effect.origin, camera.position()) > 28)
                continue;
            auto model = effect_model(effect);
            switch (effect.kind)
            {
                case EnvironmentKind::Fan:
                    draw(fan_frame_mesh_, model);
                    draw(fan_rotor_mesh_, glm::rotate(model, effect.phase, {0, 0, 1}));
                    break;
                case EnvironmentKind::Dial:
                    draw(dial_case_, model);
                    draw(dial_needle_, glm::rotate(model, glm::radians(210.F - 240.F * effect.strength), {0, 0, 1}));
                    break;
                case EnvironmentKind::FilterVessel:
                    draw(filter_vessel_, model);
                    break;
                case EnvironmentKind::Lever:
                    draw(lever_, glm::rotate(model, glm::radians(48.F - 96.F * effect.strength), {1, 0, 0}));
                    break;
                case EnvironmentKind::Handwheel:
                    draw(handwheel_, glm::rotate(model, glm::radians(-135.F * effect.strength), {0, 0, 1}));
                    break;
                case EnvironmentKind::Damper:
                case EnvironmentKind::DoorLouvers:
                {
                    float travel = effect.strength;
                    if (effect.kind == EnvironmentKind::DoorLouvers)
                    {
                        const auto door = std::ranges::find(
                            doors,
                            effect.door_entity,
                            &RelayCore::gameplay::RuntimeDoor::authored_entity_index
                        );
                        travel = door == doors.end() ? 0.F : door->open_fraction;
                    }
                    draw(louver_housing_, model);
                    for (int i = 0; i < 4; ++i)
                    {
                        const auto axle = glm::translate(model, glm::vec3{0, (i - 1.5F) * .17F, .159F});
                        draw(louver_blade_, glm::rotate(axle, glm::radians(-77.F * travel), {1, 0, 0}));
                    }
                    break;
                }
                case EnvironmentKind::LineRepeater:
                {
                    draw(line_repeater_plate_, model);
                    const float t = glm::smoothstep(0.F, 1.F, effect.strength);
                    const float degrees = -90.F + (effect.mark == "02" ? 90.F : -90.F) * t;
                    draw(line_repeater_arm_, glm::rotate(model, glm::radians(degrees), {0, 0, 1}));
                    break;
                }
                case EnvironmentKind::Decal:
                {
                    if ((!effect.required_target.empty() || !effect.stop_target.empty()) && !effect.active)
                        break;
                    draw(decal_meshes_[effect.decal_index], model);
                    break;
                }
                case EnvironmentKind::Lamp:
                case EnvironmentKind::StatusStrip:
                    if (effect.fixture_width > 0)
                    {
                        model = glm::translate(glm::mat4{1}, effect.origin + glm::vec3{0, effect.fixture_offset, 0});
                        model = glm::rotate(model, glm::radians(effect.angles.x), {0, 1, 0});
                        model = glm::rotate(model, 1.5707963F, {1, 0, 0});
                        model = glm::scale(model, glm::vec3{effect.fixture_width, effect.fixture_depth, 1});
                        if (effect.kind == EnvironmentKind::Lamp)
                            draw(lamp_meshes_[static_cast<std::size_t>(effect.strength * 15)], model);
                        else
                        {
                            const auto strip = [&](float left, float width, float height, float z, glm::vec3 emission) {
                                if (width <= 0)
                                    return;
                                auto bar = glm::translate(model, glm::vec3{left + width / 2, -.28F, z});
                                draw(lamp_meshes_[0], glm::scale(bar, glm::vec3{width, height, 1}));
                                auto& item = render_queue_.items().back();
                                item.emissive_factor = emission;
                                item.casts_shadow = item.casts_directional_shadow = false;
                            };
                            // Black bezel and two non-overlapping segments on the underside of the diffuser.
                            strip(-.46F, .92F, .35F, .003F, glm::vec3{0});
                            const auto green = .88F * effect.strength;
                            strip(-.44F, green, .24F, .005F, status_green);
                            strip(-.44F + green, (.88F - green) * effect.phase, .24F, .005F, status_amber);
                        }
                    }
                    break;
                case EnvironmentKind::Steam:
                    if (effect.strength > 0.015F)
                        for (int i = 0; i < 10; ++i)
                        {
                            const float t = std::fmod(effect.age * 1.15F + static_cast<float>(i) / 10, 1.0F);
                            const glm::vec3 local{
                                std::sin(static_cast<float>(i) * 2.4F + t * 3) * t * .085F,
                                t * t * .38F,
                                .012F + t * .72F
                            };
                            const auto position = glm::vec3{model * glm::vec4{local, 1}};
                            const float size =
                                (.035F + t * .30F) * std::sin(t * 3.1415927F) * effect.strength * effect.scale;
                            puffs.push_back({position, size});
                        }
                    break;
                case EnvironmentKind::Sparks:
                    if (effect.strength > 0)
                        render_spark_burst(
                            effect.origin,
                            glm::vec3{model[2]},
                            std::fmod(effect.age, 3.2F),
                            .32F,
                            RelayCore::SurfaceMaterial::Metal,
                            effect.scale * 1.6F
                        );
                    break;
            }
        }
        const auto forward = camera.forward();
        const auto right = glm::normalize(glm::cross(forward, glm::vec3{0, 1, 0}));
        const auto up = glm::cross(right, forward);
        for (const auto& puff : puffs)
        {
            if (puff.size < 0.001F)
                continue;
            glm::mat4 model{1};
            model[0] = glm::vec4{right * puff.size, 0};
            model[1] = glm::vec4{up * puff.size, 0};
            model[2] = glm::vec4{-forward * puff.size, 0};
            model[3] = glm::vec4{puff.position, 1};
            const glm::vec3 delta = puff.position - camera.position();
            transparent_submissions_.push_back(
                {&steam_mesh_,
                 model,
                 glm::dot(delta, forward),
                 static_cast<std::uint32_t>(steam_mesh_.index_count() / 3)}
            );
        }
    }
} // namespace RelayGame
