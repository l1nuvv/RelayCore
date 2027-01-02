#include "relaygame/world_scene_renderer.h"

#include "relaycore/core/log.h"
#include "relaycore/core/paths.h"
#include "relaycore/core/profiling.h"
#include "relaycore/render/authored_color.h"
#include "relaycore/render/blockout_mesh_builder.h"
#include "relaycore/render/camera.h"
#include "relaycore/render/renderer.h"
#include "relaycore/world/blockout_level.h"
#include "relaygame/relay_exchange_visual.h"
#include "relaygame/glass_crack_geometry.h"
#include "relaygame/world_irradiance.h"
#include "relaygame/world_scene_light_order.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <glm/common.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec4.hpp>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

namespace RelayGame
{
    namespace
    {
        constexpr std::size_t kMaxActiveLocalLights = RelayCore::render::kMaxLocalLights;

        auto make_strike_disc() -> RelayCore::render::CpuColorMeshData
        {
            constexpr std::uint32_t segments = 64;
            constexpr glm::vec3 up{0, 1, 0};
            RelayCore::render::CpuColorMeshData mesh;
            mesh.vertices.push_back({.normal = up});
            for (std::uint32_t i = 0; i < segments; ++i)
            {
                const float angle = glm::two_pi<float>() * static_cast<float>(i) / segments;
                const glm::vec3 edge{std::sin(angle), 0, std::cos(angle)};
                mesh.vertices.push_back({.position = edge * ContainmentEncounter::strike_radius, .normal = up});
                mesh.indices.insert(mesh.indices.end(), {0, i + 1, (i + 1) % segments + 1});
            }
            return mesh;
        }

        [[nodiscard]] auto normalize_plane(const glm::vec4& plane) -> glm::vec4
        {
            RELAYCORE_PROFILE_FUNCTION();
            const float length = glm::length(glm::vec3{plane.x, plane.y, plane.z});
            if (length <= 0.0001F)
            {
                return {};
            }

            return plane / length;
        }

        [[nodiscard]] auto extract_frustum_planes(const glm::mat4& view_projection) -> std::array<glm::vec4, 6>
        {
            RELAYCORE_PROFILE_FUNCTION();
            const glm::vec4
                row0{view_projection[0][0], view_projection[1][0], view_projection[2][0], view_projection[3][0]};
            const glm::vec4
                row1{view_projection[0][1], view_projection[1][1], view_projection[2][1], view_projection[3][1]};
            const glm::vec4
                row2{view_projection[0][2], view_projection[1][2], view_projection[2][2], view_projection[3][2]};
            const glm::vec4
                row3{view_projection[0][3], view_projection[1][3], view_projection[2][3], view_projection[3][3]};

            return {
                normalize_plane(row3 + row0),
                normalize_plane(row3 - row0),
                normalize_plane(row3 + row1),
                normalize_plane(row3 - row1),
                normalize_plane(row3 + row2),
                normalize_plane(row3 - row2),
            };
        }

        [[nodiscard]] auto
        aabb_intersects_frustum(const std::array<glm::vec4, 6>& planes, const glm::vec3& mins, const glm::vec3& maxs)
            -> bool
        {
            RELAYCORE_PROFILE_FUNCTION();
            for (const glm::vec4& plane : planes)
            {
                const glm::vec3 normal{plane.x, plane.y, plane.z};
                const glm::vec3 positive_vertex{
                    normal.x >= 0.0F ? maxs.x : mins.x,
                    normal.y >= 0.0F ? maxs.y : mins.y,
                    normal.z >= 0.0F ? maxs.z : mins.z,
                };

                if (glm::dot(normal, positive_vertex) + plane.w < 0.0F)
                {
                    return false;
                }
            }

            return true;
        }

        void tint_mesh_data(
            RelayCore::render::CpuColorMeshData& mesh_data,
            const glm::vec3& tint,
            const float bias,
            const RelayCore::render::ColorPipelineMode color_pipeline_mode
        )
        {
            for (auto& vertex : mesh_data.vertices)
            {
                const glm::vec3 visual_rgb = glm::clamp((vertex.color * tint) + glm::vec3{bias}, 0.0F, 1.0F);
                vertex.color = RelayCore::render::visual_rgb_for_pipeline(visual_rgb, color_pipeline_mode);
            }
        }

        [[nodiscard]] auto
        local_light_score(const RelayCore::render::LocalLight& light, const glm::vec3& camera_position) -> float
        {
            RELAYCORE_PROFILE_FUNCTION();
            const glm::vec3 delta = light.position - camera_position;
            const float distance_squared = glm::dot(delta, delta);
            const float radius = std::max(light.radius, 0.5F);
            return distance_squared / (radius * radius);
        }

    } // namespace

    auto WorldSceneRenderer::resource_items() const -> std::vector<RelayCore::render::RenderItem>
    {
        RELAYCORE_PROFILE_FUNCTION();
        RelayCore::render::RenderQueue resources;
        const auto add_mesh = [&](const auto& mesh) {
            if (mesh.cpu_data())
                resources.push(mesh, glm::mat4{1});
        };
        for (const auto* mesh :
             {&door_guide_mesh_,
              &bridge_tread_mesh_,
              &panel_mesh_,
              &scientist_thigh_mesh_,
              &scientist_shin_mesh_,
              &scientist_shoe_mesh_,
              &scientist_coat_mesh_,
              &panel_blocked_mesh_,
              &panel_highlight_mesh_,
              &panel_success_mesh_,
              &panel_warning_mesh_,
              &pickup_mesh_,
              &pickup_highlight_mesh_,
              &inspector_usable_mesh_,
              &inspector_door_mesh_,
              &inspector_trigger_mesh_,
              &inspector_solid_mesh_,
              &inspector_hit_mesh_,
              &sweep_,
              &focus_,
              &halo_,
              &emitter_,
              &tracking_,
              &locked_,
              &scorch_,
              &relay_exchange_mesh_,
              &player_shot_mesh_,
              &pellet_mesh_,
              &turret_shot_mesh_,
              &turret_warning_mesh_,
              &fan_frame_mesh_,
              &fan_rotor_mesh_,
              &line_repeater_plate_,
              &line_repeater_arm_,
              &louver_housing_,
              &louver_blade_,
              &dial_needle_,
              &filter_vessel_,
              &catch_debris_,
              &lever_,
              &steam_mesh_,
              &projection_field_, &projection_shadow_, &projection_blank_shadow_,
              &projection_lamp_, &projection_stencil_frame_, &projection_stencil_plate_,
              &projection_probe_body_, &projection_probe_rod_, &suspended_blank_, &receiving_carriage_,
              &shadowgraph_part_, &shadowgraph_template_, &shadowgraph_mount_, &shadowgraph_park_stop_,
              &dust_mesh_,
              &casing_mesh_})
            add_mesh(*mesh);
        const auto add_water_surface = [&](const RelayCore::render::StaticColorMesh& mesh) {
            resources.push(
                mesh,
                glm::mat4{1},
                RelayCore::render::RenderPass::Transparent,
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
                true
            );
        };
        if (breakable_glass_mesh_.cpu_data())
        {
            resources.push(breakable_glass_mesh_, glm::mat4{1}, RelayCore::render::RenderPass::Transparent, nullptr, false);
            for (const auto& mesh : glass_shard_meshes_)
                resources.push(mesh, glm::mat4{1}, RelayCore::render::RenderPass::Transparent, nullptr, false);
            for (const auto& mesh : glass_edge_meshes_)
                add_mesh(mesh);
        }
        if (water_surface_.cpu_data())
            add_water_surface(water_surface_);
        for (const auto& inlet : water_inlet_meshes_)
            add_water_surface(inlet.mesh);
        if (dial_case_.cpu_data())
            dial_finish_.submit(resources, dial_case_, glm::mat4{1});
        if (handwheel_.cpu_data())
            wheel_finish_.submit(resources, handwheel_, glm::mat4{1});
        for (const auto& control : controls_)
        {
            if (!control.body.cpu_data())
                continue;
            control.housing_finish.submit(resources, control.body, glm::mat4{1});
            control.handle_finish.submit(resources, control.handle, glm::mat4{1});
        }
        for (const auto& light : pilot_lights_)
            add_mesh(light);
        for (const auto& mesh : arcs_)
            add_mesh(mesh);
        for (const auto& mesh : containment_meshes_)
            add_mesh(mesh);
        for (const auto& mesh : decal_meshes_)
            add_mesh(mesh);
        for (const auto& mesh : bullet_impact_meshes_)
            add_mesh(mesh);
        for (const auto& mesh : lamp_meshes_)
            add_mesh(mesh);
        if (lamp_meshes_[0].cpu_data()
            && std::ranges::find(environment_, EnvironmentKind::StatusStrip, &EnvironmentEffect::kind)
                   != environment_.end())
            for (const auto emission : {status_amber, status_green})
            {
                resources.push(lamp_meshes_[0], glm::mat4{1});
                resources.items().back().emissive_factor = emission;
            }
        for (const auto& mesh : rover_signal_meshes_)
            add_mesh(mesh);
        for (const auto& chunk : render_chunks_)
            add_mesh(chunk.mesh);
        const auto add_model = [&](const auto& model, const bool hit = false) {
            if (model)
            {
                resources.push(model->mesh, glm::mat4{1}, RelayCore::render::RenderPass::Opaque, &model->texture);
                if (hit)
                    resources.items().back().emissive_factor = actor_hit_emission;
            }
        };
        for (const auto* model :
             {&enemy_model_, &destroyed_enemy_model_, &power_fuse_model_, &turret_model_, &destroyed_turret_model_})
            add_model(*model);
        for (const auto& wheel : rover_wheel_models_)
        {
            add_model(wheel);
            add_model(wheel, true);
        }
        add_model(enemy_model_, true);
        add_model(turret_model_, true);
        const auto add_asset = [&](const auto& asset, const bool hit = false) {
            if (asset)
                for (const auto& part : asset->parts)
                {
                    const auto& surface = asset->materials[part.material];
                    resources.push(
                        asset->meshes[part.mesh],
                        glm::mat4{1},
                        RelayCore::render::RenderPass::Opaque,
                        &surface.base_color,
                        true,
                        surface.normal.cpu_data() ? &surface.normal : nullptr,
                        surface.normal_scale,
                        surface.metallic_roughness,
                        surface.metallic_roughness_map.valid() ? &surface.metallic_roughness_map : nullptr,
                        surface.occlusion.valid() ? &surface.occlusion : nullptr,
                        surface.occlusion_strength,
                        !hit && surface.emissive.valid() ? &surface.emissive : nullptr,
                        hit ? actor_hit_emission : surface.emissive_factor
                    );
                }
        };
        add_asset(service_key_model_);
        add_asset(shotgun_world_model_);
        for (const auto& model : pistol_models_)
            add_asset(model);
        for (const auto& model : shotgun_view_models_)
            add_asset(model);
        for (const auto& model : door_models_)
            add_asset(model);
        for (const auto& model : panel_models_)
            add_asset(model);
        for (const auto& model : containment_models_)
            add_asset(model);
        for (const auto& model : shooter_models_)
            add_asset(model);
        add_asset(shooter_models_[0], true);
        for (const auto& prop : props_)
        {
            if (prop.asset)
                add_asset(prop.asset);
            else
                add_model(prop.model);
        }
        return {resources.items().begin(), resources.items().end()};
    }

