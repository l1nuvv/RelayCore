#pragma once

#include "relaycore/gameplay/combat_runtime.h"
#include "relaycore/gameplay/interaction_runtime.h"
#include "relaycore/render/blockout_mesh_builder.h"
#include "relaycore/render/mesh.h"
#include "relaycore/render/render_authoring_config.h"
#include "relaycore/render/render_diagnostics.h"
#include "relaycore/render/render_queue.h"
#include "relaycore/render/static_model.h"
#include "relaygame/containment_encounter.h"
#include "relaygame/discharge.h"
#include "relaygame/enemy_runtime.h"
#include "relaygame/player_feedback.h"
#include "relaygame/relay_exchange_feedback.h"
#include "relaygame/scientist_pose.h"
#include "relaygame/static_props.h"
#include "relaygame/weapon_presentation.h"
#include "relaygame/world_environment.h"
#include "relaygame/world_scene_data.h"

#include <array>
#include <cstdint>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace RelayCore
{
    struct BlockoutLevel;
    class Renderer;
} // namespace RelayCore

namespace RelayCore::render
{
    class PerspectiveCamera;
    struct IrradianceProbeVolume;
    struct ReflectionProbe;
} // namespace RelayCore::render

namespace RelayGame
{
    class WorldSceneRenderer {
    public:
        enum class TurretAssets {
            Preload,
            Unneeded,
        };

        // Only opt out when the caller owns the complete runtime turret list for this scene.
        void initialize(
            const PreparedWorldSceneData& scene_data,
            RelayCore::render::StaticModelCache& models,
            TurretAssets turret_assets = TurretAssets::Preload
        );

        void shutdown() noexcept;
        [[nodiscard]] auto resource_items() const -> std::vector<RelayCore::render::RenderItem>;
        [[nodiscard]] auto irradiance() const noexcept
            -> const std::shared_ptr<const RelayCore::render::IrradianceProbeVolume>&
        {
            return irradiance_;
        }

        void render(
            RelayCore::Renderer& renderer,
            const RelayCore::render::PerspectiveCamera& camera,
            float scene_time_seconds,
            std::span<const RelayCore::gameplay::RuntimeDoor> doors,
            std::span<const RelayCore::gameplay::RuntimeTurret> turrets,
            std::span<const RelayCore::gameplay::RuntimeUsable> usables,
            int focused_usable_index,
            const RelayCore::render::InspectorDiagnostics& inspector,
            bool inspector_visible,
            std::span<const std::string> activated_targets = {},
            const ScientistPose& scientist = {},
            std::span<const EnvironmentEffect> environment = {},
            std::span<const RuntimeEnemy> enemies = {},
            const RelayCore::gameplay::PlayerCombatState* player_combat = nullptr,
            std::span<const RelayCore::gameplay::CombatShotTrace> pellet_traces = {},
            const ContainmentEncounter* containment = nullptr,
            std::span<const BulletImpactMark> bullet_impact_marks = {},
            const Discharge& discharge = {},
            const RelayExchangeFeedback& relay_exchange = {}
        );

        void prepare_render_queue(
            const RelayCore::render::PerspectiveCamera& camera,
            float scene_time_seconds,
            std::span<const RelayCore::gameplay::RuntimeDoor> doors,
            std::span<const RelayCore::gameplay::RuntimeTurret> turrets,
            std::span<const RelayCore::gameplay::RuntimeUsable> usables,
            int focused_usable_index,
            const RelayCore::render::InspectorDiagnostics& inspector,
            bool inspector_visible,
            std::span<const std::string> activated_targets = {},
            const ScientistPose& scientist = {},
            std::span<const EnvironmentEffect> environment = {},
            std::span<const RuntimeEnemy> enemies = {},
            const RelayCore::gameplay::PlayerCombatState* player_combat = nullptr,
            std::span<const RelayCore::gameplay::CombatShotTrace> pellet_traces = {},
            const ContainmentEncounter* containment = nullptr,
            std::span<const BulletImpactMark> bullet_impact_marks = {},
            const Discharge& discharge = {},
            const RelayExchangeFeedback& relay_exchange = {}
        );

        [[nodiscard]] auto render_items() const noexcept -> std::span<const RelayCore::render::RenderItem>
        {
            return render_queue_.items();
        }

        [[nodiscard]] auto local_lights() const noexcept -> std::span<const RelayCore::render::LocalLight>
        {
            return active_local_lights_;
        }

