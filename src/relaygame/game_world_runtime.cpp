#include "relaygame/game_world_runtime.h"

#include "relaycore/app/engine_services.h"
#include "relaycore/audio/audio_system.h"
#include "relaycore/core/log.h"
#include "relaycore/core/paths.h"
#include "relaycore/core/profiling.h"
#include "relaycore/debug/inspector_source_reference.h"
#include "relaycore/physics/collision.h"
#include "relaycore/platform/window.h"
#include "relaycore/render/renderer.h"
#include "relaygame/diagnostics_publication_policy.h"
#include "relaygame/enemy_navigation.h"
#include "relaygame/player_controller_config.h"
#include "relaygame/usable_interaction.h"
#include "relaygame/weapon_presentation.h"
#include "relaygame/world_inspector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace RelayGame
{
    namespace
    {
        constexpr std::string_view bridge_load = "power_load_bridge";
        constexpr std::array<std::pair<std::string_view, std::string_view>, 3> power_loads{{
            {"power_load_exhaust", "вытяжка"},
            {bridge_load, "мост"},
            {"power_load_pump", "насос"},
        }};
        constexpr int power_load_capacity = 2;

        auto is_power_load(std::string_view target) -> bool
        {
            return std::ranges::any_of(power_loads, [&](const auto& load) {
                return load.first == target;
            });
        }

        auto occupied_power_loads(std::span<const std::string> active, bool bridge_retracting) -> int
        {
            return static_cast<int>(std::ranges::count_if(power_loads, [&](const auto& load) {
                return std::ranges::find(active, load.first) != active.end()
                       || (load.first == bridge_load && bridge_retracting);
            }));
        }

        [[nodiscard]] auto level_name_from_path(const std::string& level_path) -> std::string
        {
            RELAYCORE_PROFILE_FUNCTION();
            if (level_path.empty())
            {
                return {};
            }

            const std::filesystem::path path{level_path};
            const std::string stem = path.stem().string();
            return stem.empty() ? path.filename().string() : stem;
        }

        [[nodiscard]] auto is_stress_level_name(const std::string& level_name) -> bool
        {
            RELAYCORE_PROFILE_FUNCTION();
            return level_name.starts_with("stress_room_");
        }

        [[nodiscard]] auto
        has_authored_inspector_name(const RelayCore::BlockoutLevel& level, const RuntimeObjectHandle& object) -> bool
        {
            if (object.authored_entity_index < 0
                || static_cast<std::size_t>(object.authored_entity_index) >= level.entities.size())
                return false;
            const auto& properties = level.entities[static_cast<std::size_t>(object.authored_entity_index)].properties;
            const auto name = properties.find("targetname");
            return name != properties.end() && !name->second.empty() && name->second == object.name;
        }

        [[nodiscard]] auto
        find_unique_inspector_name(const RuntimeObjectRegistry& registry, RuntimeObjectKind kind, std::string_view name)
            -> const RuntimeObjectHandle*
        {
            const RuntimeObjectHandle* match = nullptr;
            for (const auto& object : registry.objects())
                if (object.kind == kind && object.name == name)
                {
                    if (match)
                        return nullptr;
                    match = &object;
                }
            return match;
        }
    } // namespace

    void Discharge::step(
        const double dt,
        const glm::vec3 feet,
        RelayCore::gameplay::PlayerCombatState& player,
        const std::span<RuntimeEnemy> enemies
    )
    {
        age += dt;
        constexpr double epsilon = 1e-9;
        if (phase == Phase::Recovering)
        {
            if (age + epsilon < recovery_seconds)
                return;
            phase = Phase::Idle;
        }
        if (phase == Phase::Idle)
        {
            // The lower bay between the stair screen, intake cabinets and gallery lip.
            if (!player.alive || feet.y >= 2.64F || feet.x < -3.1F || feet.x > 3 || feet.z < -2.8F || feet.z > 3.46F)
                return;
            phase = Phase::Tracking;
            age = 0;
        }
        if (phase == Phase::Tracking)
        {
            center = feet;
            if (age + epsilon >= tracking_seconds)
            {
                phase = Phase::Locked;
                age = 0;
            }
            return;
        }
        if (age + epsilon < delay_seconds)
            return;

        phase = Phase::Recovering;
        age = 0;
        const auto inside = [&](glm::vec3 position) {
            const auto delta = position - center;
            return (position.y >= 2.64F) == (center.y >= 2.64F)
                   && delta.x * delta.x + delta.z * delta.z <= radius * radius;
        };
        constexpr float damage = 32;
        if (player.alive && inside(feet))
            static_cast<void>(RelayCore::gameplay::apply_player_damage(player, damage, "Разрядник", center));
        for (auto& enemy : enemies)
        {
            auto& state = enemy.state;
            if (state.mode == EnemyMode::Dead || !inside(state.position))
                continue;
            state.health = std::max(0.F, state.health - damage);
            if (state.health == 0)
            {
                state.mode = EnemyMode::Dead;
                state.timer = 0;
            }
        }
    }

    void GameWorldRuntime::load_level_session(const RelayCore::core::EngineConfig& config, LevelSession session)
    {
        RELAYCORE_PROFILE_ZONE_N("GameWorldRuntime::load_level_session");
        const glm::vec3 spawn_position = session.spawn_position;
        const auto spawn_view_angles = session.spawn_view_angles;
        import_level_session(std::move(session));
        reset_runtime_for_loaded_level(config, spawn_position, spawn_view_angles);
    }

    void GameWorldRuntime::import_level_session(LevelSession session)
    {
        RELAYCORE_PROFILE_ZONE_N("GameWorldRuntime::import_level_session");
        level_ = std::move(session.level);
        world_colliders_ = std::move(session.world_colliders);
        player_controller_.set_ladder_volumes(std::move(session.ladder_volumes));
        physics_fixture_ = std::move(session.physics_fixture);
        query_doors_.clear();
        query_doors_.reserve(session.doors.size());
        exits_ = std::move(session.exits);
        deferred_level_exits_.clear();
        runtime_state_ = {};
        runtime_state_.level_path = session.level_path.string();
        swap_denial_remaining_ = 0;
        discharge_ = {};
        relay_exchange_ = {};
        swap_cooldown_ = session.level_path.filename() == "countercurrent.toml" ? std::optional{0.0} : std::nullopt;
        runtime_state_.level_entry = std::move(session.level_entry);
        runtime_state_.level_name = level_name_from_path(runtime_state_.level_path);
        runtime_state_.stress_level = is_stress_level_name(runtime_state_.level_name);
        doors_ = std::move(session.doors);
        triggers_ = std::move(session.triggers);
        usables_ = std::move(session.usables);
        trigger_spatial_index_ = std::move(session.trigger_spatial_index);
        usable_spatial_index_ = std::move(session.usable_spatial_index);
        runtime_registry_ = std::move(session.runtime_registry);
        authoring_warnings_ = std::move(session.authoring_warnings);
        containment_ = std::move(session.containment);
        enemies_ = std::move(session.enemies);
        prepare_enemy_navigation(world_query(), enemies_);
        enemy_blockers_.reserve(enemies_.size() + 1);
        loaded_level_turrets_ = std::move(session.combat.turrets);
        loaded_level_hazards_ = std::move(session.combat.hazards);
        loaded_mission_definition_ = std::move(session.mission_definition);
        retry_spawns_ = std::move(session.retry_spawns);
        audio_zones_ = std::move(session.audio_zones);
        environment_ = std::move(session.environment);
        ending_ = session.ending;
    }

    void GameWorldRuntime::reset_runtime_for_loaded_level(
        const RelayCore::core::EngineConfig& config,
        const glm::vec3& spawn_position,
        const std::optional<glm::vec2>& spawn_view_angles
    )
    {
        RELAYCORE_PROFILE_ZONE_N("GameWorldRuntime::reset_runtime_for_loaded_level");
        inventory_item_ids_.clear();
        activated_target_ids_.clear();
        signaled_target_ids_.clear();
        interaction_state_ = {};
        combat_state_ = {};
        selected_weapon_ = PlayerWeapon::Precise;
        combat_state_.spawn_position = spawn_position;
        combat_state_.spawn_view_angles = spawn_view_angles;
        auto controller_config = build_player_controller_config(config);
        auto& bindings = controller_config.bindings;
        if (swap_cooldown_ && bindings.primary_attack_button == SDL_BUTTON_RIGHT)
        {
            bindings.primary_attack_button = SDL_BUTTON_LEFT;
            bindings.primary_attack_label = "Mouse1";
        }
        combat_state_.fire_binding_label = bindings.primary_attack_label;
        combat_state_.turrets = loaded_level_turrets_;
        combat_state_.hazards = loaded_level_hazards_;
        RelayCore::gameplay::reset_player_combat_state(combat_state_.player);
        transient_hud_event_ = {};
        instruction_journal_.clear();
        damage_numbers_.clear();
        bullet_impact_marks_.clear();
        bullet_impact_marks_.reserve(256);
        inspector_state_ = {};
        mission_runtime_.reset(loaded_mission_definition_);
        interaction_state_.use_binding_label =
            config.gameplay.controls.use.empty() ? std::string{"E"} : config.gameplay.controls.use;
        configure_audio_cues(config.gameplay.audio);
        audio_state_ = {};
        sync_door_audio_state();
        player_controller_.set_config(controller_config);
        player_controller_.initialize(spawn_position, spawn_view_angles);
        player_feedback_.reset();
        paused_ = false;
        step_variant_ = 0;
        const std::array<const char*, 3> surfaces{"concrete", "metal", "tile"};
        for (std::size_t surface = 0; surface < surfaces.size(); ++surface)
        {
            for (std::size_t variant = 0; variant < 4; ++variant)
                player_sounds_[surface * 4 + variant] = RelayCore::core::asset_path(
                    "audio/player/step_" + std::string{surfaces[surface]} + '_' + std::to_string(variant + 1) + ".wav"
                );
            player_sounds_[12 + surface] =
                RelayCore::core::asset_path("audio/player/land_" + std::string{surfaces[surface]} + ".wav");
        }
        player_sounds_[15] = RelayCore::core::asset_path("audio/player/flashlight_switch.wav");
        player_controller_.set_static_collision_world(world_colliders_, physics_fixture_.get());
        simulation_loop_.reset();
    }

    void GameWorldRuntime::prepare_level_session_activation(
        RelayCore::EngineServices& services,
        const bool allow_capture,
        const RelayCore::render::PerspectiveCameraConfig* projection
    )
    {
        auto camera = services.camera();
        if (projection)
            camera.apply_projection_config(*projection);
        player_controller_.apply_camera(camera);
        services.audio_system().preload_one_shots(player_sounds_);
        const std::array combat_cues{audio_cues_.discharge_track,
                                     audio_cues_.discharge_lock,
                                     audio_cues_.discharge_strike,
                                     audio_cues_.relay_contact,
                                     audio_cues_.relay_arrival,
                                     audio_cues_.contactor,
                                     audio_cues_.drive_start,
                                     audio_cues_.guardian_lift,
                                     audio_cues_.guardian_slam,
                                     audio_cues_.pressure_release,
                                     audio_cues_.clutch,
                                     audio_cues_.brake,
                                     audio_cues_.bolts,
                                     audio_cues_.weapon_fire,
                                     audio_cues_.shotgun_fire,
                                     audio_cues_.weapon_hit,
                                     audio_cues_.impact_glass,
                                     audio_cues_.impact_crate,
                                     audio_cues_.pump_back,
                                     audio_cues_.pump_forward,
                                     audio_cues_.impact_hard,
                                     audio_cues_.impact_metal,
                                     audio_cues_.threat_windup,
                                     audio_cues_.rover_attack,
                                     audio_cues_.turret_fire,
                                     audio_cues_.turret_destroyed,
                                     audio_cues_.player_hurt};
        for (const auto& cue : combat_cues)
            if (!cue.empty())
                services.audio_system().preload_one_shots(std::span{&cue, 1});
        player_controller_.set_session_capture(services.window(), allow_capture);
        if (services.window().relative_mouse_mode())
            RelayCore::log::info("Player capture enabled (movement bindings loaded from config)");
    }

    void GameWorldRuntime::activate_level_session(RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_ZONE_N("GameWorldRuntime::activate_level_session");
        services.renderer().reset_render_history();
        services.audio_system().stop_one_shots();
        player_controller_.apply_camera(services.camera());
        try
        {
            std::vector<RelayCore::AudioSystem::SpatialLoop> loops;
            for (const auto& effect : environment_)
            {
                const std::string path = environment_sound(effect.kind);
                loops.push_back(
                    {path.empty() ? std::filesystem::path{} : RelayCore::core::asset_path(path),
                     environment_sound_origin(effect)}
                );
            }
            if (containment_)
            {
                const auto pump =
                    std::ranges::find(usables_, "grip_service", &RelayCore::gameplay::RuntimeUsable::name);
                const auto path = RelayCore::core::asset_path("audio/combat/hydraulics.wav");
                loops.push_back({path, pump->origin});
                loops.push_back({path, (containment_->trap.mins + containment_->trap.maxs) * .5F + glm::vec3{0, 2, 0}});
            }
            for (const auto& enemy : enemies_)
                if (!enemy.ranged_attack)
                    loops.push_back({RelayCore::core::asset_path("audio/combat/rover_motor.wav"), enemy.state.position}
                    );
            services.audio_system().configure_spatial_loops(loops);
            update_ambient_audio(services);
            services.audio_system().update(0.0F);
            refresh_audio_runtime_state(services);
            spatial_audio_ready_ = true;
        } catch (const std::exception& error)
        {
            services.audio_system().stop_loop();
            services.audio_system().clear_spatial_loops();
            spatial_audio_ready_ = false;
            RelayCore::log::error("Level loaded, but audio activation failed: {}", error.what());
        }
    }

    void GameWorldRuntime::refresh_audio_runtime_state(RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_ZONE_N("GameWorldRuntime::refresh_audio_runtime_state");
        audio_state_.initialized = services.audio_system().is_initialized();
        audio_state_.master_volume = services.audio_system().config().master_volume;
        audio_state_.has_active_loop = services.audio_system().has_active_loop();
        const auto& loop_path = services.audio_system().current_loop_path();
        if (audio_state_.active_loop_path != loop_path)
            audio_state_.active_loop_path = loop_path;
        audio_state_.active_loop_volume = services.audio_system().current_loop_volume();
    }

    void GameWorldRuntime::apply_player_settings(float sensitivity, bool invert_mouse_y, float camera_motion) noexcept
    {
        player_controller_.set_mouse_look(sensitivity, invert_mouse_y);
        camera_motion_ = camera_motion;
        player_controller_.set_eye_offset(player_feedback_.eye_offset(camera_motion_));
    }

    void GameWorldRuntime::set_paused(bool paused, RelayCore::EngineServices& services)
    {
        player_controller_.set_session_capture(services.window(), !paused);
        paused_ = paused;
        swap_denial_remaining_ = 0;
        clear_pending_gameplay_actions();
        player_controller_.set_input_ownership({true, true});
        services.audio_system().set_paused(paused);
        if (!paused)
            player_controller_.apply_camera(services.camera());
    }

    void GameWorldRuntime::shutdown(RelayCore::EngineServices& services) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        retire_level_session(services);
        static_cast<void>(SDL_SetWindowRelativeMouseMode(services.window().handle(), false));
    }

    void GameWorldRuntime::retire_level_session(
        RelayCore::EngineServices& services,
        const bool fade_outgoing_ambient
    ) noexcept
    {
        spatial_audio_ready_ = false;
        if (fade_outgoing_ambient)
            services.audio_system().fade_loop_on_mixer(80);
        else
            services.audio_system().stop_loop();
        services.audio_system().stop_one_shots();
        services.audio_system().clear_spatial_loops();
        clear_loaded_level_state();
    }

    void GameWorldRuntime::clear_loaded_level_state() noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        *this = GameWorldRuntime{};
        paused_ = true;
    }

    void GameWorldRuntime::on_event(const SDL_Event& event, RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_FUNCTION();
        switch (event.type)
        {
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                window_has_focus_ = false;
                break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                window_has_focus_ = true;
                break;
            case SDL_EVENT_WINDOW_MINIMIZED:
                window_minimized_ = true;
                break;
            case SDL_EVENT_WINDOW_RESTORED:
                window_minimized_ = false;
                break;
            default:
                break;
        }
        sync_imgui_capture(services);
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_MINIMIZED)
        {
            clear_pending_gameplay_actions();
        }
        if (const auto held = std::ranges::find_if(
                environment_,
                [](const auto& effect) {
                    return effect.projection_fixture == ProjectionFixture::Shadowgraph && effect.shadowgraph_gripped;
                }
            );
            held != environment_.end() && !input_ownership_.mouse_blocked && services.window().relative_mouse_mode())
        {
            if (event.type == SDL_EVENT_MOUSE_MOTION)
            {
                // The mouse manipulates the held workpiece, not the camera.
                held->shadowgraph_pose.x =
                    std::remainder(held->shadowgraph_pose.x + event.motion.xrel * .006F, 6.2831853F);
                held->shadowgraph_pose.x = std::clamp(held->shadowgraph_pose.x, -1.15F, 1.15F);
                held->shadowgraph_pose.y =
                    std::clamp(held->shadowgraph_pose.y - event.motion.yrel * .006F, -.90F, .90F);
                return;
            }
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP)
            {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
                    shadowgraph_check_requested_ = true;
                return; // Never shoot or swap while the calibration piece is held.
            }
        }
        player_controller_.on_event(event, services.window(), services);
    }

    void GameWorldRuntime::sync_imgui_capture(RelayCore::EngineServices& services) noexcept
    {
        const bool relative_mouse_mode = services.window().relative_mouse_mode();
        const GameplayInputOwnership ownership = resolve_gameplay_input_ownership(
            window_has_focus_ && !paused_,
            window_minimized_,
            relative_mouse_mode,
            services.renderer().wants_keyboard_capture(),
            services.renderer().wants_mouse_capture(),
            services.renderer().wants_text_input()
        );

        if (!input_ownership_.keyboard_blocked && ownership.keyboard_blocked)
        {
            frame_actions_.use_pressed = false;
            frame_actions_.weapon_selection.reset();
            interaction_state_.use_pressed = false;
        }
        if (should_clear_pending_gameplay_mouse_input(relative_mouse_mode, input_ownership_, ownership))
        {
            frame_actions_.swap_target.reset();
            frame_actions_.fire_pressed = false;
            combat_state_.fire_pressed = false;
        }

        player_controller_.set_input_ownership(ownership);
        input_ownership_ = ownership;
    }

    void GameWorldRuntime::clear_pending_gameplay_actions() noexcept
    {
        for (auto& effect : environment_)
            effect.shadowgraph_gripped = false;
        shadowgraph_check_requested_ = false;
        frame_actions_.swap_target.reset();
        frame_actions_.use_pressed = false;
        frame_actions_.fire_pressed = false;
        frame_actions_.inspector_pin_pressed = false;
        frame_actions_.weapon_selection.reset();
        frame_iteration_commands_ = {};
        interaction_state_.use_pressed = false;
        combat_state_.fire_pressed = false;
    }

    void GameWorldRuntime::publish_diagnostics(RelayCore::Renderer& renderer) const
    {
        RELAYCORE_PROFILE_FUNCTION();
        const DiagnosticsPublicationNeeds needs = diagnostics_publication_needs(
            renderer.diagnostics_visible(),
            renderer.advanced_diagnostics_visible(),
            renderer.inspector_visualization_enabled()
        );
        RelayCore::render::PlayerDiagnostics player = build_player_diagnostics();
        RelayCore::render::InteractionDiagnostics interaction = build_interaction_diagnostics();

        RELAYCORE_PROFILE_PLOT("Runtime/FixedSteps", runtime_state_.fixed_steps_last_frame);
        RELAYCORE_PROFILE_PLOT("Runtime/SimBacklogMs", simulation_loop_.pending_seconds() * 1000.0);
        RELAYCORE_PROFILE_PLOT("Runtime/ActiveTriggerOverlaps", runtime_state_.active_trigger_overlaps);
        RELAYCORE_PROFILE_PLOT("Gameplay/ActiveDoors", interaction.active_doors);
        RELAYCORE_PROFILE_PLOT("Gameplay/UsablesEnabled", interaction.enabled_usables);
        RELAYCORE_PROFILE_PLOT("Gameplay/UsablesBlocked", interaction.blocked_usables);
        RELAYCORE_PROFILE_PLOT("Gameplay/MissionStep", interaction.objective_current);
        RELAYCORE_PROFILE_PLOT("Player/CollisionWorldSolids", player.collision_world_solids);
        RELAYCORE_PROFILE_PLOT("Player/Health", player.health);
        RELAYCORE_PROFILE_PLOT("Gameplay/TurretsDestroyed", player.destroyed_turrets);

        renderer.set_player_diagnostics(std::move(player));
        renderer.set_interaction_diagnostics(std::move(interaction));

        if (needs.runtime_and_audio)
        {
            renderer.set_runtime_diagnostics(build_runtime_diagnostics());
            renderer.set_audio_diagnostics(build_audio_diagnostics());
        }

        if (needs.inspector)
        {
            renderer.set_inspector_diagnostics(build_inspector_diagnostics());
        }
    }

    auto GameWorldRuntime::level() const noexcept -> const RelayCore::BlockoutLevel&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return level_;
    }

    auto GameWorldRuntime::doors() const noexcept -> const std::vector<RelayCore::gameplay::RuntimeDoor>&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return doors_;
    }

    auto GameWorldRuntime::triggers() const noexcept -> const std::vector<RelayCore::gameplay::RuntimeTrigger>&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return triggers_;
    }

    auto GameWorldRuntime::usables() const noexcept -> const std::vector<RelayCore::gameplay::RuntimeUsable>&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return usables_;
    }

    auto GameWorldRuntime::turrets() const noexcept -> const std::vector<RelayCore::gameplay::RuntimeTurret>&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return combat_state_.turrets;
    }

    auto GameWorldRuntime::focused_usable_index() const noexcept -> int
    {
        RELAYCORE_PROFILE_FUNCTION();
        return interaction_state_.focused_usable_index;
    }

    auto GameWorldRuntime::consume_iteration_command_requests() noexcept -> IterationCommandRequests
    {
        RELAYCORE_PROFILE_FUNCTION();
        IterationCommandRequests commands = frame_iteration_commands_;
        frame_iteration_commands_ = {};
        return commands;
    }

    auto GameWorldRuntime::capture_pinned_inspector_restore_state() const -> std::optional<InspectorRestoreState>
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (!inspector_state_.pinned)
        {
            return std::nullopt;
        }

        const std::string primary_source_reference =
            RelayCore::debug::build_primary_inspector_source_reference(inspector_state_.pinned_diagnostics);
        if (inspector_state_.pinned_diagnostics.runtime_id == 0 && primary_source_reference.empty())
        {
            return std::nullopt;
        }

        InspectorRestoreState state{
            .runtime_object_id = inspector_state_.pinned_diagnostics.runtime_id,
            .primary_source_reference = primary_source_reference,
        };
        const auto* object = runtime_registry_.find(state.runtime_object_id);
        if (object && has_authored_inspector_name(level_, *object))
            state.named_object = InspectorRestoreState::NamedObject{
                .kind = object->kind,
                .name = object->name,
                .was_unique = find_unique_inspector_name(runtime_registry_, object->kind, object->name) != nullptr,
            };
        return state;
    }

    void GameWorldRuntime::restore_pinned_inspector(const InspectorRestoreState& state)
    {
        RELAYCORE_PROFILE_FUNCTION();
        auto runtime_object_id = state.runtime_object_id;
        if (state.named_object)
        {
            // Runtime IDs include the authored line. Old lines may now belong to entirely different objects.
            const auto& name = *state.named_object;
            const auto* object =
                name.was_unique ? find_unique_inspector_name(runtime_registry_, name.kind, name.name) : nullptr;
            if (!object || !has_authored_inspector_name(level_, *object))
            {
                inspector_state_ = {};
                return;
            }
            runtime_object_id = object->id;
        }
        if (runtime_object_id != 0)
        {
            RelayCore::render::InspectorDiagnostics restored =
                RelayGame::find_world_inspector_diagnostics_by_runtime_id(
                    level_,
                    doors_,
                    triggers_,
                    usables_,
                    runtime_registry_,
                    runtime_object_id,
                    player_controller_.eye_position_world()
                );
            if (restored.has_pick)
            {
                restored.pinned = true;
                inspector_state_.pinned = true;
                inspector_state_.pinned_diagnostics = std::move(restored);
                return;
            }
        }

        if (state.named_object || state.primary_source_reference.empty())
        {
            inspector_state_ = {};
            return;
        }

        RelayCore::render::InspectorDiagnostics restored =
            RelayGame::find_world_inspector_diagnostics_by_authored_source(
                level_,
                doors_,
                triggers_,
                usables_,
                {},
                state.primary_source_reference,
                player_controller_.eye_position_world(),
                physics_fixture_.get()
            );
        if (!restored.has_pick)
        {
            inspector_state_ = {};
            return;
        }

        restored.pinned = true;
        inspector_state_.pinned = true;
        inspector_state_.pinned_diagnostics = std::move(restored);
    }

    auto GameWorldRuntime::authoring_warnings() const noexcept
        -> const std::vector<RelayCore::render::AuthoringWarningDiagnostics>&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return authoring_warnings_;
    }

    auto GameWorldRuntime::mission_status() const -> RelayGame::MissionStatus
    {
        RELAYCORE_PROFILE_FUNCTION();
        auto status = mission_runtime_.status();
        if (!status.completed && status.current_step > 0
            && status.current_step <= loaded_mission_definition_.steps.size())
        {
            const auto& step = loaded_mission_definition_.steps[status.current_step - 1];
            return guide_campaign_objective(
                std::move(status),
                step,
                level_path(),
                doors_,
                inventory_item_ids_,
                activated_target_ids_
            );
        }
        return status;
    }

    auto GameWorldRuntime::player_combat_state() const noexcept -> const RelayCore::gameplay::PlayerCombatState&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return combat_state_.player;
    }

    auto GameWorldRuntime::inventory_item_ids() const noexcept -> const std::vector<std::string>&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return inventory_item_ids_;
    }

    auto GameWorldRuntime::activated_target_ids() const noexcept -> const std::vector<std::string>&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return activated_target_ids_;
    }

    auto GameWorldRuntime::signaled_target_ids() const noexcept -> const std::vector<std::string>&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return signaled_target_ids_;
    }

    auto GameWorldRuntime::interaction_available(const RelayCore::gameplay::RuntimeUsable& usable) const -> bool
    {
        using namespace RelayCore::gameplay;
        if (!usable.enabled || usable.consumed || !usable_targets_met(usable, activated_target_ids_, doors_))
            return false;
        if (is_power_load(usable.target))
        {
            const auto bridge = std::ranges::find(doors_, bridge_load, &RuntimeDoor::name);
            if (bridge == doors_.end()
                || std::ranges::find(activated_target_ids_, "facility_power") == activated_target_ids_.end())
                return false;
            const bool retracting = bridge->state == DoorState::Closing;
            const bool active = std::ranges::find(activated_target_ids_, usable.target) != activated_target_ids_.end();
            return active || (usable.target == bridge_load && retracting)
                   || occupied_power_loads(activated_target_ids_, retracting) < power_load_capacity;
        }
        if (usable.locked || (!usable.required_item.empty() && !has_inventory_item(usable.required_item)))
            return false;
        if (const auto pump = pump_instruction(usable.target, activated_target_ids_))
            return pump->allowed;
        return true;
    }

    auto GameWorldRuntime::power_load_status(const RelayCore::gameplay::RuntimeUsable& usable) const -> std::string
    {
        const auto& target = usable.target;
        if (!is_power_load(target))
            return {};
        if (std::ranges::find(activated_target_ids_, "facility_power") == activated_target_ids_.end())
            return "Включите резерв в щитовой.";

        const auto bridge = std::ranges::find(doors_, bridge_load, &RelayCore::gameplay::RuntimeDoor::name);
        const bool retracting = bridge != doors_.end() && bridge->state == RelayCore::gameplay::DoorState::Closing;
        const int occupied = occupied_power_loads(activated_target_ids_, retracting);
        std::string status = "Ячейки: " + std::to_string(occupied) + "/" + std::to_string(power_load_capacity);
        for (const auto& [load, name] : power_loads)
        {
            if (load == bridge_load && retracting)
                status += " · мост ждёт подъёма или поднимается";
            else if (std::ranges::find(activated_target_ids_, load) != activated_target_ids_.end())
                status += " · " + std::string{name};
        }
        if (target == bridge_load && retracting)
            status = "Можно снова опустить мост. Ячейка освободится после подъёма. " + status;
        else if (std::ranges::find(activated_target_ids_, target) != activated_target_ids_.end())
            status = "Под током · отключить. " + status;
        else if (!usable_targets_met(usable, activated_target_ids_, doors_))
            status = "Мост отключён. Пуск из щитовой. " + status;
        else if (occupied >= power_load_capacity)
            status = "Нет свободной ячейки · отключите одну ветвь. " + status;
        else
            status = "Обесточено · включить. " + status;
        return status;
    }

    auto GameWorldRuntime::apply_runtime_usable_interaction(RelayCore::gameplay::RuntimeUsable& usable)
        -> RelayCore::gameplay::InteractionEvent
    {
        using namespace RelayCore::gameplay;
        if (is_power_load(usable.target))
        {
            InteractionEvent event{
                .kind = UseInteractionOutcome::Locked,
                .source_kind = InteractionEventSourceKind::Usable,
                .source_name = usable.name,
                .source_label = usable.label,
                .target = usable.target,
            };
            const auto bridge = std::ranges::find(doors_, bridge_load, &RuntimeDoor::name);
            if (bridge == doors_.end() || !usable.enabled || usable.consumed)
                return {};
            if (!usable_targets_met(usable, activated_target_ids_, doors_))
                return event;

            const bool is_bridge = usable.target == bridge_load;
            const auto active = std::ranges::find(activated_target_ids_, usable.target);
            const bool turning_on = active == activated_target_ids_.end();
            if (!interaction_available(usable))
            {
                usable.locked_message = power_load_status(usable);
                return event;
            }

            if (turning_on)
                activated_target_ids_.push_back(usable.target);
            else
                activated_target_ids_.erase(active);
            if (is_bridge)
            {
                bridge->state = turning_on ? DoorState::Opening : DoorState::Closing;
                const auto turret =
                    std::ranges::find(combat_state_.turrets, "return_passage_turret", &RuntimeTurret::name);
                if (turret != combat_state_.turrets.end())
                {
                    turret->enabled = turning_on && !turret->destroyed;
                    if (!turret->enabled)
                    {
                        turret->warming_up = false;
                        turret->warmup_remaining_seconds = 0;
                        turret->fire_flash_remaining_seconds = 0;
                    }
                }
            }

            usable.success_message = power_load_status(usable);
            event.kind = UseInteractionOutcome::ActivatedTarget;
            event.primary_applied = true;
            return event;
        }

        const auto event = RelayGame::apply_usable_interaction(
            usable,
            doors_,
            usables_,
            inventory_item_ids_,
            activated_target_ids_,
            signaled_target_ids_
        );
        if (containment_ && event.primary_applied && event.target == "containment_engaged")
        {
            containment_->begin_capture();
        }
        return event;
    }

    auto GameWorldRuntime::debug_apply_usable_interaction(const std::size_t usable_index)
        -> RelayCore::gameplay::InteractionEvent
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (usable_index >= usables_.size())
        {
            return {};
        }

        RelayCore::gameplay::RuntimeUsable& usable = usables_[usable_index];
        const RelayCore::gameplay::InteractionEvent event = apply_runtime_usable_interaction(usable);
        remember_interaction_event(event);
        record_interaction_instruction(usable, event, false);
        refresh_runtime_usables_and_focus();
        refresh_active_door_count();
        return event;
    }

    auto GameWorldRuntime::apply_player_attack(const glm::vec3& origin, const glm::vec3& direction)
        -> PlayerAttackResult
    {
        std::vector<float> health_before;
        for (const auto& enemy : enemies_)
            health_before.push_back(enemy.state.health);
        for (const auto& turret : combat_state_.turrets)
            health_before.push_back(turret.health);
        const auto attack = fire_player_weapon(
            world_query(),
            origin,
            direction,
            combat_state_.player,
            combat_state_.turrets,
            enemies_,
            selected_weapon_
        );

        const auto add_number = [this](glm::vec3 position, float amount) {
            if (damage_numbers_.size() == 32)
                damage_numbers_.erase(damage_numbers_.begin());
            damage_numbers_.push_back({position, amount, .9F});
        };
        for (std::size_t i = 0; i < enemies_.size(); ++i)
            if (const auto damage = health_before[i] - enemies_[i].state.health; damage > 0)
                add_number(enemies_[i].state.position + glm::vec3{0, 1.2F, 0}, damage);
        for (std::size_t i = 0; i < combat_state_.turrets.size(); ++i)
            if (const auto damage = health_before[enemies_.size() + i] - combat_state_.turrets[i].health; damage > 0)
            {
                const auto& bounds = combat_state_.turrets[i].bounds;
                add_number(
                    {(bounds.mins.x + bounds.maxs.x) * .5F, bounds.maxs.y + .3F, (bounds.mins.z + bounds.maxs.z) * .5F},
                    damage
                );
            }
        bool hit_guardian = false;
        if (containment_)
            for (std::size_t i = 0; i < attack.ray_count; ++i)
                if (const auto& hit = attack.rays[i].world_impact;
                    hit && hit->object == containment_->collider().object)
                {
                    containment_->suppress();
                    hit_guardian = true;
                }
        if (hit_guardian)
            add_number(containment_->state.position + glm::vec3{0, 3.9F, 0}, 0);
        for (std::size_t i = 0; i < attack.ray_count; ++i)
        {
            const auto& ray = attack.rays[i];
            if (!ray.fired || !ray.world_impact
                || ray.world_impact->object.kind == RelayCore::physics::WorldObjectKind::Player
                || ray.world_impact->object.kind == RelayCore::physics::WorldObjectKind::Enemy
                || (containment_ && ray.world_impact->object == containment_->collider().object))
                continue;
            auto hit = *ray.world_impact;
            if (hit.surface == RelayCore::SurfaceMaterial::Glass)
            {
                apply_glass_impact(environment_, world_colliders_, hit, bullet_impact_marks_);
                continue;
            }
            if (hit.object.kind == RelayCore::physics::WorldObjectKind::Door)
            {
                const auto& door = doors_.at(hit.object.index);
                hit.position -= door.open_offset * door.open_fraction;
            }
            append_impact_mark(bullet_impact_marks_, {hit, selected_weapon_ == PlayerWeapon::Shotgun ? 0.014F : 0.032F});
        }
        return attack;
    }

    auto GameWorldRuntime::debug_apply_player_fire(const glm::vec3& origin, const glm::vec3& direction)
        -> RelayCore::gameplay::CombatFireResult
    {
        RELAYCORE_PROFILE_FUNCTION();
        const auto attack = apply_player_attack(origin, direction);
        const auto& fire_result = attack.combat;
        if (fire_result.fired)
        {
            combat_state_.pellet_traces = attack.pellet_traces;
            if (selected_weapon_ == PlayerWeapon::Shotgun)
                combat_state_.shotgun_cycle_remaining_seconds = combat_state_.player.weapon_cooldown_remaining_seconds;
            else
                combat_state_.pistol_cycle_remaining_seconds = combat_state_.player.weapon_cooldown_remaining_seconds;
        }
        for (std::size_t i = 0; i < attack.ray_count; ++i)
            if (attack.rays[i].killed_turret)
                apply_combat_target_event(attack.rays[i].target_event);
        if (fire_result.killed_turret)
        {
            refresh_runtime_usables_and_focus();
            refresh_active_door_count();
        }
        return fire_result;
    }

    auto GameWorldRuntime::scientist_pose() const noexcept -> ScientistPose
    {
        return {
            .position = player_controller_.position(),
            .forward = player_controller_.view_forward(),
            .stride_phase = player_feedback_.phase(),
            .stride_amount = player_feedback_.stride(),
            .landing = player_feedback_.landing(),
            .vertical_speed = player_controller_.velocity().y,
            .grounded = player_controller_.grounded(),
            .visible = combat_state_.player.alive && player_controller_.movement_mode() != MovementMode::Noclip,
            .travel_direction = player_feedback_.travel_direction(),
        };
    }

    auto GameWorldRuntime::debug_player_position() const noexcept -> glm::vec3
    {
        RELAYCORE_PROFILE_FUNCTION();
        return player_controller_.position();
    }

    auto GameWorldRuntime::debug_player_eye_position() const noexcept -> glm::vec3
    {
        RELAYCORE_PROFILE_FUNCTION();
        return player_controller_.eye_position_world();
    }

    void GameWorldRuntime::debug_set_player_position(const glm::vec3& position) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        player_controller_.initialize(position);
        player_feedback_.reset();
        refresh_runtime_usables_and_focus();
    }

    auto GameWorldRuntime::debug_apply_combat_threats(
        const RelayCore::physics::Aabb& player_bounds,
        const glm::vec3& player_eye_position,
        const float dt
    ) -> RelayCore::gameplay::CombatThreatResult
    {
        RELAYCORE_PROFILE_FUNCTION();
        const RelayCore::gameplay::CombatThreatResult combat_result = RelayCore::gameplay::update_combat_threats(
            world_query(),
            player_bounds,
            player_eye_position,
            combat_state_.player,
            combat_state_.turrets,
            combat_state_.hazards,
            dt,
            activated_target_ids_
        );
        combat_state_.active_hazard_contacts = combat_result.hazard_contacts;
        combat_state_.turret_shots_last_frame = combat_result.turret_shots;
        return combat_result;
    }

    auto GameWorldRuntime::debug_advance_player_respawn(const float dt) noexcept -> bool
    {
        RELAYCORE_PROFILE_FUNCTION();
        tick_combat_state(dt);
        if (combat_state_.player.alive)
        {
            return false;
        }

        return advance_dead_player_state(dt);
    }

    void GameWorldRuntime::update_containment(float dt)
    {
        if (containment_ && !paused_)
        {
            enemy_blockers_.clear();
            enemy_blockers_.push_back(
                {.bounds = player_controller_.player_bounds(), .object = {RelayCore::physics::WorldObjectKind::Player}}
            );
            for (const auto& enemy : enemies_)
                if (enemy.state.mode != EnemyMode::Dead)
                    enemy_blockers_.push_back(
                        {.bounds = enemy_bounds(enemy.state), .object = {RelayCore::physics::WorldObjectKind::Enemy}}
                    );
            containment_->update(
                world_query(false),
                player_controller_.player_bounds(),
                player_controller_.eye_position_world(),
                combat_state_.player,
                dt,
                doors_,
                activated_target_ids_,
                enemy_blockers_
            );
            containment_->sync_usables(usables_, activated_target_ids_, inventory_item_ids_);
        }
    }

    void GameWorldRuntime::debug_update_containment(float dt)
    {
        update_containment(dt);
    }

    void GameWorldRuntime::debug_tick_combat(const float dt) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        tick_combat_state(dt);
    }

    void GameWorldRuntime::debug_update_mission(const RelayCore::physics::Aabb& actor_bounds)
    {
        RELAYCORE_PROFILE_FUNCTION();
        mission_runtime_.update(actor_bounds, doors_, inventory_item_ids_, activated_target_ids_, signaled_target_ids_);
        refresh_runtime_usables_and_focus();
        refresh_active_door_count();
    }

    auto GameWorldRuntime::select_weapon(PlayerWeapon weapon) noexcept -> bool
    {
        if (!combat_state_.player.alive || paused_
            || (weapon != PlayerWeapon::Precise && weapon != PlayerWeapon::Shotgun)
            || (weapon == PlayerWeapon::Shotgun
                && std::ranges::find(inventory_item_ids_, shotgun_item_id) == inventory_item_ids_.end()))
            return false;
        selected_weapon_ = weapon;
        return true;
    }

    auto GameWorldRuntime::capture_runtime_snapshot() const -> RelayGame::RuntimeLevelSnapshot
    {
        RELAYCORE_PROFILE_FUNCTION();
        auto snapshot = RelayGame::capture_runtime_level_snapshot(
            runtime_state_.level_path,
            runtime_registry_,
            doors_,
            triggers_,
            usables_,
            combat_state_.turrets,
            inventory_item_ids_,
            activated_target_ids_,
            signaled_target_ids_,
            combat_state_.player,
            mission_runtime_,
            simulation_loop_.tick_index()
        );
        if (containment_)
            snapshot.containment = containment_->state;
        snapshot.selected_weapon = selected_weapon_;
        return snapshot;
    }

    auto GameWorldRuntime::restore_runtime_snapshot(const RelayGame::RuntimeLevelSnapshot& snapshot)
        -> RelayGame::SnapshotRestoreResult
    {
        RELAYCORE_PROFILE_FUNCTION();
        if ((snapshot.selected_weapon != PlayerWeapon::Precise && snapshot.selected_weapon != PlayerWeapon::Shotgun)
            || (snapshot.selected_weapon == PlayerWeapon::Shotgun
                && std::ranges::find(snapshot.inventory_item_ids, shotgun_item_id) == snapshot.inventory_item_ids.end()
            ))
            return {.error = "Snapshot contains an unavailable player weapon."};
        if (snapshot.containment.has_value() != containment_.has_value()
            || (containment_ && !containment_->validate_state(*snapshot.containment, snapshot.activated_target_ids)))
            return {.error = "Snapshot contains missing or inconsistent containment state."};
        if (containment_)
        {
            for (std::size_t i = 0; i < usables_.size(); ++i)
            {
                const auto& usable = usables_[i];
                if (usable.name != "grip_service" && usable.name != "limiter_socket"
                    && usable.name != "containment_fire")
                    continue;
                const auto* handle = runtime_registry_.find_usable(i);
                const auto saved = std::ranges::find(snapshot.usables, handle->id, &RuntimeUsableSnapshot::runtime_id);
                const bool activated = std::ranges::find(snapshot.activated_target_ids, usable.target)
                                       != snapshot.activated_target_ids.end();
                if (saved == snapshot.usables.end() || saved->consumed != activated)
                    return {.error = "Snapshot contains inconsistent apparatus interaction state."};
            }
            const auto exit = std::ranges::find(doors_, "containment_exit", &RelayCore::gameplay::RuntimeDoor::name);
            const auto* handle = runtime_registry_.find_door(static_cast<std::size_t>(exit - doors_.begin()));
            const auto saved = std::ranges::find(snapshot.doors, handle->id, &RuntimeDoorSnapshot::runtime_id);
            if (saved == snapshot.doors.end()
                || (snapshot.containment->mode == GuardianMode::Contained
                        ? saved->state != RelayCore::gameplay::DoorState::Opening
                              && saved->state != RelayCore::gameplay::DoorState::Open
                        : saved->state != RelayCore::gameplay::DoorState::Closed || saved->open_fraction != 0))
                return {.error = "Snapshot contains an exit state inconsistent with containment."};
        }
        const RelayGame::SnapshotRestoreResult result = RelayGame::restore_runtime_level_snapshot(
            snapshot,
            runtime_state_.level_path,
            runtime_registry_,
            doors_,
            triggers_,
            usables_,
            combat_state_.turrets,
            inventory_item_ids_,
            activated_target_ids_,
            signaled_target_ids_,
            combat_state_.player,
            mission_runtime_
        );
        if (result.restored)
        {
            discharge_ = {};
            relay_exchange_ = {};
            audio_state_.mission_completion_pending = false;
            for (auto& turret : combat_state_.turrets)
                turret.hit_feedback = {};
            for (auto& enemy : enemies_)
                enemy.hit_feedback = {};
            if (containment_)
                containment_->state = *snapshot.containment;
            selected_weapon_ = snapshot.selected_weapon;
            combat_state_.pellet_traces = {};
            combat_state_.shotgun_cycle_remaining_seconds = 0;
            combat_state_.pistol_cycle_remaining_seconds = 0;
            frame_actions_.weapon_selection.reset();
            (void) player_controller_.consume_weapon_selection();
            transient_hud_event_ = {};
            damage_numbers_.clear();
            bullet_impact_marks_.clear();
            interaction_state_.last_event = {};
            interaction_state_.fired_triggers = 0;
            combat_state_.active_hazard_contacts = 0;
            combat_state_.turret_shots_last_frame = 0;
            refresh_active_door_count();
            sync_door_audio_state();
            refresh_runtime_usables_and_focus();
            if (inspector_state_.pinned)
            {
                restore_pinned_inspector(InspectorRestoreState{
                    .runtime_object_id = inspector_state_.pinned_diagnostics.runtime_id,
                    .primary_source_reference =
                        RelayCore::debug::build_primary_inspector_source_reference(inspector_state_.pinned_diagnostics),
                });
            }
        }
        return result;
    }

    auto GameWorldRuntime::capture_saved_game(float played_seconds, bool flashlight) const -> SavedGame
    {
        SavedGame save{
            capture_runtime_snapshot(),
            player_controller_.capture_state(),
            fingerprint_level(level_),
            played_seconds,
            flashlight
        };
        save.level_entry = runtime_state_.level_entry;
        save.instructions = instruction_journal_;
        for (const auto& effect : environment_)
            if (effect.glass_pane && effect.glass_pane->hits)
            {
                const auto& pane = *effect.glass_pane;
                save.glass_panes.push_back({pane.id,pane.hits,pane.age,pane.shards});
            }
        for (const auto& mark : bullet_impact_marks_)
            if (mark.hit.surface == RelayCore::SurfaceMaterial::Glass)
                save.glass_marks.push_back(mark);
        for (const auto& enemy : enemies_)
            save.enemies.push_back(enemy.state);
        return save;
    }

    auto GameWorldRuntime::active_level_exit() -> const LevelExit*
    {
        const auto bounds = player_controller_.player_bounds();
        std::erase_if(deferred_level_exits_, [&](std::size_t index) {
            return !RelayCore::physics::overlaps(bounds, exits_[index].bounds, 0);
        });
        if (!combat_state_.player.alive)
            return nullptr;
        for (std::size_t index = 0; index < exits_.size(); ++index)
        {
            const auto& exit = exits_[index];
            if (RelayCore::physics::overlaps(bounds, exit.bounds, 0)
                && std::ranges::find(deferred_level_exits_, index) == deferred_level_exits_.end()
                // A direct sector 02 start has no workshop history. Its return landing
                // is on the far side of the locked workshop door.
                && (!exit.requires_completion || mission_runtime_.status().completed
                    || (runtime_state_.level_entry == "return" && level_path().ends_with("foundation_intake.toml")
                        && exit.destination.filename() == "foundation_pump.toml" && exit.entry == "arrival")))
                return &exit;
        }
        return nullptr;
    }

    auto GameWorldRuntime::take_pending_mission_completion_cue() -> std::filesystem::path
    {
        return std::exchange(audio_state_.mission_completion_pending, false) ? audio_cues_.mission_complete
                                                                             : std::filesystem::path{};
    }

    void GameWorldRuntime::defer_level_exit_until_left(const LevelExit& failed_exit)
    {
        const auto bounds = player_controller_.player_bounds();
        for (std::size_t index = 0; index < exits_.size(); ++index)
        {
            const auto& exit = exits_[index];
            if (exit.destination == failed_exit.destination && exit.entry == failed_exit.entry
                && exit.requires_completion == failed_exit.requires_completion
                && exit.bounds.mins == failed_exit.bounds.mins && exit.bounds.maxs == failed_exit.bounds.maxs
                && RelayCore::physics::overlaps(bounds, exit.bounds, 0)
                && std::ranges::find(deferred_level_exits_, index) == deferred_level_exits_.end())
                deferred_level_exits_.push_back(index);
        }
    }

    // A new screen or cabinet may occupy formerly walkable floor. Prefer a nearby
    // supported position and keep the authored respawn as a last resort.
    static auto clear_campaign_position(
        RelayCore::physics::WorldQuery world,
        const glm::vec3& position,
        RelayCore::physics::Aabb bounds,
        const glm::vec3& spawn
    ) -> glm::vec3
    {
        if (!world.overlaps_box(bounds, .001F))
            return position;
        // First try standing on the new threshold strips, then search around relocated equipment.
        for (int step = 0; step <= 16; ++step)
            for (const auto direction :
                 {glm::vec3{1, 0, 0}, glm::vec3{-1, 0, 0}, glm::vec3{0, 0, 1}, glm::vec3{0, 0, -1}})
            {
                const auto offset = direction * (.1F * step) + glm::vec3{0, .02F, 0};
                if (!world.overlaps_box({bounds.mins + offset, bounds.maxs + offset}, .001F)
                    && RelayCore::physics::probe_ground(world, position + offset, {}))
                    return RelayCore::physics::snap_to_ground(world, position + offset, {});
            }
        return spawn;
    }

    void GameWorldRuntime::restore_saved_game(const SavedGame& save)
    {
        const auto match = match_saved_level(level_, save.level_fingerprint);
        if (match == LevelMatch::Incompatible)
            throw std::runtime_error("Карта изменилась после сохранения. Начните новый эпизод.");
        if (save.enemies.size() != enemies_.size())
            throw std::runtime_error("Сохранение содержит другой состав противников.");
        for (std::size_t i = 0; i < enemies_.size(); ++i)
            if (save.enemies[i].entity_index != enemies_[i].state.entity_index
                || save.enemies[i].health > enemies_[i].max_health
                || (save.enemies[i].mode == EnemyMode::Lunging && !enemies_[i].lunge_attack))
                throw std::runtime_error("Сохранение противника несовместимо с картой.");
        const auto intake = remap_intake_layout(level_, runtime_registry_, doors_, usables_, save);
        const auto& restored = intake ? *intake : save;
        const auto lab = remap_lab_airlock(level_, runtime_registry_, usables_, restored);
        const auto pump = remap_pump_priming(level_, runtime_registry_, doors_, usables_, restored);
        const auto hydraulic = remap_settling_hydraulic(level_, runtime_registry_, doors_, usables_, restored);
        const auto result = restore_runtime_snapshot(
            hydraulic ? *hydraulic
            : pump    ? *pump
            : lab     ? *lab
                      : restored.world
        );
        if (!result.restored)
            throw std::runtime_error("Сохранение несовместимо с текущим уровнем: " + result.error);
        for (std::size_t i = 0; i < enemies_.size(); ++i)
        {
            enemies_[i].state = save.enemies[i];
            enemies_[i].presentation = {};
            enemies_[i].hit_feedback = {};
            enemies_[i].route_count = enemies_[i].route_cursor = 0;
            enemies_[i].route_replan_seconds = 0;
            enemies_[i].seeking_last_seen = false;
            enemies_[i].displaced = false;
            enemies_[i].shot_trace = {};
        }
        auto player = restored.player;
        if (match == LevelMatch::CampaignLayout)
        {
            if (const auto repaired = repaired_portal_position(level_, player.position, save.level_fingerprint))
            {
                player.position = *repaired;
                player.velocity = {};
            }
        }
        player_controller_.restore_state(player);
        if (match == LevelMatch::CampaignLayout)
        {
            const auto restored_position = player.position;
            player.position = clear_campaign_position(
                world_query(),
                player.position,
                player_controller_.player_bounds(),
                combat_state_.spawn_position
            );
            if (player.position != restored_position)
            {
                player.velocity = {};
                player_controller_.restore_state(player);
            }
        }
        player_feedback_.reset();
        simulation_loop_.reset(save.world.simulation_tick);
        instruction_journal_ = restored.instructions;
        settle_restored_world_environment(environment_, activated_target_ids_);
        for (auto& effect : environment_)
            if (effect.glass_pane)
            {
                auto& pane = *effect.glass_pane;
                pane.hits = 0;
                pane.age = 0;
                pane.shards = {};
                if (const auto state = std::ranges::find(restored.glass_panes, pane.id, &GlassPaneSave::id);
                    state != restored.glass_panes.end())
                {
                    pane.hits = state->hits;
                    pane.age = state->age;
                    pane.shards = state->shards;
                }
            }
        for (const auto& mark : restored.glass_marks)
            if (const auto clipped = glass_surface_mark(environment_, world_colliders_, mark.hit, mark.radius))
                append_impact_mark(bullet_impact_marks_, *clipped);
        refresh_runtime_usables_and_focus();
    }

    auto GameWorldRuntime::capture_encounter_snapshot(float played_seconds, float scene_time, bool flashlight) const
        -> EncounterSnapshot
    {
        return {capture_saved_game(played_seconds, flashlight), scene_time, environment_};
    }

    void GameWorldRuntime::restore_encounter_snapshot(const EncounterSnapshot& snapshot)
    {
        if (snapshot.environment.size() != environment_.size())
            throw std::runtime_error("Encounter snapshot contains incompatible environment effects.");
        restore_saved_game(snapshot.game);
        environment_ = snapshot.environment;
        clear_pending_gameplay_actions();
        combat_state_.player.shot_trace = {};
        combat_state_.player.hit_confirmation_remaining_seconds = 0;
        for (auto& turret : combat_state_.turrets)
        {
            turret.shot_trace = {};
            turret.hit_flash_remaining_seconds = 0;
            turret.fire_flash_remaining_seconds = 0;
        }
        for (auto& usable : usables_)
        {
            usable.feedback_style = RelayCore::gameplay::UsableFeedbackStyle::None;
            usable.feedback_remaining_seconds = 0;
            usable.feedback_total_seconds = 0;
        }
    }

    void GameWorldRuntime::begin_ending()
    {
        if (ending_)
            doors_[ending_->closing_door].state = RelayCore::gameplay::DoorState::Closing;
    }

    void GameWorldRuntime::update_ending(float delta_seconds, RelayCore::EngineServices& services)
    {
        update_door_runtime(delta_seconds);
        play_door_state_change_audio(services);
        sync_door_audio_state();
        update_presentation(services, delta_seconds);
    }

    auto GameWorldRuntime::runtime_registry() const noexcept -> const RelayGame::RuntimeObjectRegistry&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return runtime_registry_;
    }

    auto GameWorldRuntime::level_path() const noexcept -> const std::string&
    {
        RELAYCORE_PROFILE_FUNCTION();
        return runtime_state_.level_path;
    }

    auto GameWorldRuntime::simulation_tick() const noexcept -> std::uint64_t
    {
        RELAYCORE_PROFILE_FUNCTION();
        return simulation_loop_.tick_index();
    }

    auto GameWorldRuntime::advance_dead_player_state(const float sim_delta_seconds) noexcept -> bool
    {
        RELAYCORE_PROFILE_FUNCTION();
        update_door_runtime(sim_delta_seconds);
        sync_door_audio_state();
        if (combat_state_.player.respawn_remaining_seconds > 0.0F)
        {
            return false;
        }

        respawn_player_at_spawn();
        return true;
    }

    void GameWorldRuntime::simulate_fixed_step(
        const RelayCore::FrameInfo& sim_frame,
        FrameGameplayActions& actions,
        RelayCore::EngineServices& services
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        const float sim_delta_seconds = static_cast<float>(sim_frame.delta_seconds);
        const float pump_before = combat_state_.shotgun_cycle_remaining_seconds;
        const auto update_discharge = [&] {
            if (!swap_cooldown_)
                return;
            const auto previous = discharge_.phase;
            auto feet = player_controller_.position();
            if (!player_controller_.grounded() && previous != Discharge::Phase::Locked)
                feet.y = feet.y >= 2.64F ? 3.F : 0.F;
            const bool dead_at_start = !combat_state_.player.alive;
            discharge_.step(sim_frame.delta_seconds, feet, combat_state_.player, enemies_);
            if (previous == discharge_.phase || discharge_.phase == Discharge::Phase::Idle)
                return;
            if (discharge_.phase == Discharge::Phase::Recovering)
            {
                if (combat_state_.player.alive || dead_at_start)
                    play_gameplay_audio(services, audio_cues_.discharge_strike, discharge_.center);
            } else
                play_gameplay_audio(
                    services,
                    discharge_.phase == Discharge::Phase::Tracking ? audio_cues_.discharge_track
                                                                   : audio_cues_.discharge_lock,
                    Discharge::electrode
                );
        };
        tick_combat_state(sim_delta_seconds);
        if (combat_state_.player.alive && selected_weapon_ == PlayerWeapon::Shotgun)
        {
            const float after = combat_state_.shotgun_cycle_remaining_seconds;
            if (crossed_pump_phase(pump_before, after, shotgun_extract_seconds))
                play_gameplay_audio(services, audio_cues_.pump_back);
            if (crossed_pump_phase(pump_before, after, shotgun_chamber_seconds))
                play_gameplay_audio(services, audio_cues_.pump_forward);
        }

        if (!combat_state_.player.alive)
        {
            for (auto& effect : environment_)
                effect.shadowgraph_gripped = false;
            shadowgraph_check_requested_ = false;
            update_discharge();
            actions.swap_target.reset();
            actions.use_pressed = false;
            actions.fire_pressed = false;
            actions.weapon_selection.reset();
            if (advance_dead_player_state(sim_delta_seconds))
            {
                services.renderer().reset_render_history();
                play_gameplay_audio(services, audio_cues_.player_respawn);
                push_transient_hud_event(
                    "Вы у входа. Выполненные задачи и состояние врагов сохранены.",
                    RelayCore::render::HudEventStyle::Neutral,
                    3.0F
                );
            }
            return;
        }

        if (actions.swap_target)
        {
            if (try_swap(*actions.swap_target))
                services.renderer().reset_render_history();
            else
                swap_denial_remaining_ = 0.2F;
            actions.swap_target.reset();
        }

        RelayCore::gameplay::collect_blocking_doors(doors_, player_controller_.player_bounds(), dynamic_blockers_);
        append_glass_blockers(environment_, dynamic_blockers_);
        for (const auto& enemy : enemies_)
            if (enemy.state.mode != EnemyMode::Dead)
                dynamic_blockers_.push_back(
                    {.bounds = enemy_bounds(enemy.state),
                     .object =
                         {RelayCore::physics::WorldObjectKind::Enemy,
                          static_cast<std::size_t>(&enemy - enemies_.data()),
                          enemy.state.entity_index}}
                );
        if (containment_)
            dynamic_blockers_.push_back(containment_->collider());
        const glm::vec3 previous_position = player_controller_.position();
        const bool was_grounded = player_controller_.grounded();
        const float previous_vertical_speed = player_controller_.velocity().y;
        player_controller_.update(sim_frame, dynamic_blockers_);
        if (std::ranges::any_of(environment_, [](const auto& effect) {
                return effect.glass_pane && effect.glass_pane->broken()
                    && effect.glass_pane->age < glass_debris_lifetime;
            }))
        {
            const auto glass_query = world_query(false);
            for (auto& effect : environment_)
                if (effect.glass_pane)
                    advance_glass(*effect.glass_pane, sim_delta_seconds, [&](auto origin, auto direction, float distance) {
                        return glass_query.raycast(origin, direction, distance);
                    });
        }
        const glm::vec3 displacement = player_controller_.position() - previous_position;
        const auto feedback = player_feedback_.update(
            sim_delta_seconds,
            displacement,
            previous_vertical_speed,
            was_grounded,
            player_controller_.grounded(),
            player_controller_.movement_mode() == MovementMode::Noclip
        );
        player_controller_.set_eye_offset(player_feedback_.eye_offset(camera_motion_));
        if (feedback.step || feedback.landed > 0)
        {
            const auto native_support =
                physics_fixture_ ? native_footstep_surface(*physics_fixture_, player_controller_.player_bounds())
                                 : std::nullopt;
            const auto surface = static_cast<std::size_t>(
                native_support ? *native_support : footstep_surface(level_, player_controller_.position())
            );
            const auto sound = feedback.landed > 0 ? 12 + surface : surface * 4 + ((step_variant_++ * 3) % 4);
            services.audio_system().play_one_shot(player_sounds_[sound], std::nullopt, feedback.contact_volume());
        }
        refresh_runtime_usables_and_focus();

        const bool fire_pressed_this_step = actions.fire_pressed;
        const bool use_pressed_this_step = actions.use_pressed;
        actions.fire_pressed = false;
        actions.use_pressed = false;

        if (actions.weapon_selection)
        {
            if (!select_weapon(*actions.weapon_selection))
                push_transient_hud_event("Сначала возьмите дробовик", RelayCore::render::HudEventStyle::Neutral, 1.4F);
            actions.weapon_selection.reset();
        }

        process_fire_input(fire_pressed_this_step, services);
        process_use_input(use_pressed_this_step, services);

        RelayCore::gameplay::query_trigger_candidates(
            trigger_spatial_index_,
            player_controller_.player_bounds(),
            trigger_candidates_
        );
        interaction_state_.fired_triggers += RelayCore::gameplay::update_trigger_overlaps(
            player_controller_.player_bounds(),
            trigger_candidates_,
            triggers_,
            doors_,
            usables_,
            activated_target_ids_,
            signaled_target_ids_,
            interaction_state_.last_event
        );
        update_door_runtime(sim_delta_seconds);
        play_door_state_change_audio(services);
        sync_door_audio_state();

        const auto before = containment_ ? containment_->state : ContainmentState{};
        const auto health_before_guardian = combat_state_.player.health;
        update_containment(sim_delta_seconds);
        if (containment_)
        {
            const auto& state = containment_->state;
            if (before.grip_fraction < .05F && state.grip_fraction >= .05F)
            {
                const auto pump =
                    std::ranges::find(usables_, "grip_service", &RelayCore::gameplay::RuntimeUsable::name);
                play_gameplay_audio(services, audio_cues_.drive_start, pump->origin);
            }
            if (before.grip_fraction < 1 && state.grip_fraction == 1)
            {
                const auto pump =
                    std::ranges::find(usables_, "grip_service", &RelayCore::gameplay::RuntimeUsable::name);
                play_gameplay_audio(services, audio_cues_.brake, pump->origin);
            }
            if (state.mode == GuardianMode::Windup && before.mode != state.mode)
                play_gameplay_audio(services, audio_cues_.guardian_lift, state.position + glm::vec3{0, 2.8F, 0});
            if (before.mode == GuardianMode::Windup && state.mode == GuardianMode::Recovery)
                play_gameplay_audio(services, audio_cues_.guardian_slam, state.strike_target);
            if (containment_pressure_release_due(before, state))
                play_gameplay_audio(services, audio_cues_.pressure_release, state.position + glm::vec3{0, 2, 0});
            if (before.mode == GuardianMode::Capturing && state.mode == GuardianMode::Contained)
                play_gameplay_audio(services, audio_cues_.bolts, containment_->head());
        }
        if (combat_state_.player.health < health_before_guardian)
            play_gameplay_audio(services, audio_cues_.player_hurt);
        const float health_before_enemies = combat_state_.player.health;
        const auto enemy_threats = update_enemies(
            world_query(),
            player_controller_.player_bounds(),
            player_controller_.eye_position_world(),
            combat_state_.player,
            enemies_,
            sim_delta_seconds,
            enemy_blockers_,
            containment_ ? std::span<const RelayCore::physics::WorldCollider>{guardian_collider_}
                         : std::span<const RelayCore::physics::WorldCollider>{},
            swap_cooldown_.has_value()
        );
        if (enemy_threats.strikes > 0)
            play_gameplay_audio(services, audio_cues_.rover_attack, enemy_threats.strike_position);
        if (enemy_threats.windups > 0)
            play_gameplay_audio(services, audio_cues_.threat_windup, enemy_threats.windup_position);
        if (enemy_threats.shots > 0)
            play_gameplay_audio(services, audio_cues_.turret_fire, enemy_threats.shot_position);
        update_discharge();
        if (combat_state_.player.health < health_before_enemies)
            play_gameplay_audio(services, audio_cues_.player_hurt);
        const float player_health_before_threats = combat_state_.player.health;
        const bool hazard_contact_before_threats = combat_state_.hazard_contact_last_step;
        const RelayCore::gameplay::CombatThreatResult combat_result = RelayCore::gameplay::update_combat_threats(
            world_query(),
            player_controller_.player_bounds(),
            player_controller_.eye_position_world(),
            combat_state_.player,
            combat_state_.turrets,
            combat_state_.hazards,
            sim_delta_seconds,
            activated_target_ids_
        );
        combat_state_.active_hazard_contacts = combat_result.hazard_contacts;
        combat_state_.hazard_contact_last_step = combat_result.hazard_contacts > 0;
        combat_state_.turret_shots_last_frame += combat_result.turret_shots;
        if (combat_state_.player.alive && combat_result.turret_windups > 0)
            play_gameplay_audio(services, audio_cues_.threat_windup);
        if (combat_result.turret_shots > 0)
        {
            play_gameplay_audio(services, audio_cues_.turret_fire);
        }
        if ((combat_state_.player.health + 0.001F) < player_health_before_threats
            && (combat_result.turret_shots > 0 || !hazard_contact_before_threats))
        {
            play_gameplay_audio(services, audio_cues_.player_hurt);
        }

        if (!combat_state_.player.alive)
        {
            relay_exchange_ = {};
            for (auto& turret : combat_state_.turrets)
                turret.hit_feedback = {};
            for (auto& enemy : enemies_)
                enemy.hit_feedback = {};
            services.audio_system().stop_one_shots();
            if (discharge_.phase == Discharge::Phase::Recovering && discharge_.age == 0)
                play_gameplay_audio(services, audio_cues_.discharge_strike, discharge_.center);
            play_gameplay_audio(services, audio_cues_.player_hurt);
            push_transient_hud_event(
                "Вы погибли. Возврат ко входу; выполненные задачи сохраняются.",
                RelayCore::render::HudEventStyle::Warning,
                combat_state_.player.respawn_delay_seconds
            );
            return;
        }
        update_mission_feedback(player_controller_.player_bounds(), services);
    }

    void GameWorldRuntime::refresh_runtime_usables_and_focus()
    {
        RELAYCORE_PROFILE_FUNCTION();
        RelayCore::gameplay::update_runtime_usables(doors_, usables_);
        for (RelayCore::gameplay::RuntimeUsable& usable : usables_)
        {
            usable.requirement_met = (usable.required_item.empty() || has_inventory_item(usable.required_item))
                                     && usable_targets_met(usable, activated_target_ids_, doors_);
            if (is_power_load(usable.target))
            {
                usable.locked =
                    std::ranges::find(activated_target_ids_, "facility_power") == activated_target_ids_.end();
            }
            if (is_power_load(usable.target) || is_pump_stage_starter(usable.target))
            {
                usable.latched_on =
                    std::ranges::find(activated_target_ids_, usable.target) != activated_target_ids_.end();
            }
        }
        if (containment_)
            containment_->sync_usables(usables_, activated_target_ids_, inventory_item_ids_);
        RelayCore::gameplay::rebuild_usable_spatial_index(usables_, usable_spatial_index_);
        refresh_interaction_focus();
    }

    auto GameWorldRuntime::query_physics_fixture(
        const glm::vec3& origin,
        const glm::vec3& direction,
        const float max_distance
    ) const -> std::optional<RelayCore::physics::WorldQueryHit>
    {
        if (!physics_fixture_)
            throw std::logic_error("No native collision world is active");
        return physics_fixture_->raycast(origin, direction, max_distance);
    }

    auto GameWorldRuntime::world_query(bool include_guardian) -> RelayCore::physics::WorldQuery
    {
        RelayCore::gameplay::collect_blocking_doors(doors_, query_doors_);
        append_glass_blockers(environment_, query_doors_);
        std::span<const RelayCore::physics::WorldCollider> actors;
        if (containment_ && include_guardian)
        {
            guardian_collider_[0] = containment_->collider();
            actors = guardian_collider_;
        }
        if (physics_fixture_)
            return {*physics_fixture_, query_doors_, actors};
        return {world_colliders_, query_doors_, actors};
    }

    void GameWorldRuntime::refresh_interaction_focus()
    {
        RELAYCORE_PROFILE_FUNCTION();
        const float interaction_distance = interaction_query_distance();
        RelayCore::gameplay::query_usable_candidates(
            usable_spatial_index_,
            player_controller_.eye_position_world(),
            interaction_distance,
            usable_candidates_
        );
        const auto focus = RelayCore::gameplay::find_focused_usable(
            player_controller_.eye_position_world(),
            player_controller_.view_forward(),
            usables_,
            usable_candidates_,
            interaction_distance,
            0.75F,
            world_query()
        );
        interaction_state_.focused_usable_index = focus.usable_index;
        interaction_state_.focused_distance = focus.distance;
    }

} // namespace RelayGame