    void WorldSceneRenderer::initialize(
        const PreparedWorldSceneData& scene_data,
        RelayCore::render::StaticModelCache& models,
        const TurretAssets turret_assets
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        static_prop_draws_.clear();
        static_prop_triangles_ = 0;
        props_.clear();
        viewmodel_motion_ = {};
        panel_presentations_ = scene_data.panel_presentations;
        pickup_surfaces_ = scene_data.pickup_surfaces;
        enemy_model_.reset();
        rover_wheel_models_ = {};
        destroyed_enemy_model_.reset();
        power_fuse_model_.reset();
        service_key_model_.reset();
        turret_model_.reset();
        destroyed_turret_model_.reset();
        containment_models_ = {};
        shooter_models_ = {};
        if (scene_data.has_containment)
        {
            const std::array paths{
                "models/guardian_body.rcmodel",
                "models/guardian_arm.rcmodel",
                "models/containment_grip.rcmodel",
                "models/containment_ram.rcmodel",
                "models/limiter_cassette.rcmodel"
            };
            for (std::size_t i = 0; i < paths.size(); ++i)
                containment_models_[i] =
                    models.load(RelayCore::core::asset_path(paths[i]), RelayCore::render::TextureEncoding::srgb);
        }
        if (scene_data.has_shooters)
        {
            shooter_models_[0] = models.load(
                RelayCore::core::asset_path("models/mobile_shooter.rcmodel"),
                RelayCore::render::TextureEncoding::srgb
            );
            shooter_models_[1] = models.load(
                RelayCore::core::asset_path("models/mobile_shooter_destroyed.rcmodel"),
                RelayCore::render::TextureEncoding::srgb
            );
        }
        if (scene_data.has_enemies)
        {
            const auto encoding = scene_data.color_pipeline_mode == RelayCore::render::ColorPipelineMode::hardware_srgb
                                      ? RelayCore::render::TextureEncoding::srgb
                                      : RelayCore::render::TextureEncoding::linear;
            std::array<std::filesystem::path, 6> paths;
            paths.front() = RelayCore::core::asset_path("models/security_rover_body.obj");
            for (std::size_t i = 0; i < rover_wheel_models_.size(); ++i)
                paths[i + 1] = RelayCore::core::asset_path("models/security_rover_wheel_" + std::to_string(i) + ".obj");
            paths.back() = RelayCore::core::asset_path("models/security_rover_destroyed.obj");
            auto rover =
                models.load_obj_group(paths, RelayCore::core::asset_path("models/security_rover.bmp"), encoding);
            enemy_model_ = std::move(rover.front());
            for (std::size_t i = 0; i < rover_wheel_models_.size(); ++i)
                rover_wheel_models_[i] = std::move(rover[i + 1]);
            destroyed_enemy_model_ = std::move(rover.back());
        }
        if (turret_assets == TurretAssets::Preload)
            turret_model_ = models.load(
                RelayCore::core::asset_path("models/security_turret.obj"),
                RelayCore::core::asset_path("models/security_turret.bmp"),
                scene_data.color_pipeline_mode == RelayCore::render::ColorPipelineMode::hardware_srgb
                    ? RelayCore::render::TextureEncoding::srgb
                    : RelayCore::render::TextureEncoding::linear
            );
        service_key_model_ = models.load(
            RelayCore::core::asset_path("models/service_key.rcmodel"),
            RelayCore::render::TextureEncoding::srgb
        );
        const std::array door_paths{"models/door_lift.rcmodel", "models/door_slide.rcmodel"};
        for (std::size_t index = 0; index < door_paths.size(); ++index)
            door_models_[index] =
                models.load(RelayCore::core::asset_path(door_paths[index]), RelayCore::render::TextureEncoding::srgb);
        const std::array panel_paths{
            "models/panel_door.rcmodel",
            "models/panel_isolator.rcmodel",
            "models/panel_start.rcmodel",
            "models/panel_instrument.rcmodel"
        };
        for (std::size_t index = 0; index < panel_paths.size(); ++index)
            panel_models_[index] =
                models.load(RelayCore::core::asset_path(panel_paths[index]), RelayCore::render::TextureEncoding::srgb);
        power_fuse_model_ = models.load(
            RelayCore::core::asset_path("models/power_fuse.obj"),
            RelayCore::core::asset_path("models/power_fuse.bmp"),
            scene_data.color_pipeline_mode == RelayCore::render::ColorPipelineMode::hardware_srgb
                ? RelayCore::render::TextureEncoding::srgb
                : RelayCore::render::TextureEncoding::linear
        );
        if (turret_assets == TurretAssets::Preload)
            destroyed_turret_model_ = models.load(
                RelayCore::core::asset_path("models/security_turret_destroyed.obj"),
                RelayCore::core::asset_path("models/security_turret_destroyed.bmp"),
                scene_data.color_pipeline_mode == RelayCore::render::ColorPipelineMode::hardware_srgb
                    ? RelayCore::render::TextureEncoding::srgb
                    : RelayCore::render::TextureEncoding::linear
            );
        shotgun_world_model_ = models.load(
            RelayCore::core::asset_path("models/shotgun_world.rcmodel"),
            RelayCore::render::TextureEncoding::srgb
        );
        const std::array pistol_paths{"models/pistol_frame.rcmodel", "models/pistol_slide.rcmodel"};
        std::size_t pistol_part_count = 0;
        for (std::size_t index = 0; index < pistol_paths.size(); ++index)
        {
            pistol_models_[index] =
                models.load(RelayCore::core::asset_path(pistol_paths[index]), RelayCore::render::TextureEncoding::srgb);
            pistol_part_count += pistol_models_[index]->parts.size();
        }
        pistol_viewmodel_.clear();
        // Three flash streaks and one ejected case can overlap.
        constexpr std::size_t transient_parts = 4;
        pistol_viewmodel_.reserve(pistol_part_count + transient_parts);
        const std::array shotgun_view_paths{"models/shotgun_view_body.rcmodel", "models/shotgun_view_pump.rcmodel"};
        std::size_t shotgun_part_count = 0;
        for (std::size_t index = 0; index < shotgun_view_paths.size(); ++index)
        {
            shotgun_view_models_[index] = models.load(
                RelayCore::core::asset_path(shotgun_view_paths[index]),
                RelayCore::render::TextureEncoding::srgb
            );
            shotgun_part_count += shotgun_view_models_[index]->parts.size();
        }
        shotgun_viewmodel_.clear();
        shotgun_viewmodel_.reserve(shotgun_part_count + transient_parts);
        RelayCore::render::StaticModelCache::NativeTextureBatch prop_textures;
        for (const auto& prop : scene_data.props)
        {
            const auto encoding = scene_data.color_pipeline_mode == RelayCore::render::ColorPipelineMode::hardware_srgb
                                      ? RelayCore::render::TextureEncoding::srgb
                                      : RelayCore::render::TextureEncoding::linear;
            if (prop.model.extension() == ".rcmodel")
            {
                props_.push_back(
                    {{}, prop.transform, models.load(prop.model, encoding, &prop_textures), prop.casts_shadow}
                );
                continue;
            }
            props_.push_back(
                {models.load(
                     prop.model,
                     prop.texture,
                     scene_data.color_pipeline_mode == RelayCore::render::ColorPipelineMode::hardware_srgb
                         ? RelayCore::render::TextureEncoding::srgb
                         : RelayCore::render::TextureEncoding::linear
                 ),
                 prop.transform,
                 {},
                 prop.casts_shadow}
            );
        }
        // Static prop materials and world transforms last for the installed scene.
        for (const auto& prop : props_)
        {
            if (prop.asset)
            {
                for (const auto& part : prop.asset->parts)
                {
                    const auto& mesh = prop.asset->meshes[part.mesh];
                    const auto& surface = prop.asset->materials[part.material];
                    static_prop_draws_.push(
                        mesh,
                        prop.transform * part.transform,
                        RelayCore::render::RenderPass::Opaque,
                        &surface.base_color,
                        true,
                        surface.normal.cpu_data() ? &surface.normal : nullptr,
                        surface.normal_scale,
                        surface.metallic_roughness,
                        surface.metallic_roughness_map.valid() ? &surface.metallic_roughness_map : nullptr,
                        surface.occlusion.valid() ? &surface.occlusion : nullptr,
                        surface.occlusion_strength,
                        surface.emissive.valid() ? &surface.emissive : nullptr,
                        surface.emissive_factor,
                        prop.casts_shadow
                    );
                    static_prop_triangles_ += static_cast<std::uint32_t>(mesh.index_count() / 3);
                }
                continue;
            }
            static_prop_draws_
                .push(prop.model->mesh, prop.transform, RelayCore::render::RenderPass::Opaque, &prop.model->texture);
            static_prop_draws_.items().back().casts_shadow = prop.casts_shadow;
            static_prop_triangles_ += static_cast<std::uint32_t>(prop.model->mesh.index_count() / 3);
        }
        for (auto& item : static_prop_draws_.items())
            item.previous_model_matrix = item.model_matrix;
        RelayCore::render::CpuColorMeshData door_mesh_data = RelayCore::render::make_color_box_mesh_data();
        RelayCore::render::CpuColorMeshData pickup_mesh_data = RelayCore::render::make_color_box_mesh_data();
        RelayCore::render::CpuColorMeshData pickup_highlight_mesh_data = RelayCore::render::make_color_box_mesh_data();
        RelayCore::render::CpuColorMeshData inspector_usable_mesh_data = RelayCore::render::make_color_box_mesh_data();
        RelayCore::render::CpuColorMeshData inspector_door_mesh_data = RelayCore::render::make_color_box_mesh_data();
        RelayCore::render::CpuColorMeshData inspector_trigger_mesh_data = RelayCore::render::make_color_box_mesh_data();
        RelayCore::render::CpuColorMeshData inspector_solid_mesh_data = RelayCore::render::make_color_box_mesh_data();
        RelayCore::render::CpuColorMeshData inspector_hit_mesh_data = RelayCore::render::make_color_box_mesh_data();
        RelayCore::render::CpuColorMeshData player_shot_mesh_data = RelayCore::render::make_color_box_mesh_data();
        RelayCore::render::CpuColorMeshData pellet_mesh_data = RelayCore::render::make_color_box_mesh_data();
        RelayCore::render::CpuColorMeshData turret_shot_mesh_data = RelayCore::render::make_color_box_mesh_data();

        const auto tint = [&scene_data](auto& mesh, const glm::vec3& multiplier, const float bias) {
            tint_mesh_data(mesh, multiplier, bias, scene_data.color_pipeline_mode);
        };
        for (auto& vertex : door_mesh_data.vertices)
        {
            vertex.color =
                RelayCore::render::visual_rgb_for_pipeline({0.24F, 0.28F, 0.26F}, scene_data.color_pipeline_mode);
            vertex.material_kind = static_cast<float>(RelayCore::SurfaceMaterial::Metal);
        }
        tint(pickup_mesh_data, {0.52F, 1.82F, 1.90F}, 0.06F);
        tint(pickup_highlight_mesh_data, {0.86F, 2.20F, 2.30F}, 0.14F);
        tint(inspector_usable_mesh_data, {2.25F, 1.82F, 0.62F}, 0.12F);
        tint(inspector_door_mesh_data, {0.62F, 2.08F, 2.28F}, 0.10F);
        tint(inspector_trigger_mesh_data, {2.28F, 0.92F, 0.58F}, 0.08F);
        tint(inspector_solid_mesh_data, {1.18F, 1.55F, 2.18F}, 0.08F);
        tint(inspector_hit_mesh_data, {2.60F, 2.60F, 2.60F}, 0.16F);
        tint(player_shot_mesh_data, {2.4F, 1.9F, 0.85F}, 0.20F);
        tint(pellet_mesh_data, {1.6F, 1.5F, 1.3F}, 0.10F);
        tint(turret_shot_mesh_data, {2.5F, 0.75F, 0.35F}, 0.10F);
        for (auto* mesh : {&player_shot_mesh_data, &pellet_mesh_data, &turret_shot_mesh_data})
            for (auto& vertex : mesh->vertices)
                vertex.material_kind = static_cast<float>(RelayCore::surface_material_count() + 2);

        door_guide_mesh_.initialize(door_mesh_data);
        for (auto& vertex : door_mesh_data.vertices)
        {
            vertex.color =
                RelayCore::render::visual_rgb_for_pipeline({.53F, .58F, .56F}, scene_data.color_pipeline_mode);
            vertex.material_kind = static_cast<float>(RelayCore::SurfaceMaterial::PlatformTop);
        }
        bridge_tread_mesh_.initialize(door_mesh_data);
        pickup_mesh_.initialize(pickup_mesh_data);
        pickup_highlight_mesh_.initialize(pickup_highlight_mesh_data);
        inspector_usable_mesh_.initialize(inspector_usable_mesh_data);
        inspector_door_mesh_.initialize(inspector_door_mesh_data);
        inspector_trigger_mesh_.initialize(inspector_trigger_mesh_data);
        inspector_solid_mesh_.initialize(inspector_solid_mesh_data);
        inspector_hit_mesh_.initialize(inspector_hit_mesh_data);
        // Small fragments need visible facets even against unlit panels. Keep them below tracer brightness.
        auto fragment = RelayCore::render::make_color_box_mesh_data();
        for (auto& vertex : fragment.vertices)
        {
            const auto brass = vertex.position.y > 0 ? glm::vec3{.60F, .40F, .18F} : glm::vec3{.31F, .18F, .08F};
            vertex.color = RelayCore::render::visual_rgb_for_pipeline(brass, scene_data.color_pipeline_mode);
            vertex.material_kind = static_cast<float>(RelayCore::surface_material_count() + 2);
        }
        casing_mesh_.initialize(fragment);
        for (auto& vertex : fragment.vertices)
        {
            const float shade = vertex.position.z > 0 ? .35F : .53F;
            vertex.color = RelayCore::render::visual_rgb_for_pipeline(
                {shade, shade * .95F, shade * .86F},
                scene_data.color_pipeline_mode
            );
            if (vertex.position.z > 0)
            {
                vertex.position.x *= .35F;
                vertex.position.y *= .6F;
            }
        }
        dust_mesh_.initialize(fragment);
        if (std::ranges::any_of(scene_data.props, [](const auto& prop) {
                return prop.model.filename() == "countercurrent_hall.rcmodel";
            }))
        {
            initialize_discharge(scene_data.color_pipeline_mode);
            relay_exchange_mesh_.initialize(make_relay_exchange_mesh());
        }
        player_shot_mesh_.initialize(player_shot_mesh_data);
        pellet_mesh_.initialize(pellet_mesh_data);
        for (std::size_t material = 0; material < bullet_impact_meshes_.size(); ++material)
        {
            RelayCore::render::CpuColorMeshData mark;
            if (material == 3)
            {
                const auto finish = [&](glm::vec3 rgb) {
                    return RelayCore::render::visual_rgb_for_pipeline(rgb,scene_data.color_pipeline_mode);
                };
                const auto chip = finish({.77F,.87F,.89F});
                const auto fracture = finish({.47F,.62F,.67F});
                const auto vertex = [&](glm::vec2 p, glm::vec3 rgb) {
                    mark.vertices.push_back({{p,0},rgb,{0,0,1},static_cast<float>(RelayCore::SurfaceMaterial::Matte)});
                };
                const auto line = [&](glm::vec2 a, glm::vec2 b, float thickness, glm::vec3 rgb) {
                    const auto d = b-a;
                    const auto n = glm::normalize(glm::vec2{-d.y,d.x}) * thickness * .5F;
                    const auto first = static_cast<std::uint32_t>(mark.vertices.size());
                    vertex(a-n,rgb); vertex(b-n,rgb); vertex(b+n,rgb); vertex(a+n,rgb);
                    mark.indices.insert(mark.indices.end(),{first,first+1,first+2,first,first+2,first+3});
                };
                // Asymmetric laminated-glass spall: chipped core, interrupted circumferential
                // cracks, long uneven radial fractures, and shorter branching cracks.
                constexpr int rays = 11;
                const auto point = [](int i, float radius, float offset=0.F) {
                    const float a = i * 6.2831853F / rays + .27F * std::sin(i*4.1F)+offset;
                    return glm::vec2{std::cos(a),std::sin(a)}*radius;
                };
                for (int i=0;i<rays;++i)
                {
                    const auto a = point(i,.065F+.033F*std::sin(i*7.1F));
                    const auto b = point((i+1)%rays,.065F+.033F*std::sin(((i+1)%rays)*7.1F));
                    const auto first=static_cast<std::uint32_t>(mark.vertices.size());
                    vertex({},chip);vertex(a,chip);vertex(b,chip);
                    mark.indices.insert(mark.indices.end(),{first,first+1,first+2});
                    const float reach=.37F+.55F*std::abs(std::sin(i*3.7F+.4F));
                    const auto near=point(i,reach*.23F,.12F*std::sin(i*5.2F));
                    const auto mid=point(i,reach*.61F,-.13F*std::cos(i*4.2F));
                    const auto end=point(i,reach,.18F*std::cos(i*2.7F));
                    line(a,near,.023F,chip);line(near,mid,.015F,fracture);line(mid,end,.009F,fracture);
                    if (i%2==0)
                        line(near,point(i,reach*.57F,.35F),.011F,fracture);
                    if (i%4!=2)
                        line(point(i,.12F+.035F*std::cos(i)),point((i+1)%rays,.15F),.019F,chip);
                    if (i%3!=0)
                        line(point(i,.26F+.05F*std::sin(i)),point((i+1)%rays,.29F),.011F,fracture);
                    if (i%3==0)
                        line(mid,point(i,reach*.79F,-.34F),.008F,fracture);
                    // Tiny uneven bright flakes clustered at the impact, rather than a painted dot.
                    const auto ca=point(i,.105F+.018F*std::sin(i*3.8F),.09F);
                    const auto cb=point(i,.19F+.031F*std::cos(i*5.2F),-.06F);
                    const auto cc=point(i,.10F,.21F);
                    const auto flake=static_cast<std::uint32_t>(mark.vertices.size());
                    vertex(ca,chip);vertex(cb,fracture);vertex(cc,chip);
                    mark.indices.insert(mark.indices.end(),{flake,flake+1,flake+2});
                }
                bullet_impact_meshes_[material].initialize(std::move(mark));
                continue;
            }
            const auto core =
                RelayCore::render::visual_rgb_for_pipeline({0.025F, 0.023F, 0.021F}, scene_data.color_pipeline_mode);
            const auto rim = RelayCore::render::visual_rgb_for_pipeline(
                material == 3   ? glm::vec3{.68F, .82F, .87F}
                : material == 2 ? glm::vec3{.61F, .39F, .19F}
                : material == 0 ? glm::vec3{0.38F, 0.35F, 0.31F}
                                : glm::vec3{0.16F, 0.15F, 0.13F},
                scene_data.color_pipeline_mode
            );
            mark.vertices.push_back({{0, 0, 0}, core, {0, 0, 1}, static_cast<float>(RelayCore::SurfaceMaterial::Matte)}
            );
            for (int ring = 0; ring < 2; ++ring)
                for (int i = 0; i < 12; ++i)
                {
                    const float angle = static_cast<float>(i) * 6.2831853F / 12;
                    const float radius = ring == 0 ? 0.42F : 0.88F + 0.12F * std::sin(static_cast<float>(i) * 2.7F);
                    mark.vertices.push_back(
                        {{radius * std::cos(angle), radius * std::sin(angle), 0},
                         ring == 0 ? core : rim,
                         {0, 0, 1},
                         static_cast<float>(RelayCore::SurfaceMaterial::Matte)}
                    );
                }
            for (std::uint32_t i = 0; i < 12; ++i)
            {
                const auto next = (i + 1) % 12;
                mark.indices.insert(
                    mark.indices.end(),
                    {0, 1 + i, 1 + next, 1 + i, 13 + i, 13 + next, 1 + i, 13 + next, 1 + next}
                );
            }
            bullet_impact_meshes_[material].initialize(mark);
        }
        turret_shot_mesh_.initialize(turret_shot_mesh_data);
        constexpr glm::vec3 warning{.9F, .3F, .08F};
        constexpr std::array<glm::vec3, 3> containment_colors{{warning, warning, {.2F, .8F, .3F}}};
        for (std::size_t i = 0; i < containment_meshes_.size(); ++i)
        {
            auto mesh = i == 0 ? make_strike_disc() : RelayCore::render::make_color_box_mesh_data();
            for (auto& vertex : mesh.vertices)
            {
                vertex.color =
                    RelayCore::render::visual_rgb_for_pipeline(containment_colors[i], scene_data.color_pipeline_mode);
                vertex.material_kind = static_cast<float>(RelayCore::SurfaceMaterial::Metal);
            }
            containment_meshes_[i].initialize(mesh);
        }
        initialize_prop_meshes(scene_data.color_pipeline_mode);
        environment_ = scene_data.environment;
        initialize_environment_meshes(scene_data.color_pipeline_mode);
        glass_color_pipeline_ = scene_data.color_pipeline_mode;
        environment_puffs_.reserve(environment_.size() * 12);

        render_chunks_.clear();
        render_chunks_.reserve(scene_data.blockout.chunks.size());
        local_lights_ = scene_data.local_lights;
        ambient_volume_ = scene_data.ambient_volume;
        ambient_volume_stop_target_ = scene_data.ambient_volume_stop_target;
        irradiance_ = scene_data.irradiance;
        reflection_ = scene_data.reflection;
        authoring_warnings_ = scene_data.authoring_warnings;

        for (const auto& chunk_data : scene_data.blockout.chunks)
        {
            RenderChunk chunk{};
            chunk.mesh.initialize(chunk_data.mesh);
            chunk.mins = chunk_data.mins;
            chunk.maxs = chunk_data.maxs;
            chunk.triangle_count = chunk_data.triangle_count;
            chunk.transparent = chunk_data.transparent;
            chunk.casts_directional_shadow = chunk_data.casts_directional_shadow;
            render_chunks_.push_back(std::move(chunk));
        }
        diagnostics_.total_solids = scene_data.total_solids;
        diagnostics_.total_chunks = static_cast<std::uint32_t>(render_chunks_.size());
        diagnostics_.opaque_total_chunks = static_cast<std::uint32_t>(std::count_if(
            render_chunks_.begin(),
            render_chunks_.end(),
            [](const RenderChunk& chunk) {
                return !chunk.transparent;
            }
        ));
        diagnostics_.transparent_total_chunks = diagnostics_.total_chunks - diagnostics_.opaque_total_chunks;
        diagnostics_.visible_solids = static_cast<std::uint32_t>(render_chunks_.size());
        diagnostics_.visible_chunks = static_cast<std::uint32_t>(render_chunks_.size());
        diagnostics_.opaque_visible_chunks = diagnostics_.opaque_total_chunks;
        diagnostics_.transparent_visible_chunks = diagnostics_.transparent_total_chunks;
        diagnostics_.draw_calls = diagnostics_.visible_solids;
        diagnostics_.opaque_draw_calls = diagnostics_.opaque_visible_chunks;
        diagnostics_.transparent_draw_calls = diagnostics_.transparent_visible_chunks;
        diagnostics_.triangles = scene_data.blockout.total_triangles;
        diagnostics_.total_render_lights = static_cast<std::uint32_t>(local_lights_.size());
        diagnostics_.active_local_light_budget = static_cast<std::uint32_t>(kMaxActiveLocalLights);
        diagnostics_.local_light_count =
            static_cast<std::uint32_t>(std::min(local_lights_.size(), kMaxActiveLocalLights));
    }

