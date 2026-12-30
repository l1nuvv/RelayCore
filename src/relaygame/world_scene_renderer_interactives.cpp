#include "relaycore/core/profiling.h"
#include "relaycore/render/camera.h"
#include "relaycore/render/renderer.h"
#include "relaygame/player_feedback.h"
#include "relaygame/world_scene_renderer.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace RelayGame
{
    namespace
    {
        auto weapon_basis(const RelayCore::render::PerspectiveCamera& camera) -> glm::mat4
        {
            glm::mat4 basis{1};
            basis[0] = glm::vec4{camera.right(), 0};
            basis[1] = glm::vec4{camera.up(), 0};
            basis[2] = glm::vec4{-camera.forward(), 0};
            basis[3] = glm::vec4{camera.position(), 1};
            return basis;
        }

        auto pistol_transform(const RelayCore::render::PerspectiveCamera& camera, float elapsed, float refire)
            -> glm::mat4
        {
            const float recoil = weapon_kick(elapsed, .022F, glm::min(refire, pistol_recovery_seconds));
            auto model = glm::translate(weapon_basis(camera), {.12F, -.13F + recoil * .012F, -.34F + recoil * .020F});
            model = glm::rotate(model, std::atan(.12F / 11.66F), glm::vec3{0, 1, 0});
            return glm::rotate(model, std::atan(.083F / 11.66F) + recoil * .13F, glm::vec3{1, 0, 0});
        }

        auto shotgun_transform(const RelayCore::render::PerspectiveCamera& camera, float elapsed) -> glm::mat4
        {
            const float recoil = weapon_kick(elapsed, .038F, shotgun_recovery_seconds);
            auto model = glm::translate(weapon_basis(camera), {.19F, -.18F + recoil * .018F, -.60F + recoil * .065F});
            model = glm::rotate(model, std::atan(.19F / 11.4F), glm::vec3{0, 1, 0});
            return glm::rotate(model, std::atan(.19645F / 11.4F) + recoil * .10F, glm::vec3{1, 0, 0});
        }

        auto apply_viewmodel_motion(glm::mat4 model, const ViewmodelMotion& motion) -> glm::mat4
        {
            model = glm::translate(model, motion.offset - glm::vec3{0, motion.switch_drop(), 0});
            model = glm::rotate(model, motion.angles.x, glm::vec3{1, 0, 0});
            model = glm::rotate(model, motion.angles.y, glm::vec3{0, 1, 0});
            return glm::rotate(model, motion.angles.z, glm::vec3{0, 0, 1});
        }

        void queue_casing(
            RelayCore::render::RenderQueue& queue,
            const RelayCore::render::StaticColorMesh& mesh,
            glm::mat4 basis,
            float age,
            bool shotgun
        )
        {
            const float t = age - (shotgun ? .30F : .025F);
            if (t < 0 || t > .145F)
                return;
            basis =
                glm::translate(basis, glm::vec3{.025F + 1.55F * t, .035F + .45F * t - 3.F * t * t, -.12F + .15F * t});
            basis = glm::rotate(basis, t * 24.F, glm::vec3{0, 0, 1});
            queue.push(
                mesh,
                glm::scale(basis, glm::vec3{.009F, .009F, shotgun ? .03F : .018F}),
                RelayCore::render::RenderPass::Opaque
            );
        }

        void queue_muzzle_flash(
            RelayCore::render::RenderQueue& queue,
            const RelayCore::render::StaticColorMesh& mesh,
            glm::mat4 model,
            glm::vec3 muzzle,
            float age,
            float duration,
            float scale = 1.F
        )
        {
            if (age < 0 || age >= duration)
                return;
            const float fade = 1 - age / duration;
            model = glm::translate(model, muzzle);
            for (int i = 0; i < 3; ++i)
            {
                auto flash = glm::rotate(model, i * glm::pi<float>() / 3, glm::vec3{0, 0, 1});
                flash = glm::translate(flash, {0, 0, -.025F * fade});
                queue.push(
                    mesh,
                    glm::scale(flash, glm::vec3{.047F, .008F, .06F} * scale * fade),
                    RelayCore::render::RenderPass::Overlay,
                    nullptr,
                    false
                );
            }
        }

        [[nodiscard]] auto
        aabb_intersects_planes(const std::array<glm::vec4, 6>& planes, const glm::vec3& mins, const glm::vec3& maxs)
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

        [[nodiscard]] auto make_aabb_model_matrix(const RelayCore::physics::Aabb& bounds) -> glm::mat4
        {
            RELAYCORE_PROFILE_FUNCTION();
            const glm::vec3 center = (bounds.mins + bounds.maxs) * 0.5F;
            const glm::vec3 size = bounds.maxs - bounds.mins;

            glm::mat4 model{1.0F};
            model = glm::translate(model, center);
            model = glm::scale(model, size);
            return model;
        }

        [[nodiscard]] auto expand_aabb(const RelayCore::physics::Aabb& bounds, const glm::vec3& amount)
            -> RelayCore::physics::Aabb
        {
            RELAYCORE_PROFILE_FUNCTION();
            return {bounds.mins - amount, bounds.maxs + amount};
        }

        [[nodiscard]] auto expanded_pickup_visual_bounds(const RelayCore::physics::Aabb& bounds)
            -> RelayCore::physics::Aabb
        {
            RELAYCORE_PROFILE_FUNCTION();
            const glm::vec3 center = (bounds.mins + bounds.maxs) * 0.5F;
            const glm::vec3 half_extents = (bounds.maxs - bounds.mins) * 0.5F;
            const glm::vec3 visual_half_extents{
                std::max(half_extents.x, 0.10F),
                std::max(half_extents.y, 0.06F),
                std::max(half_extents.z, 0.03F),
            };
            return {center - visual_half_extents, center + visual_half_extents};
        }

        enum class PanelPlaneAxis : std::uint8_t {
            X,
            Y,
            Z,
        };

        [[nodiscard]] auto thinnest_panel_axis(const RelayCore::physics::Aabb& bounds) -> PanelPlaneAxis
        {
            RELAYCORE_PROFILE_FUNCTION();
            const glm::vec3 size = bounds.maxs - bounds.mins;
            if (size.x <= size.y && size.x <= size.z)
            {
                return PanelPlaneAxis::X;
            }
            if (size.y <= size.x && size.y <= size.z)
            {
                return PanelPlaneAxis::Y;
            }
            return PanelPlaneAxis::Z;
        }

        [[nodiscard]] auto panel_plane_normal(
            const RelayCore::gameplay::RuntimeUsable& usable,
            const RelayCore::render::PerspectiveCamera& camera
        ) -> glm::vec3
        {
            RELAYCORE_PROFILE_FUNCTION();
            switch (usable.panel_mount_axis)
            {
                case RelayCore::gameplay::PanelMountAxis::PositiveX:
                    return {1.0F, 0.0F, 0.0F};
                case RelayCore::gameplay::PanelMountAxis::NegativeX:
                    return {-1.0F, 0.0F, 0.0F};
                case RelayCore::gameplay::PanelMountAxis::PositiveZ:
                    return {0.0F, 0.0F, 1.0F};
                case RelayCore::gameplay::PanelMountAxis::NegativeZ:
                    return {0.0F, 0.0F, -1.0F};
                case RelayCore::gameplay::PanelMountAxis::Centered:
                    break;
            }

            const RelayCore::physics::Aabb& bounds = usable.visual_bounds;
            const glm::vec3 center = (bounds.mins + bounds.maxs) * 0.5F;
            const glm::vec3 to_camera = camera.position() - center;

            switch (thinnest_panel_axis(bounds))
            {
                case PanelPlaneAxis::X:
                    return {to_camera.x >= 0.0F ? 1.0F : -1.0F, 0.0F, 0.0F};
                case PanelPlaneAxis::Y:
                    return {0.0F, to_camera.y >= 0.0F ? 1.0F : -1.0F, 0.0F};
                case PanelPlaneAxis::Z:
                    return {0.0F, 0.0F, to_camera.z >= 0.0F ? 1.0F : -1.0F};
            }

            return {0.0F, 0.0F, 1.0F};
        }

        [[nodiscard]] auto mesh_triangle_count(const RelayCore::render::StaticColorMesh& mesh) -> std::uint32_t
        {
            RELAYCORE_PROFILE_FUNCTION();
            return static_cast<std::uint32_t>(mesh.index_count() / 3);
        }

        [[nodiscard]] auto make_centered_box_model_matrix(const glm::vec3& center, const glm::vec3& half_extents)
            -> glm::mat4
        {
            RELAYCORE_PROFILE_FUNCTION();
            glm::mat4 model{1.0F};
            model = glm::translate(model, center);
            model = glm::scale(model, half_extents * 2.0F);
            return model;
        }

        [[nodiscard]] auto inspector_expanded_bounds(
            const RelayCore::render::InspectorDiagnostics& inspector,
            const float scene_time_seconds
        ) -> RelayCore::physics::Aabb
        {
            RELAYCORE_PROFILE_FUNCTION();
            const float pulse = 0.5F + (0.5F * std::sin(scene_time_seconds * 6.0F));

            glm::vec3 expansion{0.035F + (pulse * 0.012F)};
            if (inspector.object_kind == "solid")
            {
                expansion = glm::vec3{0.025F + (pulse * 0.010F)};
            } else if (inspector.object_kind == "trigger")
            {
                expansion = glm::vec3{0.045F + (pulse * 0.016F)};
            } else if (inspector.object_kind == "usable")
            {
                expansion = glm::vec3{0.030F + (pulse * 0.010F)};
            }

            return {
                .mins = inspector.bounds_mins - expansion,
                .maxs = inspector.bounds_maxs + expansion,
            };
        }

    } // namespace

    void WorldSceneRenderer::render_pistol_viewmodel(
        RelayCore::Renderer& renderer,
        const RelayCore::render::PerspectiveCamera& camera,
        const float cycle_remaining_seconds,
        const float refire_seconds
    )
    {
        const auto items = prepare_pistol_viewmodel(camera, cycle_remaining_seconds, refire_seconds);
        for (const auto& item : items)
            record_render_draw(RelayCore::render::RenderPass::Overlay, mesh_triangle_count(*item.mesh));
        renderer.draw_viewmodel(items);
    }

    auto WorldSceneRenderer::prepare_pistol_viewmodel(
        const RelayCore::render::PerspectiveCamera& camera,
        const float cycle_remaining_seconds,
        const float refire_seconds
    ) -> std::span<const RelayCore::render::RenderItem>
    {
        const float elapsed = refire_seconds - cycle_remaining_seconds;
        const float slide = cycle_remaining_seconds > 0 ? pistol_slide_travel(elapsed) : 0;
        auto model = pistol_transform(camera, cycle_remaining_seconds > 0 ? elapsed : refire_seconds, refire_seconds);
        model = apply_viewmodel_motion(model, viewmodel_motion_);
        pistol_viewmodel_.clear();
        for (std::size_t index = 0; index < pistol_models_.size(); ++index)
        {
            const auto& asset = *pistol_models_[index];
            const auto part_model = index == 1 ? glm::translate(model, {0, 0, slide}) : model;
            for (const auto& part : asset.parts)
            {
                const auto& surface = asset.materials[part.material];
                pistol_viewmodel_.push(
                    asset.meshes[part.mesh],
                    part_model * part.transform,
                    RelayCore::render::RenderPass::Opaque,
                    &surface.base_color,
                    false,
                    surface.normal.cpu_data() ? &surface.normal : nullptr,
                    surface.normal_scale,
                    surface.metallic_roughness,
                    surface.metallic_roughness_map.valid() ? &surface.metallic_roughness_map : nullptr,
                    surface.occlusion.valid() ? &surface.occlusion : nullptr,
                    surface.occlusion_strength,
                    surface.emissive.valid() ? &surface.emissive : nullptr,
                    surface.emissive_factor
                );
            }
        }
        if (cycle_remaining_seconds > 0)
            queue_muzzle_flash(pistol_viewmodel_, player_shot_mesh_, model, {0, .047F, -.174F}, elapsed, .045F);
        if (cycle_remaining_seconds > 0)
            queue_casing(pistol_viewmodel_, casing_mesh_, model, elapsed, false);
        return pistol_viewmodel_.items();
    }

    void WorldSceneRenderer::render_shotgun_viewmodel(
        RelayCore::Renderer& renderer,
        const RelayCore::render::PerspectiveCamera& camera,
        float cycle_remaining_seconds
    )
    {
        const auto items = prepare_shotgun_viewmodel(camera, cycle_remaining_seconds);
        for (const auto& item : items)
            record_render_draw(RelayCore::render::RenderPass::Overlay, mesh_triangle_count(*item.mesh));
        renderer.draw_viewmodel(items);
    }

    auto WorldSceneRenderer::prepare_shotgun_viewmodel(
        const RelayCore::render::PerspectiveCamera& camera,
        float cycle_remaining_seconds
    ) -> std::span<const RelayCore::render::RenderItem>
    {
        const float elapsed = shotgun_refire_seconds - cycle_remaining_seconds;
        const float pump = cycle_remaining_seconds > 0 ? shotgun_pump_travel(elapsed) : 0;
        auto model = shotgun_transform(camera, cycle_remaining_seconds > 0 ? elapsed : shotgun_refire_seconds);
        model = apply_viewmodel_motion(model, viewmodel_motion_);
        shotgun_viewmodel_.clear();
        for (std::size_t index = 0; index < shotgun_view_models_.size(); ++index)
        {
            const auto& asset = *shotgun_view_models_[index];
            const auto part_model = index == 1 ? glm::translate(model, {0, 0, pump}) : model;
            for (const auto& part : asset.parts)
            {
                const auto& surface = asset.materials[part.material];
                shotgun_viewmodel_.push(
                    asset.meshes[part.mesh],
                    part_model * part.transform,
                    RelayCore::render::RenderPass::Opaque,
                    &surface.base_color,
                    false,
                    surface.normal.cpu_data() ? &surface.normal : nullptr,
                    surface.normal_scale,
                    surface.metallic_roughness,
                    surface.metallic_roughness_map.valid() ? &surface.metallic_roughness_map : nullptr,
                    surface.occlusion.valid() ? &surface.occlusion : nullptr,
                    surface.occlusion_strength,
                    surface.emissive.valid() ? &surface.emissive : nullptr,
                    surface.emissive_factor
                );
            }
        }
        if (cycle_remaining_seconds > 0)
            queue_muzzle_flash(
                shotgun_viewmodel_,
                player_shot_mesh_,
                model,
                {0, -.01645F, -.680F},
                elapsed,
                .055F,
                1.65F
            );
        if (cycle_remaining_seconds > 0)
            queue_casing(shotgun_viewmodel_, casing_mesh_, model, elapsed, true);
        return shotgun_viewmodel_.items();
    }

    void WorldSceneRenderer::render_containment(
        const ContainmentEncounter& encounter,
        bool ready,
        bool limiter_installed,
        bool powered
    )
    {
        const auto& state = encounter.state;
        const auto pose = containment_pose(state);
        auto body = glm::rotate(glm::translate(glm::mat4{1}, state.position), state.yaw, glm::vec3{0, 1, 0});
        body = glm::rotate(body, pose.pitch, glm::vec3{1, 0, 0});
        body = glm::scale(body, {1, 1 - pose.compression * .33F, 1});
        queue_interactive_model(*containment_models_[0], body, true);
        auto arm = glm::translate(body, {.3436F, 2.9104F, -.1885F});
        arm = glm::rotate(arm, pose.arm, glm::vec3{1, 0, 0});
        queue_interactive_model(*containment_models_[1], arm, true);
        const auto center = (encounter.trap.mins + encounter.trap.maxs) * .5F;
        const float grip_y = pose.grip_y;
        queue_interactive_model(
            *containment_models_[2],
            glm::translate(glm::mat4{1}, {center.x, grip_y, center.z}),
            true,
            powered
        );
        const float ram_base = grip_y + .385F;
        queue_interactive_model(
            *containment_models_[3],
            glm::scale(glm::translate(glm::mat4{1}, {center.x, ram_base, center.z}), {1, 6.9F - ram_base, 1}),
            true
        );
        if (limiter_installed)
        {
            auto cassette = glm::translate(glm::mat4{1}, {-5.67F, 1.26F, 29});
            cassette = glm::rotate(cassette, -glm::half_pi<float>(), glm::vec3{0, 1, 0});
            queue_interactive_model(*containment_models_[4], cassette, true);
        }
        if (state.mode == GuardianMode::Windup)
        {
            const glm::vec3 center_on_floor{state.strike_target.x, .265F, state.strike_target.z};
            render_queue_.push(containment_meshes_[0], glm::translate(glm::mat4{1}, center_on_floor));
            render_queue_.items().back().emissive_factor = glm::vec3{.7F, .09F, .01F} * (1 - state.timer / .9F);
            record_render_draw(RelayCore::render::RenderPass::Opaque, containment_meshes_[0].index_count() / 3);
        }
        const bool locked = state.mode == GuardianMode::Contained;
        const bool engaged = state.mode == GuardianMode::Capturing;
        const bool armed = powered && limiter_installed && state.grip_fraction == 1;
        const auto lamp = [&](glm::vec3 position, bool green, float strength) {
            render_queue_.push(
                containment_meshes_[green ? 2 : 1],
                make_centered_box_model_matrix(position, {.13F, .11F, .19F})
            );
            render_queue_.items().back().emissive_factor =
                (green ? glm::vec3{.14F, 1.F, .37F} : glm::vec3{1.F, .28F, .03F}) * strength;
            record_render_draw(RelayCore::render::RenderPass::Opaque, 12);
        };
        if (powered)
            lamp({23, 5.62F, 32}, state.grip_fraction == 1, .45F + .55F * pose.load);
        lamp({-5.5F, 2.2F, 29}, armed, powered ? .45F + .55F * pose.load : 0.F);
        if (ready || engaged || locked)
            lamp({-5.54F, 1.72F, 26}, ready && !engaged, locked ? .15F : 1.F);
        if (powered)
            for (float side : {-1.F, 1.F})
                lamp(
                    {center.x + side * 2.6F, grip_y - .48F, center.z - 1.21F},
                    locked || (ready && !engaged),
                    locked ? .4F : .5F + .5F * pose.load
                );
    }

    void WorldSceneRenderer::queue_interactive_model(
        const RelayCore::render::ModelAsset& asset,
        const glm::mat4& model,
        const bool visible,
        const bool emissive_enabled,
        const bool hit
    )
    {
        for (const auto& part : asset.parts)
        {
            const auto& mesh = asset.meshes[part.mesh];
            if (!visible)
            {
                shadow_casters_.push(mesh, model * part.transform);
                continue;
            }
            const auto& surface = asset.materials[part.material];
            record_render_draw(RelayCore::render::RenderPass::Opaque, mesh_triangle_count(mesh));
            render_queue_.push(
                mesh,
                model * part.transform,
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
                hit ? actor_hit_emission : (emissive_enabled ? surface.emissive_factor : glm::vec3{0})
            );
        }
    }

    void WorldSceneRenderer::render_doors(
        const RelayCore::render::PerspectiveCamera&,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        for (const RelayCore::gameplay::RuntimeDoor& door : doors)
        {
            const RelayCore::physics::Aabb bounds = RelayCore::gameplay::current_door_bounds(door);
            const auto size = bounds.maxs - bounds.mins;
            const bool visible = aabb_intersects_planes(frustum_planes_, bounds.mins, bounds.maxs);
            if (visible)
                ++diagnostics_.door_draw_calls;
            if (door.moving_platform && size.y < std::min(size.x, size.z))
            {
                const auto center = (bounds.mins + bounds.maxs) * .5F;
                const auto member =
                    [&](glm::vec2 offset, glm::vec2 footprint, float top_depth, float bottom_depth, const auto& mesh) {
                        const glm::vec3 member_center{
                            center.x + offset.x,
                            bounds.maxs.y - size.y * (top_depth + bottom_depth) * .5F,
                            center.z + offset.y
                        };
                        const glm::vec3 extent{footprint.x, size.y * (bottom_depth - top_depth), footprint.y};
                        const auto transform = make_centered_box_model_matrix(member_center, extent * .5F);
                        if (visible)
                        {
                            record_render_draw(RelayCore::render::RenderPass::Opaque, mesh_triangle_count(mesh));
                            render_queue_.push(mesh, transform, RelayCore::render::RenderPass::Opaque);
                        } else
                            shadow_casters_.push(mesh, transform);
                    };
                // Recess the rails and ribs along all axes so their joints have no coincident faces.
                for (int panel = 0; panel < 12; ++panel)
                    member(
                        {(panel - 5.5F) * size.x / 12.F, 0},
                        {size.x / 12.F, size.z},
                        0.F,
                        .30F,
                        door.name == "power_load_bridge" ? bridge_tread_mesh_ : door_guide_mesh_
                    );
                for (float side : {-1.F, 1.F})
                    member({0, side * (size.z * .5F - .11F)}, {size.x * .99F, .12F}, .24F, .90F, door_guide_mesh_);
                for (int rib = 0; rib < 9; ++rib)
                    member({(rib - 4) * size.x / 9.F, 0}, {.09F, size.z - .26F}, .26F, .78F, door_guide_mesh_);
                continue;
            }

            const bool faces_x = size.x < size.z;
            const bool lift =
                std::abs(door.open_offset.y) >= std::max(std::abs(door.open_offset.x), std::abs(door.open_offset.z));
            auto model = glm::translate(glm::mat4{1}, (bounds.mins + bounds.maxs) * .5F);
            if (faces_x)
                model = glm::rotate(model, -glm::half_pi<float>(), glm::vec3{0, 1, 0});
            model = glm::scale(model, faces_x ? glm::vec3{size.z, size.y, size.x} : size);

            // Frame returns sit beyond both depth faces of the entire swept leaf.
            // The opening and the moving collision AABB remain exactly authored.
            const auto sweep_min = glm::min(door.closed_bounds.mins, door.closed_bounds.mins + door.open_offset);
            const auto sweep_max = glm::max(door.closed_bounds.maxs, door.closed_bounds.maxs + door.open_offset);
            const auto frame_box = [&](const glm::vec3& center, const glm::vec3& extent) {
                const auto transform = make_centered_box_model_matrix(center, extent * .5F);
                if (aabb_intersects_planes(frustum_planes_, center - extent * .5F, center + extent * .5F))
                {
                    record_render_draw(RelayCore::render::RenderPass::Opaque, mesh_triangle_count(door_guide_mesh_));
                    render_queue_.push(door_guide_mesh_, transform, RelayCore::render::RenderPass::Opaque);
                } else
                    shadow_casters_.push(door_guide_mesh_, transform);
            };
            const int width_axis = faces_x ? 2 : 0;
            const int depth_axis = faces_x ? 0 : 2;
            const auto center = (bounds.mins + bounds.maxs) * .5F;
            using Visual = RelayCore::gameplay::DoorVisualKind;
            // Explicit mechanisms never inherit a full swept lift/slide frame.
            // Their supports are either authored in the room or attached to the
            // actual moving assembly. The default retains behaviour in other maps.
            const auto member = [&](float horizontal, float vertical, float width, float height, float depth) {
                glm::vec3 position = center;
                position[width_axis] += horizontal;
                position.y += vertical;
                glm::vec3 extent{depth, height, depth};
                extent[width_axis] = width;
                frame_box(position, extent);
            };
            const float width = size[width_axis], depth = size[depth_axis];
            if (door.visual == Visual::Plate || door.visual == Visual::Barrier)
            {
                if (door.visual == Visual::Plate)
                    frame_box(center, size);
                else
                {
                    const float post = std::min(.10F, width*.10F);
                    const float rail = std::min(.11F, size.y*.12F);
                    for (float side : {-1.F, 1.F})
                    {
                        member(side*(width-post)*.5F, 0, post, size.y, depth);
                        member(0, side*(size.y-rail)*.5F, width-2*post, rail, depth*.80F);
                    }
                    const int bars = std::clamp(static_cast<int>(width/.38F), 2, 10);
                    for (int i=1; i<bars; ++i)
                        member(width*(static_cast<float>(i)/bars-.5F), 0, post*.65F,
                               size.y-2*rail, depth*.55F);
                }
                if (lift && door.open_offset.y < -.05F)
                {
                    // A lowering screen or rail hangs from its parked overhead
                    // drive, rather than a fictitious set of free-standing door rails.
                    const float anchor = door.closed_bounds.maxs.y + .10F;
                    const float cable = anchor-bounds.maxs.y;
                    if (cable > .01F)
                        for (float side : {-1.F, 1.F})
                        {
                            auto suspension = center;
                            suspension[width_axis] += side*width*.38F;
                            suspension.y = (anchor+bounds.maxs.y)*.5F;
                            frame_box(suspension, {.035F,cable,.035F});
                            suspension.y = anchor+.055F;
                            frame_box(suspension, {.18F,.11F,.18F});
                        }
                }
                continue;
            }
            if (door.visual == Visual::SuspendedBlank || door.visual == Visual::Carriage)
            {
                const auto& assembly = door.visual == Visual::SuspendedBlank ? suspended_blank_ : receiving_carriage_;
                if (assembly.cpu_data())
                {
                    if (visible)
                    {
                        render_queue_.push(assembly,model);
                        record_render_draw(RelayCore::render::RenderPass::Opaque,mesh_triangle_count(assembly));
                    } else
                        shadow_casters_.push(assembly,model);
                } else
                    frame_box(center,size);
                if (door.visual == Visual::SuspendedBlank)
                {
                    // Trolley wheels hang immediately below the room's crossbeam.
                    // The lifting lugs and yoke move with the casting.
                    frame_box({center.x,bounds.maxs.y+.04F,center.z},{width*.67F,.08F,depth*.80F});
                }
                continue;
            }
            if (door.visual == Visual::Leaf)
            {
                queue_interactive_model(*door_models_[lift ? 0 : 1], model, visible);
                continue;
            }
            if (door.visual == Visual::Grille || door.name == "bypass_open" || door.name == "settling_grille")
            {
                // Keep the dock visible through the sliding security grille.
                if (door.visual == Visual::Grille)
                {
                    for (int i = -5; i <= 5; ++i)
                        member(i*(width-.08F)/10.F, 0, .08F, size.y, depth*.65F);
                    for (float y : {-.45F, -.18F, .45F})
                        member(0, y*size.y, width, .14F, depth);
                } else
                {
                    for (int i = -5; i <= 5; ++i)
                        frame_box(center + glm::vec3{i * (size.x - .08F) / 10.F, 0, 0}, {.08F, size.y, size.z * .65F});
                    for (float y : {-.45F, -.18F, .45F})
                        frame_box(center + glm::vec3{0, y * size.y, 0}, {size.x, .14F, size.z});
                }
                if (door.name == "settling_grille" && catch_debris_.cpu_data())
                    for (int i = 0; i < 3; ++i)
                    {
                        const auto position = center + glm::vec3{(i % 2) ? .36F : -.28F, -.91F + i * .29F, -.14F};
                        auto transform = glm::translate(glm::mat4{1}, position);
                        transform = glm::rotate(transform, glm::radians(i % 2 ? -8.F : 11.F), {0, 0, 1});
                        transform = glm::scale(transform, glm::vec3{size.x * .70F, .22F, .12F});
                        if (visible)
                        {
                            render_queue_.push(catch_debris_, transform);
                            record_render_draw(
                                RelayCore::render::RenderPass::Opaque,
                                mesh_triangle_count(catch_debris_)
                            );
                        } else
                            shadow_casters_.push(catch_debris_, transform);
                    }
            } else if (door.name == "filter_flushed")
            {
                frame_box(center, size * glm::vec3{.7F, 1, 1});
                for (float z : {-.46F, -.25F, 0.F, .25F, .46F})
                    frame_box(center + glm::vec3{0, 0, z * size.z}, {size.x, size.y, .085F});
                for (float y : {-.43F, .43F})
                    frame_box(center + glm::vec3{0, y * size.y, 0}, {size.x * .92F, .16F, size.z});
            } else
                queue_interactive_model(*door_models_[lift ? 0 : 1], model, visible);
            if (door.visual != Visual::Legacy)
                continue;
            const auto closed_center = (door.closed_bounds.mins + door.closed_bounds.maxs) * .5F;
            for (const float side : {-1.0F, 1.0F})
            {
                auto rail_center = (sweep_min + sweep_max) * .5F;
                rail_center[depth_axis] = side < 0 ? sweep_min[depth_axis] - .045F : sweep_max[depth_axis] + .045F;
                auto rail_size = glm::vec3{.06F};
                if (lift)
                {
                    rail_size.y = sweep_max.y - sweep_min.y + .08F;
                    for (const float edge : {-1.0F, 1.0F})
                    {
                        rail_center[width_axis] = closed_center[width_axis] + edge * (size[width_axis] * .5F + .035F);
                        frame_box(rail_center, rail_size);
                    }
                } else
                {
                    rail_size[width_axis] = sweep_max[width_axis] - sweep_min[width_axis] + .16F;
                    rail_size.y = .10F;
                    rail_center.y = sweep_max.y + .055F;
                    frame_box(rail_center, rail_size);
                }
                auto drive_center = rail_center;
                drive_center[width_axis] = (sweep_min[width_axis] + sweep_max[width_axis]) * .5F;
                drive_center.y = door.closed_bounds.maxs.y + .14F;
                auto drive_size = glm::vec3{.12F};
                drive_size[width_axis] = .48F;
                drive_size[depth_axis] = .07F;
                frame_box(drive_center, drive_size);
            }
        }
    }

    void WorldSceneRenderer::render_interactive_usables(
        const RelayCore::render::PerspectiveCamera& camera,
        const float scene_time_seconds,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const int focused_usable_index,
        const bool highlight_visible
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        const float focus_pulse = 0.5F + (0.5F * std::sin(scene_time_seconds * 7.5F));

        for (std::size_t usable_index = 0; usable_index < usables.size(); ++usable_index)
        {
            const RelayCore::gameplay::RuntimeUsable& usable = usables[usable_index];
            if ((!usable.enabled
                 && !(usable.consumed && usable.visual_kind == RelayCore::gameplay::UsableVisualKind::Panel))
                || !usable.has_visual_bounds
                || (usable.visual_kind != RelayCore::gameplay::UsableVisualKind::Panel
                    && usable.visual_kind != RelayCore::gameplay::UsableVisualKind::Pickup))
            {
                continue;
            }

            using RelayCore::render::RenderPass;
            const bool camera_visible =
                aabb_intersects_planes(frustum_planes_, usable.visual_bounds.mins, usable.visual_bounds.maxs);
            const bool focused = static_cast<int>(usable_index) == focused_usable_index;
            if (usable.visual_kind == RelayCore::gameplay::UsableVisualKind::Panel)
            {
                using RelayCore::gameplay::UsableFeedbackStyle;
                const auto normal = panel_plane_normal(usable, camera);
                const auto size = usable.visual_bounds.maxs - usable.visual_bounds.mins;
                const glm::vec3 up = std::abs(normal.y) > 0.5F ? glm::vec3{0, 0, 1} : glm::vec3{0, 1, 0};
                const auto right = glm::cross(up, normal);
                const auto axis = thinnest_panel_axis(usable.visual_bounds);
                glm::mat4 model{1.0F};
                model[0] = glm::vec4{right * (axis == PanelPlaneAxis::X ? size.z : size.x), 0};
                model[1] = glm::vec4{glm::cross(normal, right) * (axis == PanelPlaneAxis::Y ? size.z : size.y), 0};
                model[2] = glm::vec4{normal, 0};
                model[3] = glm::vec4{(usable.visual_bounds.mins + usable.visual_bounds.maxs) * 0.5F, 1};
                const bool feedback = usable.feedback_remaining_seconds > 0.0F;
                const bool success = usable.consumed || usable.latched_on
                                     || (feedback && usable.feedback_style == UsableFeedbackStyle::Success);
                const bool warning = feedback && usable.feedback_style == UsableFeedbackStyle::Warning;
                const auto& actuator = success                                      ? panel_success_mesh_
                                       : warning                                    ? panel_warning_mesh_
                                       : (usable.locked || !usable.requirement_met) ? panel_blocked_mesh_
                                       : focused                                    ? panel_highlight_mesh_
                                                                                    : panel_mesh_;
                const auto presentation =
                    usable.authored_entity_index >= 0
                            && static_cast<std::size_t>(usable.authored_entity_index) < panel_presentations_.size()
                        ? panel_presentations_[static_cast<std::size_t>(usable.authored_entity_index)]
                        : PanelPresentation::Door;
                using P = PanelPresentation;
                if (presentation >= P::Rotary)
                {
                    const auto& control = controls_[static_cast<std::size_t>(presentation)];
                    model[1] *= .75F;
                    model[2] *= glm::length(glm::vec3{model[0]});
                    auto handle = glm::translate(model, control.pivot);
                    const auto tilt = [&](float degrees) {
                        return glm::rotate(handle, glm::radians(degrees), {1, 0, 0});
                    };
                    const bool engaged = usable.consumed || usable.latched_on;
                    const float t = feedback && usable.feedback_total_seconds > 0
                                        ? glm::clamp(
                                              1.F - usable.feedback_remaining_seconds / usable.feedback_total_seconds,
                                              0.F,
                                              1.F
                                          )
                                        : 1.F;
                    // The linkage reaches its detent before the contact spring settles.
                    const float travel =
                        glm::smoothstep(0.F, .78F, t)
                        + .035F * glm::smoothstep(.62F, .78F, t) * (1.F - glm::smoothstep(.78F, 1.F, t));
                    const float stroke = warning ? 0.F : 1.F - travel;
                    const float position = engaged ? 1.F - stroke : stroke;
                    const float press = glm::smoothstep(0.F, .25F, t) * (1.F - glm::smoothstep(.46F, .94F, t));
                    if (presentation == P::Bridge)
                    {
                        const auto drive =
                            std::ranges::find(doors, usable.target, &RelayCore::gameplay::RuntimeDoor::name);
                        const float deck = drive == doors.end() ? (engaged ? 1.F : 0.F) : drive->open_fraction;
                        handle = tilt(glm::mix(-36.F, 36.F, deck));
                    } else if (presentation == P::Breaker)
                        handle = tilt(56.F * (1.F - position));
                    else if (presentation == P::Rotary)
                    {
                        const auto drive =
                            std::ranges::find(doors, usable.target, &RelayCore::gameplay::RuntimeDoor::name);
                        const float degrees =
                            drive == doors.end() ? 60.F - 120.F * position : 45.F - 90.F * drive->open_fraction;
                        handle = glm::rotate(handle, glm::radians(degrees), {0, 0, 1});
                    } else if (presentation == P::Rocker)
                        handle = tilt(-17.F + (warning ? 7.F : 34.F) * press);
                    else if (presentation == P::Starter)
                        handle = glm::translate(handle, {0, 0, (warning ? -.02F : -.068F) * press});
                    else if (presentation == P::Emergency && success)
                        handle = glm::translate(handle, {0, 0, -.068F});
                    const auto submit =
                        [&](const auto& mesh, const glm::mat4& transform, const EquipmentFinish* finish = nullptr) {
                            if (!camera_visible)
                            {
                                shadow_casters_.push(mesh, transform);
                                return;
                            }
                            ++diagnostics_.usable_draw_calls;
                            record_render_draw(RenderPass::Opaque, mesh_triangle_count(mesh));
                            if (finish)
                                finish->submit(render_queue_, mesh, transform);
                            else
                                render_queue_.push(mesh, transform, RenderPass::Opaque);
                        };
                    submit(control.body, model, &control.housing_finish);
                    submit(control.handle, handle, &control.handle_finish);
                    if (camera_visible)
                    {
                        const auto lamp = success                                      ? 3
                                          : warning                                    ? 4
                                          : (usable.locked || !usable.requirement_met) ? 1
                                          : focused                                    ? 2
                                                                                       : 0;
                        submit(
                            pilot_lights_[lamp],
                            presentation == P::Bridge ? glm::translate(model, {0, .21F, 0}) : model
                        );
                        constexpr glm::vec3 glow[]{
                            {.20F, .085F, .013F},
                            {.19F, .041F, .012F},
                            {.23F, .14F, .035F},
                            {.045F, .21F, .082F},
                            {.23F, .035F, .012F}
                        };
                        constexpr float slots[]{0, -.089F, 0, .089F, -.089F};
                        const float y = presentation == P::Bridge ? .51F : .30F;
                        const auto lens = glm::vec3{model * glm::vec4{slots[lamp], y, .185F, 1}};
                        active_local_lights_.push_back({lens + normal * .035F, glow[lamp], .47F, false});
                        if (feedback)
                            ++diagnostics_.feedback_draw_calls;
                        if (focused)
                            ++diagnostics_.highlight_draw_calls;
                    }
                    continue;
                }
                const auto& housing = *panel_models_[static_cast<std::size_t>(presentation)];
                queue_interactive_model(housing, model, camera_visible);
                if (!camera_visible)
                {
                    shadow_casters_.push(actuator, model);
                    continue;
                }
                ++diagnostics_.usable_draw_calls;
                record_render_draw(RenderPass::Opaque, mesh_triangle_count(actuator));
                render_queue_.push(actuator, model, RenderPass::Opaque);
                if (feedback)
                {
                    ++diagnostics_.feedback_draw_calls;
                }
                if (focused)
                {
                    ++diagnostics_.highlight_draw_calls;
                }
            } else
            {
                auto bounds = expanded_pickup_visual_bounds(usable.visual_bounds);
                glm::mat4 pickup_model = make_aabb_model_matrix(bounds);
                const bool is_power_fuse = usable.item_id == "power_fuse";
                const bool is_shotgun = usable.item_id == shotgun_item_id;
                const bool is_service_key = usable.item_id == "service_key";
                const bool is_limiter = usable.item_id == "limiter_cassette";
                const auto entity_index = static_cast<std::size_t>(usable.authored_entity_index);
                const auto surface_y = entity_index < pickup_surfaces_.size()
                                           ? pickup_surfaces_[entity_index].value_or(bounds.mins.y)
                                           : bounds.mins.y;
                if (is_limiter)
                {
                    auto origin = (bounds.mins + bounds.maxs) * .5F;
                    origin.y = surface_y + .002F;
                    pickup_model = glm::translate(glm::mat4{1}, origin);
                } else if (is_shotgun)
                {
                    const auto center = (shotgun_world_model_->mins + shotgun_world_model_->maxs) * .5F;
                    auto rotation = glm::rotate(glm::mat4{1}, glm::half_pi<float>(), glm::vec3{0, 1, 0});
                    rotation = glm::rotate(rotation, glm::half_pi<float>(), glm::vec3{0, 0, 1});
                    const auto half = (shotgun_world_model_->maxs - shotgun_world_model_->mins) * .5F;
                    const auto rotated_half = glm::abs(glm::vec3{rotation[0]}) * half.x
                                              + glm::abs(glm::vec3{rotation[1]}) * half.y
                                              + glm::abs(glm::vec3{rotation[2]}) * half.z;
                    auto origin = (bounds.mins + bounds.maxs) * .5F;
                    origin.y = surface_y + rotated_half.y + .002F;
                    bounds = {origin - rotated_half, origin + rotated_half};
                    pickup_model = glm::translate(glm::mat4{1}, origin) * rotation;
                    pickup_model = glm::translate(pickup_model, -center);
                } else if (is_power_fuse)
                {
                    const auto size = bounds.maxs - bounds.mins;
                    auto origin = (bounds.mins + bounds.maxs) * .5F;
                    origin.y = surface_y + .002F - power_fuse_model_->mins.y * size.y;
                    pickup_model = glm::scale(glm::translate(glm::mat4{1}, origin), size);
                    bounds = {origin + power_fuse_model_->mins * size, origin + power_fuse_model_->maxs * size};
                }
                if (!camera_visible)
                {
                    if (is_limiter)
                        queue_interactive_model(*containment_models_[4], pickup_model, false);
                    else if (is_service_key)
                    {
                        for (const auto& part : service_key_model_->parts)
                            shadow_casters_.push(service_key_model_->meshes[part.mesh], pickup_model * part.transform);
                    } else if (is_shotgun)
                    {
                        queue_interactive_model(*shotgun_world_model_, pickup_model, false);
                    } else if (is_power_fuse)
                        shadow_casters_.push(power_fuse_model_->mesh, pickup_model);
                    else
                        shadow_casters_.push(pickup_mesh_, pickup_model);
                    continue;
                }
                ++diagnostics_.usable_draw_calls;
                if (is_limiter)
                    queue_interactive_model(*containment_models_[4], pickup_model, true);
                else if (is_service_key)
                {
                    queue_interactive_model(*service_key_model_, pickup_model, true);
                } else if (is_shotgun)
                {
                    queue_interactive_model(*shotgun_world_model_, pickup_model, true);
                } else if (is_power_fuse)
                {
                    record_render_draw(
                        RenderPass::Opaque,
                        static_cast<std::uint32_t>(power_fuse_model_->mesh.index_count() / 3)
                    );
                    render_queue_
                        .push(power_fuse_model_->mesh, pickup_model, RenderPass::Opaque, &power_fuse_model_->texture);
                } else
                {
                    record_render_draw(RenderPass::Opaque, mesh_triangle_count(pickup_mesh_));
                    render_queue_.push(pickup_mesh_, pickup_model, RenderPass::Opaque);
                }
                if (focused && highlight_visible)
                {
                    if (is_service_key || is_shotgun || is_power_fuse)
                    {
                        const auto frame =
                            expand_aabb(bounds, {0.02F + focus_pulse * 0.01F, 0, 0.02F + focus_pulse * 0.01F});
                        const auto frame_size = frame.maxs - frame.mins;
                        const auto center = (frame.mins + frame.maxs) * .5F;
                        for (const int axis : {0, 2})
                            for (const float side : {-1.0F, 1.0F})
                            {
                                auto bar_center = center;
                                bar_center.y = bounds.mins.y + .012F;
                                bar_center[axis] += side * frame_size[axis] * .5F;
                                auto bar_size = frame_size;
                                bar_size.y = .008F;
                                bar_size[axis] = .008F;
                                ++diagnostics_.highlight_draw_calls;
                                record_render_draw(RenderPass::Overlay, mesh_triangle_count(pickup_highlight_mesh_));
                                render_queue_.push(
                                    pickup_highlight_mesh_,
                                    glm::scale(glm::translate(glm::mat4{1}, bar_center), bar_size),
                                    RenderPass::Overlay
                                );
                            }
                        continue;
                    }
                    ++diagnostics_.highlight_draw_calls;
                    record_render_draw(RenderPass::Overlay, mesh_triangle_count(pickup_highlight_mesh_));
                    render_queue_.push(
                        pickup_highlight_mesh_,
                        make_aabb_model_matrix(expand_aabb(bounds, glm::vec3{0.02F + focus_pulse * 0.01F})),
                        RenderPass::Overlay
                    );
                }
            }
        }
    }
    void WorldSceneRenderer::render_turrets(
        const RelayCore::render::PerspectiveCamera&,
        const std::span<const RelayCore::gameplay::RuntimeTurret> turrets
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        for (const RelayCore::gameplay::RuntimeTurret& turret : turrets)
        {
            const glm::vec3 size = turret.bounds.maxs - turret.bounds.mins;
            const auto& turret_model = turret.destroyed ? destroyed_turret_model_ : turret_model_;
            auto model = glm::translate(glm::mat4{1.0F}, turret.origin);
            model = glm::rotate(model, glm::radians(turret.yaw), glm::vec3{0, 1, 0});
            model = glm::scale(model, size);
            if (!aabb_intersects_planes(frustum_planes_, turret.bounds.mins, turret.bounds.maxs))
            {
                shadow_casters_.push(turret_model->mesh, model);
                continue;
            }

            record_render_draw(
                RelayCore::render::RenderPass::Opaque,
                static_cast<std::uint32_t>(turret_model->mesh.index_count() / 3)
            );
            render_queue_
                .push(turret_model->mesh, model, RelayCore::render::RenderPass::Opaque, &turret_model->texture);
            if (!turret.destroyed && turret.hit_feedback.remaining_seconds > 0)
                render_queue_.items().back().emissive_factor = actor_hit_emission;
            if (turret.enabled && !turret.destroyed && turret.warming_up
                && std::sin(turret.warmup_remaining_seconds * 24.0F) >= 0.0F)
            {
                record_render_draw(RelayCore::render::RenderPass::Opaque, mesh_triangle_count(turret_warning_mesh_));
                render_queue_.push(turret_warning_mesh_, model, RelayCore::render::RenderPass::Opaque);
            }
            if (!turret.destroyed && turret.fire_flash_remaining_seconds > .115F)
            {
                const float yaw = glm::radians(turret.yaw);
                const glm::vec3 muzzle =
                    turret.origin
                    + glm::vec3{std::sin(yaw) * size.z * .49F, size.y * .01F, std::cos(yaw) * size.z * .49F};
                const float fade = (turret.fire_flash_remaining_seconds - .115F) / .045F;
                const glm::vec3 forward{std::sin(yaw), 0, std::cos(yaw)};
                render_effect_streak(muzzle, muzzle + forward * .09F * fade, .025F * fade, player_shot_mesh_);
            }
            if (!turret.destroyed && turret.hit_feedback.remaining_seconds > 0)
                render_spark_burst(
                    turret.hit_feedback.position,
                    turret.hit_feedback.normal,
                    RelayCore::gameplay::actor_hit_seconds - turret.hit_feedback.remaining_seconds,
                    RelayCore::gameplay::actor_hit_seconds
                );
            if (turret.destroyed && turret.hit_flash_remaining_seconds > 0.0F)
            {
                const float yaw = glm::radians(turret.yaw);
                const glm::vec3 head =
                    turret.origin
                    + glm::vec3{std::sin(yaw) * size.z * 0.42F, -size.y * 0.25F, std::cos(yaw) * size.z * 0.42F};
                render_spark_burst(head, {0, 1, 0}, .32F - turret.hit_flash_remaining_seconds, .32F);
            }
        }
    }

    void WorldSceneRenderer::render_shot_trace(
        const RelayCore::render::PerspectiveCamera& camera,
        const RelayCore::gameplay::CombatShotTrace& trace,
        const bool hostile,
        const bool pellet
    )
    {
        if (trace.remaining_seconds <= 0.0F)
            return;
        const float lifetime = hostile ? .08F : (pellet ? .06F : .25F);
        const float age = std::max(0.F, lifetime - trace.remaining_seconds);
        if (trace.impact)
            render_spark_burst(
                trace.end,
                trace.impact->normal,
                age,
                pellet ? .06F : .16F,
                trace.impact->surface,
                pellet ? .72F : 1.F,
                pellet
            );
        const float visible_seconds = hostile ? .08F : (pellet ? .055F : .065F);
        if (age >= visible_seconds)
            return;
        const auto weapon = apply_viewmodel_motion(
            pellet ? shotgun_transform(camera, age) : pistol_transform(camera, age, .24F),
            viewmodel_motion_
        );
        const glm::vec3 muzzle = pellet ? glm::vec3{0, -.01645F, -.680F} : glm::vec3{0, .047F, -.174F};
        const glm::vec3 visual_start =
            hostile ? trace.start : trace.start + glm::vec3{weapon * glm::vec4{muzzle, 1}} - camera.position();
        const glm::vec3 delta = trace.end - visual_start;
        const float distance = glm::length(delta);
        if (distance <= 0.05F)
            return;

        const glm::vec3 forward = delta / distance;
        const float front = glm::clamp(.15F + age / visible_seconds, 0.F, 1.F);
        const float end_distance = front * distance;
        const float start_distance = std::max(0.F, end_distance - (pellet ? .16F : (hostile ? .55F : .45F)));
        if (end_distance <= start_distance)
            return;

        const auto& mesh = hostile ? turret_shot_mesh_ : (pellet ? pellet_mesh_ : player_shot_mesh_);
        const float width = (pellet ? .004F : (hostile ? .011F : .009F)) * (1 - age / visible_seconds);
        render_effect_streak(
            visual_start + forward * start_distance,
            visual_start + forward * end_distance,
            width,
            mesh
        );
    }

    void WorldSceneRenderer::render_discharge(const Discharge& d, const RelayCore::render::PerspectiveCamera& camera)
    {
        using Phase = Discharge::Phase;
        using RelayCore::render::RenderPass;
        const auto submit = [&](const auto& mesh, const glm::mat4& model, RenderPass pass = RenderPass::Overlay) {
            record_render_draw(pass, mesh_triangle_count(mesh));
            render_queue_.push(mesh, model, pass, nullptr, false);
        };
        const auto source = Discharge::electrode;
        const glm::vec3 up{0, 1, 0};
        submit(emitter_, glm::translate(glm::mat4{1}, source), RenderPass::Opaque);
        if (d.phase == Phase::Idle)
            return;
        const float t = static_cast<float>(d.age);
        const auto floor = d.center + up * .019F;
        const auto origin = glm::translate(glm::mat4{1}, floor);
        const auto arc = [&](glm::vec3 a, glm::vec3 b, float spread, int seed) {
            const auto axis = glm::normalize(b - a);
            const auto x = glm::normalize(glm::cross(axis, std::abs(axis.y) > .9F ? glm::vec3{1, 0, 0} : up));
            glm::mat4 model{1};
            model[0] = glm::vec4{x * spread, 0};
            model[1] = glm::vec4{b - a, 0};
            model[2] = glm::vec4{glm::cross(x, axis) * spread, 0};
            model[3] = glm::vec4{a, 1};
            submit(arcs_[seed % arcs_.size()], model);
        };
        const auto ribbon = [&](glm::vec3 a, glm::vec3 b, float width, const auto& mesh) {
            const auto middle = (a + b) * .5F;
            const auto eye = camera.position() - middle;
            const auto side = glm::cross(b - a, eye);
            if (glm::dot(side, side) < .00001F)
                return;
            const glm::mat4 model{
                glm::vec4{glm::normalize(side) * width, 0},
                glm::vec4{b - a, 0},
                glm::vec4{glm::normalize(glm::cross(side, b - a)), 0},
                glm::vec4{middle, 1}
            };
            transparent_submissions_.push_back(
                {&mesh, model, glm::dot(-eye, camera.forward()), mesh_triangle_count(mesh)}
            );
        };
        const int frame = static_cast<int>(t * 48);
        if (d.phase != Phase::Recovering)
        {
            const bool locked = d.phase == Phase::Locked;
            const float charge = locked ? t / static_cast<float>(Discharge::delay_seconds) : 0;
            submit(locked ? locked_ : tracking_, glm::rotate(origin, locked ? 0.F : t * 1.2F, up));
            const float spin = locked ? 0.F : t * 1.2F;
            for (int i = 0; i < 6; ++i)
            {
                const float angle = spin + glm::two_pi<float>() * i / 6;
                const glm::vec3 rim = floor + glm::vec3{std::cos(angle), 0, std::sin(angle)} * Discharge::radius;
                if (i % 2 == 0)
                {
                    if (locked)
                    {
                        // A short pulse at engagement and a travelling focus remain visible above the floor.
                        const float pulse = std::exp(-11.F * t);
                        ribbon(rim, source, .125F + .28F * pulse, focus_);
                        const auto travel = (source - rim) * .16F;
                        const auto spot = glm::mix(source, rim, .36F + .64F * charge);
                        ribbon(spot - travel, spot + travel, .34F, focus_);
                    } else
                        ribbon(rim, source, .135F, sweep_);
                }
                if (locked && (frame / 3 + i) % 3 == 0)
                {
                    const auto tip = glm::mix(rim, source, .058F + .15F * charge);
                    arc(rim, tip, .34F, i + frame);
                    ribbon(rim - up * .1F, tip, .18F, halo_);
                }
            }
            if (locked)
            {
                const float reach = .18F + charge * .82F;
                ribbon(source - up * (reach + .18F), source + up * .16F, .53F, halo_);
                arc(source - up * reach, source, .34F, frame);
                active_local_lights_.push_back({source - up * .1F, glm::vec3{.38F, .61F, 1.3F} * (1 + charge), 1.65F});
            }
            active_local_lights_.push_back(
                {floor + up * .36F, locked ? glm::vec3{1.45F + charge, .24F, .04F} : glm::vec3{.6F, .36F, .09F}, 1.7F}
            );
            return;
        }
        if (t > .07F)
            submit(scorch_, origin);
        if (t < .24F)
        {
            const float flash = std::exp(-13 * t) + .47F * std::exp(-52 * std::abs(t - .081F));
            ribbon(floor - up * .38F, source + up * .2F, .42F + .5F * flash, halo_);
            arc(floor, source, .42F + flash, frame);
            if (t < .12F)
                arc(floor, source, .75F, frame + 2);
            active_local_lights_.push_back({floor + up * .66F, glm::vec3{2.6F, 3.6F, 5.1F} * flash, 3.3F});
            active_local_lights_.push_back({source - up * .45F, glm::vec3{2.1F, 2.6F, 4.F} * flash, 2.8F});
        }
        if (t < .46F)
        {
            render_spark_burst(floor, up, t, .46F, RelayCore::SurfaceMaterial::Metal, 2.45F);
            const float angle = frame * 2.4F;
            arc(floor + up * .05F, floor + glm::vec3{std::sin(angle), .12F, std::cos(angle)} * (1 - t * 2), .21F, frame
            );
        }
        if (t < .85F)
        {
            const float size = .87F * std::sin(t * 3.69F);
            const auto center = floor + glm::vec3{.25F * t, .12F + t * .82F, 0};
            const glm::mat4 puff{
                glm::vec4{camera.right() * size, 0},
                glm::vec4{camera.up() * size, 0},
                glm::vec4{-camera.forward() * size, 0},
                glm::vec4{center, 1}
            };
            transparent_submissions_.push_back(
                {&steam_mesh_,
                 puff,
                 glm::dot(center - camera.position(), camera.forward()),
                 mesh_triangle_count(steam_mesh_)}
            );
        }
    }

    void WorldSceneRenderer::render_effect_streak(
        glm::vec3 start,
        glm::vec3 end,
        float width,
        const RelayCore::render::StaticColorMesh& mesh
    )
    {
        const auto delta = end - start;
        const float length = glm::length(delta);
        if (length < .0001F || width <= 0)
            return;
        const auto forward = delta / length;
        const auto reference = std::abs(forward.y) > .95F ? glm::vec3{0, 0, 1} : glm::vec3{0, 1, 0};
        const auto right = glm::normalize(glm::cross(reference, forward));
        glm::mat4 model{1};
        model[0] = glm::vec4{right * width, 0};
        model[1] = glm::vec4{glm::cross(forward, right) * width, 0};
        model[2] = glm::vec4{forward * length, 0};
        model[3] = glm::vec4{(start + end) * .5F, 1};
        record_render_draw(RelayCore::render::RenderPass::Overlay, mesh_triangle_count(mesh));
        render_queue_.push(mesh, model, RelayCore::render::RenderPass::Overlay, nullptr, false);
    }

    void WorldSceneRenderer::render_spark_burst(
        glm::vec3 origin,
        glm::vec3 normal,
        float age,
        float duration,
        RelayCore::SurfaceMaterial surface,
        float scale,
        bool pellet
    )
    {
        if (age < 0 || age >= duration)
            return;
        const float fade = 1 - age / duration;
        normal = glm::dot(normal, normal) > .0001F ? glm::normalize(normal) : glm::vec3{0, 1, 0};
        const auto reference = std::abs(normal.y) > .95F ? glm::vec3{0, 0, 1} : glm::vec3{0, 1, 0};
        const auto right = glm::normalize(glm::cross(normal, reference));
        const auto up = glm::cross(normal, right);
        const bool glass = surface == RelayCore::SurfaceMaterial::Glass;
        const bool wood = surface == RelayCore::SurfaceMaterial::Crate;
        const bool metal = weapon_impact_is_metal(surface);
        const float speed = metal ? 1.45F : glass ? .91F : wood ? .77F : .55F;
        const auto& mesh = metal ? turret_shot_mesh_ : wood ? casing_mesh_ : glass ? pellet_mesh_ : dust_mesh_;
        const float length = metal ? .058F : wood ? .045F : glass ? .023F : .024F;
        const float width = metal ? .004F : wood ? .006F : glass ? .011F : .016F + age * .12F;
        for (int i = 0; i < (pellet ? 2 : metal ? 6 : 4); ++i)
        {
            const float angle = i * 2.399963F;
            const auto velocity =
                (normal * (.5F + i * .09F) + right * std::cos(angle) * .65F + up * std::sin(angle) * .65F) * speed;
            // Keep both endpoints on the exposed side, even on floors and sloped faces.
            const auto exposed = [&](glm::vec3 offset) {
                return origin + (offset + normal * std::max(0.F, width - glm::dot(offset, normal))) * scale;
            };
            const auto tip = normal * .012F + velocity * (age + .018F) - glm::vec3{0, 2.5F * age * age, 0};
            render_effect_streak(
                exposed(tip - glm::normalize(velocity) * length * fade),
                exposed(tip),
                width * fade * scale,
                mesh
            );
        }
    }

    void WorldSceneRenderer::render_inspector_pick(
        const RelayCore::render::PerspectiveCamera&,
        const float scene_time_seconds,
        const RelayCore::render::InspectorDiagnostics& inspector
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (!inspector.has_pick)
        {
            return;
        }

        const RelayCore::physics::Aabb expanded_bounds = inspector_expanded_bounds(inspector, scene_time_seconds);
        if (!aabb_intersects_planes(frustum_planes_, expanded_bounds.mins, expanded_bounds.maxs))
        {
            return;
        }

        RelayCore::render::StaticColorMesh* highlight_mesh = &inspector_solid_mesh_;
        if (inspector.object_kind == "usable")
        {
            highlight_mesh = &inspector_usable_mesh_;
        } else if (inspector.object_kind == "door")
        {
            highlight_mesh = &inspector_door_mesh_;
        } else if (inspector.object_kind == "trigger")
        {
            highlight_mesh = &inspector_trigger_mesh_;
        }

        ++diagnostics_.inspector_draw_calls;
        record_render_draw(RelayCore::render::RenderPass::Overlay, mesh_triangle_count(*highlight_mesh));
        render_queue_
            .push(*highlight_mesh, make_aabb_model_matrix(expanded_bounds), RelayCore::render::RenderPass::Overlay);

        const glm::vec3 hit_half_extents{
            inspector.object_kind == "solid" ? 0.045F : 0.055F,
            inspector.object_kind == "solid" ? 0.045F : 0.055F,
            inspector.object_kind == "solid" ? 0.045F : 0.055F,
        };
        const RelayCore::physics::Aabb hit_bounds{
            .mins = inspector.hit_point - hit_half_extents,
            .maxs = inspector.hit_point + hit_half_extents,
        };
        if (!aabb_intersects_planes(frustum_planes_, hit_bounds.mins, hit_bounds.maxs))
        {
            return;
        }

        ++diagnostics_.inspector_marker_draw_calls;
        record_render_draw(RelayCore::render::RenderPass::Overlay, mesh_triangle_count(inspector_hit_mesh_));
        render_queue_.push(
            inspector_hit_mesh_,
            make_centered_box_model_matrix(inspector.hit_point, hit_half_extents),
            RelayCore::render::RenderPass::Overlay
        );
    }
} // namespace RelayGame
