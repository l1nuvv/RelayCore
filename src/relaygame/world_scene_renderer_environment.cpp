#include "relaycore/render/authored_color.h"
#include "relaycore/render/camera.h"
#include "relaycore/world/surface_material_utils.h"
#include "relaygame/world_scene_renderer.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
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
        if (has_effect(EnvironmentKind::FloatIndicator))
        {
            CpuColorMeshData collar;
            turn(
                collar,
                {},
                {{0, -.05F}, {.063F, -.05F}, {.075F, -.037F}, {.075F, .037F}, {.063F, .05F}, {0, .05F}},
                {.84F, .56F, .15F},
                24
            );
            float_indicator_.initialize(std::move(collar));
        }
        if (has_effect(EnvironmentKind::BreakableGlass))
        {
            constexpr float glass = static_cast<float>(RelayCore::SurfaceMaterial::Glass);
            constexpr float edge = static_cast<float>(RelayCore::SurfaceMaterial::Matte);
            auto panel = RelayCore::render::make_color_double_sided_quad_mesh_data();
            const auto glass_color = color({.45F,.72F,.84F});
            for (auto& vertex : panel.vertices)
            {
                vertex.color = glass_color;
                vertex.material_kind = glass;
            }
            breakable_glass_mesh_.initialize(std::move(panel));
            const auto& cells = glass_cells();
            for (std::size_t i = 0; i < cells.size(); ++i)
            {
                CpuColorMeshData surface, edges;
                const auto& cell = cells[i];
                const auto point = [&](std::size_t k) { return glm::vec3{cell.polygon[k] - cell.center,0}; };
                for (std::size_t k = 1; k + 1 < cell.polygon.size(); ++k)
                    face(surface,point(0),point(k),point(k+1),glass_color,glass);
                for (std::size_t k = 0; k < cell.polygon.size(); ++k)
                {
                    const auto a = point(k), b = point((k + 1) % cell.polygon.size());
                    const auto inset = glm::normalize(glm::vec3{b.y-a.y,a.x-b.x,0}) * .0035F;
                    const auto finish = color(i % 3 == 0 ? glm::vec3{.60F,.76F,.79F} : glm::vec3{.32F,.46F,.49F});
                    face(edges,a,b,b-inset,finish,edge);
                    face(edges,a,b-inset,a-inset,finish,edge);
                    // The exposed edge of fractured glass catches light from both sides.
                    auto c = a, d = b;
                    c.z = .004F; d.z = .004F;
                    face(edges,a,b,d,finish,edge);
                    face(edges,a,d,c,finish,edge);
                }
                glass_shard_meshes_[i].initialize(std::move(surface));
                glass_edge_meshes_[i].initialize(std::move(edges));
            }
        }
        if (has_effect(EnvironmentKind::WaterSurface))
        {
            auto surface = RelayCore::render::make_color_double_sided_quad_mesh_data();
            for (auto& vertex : surface.vertices)
            {
                vertex.material_kind = static_cast<float>(RelayCore::surface_material_count() + 3);
                vertex.color = {};
            }
            water_surface_.initialize(surface);
            for (const auto& effect : environment_)
                if (effect.water_inlet)
                {
                    const auto& inlet = *effect.water_inlet;
                    const glm::vec2 across{-inlet.direction.y, inlet.direction.x};
                    const glm::vec2 center{effect.origin.x, effect.origin.z};
                    auto receiver_surface = surface;
                    for (auto& vertex : receiver_surface.vertices)
                    {
                        const glm::vec2 position = center
                                                   + glm::vec2{
                                                       vertex.position.x * effect.water_width,
                                                       -vertex.position.y * effect.water_depth
                                                   };
                        const auto delta = position - inlet.position;
                        vertex.uv = {glm::dot(delta, inlet.direction), glm::dot(delta, across)};
                        // Water reads vertex red as the inlet marker and UV as metres along and across the flow.
                        vertex.color.r = 1.F;
                    }
                    WaterInletMesh receiver{.drive = effect.door_entity, .mesh = {}};
                    receiver.mesh.initialize(std::move(receiver_surface));
                    water_inlet_meshes_.push_back(std::move(receiver));
                }
            auto debris = RelayCore::render::make_color_box_mesh_data();
            for (auto& vertex : debris.vertices)
            {
                vertex.color = color({.45F, .30F, .17F});
                vertex.material_kind = static_cast<float>(RelayCore::SurfaceMaterial::Crate);
            }
            catch_debris_.initialize(std::move(debris));
        }
        if (has_effect(EnvironmentKind::WaterJet))
        {
            CpuColorMeshData jet;
            turn(jet, {}, {{0, 0}, {.033F, 0}, {.024F, .14F}, {.017F, .31F}, {0, .43F}}, {.42F, .68F, .72F}, 12);
            water_jet_.initialize(std::move(jet));
        }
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
            turn(bezel, {}, {{.421F, .112F}, {.413F, .128F}, {.402F, .129F}, {.399F, .112F}}, brass, 56);
            for (float side : {-1.F, 1.F})
            {
                turn(bezel, {.21F * side, -.177F, .112F}, {{.019F, 0}, {.016F, .008F}, {0, .008F}}, nickel, 10);
                rect(bezel, .21F * side, -.177F, .022F, .005F, color(graphite), 22, .121F);
            }
            rect(bezel, 0, -.211F, .162F, .006F, color(graphite), 22, .115F);
            rect(bezel, 0, -.23F, .095F, .005F, color(graphite), 22, .115F);
            face(needle, {-.1F, -.032F, .13F}, {.36F, 0, .13F}, {-.1F, .032F, .13F}, color({.48F, .06F, .04F}), 22);
            turn(needle, {}, {{.05F, .132F}, {.04F, .15F}, {0, .15F}}, brass, 16);
            dial_finish_.bake(bezel, PanelPresentation::Rotary, EquipmentPart::Gauge, pipeline);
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
            for (int spoke = 0; spoke < 5; ++spoke)
            {
                const float angle = glm::radians(18.F + 72.F * spoke);
                const glm::vec3 radial{std::cos(angle), std::sin(angle), 0}, tangent{-radial.y, radial.x, 0};
                const auto point = [&](int step, bool outer) {
                    const float a = glm::radians(45.F * step);
                    return radial * (outer ? .35F : .052F) + tangent * (std::sin(a) * (outer ? .021F : .04F))
                           + glm::vec3{0, 0, .15F + .023F * std::cos(a)};
                };
                for (int i = 0; i < 8; ++i)
                {
                    const auto a = point(i, false), b = point(i, true), c = point(i + 1, true), d = point(i + 1, false);
                    face(wheel, a, b, c, color(enamel), 1);
                    face(wheel, a, c, d, color(enamel), 1);
                }
            }
            turn(wheel, {}, {{.046F, .212F}, {.046F, .24F}, {.04F, .25F}, {0, .25F}}, brass, 6);
            turn(
                wheel,
                {0, .36F, .18F},
                {{.023F, 0}, {.023F, .07F}, {.034F, .07F}, {.034F, .24F}, {0, .24F}},
                nickel,
                16
            );
            turn(
                wheel,
                {0, .36F, .18F},
                {{.034F, .074F}, {.044F, .083F}, {.039F, .218F}, {.033F, .233F}},
                graphite,
                20
            );
            wheel_finish_.bake(wheel, PanelPresentation::Valve, EquipmentPart::Wheel, pipeline);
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
        if (has_effect(EnvironmentKind::ProjectionStrip) || has_effect(EnvironmentKind::ProjectionFixture))
        {
            constexpr float steel = static_cast<float>(RelayCore::SurfaceMaterial::Metal);
            constexpr float matte = static_cast<float>(RelayCore::SurfaceMaterial::Matte);
            const glm::vec3 enamel{.50F, .37F, .16F}, light_field{.57F, .47F, .30F};
            const auto box = [&](CpuColorMeshData& mesh, glm::vec3 center, glm::vec3 size, glm::vec3 rgb,
                                 float material = static_cast<float>(RelayCore::SurfaceMaterial::Metal)) {
                const glm::vec3 h = size * .5F;
                for (int axis = 0; axis < 3; ++axis)
                    for (float sign : {-1.F, 1.F})
                    {
                        glm::vec3 a = center, b = center, c = center, d = center;
                        const int u = (axis + 1) % 3, v = (axis + 2) % 3;
                        a[axis] += h[axis] * sign; b[axis] = c[axis] = d[axis] = a[axis];
                        a[u] -= h[u]; a[v] -= h[v]; b[u] += h[u]; b[v] -= h[v];
                        c[u] += h[u]; c[v] += h[v]; d[u] -= h[u]; d[v] += h[v];
                        if (sign < 0) std::swap(b, d);
                        face(mesh,a,b,c,color(rgb),material); face(mesh,a,c,d,color(rgb),material);
                    }
            };
            // A round slotted mask, not a luminous rectangular bar. The two
            // half-discs leave a genuine negative-space slot through the plate.
            const auto slotted_plate = [&](CpuColorMeshData& mesh, float radius, float gap, float depth,
                                           glm::vec3 rgb, float material) {
                constexpr int steps = 24;
                const float begin = std::asin(gap/radius);
                for (float side : {-1.F, 1.F})
                {
                    const auto point = [&](int i, float z) {
                        const float a = begin + (glm::pi<float>() - 2*begin)*i/steps;
                        return glm::vec3{radius*std::cos(a), side*radius*std::sin(a), z};
                    };
                    const glm::vec3 hinge{0, side*gap, depth};
                    for (int i=0; i<steps; ++i)
                    {
                        auto a=point(i,depth), b=point(i+1,depth);
                        if (side<0) std::swap(a,b);
                        face(mesh,hinge,a,b,color(rgb),material);
                        if (depth>0)
                        {
                            auto aa=a, bb=b; aa.z=bb.z=-depth;
                            face(mesh,glm::vec3{0,side*gap,-depth},bb,aa,color(rgb),material);
                            face(mesh,a,aa,bb,color(rgb),material);
                            face(mesh,a,bb,b,color(rgb),material);
                        }
                    }
                    if (depth>0)
                    {
                        auto a=point(0,depth), b=point(steps,depth), c=b, d=a;
                        c.z=d.z=-depth;
                        face(mesh,a,b,c,color(rgb),material);face(mesh,a,c,d,color(rgb),material);
                    }
                }
            };
            CpuColorMeshData field, shadow, obstruction, lamp, frame, plate, probe, rod, blank, carriage;
            rect(field,0,0,.96F,.92F,color({.21F,.21F,.17F}),matte);
            rect(field,0,0,.94F,.86F,color(light_field),emissive_material,.001F);
            for (float y : {-.38F,.38F})
                for (int i=-3;i<=3;++i)
                    rect(field,i*.13F,y,.009F,i==0?.07F:.042F,color({.21F,.19F,.14F}),matte,.003F);
            slotted_plate(shadow,.468F,.105F,0,{.07F,.075F,.06F},matte);
            // The obstruction has the same bored/shouldered profile as the
            // suspended casting. As it withdraws, the centre slot is exposed.
            rect(obstruction,0,0,1,.31F,color({.075F,.075F,.06F}),matte);
            rect(obstruction,0,.19F,.62F,.12F,color({.075F,.075F,.06F}),matte);
            rect(obstruction,0,-.19F,.62F,.12F,color({.075F,.075F,.06F}),matte);

            // Optical source: a ribbed cast housing, focusing barrel, warm lens,
            // foot and cable boss. The barrel faces the plate, not the player.
            box(lamp,{0,-.25F,-.18F},{.88F,.13F,.66F},graphite);
            box(lamp,{0,0,-.17F},{.69F,.54F,.62F},enamel);
            for (int i=-2;i<=2;++i)
                box(lamp,{0,i*.088F,-.18F},{.75F,.034F,.49F},graphite);
            turn(lamp,{},{{.30F,.09F},{.31F,.15F},{.24F,.27F},{.24F,.35F},{.20F,.35F},{.20F,.30F}},graphite,32);
            for (int i=0;i<32;++i)
            {
                const float a=2*glm::pi<float>()*i/32, b=2*glm::pi<float>()*(i+1)/32;
                face(lamp,{0,0,.302F},{.198F*std::cos(a),.198F*std::sin(a),.302F},
                     {.198F*std::cos(b),.198F*std::sin(b),.302F},color({.82F,.64F,.36F}),emissive_material);
            }
            box(lamp,{0,-.17F,-.53F},{.16F,.16F,.14F},graphite);
            // Separate fixed yoke and moving nickel stencil. The plate rotates
            // in a real bearing; the same slot silhouette appears on the screen.
            box(frame,{0,-.53F,-.03F},{1.14F,.13F,.37F},enamel);
            for(float side:{-1.F,1.F})
                box(frame,{side*.50F,-.21F,-.02F},{.11F,.66F,.21F},graphite);
            turn(frame,{},{{.54F,-.11F},{.56F,-.06F},{.56F,.06F},{.51F,.10F},{.49F,.10F},{.49F,-.11F}},graphite,40);
            turn(frame,{},{{.519F,.099F},{.50F,.12F},{.49F,.10F}},brass,40);
            slotted_plate(plate,.47F,.105F,.045F,nickel,steel);
            turn(plate,{},{{.465F,-.045F},{.484F,-.045F},{.484F,.045F},{.465F,.045F}},nickel,40);
            box(plate,{0,.34F,.066F},{.12F,.13F,.04F},enamel);
            // Mechanical feeler: anchored actuator and polished sliding rod
            // with a stepped tip; driven by the real button feedback.
            box(probe,{0,-.15F,-.15F},{.51F,.16F,.55F},enamel);
            turn(probe,{},{{.17F,-.33F},{.22F,-.27F},{.22F,.13F},{.16F,.19F},{.10F,.19F},{.10F,.13F}},graphite,24);
            for(float z:{-.24F,.06F})
                turn(probe,{},{{.225F,z},{.23F,z+.03F},{.221F,z+.06F}},brass,24);
            turn(rod,{},{{.075F,-.25F},{.075F,.24F},{.042F,.32F},{.042F,.42F},{0,.46F}},nickel,24);

            // Suspended forged bearing housing: the bore is open, the shoulder
            // and lifting lugs read as metalwork, and the trolley rides above it.
            turn(blank,{0,-.12F,0},{{.42F,-.36F},{.46F,-.30F},{.46F,.30F},{.42F,.36F},
                  {.21F,.36F},{.19F,.28F},{.19F,-.28F},{.21F,-.36F},{.42F,-.36F}},nickel,32);
            for(float side:{-1.F,1.F})
            {
                box(blank,{side*.34F,.09F,0},{.23F,.23F,.66F},nickel);
                box(blank,{side*.25F,.34F,0},{.09F,.28F,.24F},graphite);
                turn(blank,{side*.31F,.435F,0},{{.09F,-.53F},{.12F,-.46F},{.12F,.46F},{.09F,.53F}},graphite,20);
            }
            box(blank,{0,.455F,0},{.89F,.10F,.64F},enamel);
            // Carriage chassis, rail wheels, tall gripped test load and braces.
            box(carriage,{0,-.39F,0},{.99F,.11F,.96F},enamel);
            box(carriage,{0,-.28F,0},{.83F,.09F,.87F},graphite);
            box(carriage,{0,.04F,0},{.71F,.58F,.68F},nickel);
            for(float side:{-1.F,1.F})
            {
                box(carriage,{side*.44F,.04F,0},{.08F,.71F,.88F},enamel);
                box(carriage,{side*.28F,.04F,0},{.055F,.58F,.81F},graphite);
                turn(carriage,{side*.34F,-.452F,0},{{.052F,-.48F},{.052F,.48F},{.024F,.48F}},graphite,24);
            }
            box(carriage,{0,.40F,0},{.97F,.10F,.88F},enamel);
            for(float y:{-.20F,.25F})
                box(carriage,{0,y,0},{.8F,.045F,.91F},graphite);

            // The shadowgraph casts actual dynamic point-light shadows. The
            // exact same indexed plate vertices feed the geometric comparator.
            if (const auto fixture=std::ranges::find_if(environment_,[](const auto& effect) {
                    return effect.projection_fixture==ProjectionFixture::Shadowgraph;
                }); fixture!=environment_.end())
            {
                CpuColorMeshData part, comparator, mount, parking;
                const auto metal_face=color(nickel);
                const auto vertex=[](glm::vec2 p,float z){return glm::vec3{p,z};};
                const auto quad=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d){
                    face(part,a,b,c,metal_face,steel);face(part,a,c,d,metal_face,steel);
                };
                for(unsigned i=0;i<Shadowgraph::rim.size();++i)
                {
                    const unsigned j=(i+1)%Shadowgraph::rim.size();
                    const auto a=Shadowgraph::rim[i], b=Shadowgraph::rim[j];
                    const auto c=Shadowgraph::bore(j), d=Shadowgraph::bore(i);
                    const float h=Shadowgraph::half_thickness;
                    quad(vertex(a,h),vertex(b,h),vertex(c,h),vertex(d,h));
                    quad(vertex(d,-h),vertex(c,-h),vertex(b,-h),vertex(a,-h));
                    quad(vertex(a,-h),vertex(b,-h),vertex(b,h),vertex(a,h));
                    quad(vertex(c,-h),vertex(d,-h),vertex(d,h),vertex(c,h));
                }
                const auto target=Shadowgraph::profile(fixture->shadowgraph,Shadowgraph::reference_pose);
                const auto line=[&](const auto& points){
                    for(unsigned i=0;i<points.size();++i)
                    {
                        const auto p=points[i],q=points[(i+1)%points.size()];
                        const auto dir=glm::normalize(q-p), side=glm::vec2{-dir.y,dir.x}*.005F;
                        const auto point=[&](glm::vec2 v){return fixture->shadowgraph.receiver+glm::vec3{v,.002F};};
                        // The fixed etched comparator profile is a reference,
                        // not a drawn imitation of the object's live shadow.
                        auto ink=color({.23F,.21F,.15F});
                        face(comparator,point(p-side),point(q-side),point(q+side),ink,matte);
                        face(comparator,point(p-side),point(q+side),point(p+side),ink,matte);
                    }
                };
                line(target.outer);line(target.aperture);
                // Bench pedestal and two-axis holder below the measuring field.
                box(mount,{0,-.50F,0},{.40F,.09F,.31F},enamel);
                box(mount,{0,-.34F,0},{.07F,.28F,.09F},graphite);
                box(mount,{0,-.19F,0},{.11F,.09F,.10F},nickel);
                box(parking,{0,.03F,-.07F},{.29F,.25F,.19F},enamel);
                box(parking,{0,-.03F,.045F},{.25F,.19F,.075F},graphite);
                box(parking,{0,.08F,.094F},{.11F,.075F,.08F},brass);
                box(parking,{0,.136F,-.035F},{.38F,.065F,.25F},nickel);
                shadowgraph_part_.initialize(std::move(part));
                shadowgraph_template_.initialize(std::move(comparator));
                shadowgraph_mount_.initialize(std::move(mount));
                shadowgraph_park_stop_.initialize(std::move(parking));
            }

            projection_field_.initialize(std::move(field)); projection_shadow_.initialize(std::move(shadow));
            projection_blank_shadow_.initialize(std::move(obstruction)); projection_lamp_.initialize(std::move(lamp));
            projection_stencil_frame_.initialize(std::move(frame)); projection_stencil_plate_.initialize(std::move(plate));
            projection_probe_body_.initialize(std::move(probe)); projection_probe_rod_.initialize(std::move(rod));
            suspended_blank_.initialize(std::move(blank)); receiving_carriage_.initialize(std::move(carriage));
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
            } else if (decal_marks[i] == "exhaust" || decal_marks[i] == "bridge" || decal_marks[i] == "pump")
            {
                // Cast brass rim and a recessed enamel field on the station's equipment badges.
                const auto name = decal_marks[i];
                const glm::vec3 enamel = name == "pump"     ? glm::vec3{.09F, .235F, .212F}
                                         : name == "bridge" ? glm::vec3{.245F, .158F, .095F}
                                                            : glm::vec3{.105F, .181F, .23F};
                turn(
                    decal,
                    {},
                    {{.475F, -.035F}, {.475F, .009F}, {.458F, .027F}, {.425F, .027F}, {.409F, .015F}},
                    brass,
                    48
                );
                turn(decal, {}, {{.414F, .016F}, {0, .016F}}, enamel, 48);
                const auto cream = color({.88F, .82F, .65F});
                for (float side : {-1.F, 1.F})
                    turn(decal, {side * .442F, 0, .027F}, {{.018F, 0}, {.015F, .01F}, {0, .01F}}, graphite, 8);
                const auto stroke = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) {
                    face(decal, a, b, c, cream, 22);
                    face(decal, a, c, d, cream, 22);
                };
                if (name == "exhaust")
                {
                    // The blade widens from its root to a swept, rounded tip.
                    for (int blade = 0; blade < 5; ++blade)
                    {
                        const float a = glm::radians(72.F * blade);
                        const glm::vec3 u{std::cos(a), std::sin(a), 0}, v{-u.y, u.x, 0};
                        const auto point = [&](float t, float side) {
                            const float width = .027F + .103F * std::sin(t * 2.46F);
                            return (.065F + .241F * t - .046F * side * side * t) * u
                                   + (.136F * t * t + width * side) * v + glm::vec3{0, 0, .021F};
                        };
                        for (int j = 0; j < 12; ++j)
                        {
                            const float a0 = j / 12.F, a1 = (j + 1) / 12.F;
                            for (float k : {-1.F, 0.F})
                                stroke(point(a0, k), point(a1, k), point(a1, k + 1), point(a0, k + 1));
                        }
                    }
                    turn(decal, {}, {{.094F, .02F}, {.094F, .028F}, {0, .028F}}, enamel, 24);
                    turn(decal, {}, {{.061F, .028F}, {.055F, .04F}, {0, .04F}}, brass, 20);
                } else if (name == "bridge")
                {
                    for (float s : {-1.F, 1.F})
                    {
                        rect(decal, s * .27F, -.049F, .086F, .144F, cream, 22, .022F);
                        rect(decal, s * .275F, .035F, .129F, .044F, cream, 22, .023F);
                        const glm::vec3 a{s * .233F, .028F, .024F}, b{s * .035F, .229F, .024F};
                        const glm::vec3 h{0, .074F, 0};
                        if (s > 0)
                            stroke(b, a, a + h, b + h);
                        else
                            stroke(a, b, b + h, a + h);
                    }
                    for (float y : {-.177F, -.262F})
                    {
                        const float span = y > -.2F ? .31F : .231F;
                        const auto wave = [&](int j, float dy) {
                            const float x = span * (j / 24.F - 1);
                            return glm::vec3{x, y + .023F * std::cos(x * 29.F) + dy, .022F};
                        };
                        for (int j = 0; j < 48; ++j)
                            stroke(wave(j, 0), wave(j + 1, 0), wave(j + 1, .036F), wave(j, .036F));
                    }
                } else
                {
                    const glm::vec3 hub{-.052F, -.037F, 0};
                    turn(
                        decal,
                        hub,
                        {{.26F, .017F}, {.26F, .025F}, {.191F, .025F}, {.191F, .017F}},
                        {.88F, .82F, .65F},
                        40
                    );
                    rect(decal, .091F, .186F, .29F, .075F, cream, 22, .027F);
                    rect(decal, .251F, .186F, .037F, .142F, cream, 22, .028F);
                    rect(decal, -.052F, -.294F, .306F, .041F, cream, 22, .027F);
                    const auto drop = [&](int j) {
                        const float a = glm::radians(145.F + 250.F * j / 24.F);
                        return hub + glm::vec3{.096F * std::cos(a), .096F * std::sin(a) - .041F, .028F};
                    };
                    for (int j = 0; j < 24; ++j)
                        face(decal, hub + glm::vec3{0, .154F, .028F}, drop(j), drop(j + 1), cream, 22);
                }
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
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables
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
            if (effect.kind != EnvironmentKind::WaterSurface && glm::distance(effect.origin, camera.position()) > 28)
                continue;
            auto model = effect_model(effect);
            switch (effect.kind)
            {
                case EnvironmentKind::Fan:
                    draw(fan_frame_mesh_, model);
                    draw(fan_rotor_mesh_, glm::rotate(model, effect.phase, {0, 0, 1}));
                    break;
                case EnvironmentKind::Dial:
                    dial_finish_.submit(render_queue_, dial_case_, model);
                    record_render_draw(RenderPass::Opaque, static_cast<std::uint32_t>(dial_case_.index_count() / 3));
                    draw(
                        dial_needle_,
                        glm::rotate(
                            model,
                            glm::radians(210.F - 240.F * glm::smoothstep(0.F, 1.F, effect.strength)),
                            {0, 0, 1}
                        )
                    );
                    break;
                case EnvironmentKind::FilterVessel:
                    draw(filter_vessel_, model);
                    break;
                case EnvironmentKind::Lever:
                    draw(
                        lever_,
                        glm::rotate(
                            model,
                            glm::radians(48.F - 96.F * glm::smoothstep(0.F, 1.F, effect.strength)),
                            {1, 0, 0}
                        )
                    );
                    break;
                case EnvironmentKind::Handwheel:
                    wheel_finish_.submit(
                        render_queue_,
                        handwheel_,
                        glm::rotate(model, glm::radians(-135.F * glm::smoothstep(0.F, 1.F, effect.strength)), {0, 0, 1})
                    );
                    record_render_draw(RenderPass::Opaque, static_cast<std::uint32_t>(handwheel_.index_count() / 3));
                    break;
                case EnvironmentKind::FloatIndicator:
                    model = glm::translate(model, {0, .33F * glm::smoothstep(0.F, 1.F, effect.strength), 0});
                    draw(float_indicator_, glm::rotate(model, glm::radians(90.F), {1, 0, 0}));
                    break;
                case EnvironmentKind::WaterJet:
                    if (effect.active)
                        draw(water_jet_, model);
                    break;
                case EnvironmentKind::BreakableGlass:
                {
                    const auto& pane = *effect.glass_pane;
                    const auto submit = [&](const auto& mesh, glm::vec3 position, glm::vec3 rotation, RenderPass pass) {
                        auto transform = glm::translate(glm::mat4{1},position);
                        if (pane.thin_axis == 0)
                            transform = glm::rotate(transform,-glm::half_pi<float>(),{0,1,0});
                        transform = glm::rotate(transform,rotation.x,{1,0,0});
                        transform = glm::rotate(transform,rotation.y,{0,1,0});
                        transform = glm::rotate(transform,rotation.z,{0,0,1});
                        transform = glm::scale(transform,{pane.width(),pane.height(),1.F});
                        render_queue_.push(mesh,transform,pass,nullptr,false);
                        render_queue_.items().back().casts_shadow = false;
                        record_render_draw(pass,static_cast<std::uint32_t>(mesh.index_count()/3));
                    };
                    if (!pane.broken())
                        submit(breakable_glass_mesh_,pane.center(),{},RenderPass::Transparent);
                    else
                        for (std::size_t i = 0; i < pane.shards.size(); ++i)
                        {
                            const auto& shard = pane.shards[i];
                            if (pane.age >= glass_debris_lifetime && !shard.settled)
                                continue;
                            submit(glass_shard_meshes_[i],shard.position,shard.rotation,RenderPass::Transparent);
                            submit(glass_edge_meshes_[i],shard.position,shard.rotation,RenderPass::Opaque);
                        }
                    break;
                }
                case EnvironmentKind::WaterSurface:
                {
                    const glm::vec3 position{effect.origin.x, water_surface_height(effect, doors), effect.origin.z};
                    const float depth = position.y - effect.water_bottom;
                    if (depth > .002F)
                    {
                        const auto inlet =
                            std::ranges::find(water_inlet_meshes_, effect.door_entity, &WaterInletMesh::drive);
                        const auto& mesh =
                            effect.water_inlet && inlet != water_inlet_meshes_.end() ? inlet->mesh : water_surface_;
                        auto surface = glm::translate(glm::mat4{1}, position);
                        surface = glm::rotate(surface, glm::radians(-90.F), {1, 0, 0});
                        surface = glm::scale(surface, glm::vec3{effect.water_width, effect.water_depth, depth});
                        render_queue_.push(
                            mesh,
                            surface,
                            RenderPass::Transparent,
                            nullptr,
                            false,
                            nullptr,
                            1,
                            std::nullopt,
                            nullptr,
                            nullptr,
                            1,
                            nullptr,
                            {},
                            false,
                            true,
                            effect.water_agitation
                        );
                        record_render_draw(RenderPass::Transparent, static_cast<std::uint32_t>(mesh.index_count() / 3));
                    }
                    break;
                }
                case EnvironmentKind::Damper:
                case EnvironmentKind::DoorLouvers:
                {
                    float travel = glm::smoothstep(0.F, 1.F, effect.strength);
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
                case EnvironmentKind::ProjectionStrip:
                {
                    const auto pose = projection_strip_pose(effect, doors);
                    const auto screen = [&](const auto& mesh, const glm::mat4& transform) {
                        draw(mesh,transform);
                        auto& item = render_queue_.items().back();
                        item.casts_shadow = item.casts_directional_shadow = false;
                    };
                    screen(projection_field_,model);
                    auto shadow = glm::translate(model,{0,0,.006F});
                    shadow = glm::rotate(shadow,glm::radians(pose.turn_degrees),{0,0,1});
                    screen(projection_shadow_,shadow);
                    if (effect.projection_turn == 0 && pose.visible_fraction < .999F)
                    {
                        // The moving silhouette clips to the frosted field while
                        // its exposed central slot follows the actual travel.
                        auto blank = glm::translate(model,{-pose.visible_fraction*.48F,0,.010F});
                        blank = glm::scale(blank,{1-pose.visible_fraction,1,1});
                        screen(projection_blank_shadow_,blank);
                    }
                    break;
                }
                case EnvironmentKind::ProjectionFixture:
                {
                    if (effect.projection_fixture == ProjectionFixture::Lamp)
                        draw(projection_lamp_,model);
                    else if (effect.projection_fixture == ProjectionFixture::Shadowgraph)
                    {
                        const auto drive=std::ranges::find(doors,effect.door_entity,
                                                            &RelayCore::gameplay::RuntimeDoor::authored_entity_index);
                        const bool certified=drive!=doors.end() && drive->state!=RelayCore::gameplay::DoorState::Closed;
                        const auto pose=certified?Shadowgraph::reference_pose:effect.shadowgraph_pose;
                        draw(shadowgraph_mount_,model);
                        draw(shadowgraph_part_,model*Shadowgraph::pose_matrix(pose));
                        // The rotating opaque mesh above uses the normal
                        // world shadow caster queue for the actual lamp.
                        draw(shadowgraph_template_,glm::mat4{1});
                        render_queue_.items().back().casts_shadow=false;
                        render_queue_.items().back().casts_directional_shadow=false;
                    }
                    else if (effect.projection_fixture == ProjectionFixture::ParkingStop)
                        draw(shadowgraph_park_stop_,model);
                    else if (effect.projection_fixture == ProjectionFixture::Stencil)
                    {
                        draw(projection_stencil_frame_,model);
                        auto plate_model = glm::translate(model,{0,0,.09F});
                        plate_model = glm::rotate(plate_model,glm::radians(projection_strip_pose(effect,doors).turn_degrees),{0,0,1});
                        draw(projection_stencil_plate_,plate_model);
                    } else
                    {
                        draw(projection_probe_body_,model);
                        float stroke=0;
                        const auto drive=std::ranges::find(doors,effect.door_entity,&RelayCore::gameplay::RuntimeDoor::authored_entity_index);
                        if (drive != doors.end() && drive->state == RelayCore::gameplay::DoorState::Opening)
                            stroke=.48F*std::sin(glm::pi<float>()*glm::clamp(drive->open_fraction/.45F,0.F,1.F));
                        const auto control=std::ranges::find(usables,effect.projection_control,&RelayCore::gameplay::RuntimeUsable::name);
                        if (control != usables.end() && control->feedback_remaining_seconds>0
                            && control->feedback_total_seconds>0
                            && control->feedback_style==RelayCore::gameplay::UsableFeedbackStyle::Warning)
                        {
                            const float t=1-control->feedback_remaining_seconds/control->feedback_total_seconds;
                            stroke=.17F*std::sin(glm::pi<float>()*glm::clamp(t,0.F,1.F));
                        }
                        draw(projection_probe_rod_,glm::translate(model,{0,0,stroke}));
                    }
                    break;
                }
                case EnvironmentKind::Lamp:
                case EnvironmentKind::StatusStrip:
                    if (effect.fixture_width > 0)
                    {
                        model = glm::translate(glm::mat4{1}, effect.origin + glm::vec3{0, effect.fixture_offset, 0});
                        model = glm::rotate(model, glm::radians(effect.angles.x), {0, 1, 0});
                        model = glm::rotate(model, glm::radians(90.F + effect.angles.y), {1, 0, 0});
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