        [[nodiscard]] auto
        prepare_shotgun_viewmodel(const RelayCore::render::PerspectiveCamera& camera, float cycle_remaining_seconds)
            -> std::span<const RelayCore::render::RenderItem>;

        [[nodiscard]] auto prepare_pistol_viewmodel(
            const RelayCore::render::PerspectiveCamera& camera,
            float cycle_remaining_seconds,
            float refire_seconds
        ) -> std::span<const RelayCore::render::RenderItem>;

        void render_pistol_viewmodel(
            RelayCore::Renderer& renderer,
            const RelayCore::render::PerspectiveCamera& camera,
            float cycle_remaining_seconds,
            float refire_seconds
        );

        void update_viewmodel_motion(float dt, const ScientistPose& pose, bool shotgun)
        {
            if (!pose.visible)
                viewmodel_motion_ = {};
            else
                viewmodel_motion_.update(
                    dt,
                    pose.forward,
                    pose.stride_phase,
                    pose.stride_amount,
                    pose.landing,
                    shotgun,
                    pose.grounded,
                    pose.vertical_speed
                );
        }
        [[nodiscard]] auto diagnostics() const noexcept -> const RelayCore::render::WorldDiagnostics&;
        void render_shotgun_viewmodel(
            RelayCore::Renderer& renderer,
            const RelayCore::render::PerspectiveCamera& camera,
            float cycle_remaining_seconds
        );

        [[nodiscard]] auto authoring_warnings() const noexcept
            -> const std::vector<RelayCore::render::AuthoringWarningDiagnostics>&;

    private:
        ViewmodelMotion viewmodel_motion_{};
        static constexpr glm::vec3 status_amber{1.F, .52F / 1.35F, .045F / 1.35F};
        static constexpr glm::vec3 status_green{.12F / 1.05F, 1.F, .35F / 1.05F};
        static constexpr glm::vec3 actor_hit_emission{.65F, .35F, .12F};
        void initialize_prop_meshes(RelayCore::render::ColorPipelineMode pipeline);
        void initialize_environment_meshes(RelayCore::render::ColorPipelineMode pipeline);
        void render_environment(
            const RelayCore::render::PerspectiveCamera& camera,
            std::span<const EnvironmentEffect> effects,
            std::span<const RelayCore::gameplay::RuntimeDoor> doors,
            std::span<const RelayCore::gameplay::RuntimeUsable> usables
        );

        void render_glass_damage(std::span<const BulletImpactMark> marks);
        void render_scientist(const ScientistPose& pose);
        void
        render_containment(const ContainmentEncounter& encounter, bool ready, bool limiter_installed, bool powered);

        void render_doors(
            const RelayCore::render::PerspectiveCamera& camera,
            std::span<const RelayCore::gameplay::RuntimeDoor> doors
        );

        void render_interactive_usables(
            const RelayCore::render::PerspectiveCamera& camera,
            float scene_time_seconds,
            std::span<const RelayCore::gameplay::RuntimeDoor> doors,
            std::span<const RelayCore::gameplay::RuntimeUsable> usables,
            int focused_usable_index,
            bool highlight_visible
        );

        void render_turrets(
            const RelayCore::render::PerspectiveCamera& camera,
            std::span<const RelayCore::gameplay::RuntimeTurret> turrets
        );
        void render_shot_trace(
            const RelayCore::render::PerspectiveCamera& camera,
            const RelayCore::gameplay::CombatShotTrace& trace,
            bool hostile,
            bool pellet = false
        );
        void render_discharge(const Discharge& discharge, const RelayCore::render::PerspectiveCamera& camera);
        void render_effect_streak(
            glm::vec3 start,
            glm::vec3 end,
            float width,
            const RelayCore::render::StaticColorMesh& mesh
        );
        void render_spark_burst(
            glm::vec3 origin,
            glm::vec3 normal,
            float age,
            float duration,
            RelayCore::SurfaceMaterial surface = RelayCore::SurfaceMaterial::Metal,
            float scale = 1,
            bool pellet = false
        );

        void render_inspector_pick(
            const RelayCore::render::PerspectiveCamera& camera,
            float scene_time_seconds,
            const RelayCore::render::InspectorDiagnostics& inspector
        );

        void record_visible_chunk(bool transparent) noexcept;

        void record_render_draw(RelayCore::render::RenderPass pass, std::uint32_t triangles) noexcept;

        void queue_interactive_model(
            const RelayCore::render::ModelAsset& asset,
            const glm::mat4& model,
            bool visible,
            bool emissive_enabled = true,
            bool hit = false
        );