    void WorldSceneRenderer::shutdown() noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        render_queue_.clear();
        shadow_casters_.clear();
        transparent_submissions_.clear();
        render_chunks_.clear();
        render_chunks_.shrink_to_fit();
        static_prop_draws_ = {};
        static_prop_triangles_ = 0;
        props_.clear();
        viewmodel_motion_ = {};
        enemy_model_.reset();
        rover_wheel_models_ = {};
        destroyed_enemy_model_.reset();
        power_fuse_model_.reset();
        shotgun_world_model_.reset();
        shotgun_viewmodel_.clear();
        shotgun_view_models_ = {};
        pistol_viewmodel_.clear();
        pistol_models_ = {};
        service_key_model_.reset();
        turret_model_.reset();
        destroyed_turret_model_.reset();

        door_guide_mesh_ = RelayCore::render::StaticColorMesh{};
        bridge_tread_mesh_ = {};
        water_surface_ = {};
        breakable_glass_mesh_ = {};
        glass_shard_meshes_ = {};
        glass_edge_meshes_ = {};
        water_inlet_meshes_.clear();
        catch_debris_ = {};
        door_models_ = {};
        panel_models_ = {};
        controls_ = {};
        dial_finish_ = {};
        wheel_finish_ = {};
        pilot_lights_ = {};
        panel_presentations_.clear();
        pickup_surfaces_.clear();
        panel_mesh_ = RelayCore::render::StaticColorMesh{};
        scientist_thigh_mesh_ = RelayCore::render::StaticColorMesh{};
        scientist_shin_mesh_ = RelayCore::render::StaticColorMesh{};
        scientist_shoe_mesh_ = RelayCore::render::StaticColorMesh{};
        scientist_coat_mesh_ = RelayCore::render::StaticColorMesh{};
        panel_blocked_mesh_ = RelayCore::render::StaticColorMesh{};
        panel_highlight_mesh_ = RelayCore::render::StaticColorMesh{};
        panel_success_mesh_ = RelayCore::render::StaticColorMesh{};
        panel_warning_mesh_ = RelayCore::render::StaticColorMesh{};
        pickup_mesh_ = RelayCore::render::StaticColorMesh{};
        pickup_highlight_mesh_ = RelayCore::render::StaticColorMesh{};
        inspector_usable_mesh_ = RelayCore::render::StaticColorMesh{};
        inspector_door_mesh_ = RelayCore::render::StaticColorMesh{};
        inspector_trigger_mesh_ = RelayCore::render::StaticColorMesh{};
        inspector_solid_mesh_ = RelayCore::render::StaticColorMesh{};
        inspector_hit_mesh_ = RelayCore::render::StaticColorMesh{};
        sweep_ = {};
        focus_ = {};
        halo_ = {};
        emitter_ = {};
        tracking_ = {};
        locked_ = {};
        scorch_ = {};
        relay_exchange_mesh_ = {};
        arcs_ = {};
        player_shot_mesh_ = RelayCore::render::StaticColorMesh{};
        dust_mesh_ = {};
        casing_mesh_ = {};
        pellet_mesh_ = RelayCore::render::StaticColorMesh{};
        bullet_impact_meshes_ = {};
        glass_crack_geometry_ = {};
        glass_stress_haze_ = {};
        glass_mark_cache_.clear();
        turret_shot_mesh_ = RelayCore::render::StaticColorMesh{};
        turret_warning_mesh_ = RelayCore::render::StaticColorMesh{};
        rover_signal_meshes_ = {};
        shooter_models_ = {};
        containment_models_ = {};
        local_lights_.clear();
        irradiance_.reset();
        reflection_.reset();
        environment_.clear();
        environment_puffs_.clear();
        fan_frame_mesh_ = {};
        fan_rotor_mesh_ = {};
        line_repeater_plate_ = {};
        line_repeater_arm_ = {};
        louver_housing_ = {};
        louver_blade_ = {};
        dial_case_ = {};
        dial_needle_ = {};
        filter_vessel_ = {};
        lever_ = {};
        handwheel_ = {};
        steam_mesh_ = {};
        for (auto* mesh : {&projection_field_, &projection_shadow_, &projection_blank_shadow_,
                           &projection_lamp_, &projection_stencil_frame_, &projection_stencil_plate_,
                           &projection_probe_body_, &projection_probe_rod_, &suspended_blank_, &receiving_carriage_,
                           &shadowgraph_part_, &shadowgraph_template_, &shadowgraph_mount_, &shadowgraph_park_stop_})
            *mesh = {};
        for (auto& mesh : containment_meshes_)
            mesh = {};
        for (auto& mesh : decal_meshes_)
            mesh = {};
        for (auto& mesh : lamp_meshes_)
            mesh = {};
        active_local_lights_.clear();
        authoring_warnings_.clear();
        diagnostics_ = {};
    }

    void WorldSceneRenderer::render(
        RelayCore::Renderer& renderer,
        const RelayCore::render::PerspectiveCamera& camera,
        const float scene_time_seconds,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const RelayCore::gameplay::RuntimeTurret> turrets,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const int focused_usable_index,
        const RelayCore::render::InspectorDiagnostics& inspector,
        const bool inspector_visible,
        const std::span<const std::string> activated_targets,
        const ScientistPose& scientist,
        const std::span<const EnvironmentEffect> environment,
        const std::span<const RuntimeEnemy> enemies,
        const RelayCore::gameplay::PlayerCombatState* player_combat,
        const std::span<const RelayCore::gameplay::CombatShotTrace> pellet_traces,
        const ContainmentEncounter* containment,
        const std::span<const BulletImpactMark> bullet_impact_marks,
        const Discharge& discharge,
        const RelayExchangeFeedback& relay_exchange
    )
    {
        prepare_render_queue(
            camera,
            scene_time_seconds,
            doors,
            turrets,
            usables,
            focused_usable_index,
            inspector,
            inspector_visible,
            activated_targets,
            scientist,
            environment,
            enemies,
            player_combat,
            pellet_traces,
            containment,
            bullet_impact_marks,
            discharge,
            relay_exchange
        );
        const bool ambient_restored =
            !ambient_volume_stop_target_.empty()
            && std::ranges::find(activated_targets, ambient_volume_stop_target_) != activated_targets.end();
        renderer.set_local_lights(
            active_local_lights_,
            ambient_restored ? RelayCore::render::AmbientVolume{} : ambient_volume_
        );
        renderer.set_irradiance_probes(irradiance_);
        renderer.set_reflection_probe(reflection_);
        renderer.draw_render_queue(render_queue_.items(), shadow_casters_.items());
    }

    void WorldSceneRenderer::render_glass_damage(std::span<const BulletImpactMark> marks)
    {
        using namespace RelayCore::render;
        using WorldObjectKind = RelayCore::physics::WorldObjectKind;
        const auto glass = [](const auto& mark) { return mark.glass_bounds.has_value(); };
        const auto equal = [](const auto& a,const auto& b) {
            return a.hit.object==b.hit.object && a.hit.position==b.hit.position
                && a.hit.normal==b.hit.normal && a.radius==b.radius
                && a.glass_bounds->mins==b.glass_bounds->mins && a.glass_bounds->maxs==b.glass_bounds->maxs;
        };
        // Recreate only when a contact changes. Vulkan's immutable mesh cache
        // already retires expired buffers by their last-use/upload timeline.
        std::vector<BulletImpactMark> current;
        std::ranges::copy_if(marks,std::back_inserter(current),glass);
        if (!std::ranges::equal(current,glass_mark_cache_,equal))
        {
            CpuColorMeshData cracks,haze;
            const auto& pattern=*bullet_impact_meshes_[3].cpu_data();
            const auto shade=[&](glm::vec3 c){return visual_rgb_for_pipeline(c,glass_color_pipeline_);};
            for (const auto& mark : current)
            {
                const auto normal=mark.hit.normal;
                const auto tangent=glm::normalize(glm::cross(std::abs(normal.y)<.9F?glm::vec3{0,1,0}:glm::vec3{1,0,0},normal));
                const auto bitangent=glm::cross(normal,tangent);
                const float angle=glm::dot(mark.hit.position,glm::vec3{17,23,31});
                const auto x=(tangent*std::cos(angle)+bitangent*std::sin(angle))*mark.radius;
                const auto y=(bitangent*std::cos(angle)-tangent*std::sin(angle))*mark.radius;
                for (float side : {1.F,-1.F})
                    for (std::size_t i=0;i<pattern.indices.size();i+=3)
                    {
                        std::array<ColorVertex,3> triangle;
                        for (int k=0;k<3;++k)
                        {
                            auto vertex=pattern.vertices[pattern.indices[i+k]];
                            vertex.position=mark.hit.position+x*vertex.position.x+y*vertex.position.y+normal*(.0025F*side);
                            vertex.normal=normal*side;
                            triangle[k]=vertex;
                        }
                        if (side<0)
                            std::swap(triangle[1],triangle[2]);
                        GlassCracks::clipped_triangle(cracks,triangle,*mark.glass_bounds,GlassCracks::normal_axis(normal));
                    }
            }
            const auto strip=[&](CpuColorMeshData& mesh,const BulletImpactMark& mark,
                                const GlassCracks::Branch& branch,float width,glm::vec3 color,float material,
                                float side,float offset) {
                const auto normal=mark.hit.normal*side;
                const auto across=glm::normalize(glm::cross(normal,branch.end-branch.start))*width*.5F;
                const auto a=branch.start+normal*offset,b=branch.end+normal*offset;
                const ColorVertex v0{a-across,color,normal,material},v1{b-across,color,normal,material},
                                  v2{b+across,color,normal,material},v3{a+across,color,normal,material};
                const auto axis=GlassCracks::normal_axis(normal);
                GlassCracks::clipped_triangle(mesh,{v0,v1,v2},*mark.glass_bounds,axis);
                GlassCracks::clipped_triangle(mesh,{v0,v2,v3},*mark.glass_bounds,axis);
            };
            for (std::size_t i=0;i<current.size();++i)
            {
                const auto& first=current[i];
                if (first.hit.object.kind!=WorldObjectKind::GlassPane)
                    continue;
                const auto second=std::ranges::find_if(current.begin()+i+1,current.end(),[&](const auto& mark){
                    return mark.hit.object==first.hit.object;
                });
                if (second==current.end())
                    continue;
                for (const auto& branch : GlassCracks::progressive_branches(first,*second))
                {
                    for (const float side : {1.F,-1.F})
                        strip(cracks,first,branch,branch.width,shade({.55F,.66F,.68F}),
                              static_cast<float>(RelayCore::SurfaceMaterial::Matte),side,.0028F);
                    // Only local stress paths become hazy, not an arbitrary solid white pane.
                    strip(haze,first,branch,.012F,shade({.65F,.72F,.73F}),
                          static_cast<float>(RelayCore::SurfaceMaterial::Glass),1.F,.001F);
                }
            }
            glass_mark_cache_=std::move(current);
            if (!cracks.indices.empty())
                glass_crack_geometry_.initialize(std::move(cracks));
            else
                glass_crack_geometry_={};
            if (!haze.indices.empty())
                glass_stress_haze_.initialize(std::move(haze));
            else
                glass_stress_haze_={};
        }
        const auto submit=[&](const auto& mesh,RenderPass pass) {
            if (!mesh.cpu_data())
                return;
            render_queue_.push(mesh,glm::mat4{1},pass,nullptr,false);
            render_queue_.items().back().casts_shadow=false;
            record_render_draw(pass,static_cast<std::uint32_t>(mesh.index_count()/3));
        };
        submit(glass_crack_geometry_,RenderPass::Opaque);
        submit(glass_stress_haze_,RenderPass::Transparent);
    }

    void WorldSceneRenderer::prepare_render_queue(
        const RelayCore::render::PerspectiveCamera& camera,
        const float scene_time_seconds,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const RelayCore::gameplay::RuntimeTurret> turrets,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const int focused_usable_index,
        const RelayCore::render::InspectorDiagnostics& inspector,
        const bool inspector_visible,
        const std::span<const std::string> activated_targets,
        const ScientistPose& scientist,
        const std::span<const EnvironmentEffect> environment,
        const std::span<const RuntimeEnemy> enemies,
        const RelayCore::gameplay::PlayerCombatState* player_combat,
        const std::span<const RelayCore::gameplay::CombatShotTrace> pellet_traces,
        const ContainmentEncounter* containment,
        const std::span<const BulletImpactMark> bullet_impact_marks,
        const Discharge& discharge,
        const RelayExchangeFeedback& relay_exchange
    )
    {
        RELAYCORE_PROFILE_ZONE_N("WorldSceneRenderer::render");
        if (!turrets.empty() && (!turret_model_ || !destroyed_turret_model_))
            throw std::logic_error("Turret render items require preloaded turret assets");

        diagnostics_.visible_solids = 0;
        diagnostics_.visible_chunks = 0;
        diagnostics_.culled_chunks = 0;
        diagnostics_.opaque_visible_chunks = 0;
        diagnostics_.transparent_visible_chunks = 0;
        const auto static_prop_count = static_prop_draws_.items().size();
        diagnostics_.draw_calls = static_cast<std::uint32_t>(static_prop_count);
        diagnostics_.opaque_draw_calls = diagnostics_.draw_calls;
        diagnostics_.overlay_draw_calls = 0;
        diagnostics_.transparent_draw_calls = 0;
        diagnostics_.door_draw_calls = 0;
        diagnostics_.usable_draw_calls = 0;
        diagnostics_.highlight_draw_calls = 0;
        diagnostics_.feedback_draw_calls = 0;
        diagnostics_.inspector_draw_calls = 0;
        diagnostics_.inspector_marker_draw_calls = 0;
        diagnostics_.triangles = static_prop_triangles_;
        diagnostics_.opaque_triangles = static_prop_triangles_;
        diagnostics_.overlay_triangles = 0;
        diagnostics_.transparent_triangles = 0;
        diagnostics_.local_light_count = 0;
        render_queue_ = static_prop_draws_;
        shadow_casters_.clear();
        transparent_submissions_.clear();
        render_queue_.reserve(
            render_chunks_.size() + static_prop_count + doors.size() + turrets.size() + enemies.size()
            + (usables.size() * 3)
        );
        shadow_casters_.reserve(
            render_chunks_.size() + props_.size() + doors.size() + turrets.size() + enemies.size() + usables.size() * 2
        );
        transparent_submissions_.reserve(
            render_chunks_.size() + (environment.empty() ? environment_.size() : environment.size()) * 12
        );

        frustum_planes_ = extract_frustum_planes(camera.view_projection_matrix());
        {
            RELAYCORE_PROFILE_ZONE_N("WorldSceneRenderer::draw_visible_blockout_chunks");
            for (const RenderChunk& chunk : render_chunks_)
            {
                if (!aabb_intersects_frustum(frustum_planes_, chunk.mins, chunk.maxs))
                {
                    ++diagnostics_.culled_chunks;
                    if (!chunk.transparent)
                        shadow_casters_
                            .push_opaque_shadow(chunk.mesh, glm::mat4{1.0F}, nullptr, chunk.casts_directional_shadow);
                    continue;
                }

                record_visible_chunk(chunk.transparent);
                if (chunk.transparent)
                {
                    const glm::vec3 center = (chunk.mins + chunk.maxs) * 0.5F;
                    const glm::vec3 delta = center - camera.position();
                    transparent_submissions_.push_back(
                        {&chunk.mesh, glm::mat4{1.0F}, glm::dot(delta, camera.forward()), chunk.triangle_count}
                    );
                    continue;
                }

                record_render_draw(RelayCore::render::RenderPass::Opaque, chunk.triangle_count);
                render_queue_.push(
                    chunk.mesh,
                    glm::mat4{1.0F},
                    RelayCore::render::RenderPass::Opaque,
                    nullptr,
                    chunk.casts_directional_shadow
                );
            }
        }

        // Cached props already carry their transform. Visible blockout chunks are also stationary.
        for (auto& item : render_queue_.items().subspan(static_prop_count))
            item.previous_model_matrix = item.model_matrix;

        render_doors(camera, doors);
        render_scientist(scientist);
        if (containment)
            render_containment(
                *containment,
                std::ranges::any_of(
                    usables,
                    [](const auto& usable) {
                        return usable.name == "containment_fire" && !usable.locked && !usable.consumed;
                    }
                ),
                std::ranges::find(activated_targets, "limiter_ready") != activated_targets.end(),
                std::ranges::find(activated_targets, "grip_ready") != activated_targets.end()
            );
        render_turrets(camera, turrets);
        render_glass_damage(bullet_impact_marks);
        for (std::size_t i = 0; i < bullet_impact_marks.size(); ++i)
        {
            const auto& mark = bullet_impact_marks[i];
            if (mark.hit.surface == RelayCore::SurfaceMaterial::Glass)
                continue;
            auto position = mark.hit.position;
            if (mark.hit.object.kind == RelayCore::physics::WorldObjectKind::Door)
            {
                const auto& door = doors[mark.hit.object.index];
                position += door.open_offset * door.open_fraction;
            }
            if (!(glm::dot(mark.hit.normal, mark.hit.normal) > .0001F))
                continue;
            const auto normal = glm::normalize(mark.hit.normal);
            const auto tangent =
                glm::normalize(glm::cross(std::abs(normal.y) < 0.9F ? glm::vec3{0, 1, 0} : glm::vec3{1, 0, 0}, normal));
            const auto bitangent = glm::cross(normal, tangent);
            const float angle = glm::dot(mark.hit.position, glm::vec3{17, 23, 31});
            glm::mat4 transform{1};
            transform[0] = glm::vec4{(tangent * std::cos(angle) + bitangent * std::sin(angle)) * mark.radius, 0};
            transform[1] = glm::vec4{(bitangent * std::cos(angle) - tangent * std::sin(angle)) * mark.radius, 0};
            transform[2] = glm::vec4{normal, 0};
            transform[3] = glm::vec4{position + normal * .025F, 1};
            const auto& mesh = bullet_impact_meshes_
                [mark.hit.surface == RelayCore::SurfaceMaterial::Crate ? 2
                 : weapon_impact_is_metal(mark.hit.surface)              ? 1
                                                                         : 0];
            render_queue_.push(mesh, transform, RelayCore::render::RenderPass::Opaque, nullptr, false);
            render_queue_.items().back().casts_shadow = false;
            record_render_draw(
                RelayCore::render::RenderPass::Opaque,
                static_cast<std::uint32_t>(mesh.index_count() / 3)
            );
        }
        if (player_combat != nullptr)
            render_shot_trace(camera, player_combat->shot_trace, false);
        for (const auto& trace : pellet_traces)
            render_shot_trace(camera, trace, false, true);
        for (const auto& turret : turrets)
            render_shot_trace(camera, turret.shot_trace, true);
        for (const auto& enemy : enemies)
            render_shot_trace(camera, enemy.shot_trace, true);
        active_local_lights_.clear();
        if (enemy_model_)
            for (const auto& enemy : enemies)
            {
                const auto& state = enemy.state;
                const bool hit = state.mode != EnemyMode::Dead && enemy.hit_feedback.remaining_seconds > 0;
                auto transform = glm::translate(glm::mat4{1}, state.position);
                const bool live_rover = !enemy.ranged_attack && state.mode != EnemyMode::Dead;
                const float yaw = live_rover && enemy.presentation.initialized ? enemy.presentation.yaw : state.yaw;
                transform = glm::rotate(transform, glm::radians(yaw), glm::vec3{0, 1, 0});
                if (live_rover)
                {
                    for (std::size_t i = 0; i < rover_wheel_models_.size(); ++i)
                    {
                        const auto& wheel = rover_wheel_models_[i];
                        if (!wheel)
                            continue;
                        // Mount each axle one rolling radius above the contact plane.
                        auto wheel_transform =
                            glm::translate(transform, glm::vec3{i < 2 ? -.32F : .32F, .20F, i % 2 == 0 ? -.22F : .22F});
                        wheel_transform =
                            glm::rotate(wheel_transform, enemy.presentation.wheel_angles[i], glm::vec3{1, 0, 0});
                        render_queue_
                            .push(wheel->mesh, wheel_transform, RelayCore::render::RenderPass::Opaque, &wheel->texture);
                        if (hit)
                            render_queue_.items().back().emissive_factor = actor_hit_emission;
                        record_render_draw(
                            RelayCore::render::RenderPass::Opaque,
                            static_cast<std::uint32_t>(wheel->mesh.index_count() / 3)
                        );
                    }
                    transform = glm::translate(transform, glm::vec3{0, .4F, 0});
                    transform = glm::rotate(transform, enemy.presentation.pitch, glm::vec3{1, 0, 0});
                    transform = glm::translate(transform, glm::vec3{0, -.4F, 0});
                }
                if (enemy.ranged_attack)
                    queue_interactive_model(
                        *shooter_models_[state.mode == EnemyMode::Dead ? 1 : 0],
                        transform,
                        true,
                        true,
                        hit
                    );
                else
                {
                    const auto& model = state.mode == EnemyMode::Dead ? destroyed_enemy_model_ : enemy_model_;
                    render_queue_.push(model->mesh, transform, RelayCore::render::RenderPass::Opaque, &model->texture);
                    if (hit)
                        render_queue_.items().back().emissive_factor = actor_hit_emission;
                    record_render_draw(
                        RelayCore::render::RenderPass::Opaque,
                        static_cast<std::uint32_t>(model->mesh.index_count() / 3)
                    );
                }
                if (hit)
                    render_spark_burst(
                        enemy.hit_feedback.position,
                        enemy.hit_feedback.normal,
                        RelayCore::gameplay::actor_hit_seconds - enemy.hit_feedback.remaining_seconds,
                        RelayCore::gameplay::actor_hit_seconds
                    );
                if (enemy.ranged_attack && state.mode != EnemyMode::Dead)
                {
                    if (state.mode == EnemyMode::Windup)
                    {
                        render_effect_streak(
                            state.position + glm::vec3{0, .75F, 0},
                            state.last_seen + glm::vec3{0, 1, 0},
                            .012F,
                            turret_shot_mesh_
                        );
                    }
                }
                if (live_rover)
                {
                    const bool recovering = state.mode == EnemyMode::Recovery;
                    const auto eye = glm::vec3{transform * glm::vec4{0, .83F, .28F, 1}};
                    active_local_lights_.push_back(
                        {eye, recovering ? glm::vec3{.45F, .17F, .029F} : glm::vec3{.56F, .024F, .016F}, 1.85F, false}
                    );
                }
                if (live_rover || (state.mode == EnemyMode::Windup && std::sin(state.timer * 24) >= 0)
                    || state.mode == EnemyMode::Lunging || state.mode == EnemyMode::Recovery)
                {
                    const auto& signal = rover_signal_meshes_[state.mode == EnemyMode::Recovery ? 1 : 0];
                    render_queue_.push(signal, transform, RelayCore::render::RenderPass::Opaque);
                    record_render_draw(
                        RelayCore::render::RenderPass::Opaque,
                        static_cast<std::uint32_t>(signal.index_count() / 3)
                    );
                }
            }
        render_interactive_usables(camera, scene_time_seconds, doors, usables, focused_usable_index, true);
        render_environment(
            camera,
            environment.empty() ? std::span<const EnvironmentEffect>{environment_} : environment,
            doors, usables
        );
        if (inspector_visible)
        {
            render_inspector_pick(camera, scene_time_seconds, inspector);
        }

        if (emitter_.cpu_data())
            render_discharge(discharge, camera);
        if (relay_exchange.active() && relay_exchange_mesh_.cpu_data())
        {
            using RelayCore::render::RenderPass;
            for (const auto& model : relay_exchange_models(relay_exchange))
            {
                record_render_draw(
                    RenderPass::Overlay,
                    static_cast<std::uint32_t>(relay_exchange_mesh_.index_count() / 3)
                );
                render_queue_.push(relay_exchange_mesh_, model, RenderPass::Overlay, nullptr, false);
                render_queue_.items().back().casts_shadow = false;
            }
        }
        std::ranges::stable_sort(transparent_submissions_, [](const auto& lhs, const auto& rhs) {
            return lhs.depth > rhs.depth;
        });
        for (const TransparentSubmission& submission : transparent_submissions_)
        {
            record_render_draw(RelayCore::render::RenderPass::Transparent, submission.triangles);
            render_queue_.push(*submission.mesh, submission.model, RelayCore::render::RenderPass::Transparent);
        }

        if (!local_lights_.empty() || !active_local_lights_.empty())
        {
            const bool optical_inspection = std::ranges::any_of(environment,[](const auto& effect) {
                return effect.projection_fixture==ProjectionFixture::Shadowgraph && effect.shadowgraph_gripped;
            });
            auto& sorted_lights = active_local_lights_;
            sorted_lights.reserve(local_lights_.size());
            for (const WorldLocalLight& entry : local_lights_)
            {
                if (entry.required_target.empty()
                    || std::ranges::find(activated_targets, entry.required_target) != activated_targets.end())
                {
                    auto light = entry.light;
                    if (containment && entry.required_target == "grip_ready")
                    {
                        const auto& state = containment->state;
                        if (state.mode == GuardianMode::Windup)
                            light.color = glm::vec3{1.6F, .28F, .06F} * (1 - state.timer / .9F);
                        else if (containment->capture_available(activated_targets))
                            light.color = glm::vec3{.3F, 1.45F, .62F};
                        else if (state.mode == GuardianMode::Capturing)
                            light.color = glm::vec3{1.3F, .62F, .14F};
                    }
                    const auto index = static_cast<int>(&entry - local_lights_.data());
                    const auto state = std::ranges::find(environment, index, &EnvironmentEffect::light_index);
                    if (state != environment.end())
                    {
                        light.color *= state->strength;
                        // Actual room luminaires dim during optical inspection.
                        if(optical_inspection) light.color *= state->calibration_dim;
                        if(!state->dimmer.empty())
                        {
                            const auto control=std::ranges::find(doors,state->dimmer,&RelayCore::gameplay::RuntimeDoor::name);
                            if(control!=doors.end())light.color *= 1.F-.8F*control->open_fraction;
                        }
                    }
                    light.gameplay_shadow = light.gameplay_shadow
                        && glm::distance(light.position,camera.position()) <= light.radius*1.5F;
                    sorted_lights.push_back(light);
                }
            }

            for (const auto& effect : environment)
                if (effect.kind == EnvironmentKind::Sparks && effect.strength > 0
                    && std::fmod(effect.age, 3.2F) < 0.08F)
                    sorted_lights.push_back({effect.origin, {1.6F, 0.85F, 0.35F}, 2.1F});
            const auto& camera_position = camera.position();
            std::ranges::sort(sorted_lights, [&camera_position](const auto& lhs, const auto& rhs) {
                if(lhs.gameplay_shadow!=rhs.gameplay_shadow)
                    return lhs.gameplay_shadow;
                const float lhs_score = local_light_score(lhs, camera_position);
                const float rhs_score = local_light_score(rhs, camera_position);
                return detail::local_light_precedes(lhs_score, lhs.radius, rhs_score, rhs.radius);
            });

            const std::size_t active_count = std::min(sorted_lights.size(), kMaxActiveLocalLights);
            sorted_lights.resize(active_count);
        }

        diagnostics_.local_light_count = static_cast<std::uint32_t>(active_local_lights_.size());
        RELAYCORE_PROFILE_PLOT("Render/VisibleChunks", diagnostics_.visible_chunks);
        RELAYCORE_PROFILE_PLOT("Render/TransparentVisibleChunks", diagnostics_.transparent_visible_chunks);
        RELAYCORE_PROFILE_PLOT("Render/DrawCalls", diagnostics_.draw_calls);
        RELAYCORE_PROFILE_PLOT("Render/OpaqueDrawCalls", diagnostics_.opaque_draw_calls);
        RELAYCORE_PROFILE_PLOT("Render/OverlayDrawCalls", diagnostics_.overlay_draw_calls);
        RELAYCORE_PROFILE_PLOT("Render/TransparentDrawCalls", diagnostics_.transparent_draw_calls);
        RELAYCORE_PROFILE_PLOT("Render/InspectorDrawCalls", diagnostics_.inspector_draw_calls);
        RELAYCORE_PROFILE_PLOT("Render/InspectorMarkerDrawCalls", diagnostics_.inspector_marker_draw_calls);
        RELAYCORE_PROFILE_PLOT("Render/Triangles", diagnostics_.triangles);
        RELAYCORE_PROFILE_PLOT("Render/OpaqueTriangles", diagnostics_.opaque_triangles);
        RELAYCORE_PROFILE_PLOT("Render/OverlayTriangles", diagnostics_.overlay_triangles);
        RELAYCORE_PROFILE_PLOT("Render/TransparentTriangles", diagnostics_.transparent_triangles);
        RELAYCORE_PROFILE_PLOT("Render/LocalLightsActive", diagnostics_.local_light_count);
        for (const RelayCore::render::RenderItem& item : render_queue_.items())
        {
            if (item.mesh != nullptr && item.pass == RelayCore::render::RenderPass::Opaque && item.casts_shadow)
                shadow_casters_.push_opaque_shadow(
                    *item.mesh,
                    item.model_matrix,
                    item.diffuse_texture,
                    item.casts_directional_shadow
                );
        }
    }

    auto WorldSceneRenderer::diagnostics() const noexcept -> const RelayCore::render::WorldDiagnostics&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return diagnostics_;
    }

    auto WorldSceneRenderer::authoring_warnings() const noexcept
        -> const std::vector<RelayCore::render::AuthoringWarningDiagnostics>&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return authoring_warnings_;
    }

    void WorldSceneRenderer::record_visible_chunk(const bool transparent) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        ++diagnostics_.visible_solids;
        ++diagnostics_.visible_chunks;
        if (transparent)
        {
            ++diagnostics_.transparent_visible_chunks;
        } else
        {
            ++diagnostics_.opaque_visible_chunks;
        }
    }

    void WorldSceneRenderer::record_render_draw(
        const RelayCore::render::RenderPass pass,
        const std::uint32_t triangles
    ) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        ++diagnostics_.draw_calls;
        diagnostics_.triangles += triangles;

        switch (pass)
        {
            case RelayCore::render::RenderPass::Opaque:
                ++diagnostics_.opaque_draw_calls;
                diagnostics_.opaque_triangles += triangles;
                break;
            case RelayCore::render::RenderPass::Overlay:
                ++diagnostics_.overlay_draw_calls;
                diagnostics_.overlay_triangles += triangles;
                break;
            case RelayCore::render::RenderPass::Transparent:
                ++diagnostics_.transparent_draw_calls;
                diagnostics_.transparent_triangles += triangles;
                break;
        }
    }
} // namespace RelayGame