        struct RenderChunk {
            RelayCore::render::StaticColorMesh mesh{};
            glm::vec3 mins{};
            glm::vec3 maxs{};
            std::uint32_t triangle_count = 0;
            bool transparent = false;
            bool casts_directional_shadow = true;
        };

        std::array<glm::vec4, 6> frustum_planes_{};
        RelayCore::render::StaticColorMesh door_guide_mesh_{};
        RelayCore::render::StaticColorMesh bridge_tread_mesh_{};
        RelayCore::render::StaticColorMesh panel_mesh_{};
        std::array<std::shared_ptr<const RelayCore::render::ModelAsset>, 2> door_models_;
        std::array<std::shared_ptr<const RelayCore::render::ModelAsset>, 4> panel_models_;
        enum class EquipmentPart {
            Housing,
            Handle,
            Wheel,
            Gauge
        };
        struct EquipmentFinish {
            RelayCore::render::Texture2D albedo, surface;
            void bake(
                RelayCore::render::CpuColorMeshData& mesh,
                PanelPresentation style,
                EquipmentPart part,
                RelayCore::render::ColorPipelineMode pipeline
            );
            void submit(
                RelayCore::render::RenderQueue& queue,
                const RelayCore::render::StaticColorMesh& mesh,
                const glm::mat4& model
            ) const;
        };
        EquipmentFinish dial_finish_, wheel_finish_;
        struct Control {
            EquipmentFinish housing_finish, handle_finish;
            RelayCore::render::StaticColorMesh body, handle;
            glm::vec3 pivot{};
        };
        std::array<Control, static_cast<std::size_t>(PanelPresentation::Count)> controls_;
        std::array<RelayCore::render::StaticColorMesh, 5> pilot_lights_;
        std::vector<PanelPresentation> panel_presentations_;
        std::vector<std::optional<float>> pickup_surfaces_;
        RelayCore::render::StaticColorMesh scientist_thigh_mesh_{};
        RelayCore::render::StaticColorMesh scientist_shin_mesh_{};
        RelayCore::render::StaticColorMesh scientist_shoe_mesh_{};
        RelayCore::render::StaticColorMesh scientist_coat_mesh_{};
        RelayCore::render::StaticColorMesh panel_blocked_mesh_{};
        RelayCore::render::StaticColorMesh panel_highlight_mesh_{};
        RelayCore::render::StaticColorMesh panel_success_mesh_{};
        RelayCore::render::StaticColorMesh panel_warning_mesh_{};
        RelayCore::render::StaticColorMesh pickup_mesh_{};
        RelayCore::render::StaticColorMesh pickup_highlight_mesh_{};
        RelayCore::render::StaticColorMesh inspector_usable_mesh_{};
        RelayCore::render::StaticColorMesh inspector_door_mesh_{};
        RelayCore::render::StaticColorMesh inspector_trigger_mesh_{};
        RelayCore::render::StaticColorMesh inspector_solid_mesh_{};
        RelayCore::render::StaticColorMesh inspector_hit_mesh_{};
        RelayCore::render::StaticColorMesh sweep_, focus_, halo_;
        void initialize_discharge(RelayCore::render::ColorPipelineMode pipeline);
        RelayCore::render::StaticColorMesh emitter_, tracking_, locked_, scorch_, relay_exchange_mesh_;
        std::array<RelayCore::render::StaticColorMesh, 5> arcs_;
        RelayCore::render::StaticColorMesh player_shot_mesh_{};
        RelayCore::render::StaticColorMesh dust_mesh_{};
        RelayCore::render::StaticColorMesh casing_mesh_{};
        RelayCore::render::StaticColorMesh pellet_mesh_{};
        std::array<RelayCore::render::StaticColorMesh, 4> bullet_impact_meshes_{};
        RelayCore::render::StaticColorMesh glass_crack_geometry_, glass_stress_haze_;
        std::vector<BulletImpactMark> glass_mark_cache_;
        RelayCore::render::ColorPipelineMode glass_color_pipeline_{};
        RelayCore::render::StaticColorMesh turret_shot_mesh_{};
        RelayCore::render::StaticColorMesh turret_warning_mesh_{};
        std::array<RelayCore::render::StaticColorMesh, 2> rover_signal_meshes_{};
        std::array<std::shared_ptr<const RelayCore::render::ModelAsset>, 2> shooter_models_;
        std::array<std::shared_ptr<const RelayCore::render::ModelAsset>, 5> containment_models_;
        std::vector<RenderChunk> render_chunks_{};
        std::shared_ptr<const RelayCore::render::StaticModel> enemy_model_;
        std::array<std::shared_ptr<const RelayCore::render::StaticModel>, 4> rover_wheel_models_{};
        std::shared_ptr<const RelayCore::render::StaticModel> destroyed_enemy_model_;
        std::shared_ptr<const RelayCore::render::StaticModel> power_fuse_model_;
        std::shared_ptr<const RelayCore::render::ModelAsset> service_key_model_;
        std::shared_ptr<const RelayCore::render::ModelAsset> shotgun_world_model_;
        std::array<std::shared_ptr<const RelayCore::render::ModelAsset>, 2> shotgun_view_models_;
        RelayCore::render::RenderQueue shotgun_viewmodel_;
        std::array<std::shared_ptr<const RelayCore::render::ModelAsset>, 2> pistol_models_;
        RelayCore::render::RenderQueue pistol_viewmodel_;
        std::shared_ptr<const RelayCore::render::StaticModel> turret_model_;
        std::shared_ptr<const RelayCore::render::StaticModel> destroyed_turret_model_;
        std::vector<WorldLocalLight> local_lights_{};
        RelayCore::render::AmbientVolume ambient_volume_{};
        std::string ambient_volume_stop_target_{};
        std::shared_ptr<const RelayCore::render::IrradianceProbeVolume> irradiance_;
        std::shared_ptr<const RelayCore::render::ReflectionProbe> reflection_;
        std::vector<EnvironmentEffect> environment_{};
        RelayCore::render::StaticColorMesh fan_frame_mesh_, fan_rotor_mesh_, steam_mesh_;
        RelayCore::render::StaticColorMesh line_repeater_plate_, line_repeater_arm_;
        RelayCore::render::StaticColorMesh louver_housing_, louver_blade_;
        RelayCore::render::StaticColorMesh dial_case_, dial_needle_, filter_vessel_, lever_, handwheel_;
        RelayCore::render::StaticColorMesh breakable_glass_mesh_;
        std::array<RelayCore::render::StaticColorMesh, glass_cell_count> glass_shard_meshes_, glass_edge_meshes_;
        RelayCore::render::StaticColorMesh float_indicator_, water_jet_, water_surface_, catch_debris_;
        struct WaterInletMesh {
            int drive;
            RelayCore::render::StaticColorMesh mesh;
        };
        std::vector<WaterInletMesh> water_inlet_meshes_;
        std::array<RelayCore::render::StaticColorMesh, 3> containment_meshes_;
        std::array<RelayCore::render::StaticColorMesh, decal_marks.size()> decal_meshes_;
        std::array<RelayCore::render::StaticColorMesh, 16> lamp_meshes_;
        // Optical bench parts are reusable local-space hardware; the authored drives
        // continue to own the puzzle, not a second renderer-side state machine.
        RelayCore::render::StaticColorMesh projection_field_, projection_shadow_, projection_blank_shadow_;
        RelayCore::render::StaticColorMesh projection_lamp_, projection_stencil_frame_, projection_stencil_plate_;
        RelayCore::render::StaticColorMesh projection_probe_body_, projection_probe_rod_;
        RelayCore::render::StaticColorMesh suspended_blank_, receiving_carriage_;
        RelayCore::render::StaticColorMesh shadowgraph_part_, shadowgraph_template_, shadowgraph_mount_, shadowgraph_park_stop_;
        struct EnvironmentPuff {
            glm::vec3 position;
            float size;
        };
        std::vector<EnvironmentPuff> environment_puffs_;
        struct TransparentSubmission {
            const RelayCore::render::StaticColorMesh* mesh = nullptr;
            glm::mat4 model{1.0F};
            float depth = 0.0F;
            std::uint32_t triangles = 0;
        };
        std::vector<TransparentSubmission> transparent_submissions_{};
        std::vector<RelayCore::render::LocalLight> active_local_lights_{};
        std::vector<RelayCore::render::AuthoringWarningDiagnostics> authoring_warnings_{};
        struct PropInstance {
            std::shared_ptr<const RelayCore::render::StaticModel> model;
            glm::mat4 transform{1};
            std::shared_ptr<const RelayCore::render::ModelAsset> asset;
            bool casts_shadow = true;
        };
        std::vector<PropInstance> props_;
        RelayCore::render::RenderQueue render_queue_{};
        RelayCore::render::RenderQueue shadow_casters_{};
        RelayCore::render::WorldDiagnostics diagnostics_{};
        RelayCore::render::RenderQueue static_prop_draws_{};
        std::uint32_t static_prop_triangles_ = 0;
    };
} // namespace RelayGame
