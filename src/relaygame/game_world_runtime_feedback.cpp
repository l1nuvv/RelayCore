#include "relaycore/app/engine_services.h"
#include "relaycore/core/paths.h"
#include "relaycore/core/profiling.h"
#include "relaygame/game_world_runtime.h"
#include "relaygame/usable_interaction.h"

#include <algorithm>

namespace RelayGame
{
    namespace
    {
        constexpr float kAmbientFadeSeconds = 0.55F;

        void append_unique_string(std::vector<std::string>& values, std::string_view value)
        {
            if (value.empty())
            {
                return;
            }

            if (std::ranges::find(values, value) == values.end())
            {
                values.emplace_back(value);
            }
        }
    } // namespace

    void GameWorldRuntime::tick_combat_state(float dt) noexcept
    {
        RelayCore::gameplay::tick_combat_state(dt, combat_state_.player, combat_state_.turrets);
        const float step = std::max(dt, 0.0F);
        if (swap_cooldown_)
            *swap_cooldown_ = std::max(0.0, *swap_cooldown_ - step);
        if (combat_state_.player.alive)
            relay_exchange_.advance(step);
        else
            relay_exchange_ = {};
        const float cooldown = combat_state_.player.weapon_cooldown_remaining_seconds;
        if (combat_state_.shotgun_cycle_remaining_seconds > 0)
            combat_state_.shotgun_cycle_remaining_seconds = cooldown;
        if (combat_state_.pistol_cycle_remaining_seconds > 0)
            combat_state_.pistol_cycle_remaining_seconds = cooldown;
        for (auto& trace : combat_state_.pellet_traces)
            trace.remaining_seconds = std::max(0.0F, trace.remaining_seconds - step);
    }

    void GameWorldRuntime::configure_audio_cues(const RelayCore::core::GameplayAudioConfig& gameplay_audio)
    {
        RELAYCORE_PROFILE_FUNCTION();
        audio_cues_.ambient_loop = gameplay_audio.ambient_loop.empty()
                                       ? std::filesystem::path{}
                                       : RelayCore::core::asset_path(gameplay_audio.ambient_loop);
        audio_cues_.panel_press = gameplay_audio.panel_press.empty()
                                      ? std::filesystem::path{}
                                      : RelayCore::core::asset_path(gameplay_audio.panel_press);
        audio_cues_.pickup = gameplay_audio.pickup.empty() ? audio_cues_.panel_press
                                                           : RelayCore::core::asset_path(gameplay_audio.pickup);
        audio_cues_.door_open = gameplay_audio.door_open.empty()
                                    ? std::filesystem::path{}
                                    : RelayCore::core::asset_path(gameplay_audio.door_open);
        audio_cues_.door_close = gameplay_audio.door_close.empty()
                                     ? std::filesystem::path{}
                                     : RelayCore::core::asset_path(gameplay_audio.door_close);
        audio_cues_.access_denied = gameplay_audio.access_denied.empty()
                                        ? audio_cues_.door_close
                                        : RelayCore::core::asset_path(gameplay_audio.access_denied);
        audio_cues_.mission_complete = gameplay_audio.mission_complete.empty()
                                           ? audio_cues_.door_open
                                           : RelayCore::core::asset_path(gameplay_audio.mission_complete);
        audio_cues_.retry_point = gameplay_audio.retry_point.empty()
                                      ? std::filesystem::path{}
                                      : RelayCore::core::asset_path(gameplay_audio.retry_point);
        audio_cues_.pressure_equalize = gameplay_audio.pressure_equalize.empty()
                                            ? std::filesystem::path{}
                                            : RelayCore::core::asset_path(gameplay_audio.pressure_equalize);
        audio_cues_.weapon_fire = gameplay_audio.weapon_fire.empty()
                                      ? audio_cues_.panel_press
                                      : RelayCore::core::asset_path(gameplay_audio.weapon_fire);
        audio_cues_.shotgun_fire = RelayCore::core::asset_path("audio/combat/shotgun_fire.wav");
        audio_cues_.impact_glass = RelayCore::core::asset_path("audio/combat/impact_glass.wav");
        audio_cues_.impact_crate = RelayCore::core::asset_path("audio/combat/impact_crate.wav");
        audio_cues_.pump_back = RelayCore::core::asset_path("audio/combat/pump_back.wav");
        audio_cues_.pump_forward = RelayCore::core::asset_path("audio/combat/pump_forward.wav");
        audio_cues_.impact_hard = RelayCore::core::asset_path("audio/combat/impact_hard.wav");
        audio_cues_.impact_metal = RelayCore::core::asset_path("audio/combat/impact_metal.wav");
        audio_cues_.weapon_hit = gameplay_audio.weapon_hit.empty()
                                     ? std::filesystem::path{}
                                     : RelayCore::core::asset_path(gameplay_audio.weapon_hit);
        audio_cues_.threat_windup = gameplay_audio.threat_windup.empty()
                                        ? std::filesystem::path{}
                                        : RelayCore::core::asset_path(gameplay_audio.threat_windup);
        if (swap_cooldown_)
        {
            audio_cues_.discharge_track = RelayCore::core::asset_path("audio/combat/discharge_track.wav");
            audio_cues_.discharge_lock = RelayCore::core::asset_path("audio/combat/discharge_lock.wav");
            audio_cues_.discharge_strike = RelayCore::core::asset_path("audio/combat/discharge_strike.wav");
            audio_cues_.relay_contact = RelayCore::core::asset_path("audio/combat/relay_contact.wav");
            audio_cues_.relay_arrival = RelayCore::core::asset_path("audio/combat/relay_arrival.wav");
        }
        if (containment_)
        {
            audio_cues_.contactor = RelayCore::core::asset_path("audio/combat/contactor.wav");
            audio_cues_.bolts = RelayCore::core::asset_path("audio/combat/bolts.wav");
            audio_cues_.drive_start = RelayCore::core::asset_path("audio/combat/drive_start.wav");
            audio_cues_.guardian_lift = RelayCore::core::asset_path("audio/combat/guardian_lift.wav");
            audio_cues_.guardian_slam = RelayCore::core::asset_path("audio/combat/guardian_slam.wav");
            audio_cues_.pressure_release = RelayCore::core::asset_path("audio/combat/pressure_release.wav");
            audio_cues_.clutch = RelayCore::core::asset_path("audio/combat/clutch.wav");
            audio_cues_.brake = RelayCore::core::asset_path("audio/combat/brake.wav");
        }
        audio_cues_.rover_attack = gameplay_audio.rover_attack.empty()
                                       ? std::filesystem::path{}
                                       : RelayCore::core::asset_path(gameplay_audio.rover_attack);
        audio_cues_.turret_fire = gameplay_audio.turret_fire.empty()
                                      ? audio_cues_.access_denied
                                      : RelayCore::core::asset_path(gameplay_audio.turret_fire);
        audio_cues_.turret_destroyed = gameplay_audio.turret_destroyed.empty()
                                           ? audio_cues_.door_open
                                           : RelayCore::core::asset_path(gameplay_audio.turret_destroyed);
        audio_cues_.player_hurt = gameplay_audio.player_hurt.empty()
                                      ? audio_cues_.access_denied
                                      : RelayCore::core::asset_path(gameplay_audio.player_hurt);
        audio_cues_.player_respawn = gameplay_audio.player_respawn.empty()
                                         ? audio_cues_.door_close
                                         : RelayCore::core::asset_path(gameplay_audio.player_respawn);
    }

    void GameWorldRuntime::update_mission_feedback(
        const RelayCore::physics::Aabb& player_bounds,
        RelayCore::EngineServices& services
    )
    {
        const auto previous = mission_runtime_.completed_steps().size();
        const auto milestone =
            mission_runtime_
                .update(player_bounds, doors_, inventory_item_ids_, activated_target_ids_, signaled_target_ids_);
        for (const auto& step : mission_runtime_.completed_steps().subspan(previous))
            if (step.pipe_knock_origin)
                play_gameplay_audio(
                    services,
                    RelayCore::core::asset_path("audio/environment/pipe_knocks.wav"),
                    step.pipe_knock_origin
                );

        if (milestone == MissionMilestone::Completed)
            audio_state_.mission_completion_pending = !audio_cues_.mission_complete.empty();
        else if (milestone == MissionMilestone::RetryPoint)
            play_gameplay_audio(services, audio_cues_.retry_point);
    }

    void GameWorldRuntime::process_use_input(const bool use_pressed_this_step, RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_FUNCTION();
        interaction_state_.use_pressed = interaction_state_.use_pressed || use_pressed_this_step;
        auto optical=std::ranges::find_if(environment_,[](const auto& effect) {
            return effect.projection_fixture==ProjectionFixture::Shadowgraph;
        });
        int selected=interaction_state_.focused_usable_index;
        bool certified=false;
        if(optical!=environment_.end() && optical->shadowgraph_gripped)
        {
            if(use_pressed_this_step || glm::distance(player_controller_.position()+glm::vec3{0,1.4F,0},optical->origin)>2.15F)
            {
                optical->shadowgraph_gripped=false;
                shadowgraph_check_requested_=false;
                return;
            }
            if(!shadowgraph_check_requested_)return;
            shadowgraph_check_requested_=false;
            const float fit=Shadowgraph::fit(optical->shadowgraph,optical->shadowgraph_pose);
            if(fit<Shadowgraph::acceptance)
            {
                push_transient_hud_event("Контуры не совпали ("+std::to_string(static_cast<int>(fit*100))+
                    "%). Поверните калибр и повторите проверку.",RelayCore::render::HudEventStyle::Warning,4.F);
                return;
            }
            auto control=std::ranges::find(usables_,std::string_view{"intake_front_turn"},&RelayCore::gameplay::RuntimeUsable::name);
            if(control==usables_.end())return;
            selected=static_cast<int>(control-usables_.begin());
            optical->shadowgraph_gripped=false;
            optical->shadowgraph_pose=Shadowgraph::reference_pose;
            certified=true;
        }
        if((!use_pressed_this_step&&!certified)||selected<0)return;
        RelayCore::gameplay::RuntimeUsable& usable=usables_[static_cast<std::size_t>(selected)];
        if(usable.name=="intake_front_turn"&&optical!=environment_.end()&&!certified)
        {
            if(!usable.enabled||usable.consumed)return;
            optical->shadowgraph_gripped=true;
            shadowgraph_check_requested_=false;
            push_transient_hud_event("Мышь — вращать калибр; ЛКМ — сверить тень; "+interaction_state_.use_binding_label+
                " — отпустить.",RelayCore::render::HudEventStyle::Neutral,8.F);
            return;
        }
        const RelayCore::gameplay::InteractionEvent event = apply_runtime_usable_interaction(usable);
        remember_interaction_event(event);
        const RelayCore::gameplay::UseInteractionOutcome outcome = event.kind;
        record_interaction_instruction(usable, event, true);

        // A cabinet beeps in the room; collecting an item is feedback for the player.
        const auto panel_position = usable.visual_kind == RelayCore::gameplay::UsableVisualKind::Panel
                                        ? std::optional{usable.origin}
                                        : std::nullopt;

        // Vent at the local valve when both halves of an authored cycle actually switch.
        // Never reconstruct this transient from door states on load.
        if (usable.vent_on_cycle && event.primary_applied && event.chain_applied)
            play_gameplay_audio(services, audio_cues_.pressure_equalize, usable.origin);

        if (outcome == RelayCore::gameplay::UseInteractionOutcome::Locked)
        {
            play_gameplay_audio(services, audio_cues_.access_denied, panel_position);
            push_usable_feedback(usable, RelayCore::gameplay::UsableFeedbackStyle::Warning, 0.44F);
            return;
        }

        if (outcome == RelayCore::gameplay::UseInteractionOutcome::PickedUpItem)
        {
            play_gameplay_audio(services, audio_cues_.pickup);
            return;
        }

        if (outcome == RelayCore::gameplay::UseInteractionOutcome::ActivatedTarget)
        {
            if (containment_ && event.target == "grip_ready")
                play_gameplay_audio(services, audio_cues_.contactor, usable.origin);
            else if (containment_ && event.target == "containment_engaged")
                play_gameplay_audio(services, audio_cues_.clutch, containment_->head());
            else
                play_gameplay_audio(
                    services,
                    audio_cues_.panel_press,
                    containment_ ? std::optional{usable.origin} : panel_position
                );
            push_usable_feedback(usable, RelayCore::gameplay::UsableFeedbackStyle::Success, 0.34F);
            return;
        }

        if (outcome == RelayCore::gameplay::UseInteractionOutcome::SignaledTarget)
        {
            play_gameplay_audio(services, audio_cues_.panel_press, panel_position);
            push_usable_feedback(usable, RelayCore::gameplay::UsableFeedbackStyle::Success, 0.34F);
            return;
        }

        if (outcome == RelayCore::gameplay::UseInteractionOutcome::MissingRequiredItem)
        {
            play_gameplay_audio(services, audio_cues_.access_denied, panel_position);
            push_usable_feedback(usable, RelayCore::gameplay::UsableFeedbackStyle::Warning, 0.44F);
        }
    }

    void GameWorldRuntime::record_interaction_instruction(
        const RelayCore::gameplay::RuntimeUsable& usable,
        const RelayCore::gameplay::InteractionEvent& event,
        const bool show_toast
    )
    {
        using namespace RelayCore::gameplay;
        using Style = RelayCore::render::HudEventStyle;
        std::string text, outcome;
        Style style = Style::Success;
        const auto pump = pump_instruction(usable.target, activated_target_ids_);
        switch (event.kind)
        {
            case UseInteractionOutcome::Locked:
                text = build_focused_usable_detail(usable);
                if (text.empty()) text = "Заблокировано";
                outcome = "blocked";
                style = Style::Warning;
                break;
            case UseInteractionOutcome::MissingRequiredItem:
            {
                const auto& name = usable.required_item_name.empty() ? usable.required_item : usable.required_item_name;
                text = !usable.denied_message.empty() ? usable.denied_message : "Требуется: " + name;
                outcome = "missing-item";
                style = Style::Warning;
                break;
            }
            case UseInteractionOutcome::PickedUpItem:
                text = !usable.success_message.empty() ? usable.success_message :
                    "Получено: " + (usable.item_name.empty() ? usable.item_id : usable.item_name);
                outcome = "pickup";
                break;
            case UseInteractionOutcome::ActivatedTarget:
            case UseInteractionOutcome::SignaledTarget:
                text = usable.success_message;
                outcome = "success";
                break;
            default: return;
        }
        if (text.empty()) return;
        if (show_toast)
            push_transient_hud_event(text, style, instruction_read_seconds(text), true);

        // Only instructions actually produced by a named authored interaction enter
        // the journal. No enumeration of the level's future clues or combat spam.
        const auto authored = usable.authored_entity_index;
        if (authored < 0 || static_cast<std::size_t>(authored) >= level_.entities.size()
            || !level_.entities[authored].properties.contains("targetname") || usable.name.empty()
            || text == "Заблокировано" || (outcome == "missing-item" && usable.required_item.empty()))
            return;
        std::string id = std::filesystem::path(level_path()).stem().string() + "/"
                       + level_.entities[authored].properties.at("targetname") + "/" + outcome;
        if (pump)
            id += "/" + pump->state_id;
        else if (const auto power = power_load_status(usable); !power.empty())
        {
            const bool active = std::ranges::find(activated_target_ids_, usable.target) != activated_target_ids_.end();
            id += active ? "/on" : "/off";
            if (outcome == "blocked")
                id += std::ranges::find(activated_target_ids_, "facility_power") == activated_target_ids_.end()
                    ? "/no-power" : "/interlock";
        }
        else if (outcome == "blocked")
        {
            for (const auto& target : usable.required_targets)
                if (std::ranges::find(activated_target_ids_, target) == activated_target_ids_.end())
                    id += "/" + target;
            for (const auto& name : usable.required_open_doors)
                if (const auto d = std::ranges::find(doors_, name, &RuntimeDoor::name);
                    d == doors_.end() || d->state != DoorState::Open || d->open_fraction != 1.F)
                    id += "/" + name;
        }
        else if (const auto door = std::ranges::find(doors_, usable.target, &RuntimeDoor::name); door != doors_.end())
        {
            // Opening/Open and Closing/Closed are the same advertised action.
            id += (door->state == DoorState::Opening || door->state == DoorState::Open) ? "/open" : "/closed";
        }
        remember_instruction(instruction_journal_, {std::move(id), usable.label, std::move(text)});
    }

    void GameWorldRuntime::remember_interaction_event(const RelayCore::gameplay::InteractionEvent& event) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (event.kind == RelayCore::gameplay::UseInteractionOutcome::None)
        {
            return;
        }

        interaction_state_.last_event = event;
    }

    void GameWorldRuntime::process_fire_input(const bool fire_pressed_this_step, RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_FUNCTION();
        combat_state_.fire_pressed = combat_state_.fire_pressed || fire_pressed_this_step;
        if (!fire_pressed_this_step || !combat_state_.player.alive)
        {
            return;
        }

        const auto attack =
            apply_player_attack(player_controller_.eye_position_world(), player_controller_.view_forward());
        const auto& fire_result = attack.combat;
        if (!fire_result.fired)
        {
            return;
        }

        combat_state_.pellet_traces = attack.pellet_traces;
        if (selected_weapon_ == PlayerWeapon::Shotgun)
            combat_state_.shotgun_cycle_remaining_seconds = combat_state_.player.weapon_cooldown_remaining_seconds;
        else
            combat_state_.pistol_cycle_remaining_seconds = combat_state_.player.weapon_cooldown_remaining_seconds;
        play_gameplay_audio(
            services,
            selected_weapon_ == PlayerWeapon::Shotgun ? audio_cues_.shotgun_fire : audio_cues_.weapon_fire
        );
        const auto impacts = weapon_impact_feedback(std::span{attack.rays.data(), attack.ray_count});
        if (impacts.glass)
            play_gameplay_audio(services, audio_cues_.impact_glass, impacts.glass->position);
        if (impacts.crate)
            play_gameplay_audio(services, audio_cues_.impact_crate, impacts.crate->position);
        if (impacts.hard)
            play_gameplay_audio(services, audio_cues_.impact_hard, impacts.hard->position);
        if (impacts.metal)
            play_gameplay_audio(services, audio_cues_.impact_metal, impacts.metal->position);
        std::optional<glm::vec3> contact, destruction;
        for (std::size_t i = 0; i < attack.ray_count; ++i)
        {
            const auto& ray = attack.rays[i];
            if (ray.killed_turret)
                apply_combat_target_event(ray.target_event);
            if (!ray.actor_contact)
                continue;
            const auto& actor = *ray.actor_contact;
            if (!contact)
                contact = actor.position;
            if (!destruction
                && (ray.killed_turret
                    || (actor.kind == RelayCore::gameplay::CombatActorKind::Enemy
                        && enemies_[static_cast<std::size_t>(actor.index)].state.mode == EnemyMode::Dead)))
                destruction = actor.position;
        }
        if (contact)
            play_gameplay_audio(services, audio_cues_.weapon_hit, contact);
        if (destruction)
            play_gameplay_audio(services, audio_cues_.turret_destroyed, destruction);
        if (attack.killed_enemy)
        {
            push_transient_hud_event(
                "Охранный робот выведен из строя",
                RelayCore::render::HudEventStyle::Success,
                1.4F
            );
        }
        if (!fire_result.hit_turret)
        {
            return;
        }

        if (fire_result.killed_turret)
        {
            const RelayCore::gameplay::RuntimeTurret& turret =
                combat_state_.turrets[static_cast<std::size_t>(fire_result.turret_index)];
            const std::string label = turret.label.empty() ? turret.name : turret.label;
            push_transient_hud_event(
                label.empty() ? std::string{"Защитная турель уничтожена"} : label + " уничтожена",
                RelayCore::render::HudEventStyle::Success,
                1.4F
            );
        }
    }

    void GameWorldRuntime::apply_combat_target_event(const RelayCore::gameplay::CombatTargetEvent& event)
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (event.target.empty() || event.action == RelayCore::gameplay::CombatTargetActionKind::None)
        {
            return;
        }

        switch (event.action)
        {
            case RelayCore::gameplay::CombatTargetActionKind::ActivateTarget:
                (void) RelayCore::gameplay::activate_target(event.target, doors_);
                append_unique_string(activated_target_ids_, event.target);
                break;
            case RelayCore::gameplay::CombatTargetActionKind::SignalTarget:
                if (RelayCore::gameplay::signal_target(event.target, doors_, usables_))
                {
                    append_unique_string(signaled_target_ids_, event.target);
                }
                break;
            case RelayCore::gameplay::CombatTargetActionKind::None:
            default:
                break;
        }
    }

    void GameWorldRuntime::play_gameplay_audio(
        RelayCore::EngineServices& services,
        const std::filesystem::path& cue_path,
        const std::optional<glm::vec3> position
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (cue_path.empty())
        {
            return;
        }
        audio_state_.last_one_shot_path = cue_path;
        ++audio_state_.one_shot_count;
        services.audio_system().play_one_shot(cue_path, position);
    }

    void GameWorldRuntime::play_door_state_change_audio(RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_FUNCTION();
        const std::size_t state_count = std::min(previous_door_states_.size(), doors_.size());
        for (std::size_t i = 0; i < state_count; ++i)
        {
            const RelayCore::gameplay::DoorState previous_state = previous_door_states_[i];
            const RelayCore::gameplay::DoorState current_state = doors_[i].state;
            if (previous_state == current_state)
            {
                continue;
            }

            const std::filesystem::path* cue = nullptr;
            if (current_state == RelayCore::gameplay::DoorState::Opening)
                cue = &audio_cues_.door_open;
            else if (current_state == RelayCore::gameplay::DoorState::Closing)
                cue = &audio_cues_.door_close;
            if (!cue)
                continue;

            // The mission and respawn may use these same WAVs independently of any door.
            if (!cue->empty())
            {
                audio_state_.last_one_shot_path = *cue;
                ++audio_state_.one_shot_count;
            }
            const auto bounds = RelayCore::gameplay::current_door_bounds(doors_[i]);
            services.audio_system().play_exclusive_one_shot(i, *cue, 0.5F * (bounds.mins + bounds.maxs));
        }
    }

    void GameWorldRuntime::sync_door_audio_state()
    {
        RELAYCORE_PROFILE_FUNCTION();
        previous_door_states_.resize(doors_.size(), RelayCore::gameplay::DoorState::Closed);
        for (std::size_t i = 0; i < doors_.size(); ++i)
        {
            previous_door_states_[i] = doors_[i].state;
        }
    }

    void GameWorldRuntime::update_ambient_audio(RelayCore::EngineServices& services)
    {
        RELAYCORE_PROFILE_FUNCTION();
        const int next_zone_index = RelayGame::find_active_audio_zone(
            audio_zones_,
            player_controller_.player_bounds(),
            audio_state_.active_zone_index,
            activated_target_ids_
        );

        const RuntimeAudioZone* zone =
            next_zone_index >= 0 && static_cast<std::size_t>(next_zone_index) < audio_zones_.size()
                ? &audio_zones_[static_cast<std::size_t>(next_zone_index)]
                : nullptr;
        const auto& desired_loop_path = zone ? zone->loop_path : audio_cues_.ambient_loop;
        float desired_loop_gain = 0.0F;
        std::string_view desired_source_kind{};
        std::string_view desired_zone_name{};

        if (zone)
        {
            desired_loop_gain = zone->gain;
            desired_source_kind = "zone";
            desired_zone_name = zone->name;
        } else if (!audio_cues_.ambient_loop.empty())
        {
            desired_loop_gain = 1.0F;
            desired_source_kind = "global";
        }

        // The selected source is stable even while the backend is disabled or retrying playback.
        const bool ambient_source_changed =
            next_zone_index != audio_state_.active_zone_index || desired_source_kind != audio_state_.active_source_kind;

        if (desired_loop_path.empty())
        {
            if (audio_state_.has_active_loop || !audio_state_.active_loop_path.empty())
            {
                services.audio_system().stop_loop(kAmbientFadeSeconds);
            }
        } else
        {
            services.audio_system().play_loop(desired_loop_path, desired_loop_gain, kAmbientFadeSeconds);
        }

        if (ambient_source_changed)
        {
            ++audio_state_.ambient_switch_count;
        }

        audio_state_.active_zone_index = next_zone_index;
        audio_state_.active_source_kind = desired_source_kind;
        audio_state_.active_zone_name = desired_zone_name;
    }

    void GameWorldRuntime::tick_transient_hud_event(const float delta_seconds) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (transient_hud_event_.remaining_seconds <= 0.0F)
        {
            transient_hud_event_.remaining_seconds = 0.0F;
            return;
        }

        transient_hud_event_.remaining_seconds =
            std::max(0.0F, transient_hud_event_.remaining_seconds - std::max(delta_seconds, 0.0F));
        if (transient_hud_event_.remaining_seconds <= 0.0F)
        {
            transient_hud_event_.text.clear();
            transient_hud_event_.style = RelayCore::render::HudEventStyle::Neutral;
            transient_hud_event_.total_seconds = 0.0F;
        }
    }

    void GameWorldRuntime::tick_usable_feedback(const float delta_seconds) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        const float step = std::max(delta_seconds, 0.0F);
        for (RelayCore::gameplay::RuntimeUsable& usable : usables_)
        {
            if (usable.feedback_remaining_seconds <= 0.0F)
            {
                usable.feedback_remaining_seconds = 0.0F;
                usable.feedback_total_seconds = 0.0F;
                usable.feedback_style = RelayCore::gameplay::UsableFeedbackStyle::None;
                continue;
            }

            usable.feedback_remaining_seconds = std::max(0.0F, usable.feedback_remaining_seconds - step);
            if (usable.feedback_remaining_seconds <= 0.0F)
            {
                usable.feedback_total_seconds = 0.0F;
                usable.feedback_style = RelayCore::gameplay::UsableFeedbackStyle::None;
            }
        }
    }

    void GameWorldRuntime::push_usable_feedback(
        RelayCore::gameplay::RuntimeUsable& usable,
        const RelayCore::gameplay::UsableFeedbackStyle style,
        const float duration_seconds
    ) noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        usable.feedback_style = style;
        usable.feedback_remaining_seconds = std::max(duration_seconds, 0.0F);
        usable.feedback_total_seconds = usable.feedback_remaining_seconds;
    }

    void GameWorldRuntime::push_transient_hud_event(
        std::string text,
        const RelayCore::render::HudEventStyle style,
        const float duration_seconds,
        const bool instruction
    )
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (!instruction && transient_hud_event_.instruction && transient_hud_event_.remaining_seconds > .65F
            && style != RelayCore::render::HudEventStyle::Warning)
            return; // A kill notification must not cut off an instruction being read.
        transient_hud_event_.text = std::move(text);
        transient_hud_event_.instruction = instruction;
        transient_hud_event_.style = style;
        transient_hud_event_.remaining_seconds = std::max(duration_seconds, 0.0F);
        transient_hud_event_.total_seconds = transient_hud_event_.remaining_seconds;
    }

    void GameWorldRuntime::respawn_player_at_spawn() noexcept
    {
        RELAYCORE_PROFILE_FUNCTION();
        auto position = combat_state_.spawn_position;
        auto view_angles = combat_state_.spawn_view_angles;
        const auto progress =
            mission_runtime_.retry_progress(doors_, inventory_item_ids_, activated_target_ids_, signaled_target_ids_);
        for (const auto& retry : retry_spawns_)
            if (progress >= retry.completed_steps)
            {
                position = retry.position;
                view_angles = retry.view_angles;
            }
        if (containment_)
            containment_->reset_threat_after_death();
        player_controller_.initialize(position, view_angles);
        relay_exchange_ = {};
        // Space pressed during the death wait must not jump in the new life.
        player_controller_.require_fresh_jump_press();
        player_feedback_.reset();
        combat_state_.pellet_traces = {};
        combat_state_.shotgun_cycle_remaining_seconds = 0;
        combat_state_.pistol_cycle_remaining_seconds = 0;
        RelayCore::gameplay::respawn_player_combat_state(combat_state_.player);
        refresh_runtime_usables_and_focus();
    }

    auto GameWorldRuntime::has_inventory_item(const std::string_view item_id) const -> bool
    {
        RELAYCORE_PROFILE_FUNCTION();
        return !item_id.empty()
               && std::ranges::find_if(inventory_item_ids_, [item_id](const std::string& inventory_item) {
                      return inventory_item == item_id;
                  }) != inventory_item_ids_.end();
    }

    auto GameWorldRuntime::build_focused_usable_label(const RelayCore::gameplay::RuntimeUsable& usable) const
        -> std::string
    {
        RELAYCORE_PROFILE_FUNCTION();
        if(usable.name=="intake_front_turn" && std::ranges::any_of(environment_,[](const auto& effect) {
                return effect.projection_fixture==ProjectionFixture::Shadowgraph&&effect.shadowgraph_gripped;
            }))return "Калибр в руках · вращайте мышью";
        return usable.label;
    }

    auto GameWorldRuntime::build_focused_usable_detail(const RelayCore::gameplay::RuntimeUsable& usable) const
        -> std::string
    {
        RELAYCORE_PROFILE_FUNCTION();
        if(usable.name=="intake_front_turn")
        {
            if(const auto optical=std::ranges::find_if(environment_,[](const auto& effect) {
                    return effect.projection_fixture==ProjectionFixture::Shadowgraph;
                }); optical!=environment_.end())
                return optical->shadowgraph_gripped
                    ? "Мышь — вращать; ЛКМ — сверить; "+interaction_state_.use_binding_label+" — отпустить"
                    : "Сверьте тень детали с контуром на матовой поверхности. Рабочий свет приглушится.";
        }
        if (const auto load = power_load_status(usable); !load.empty())
            return load;
        if (usable.locked || !usable_targets_met(usable, activated_target_ids_, doors_))
            {
            if (usable.name == "intake_probe")
            {
                using RelayCore::gameplay::RuntimeDoor;
                using RelayCore::gameplay::DoorState;
                for (const auto& name : usable.required_open_doors)
                {
                    const auto d = std::ranges::find(doors_, name, &RuntimeDoor::name);
                    if (d != doors_.end() && d->state == DoorState::Open && d->open_fraction == 1.F) continue;
                    if (name == "intake_front_holder") return "Сверьте тень рабочего калибра с эталоном у лампы.";
                    if (name == "intake_hoist_blank") return "Переместите груз талью к парковочному упору.";
                }
            }
            return usable.locked_message.empty() ? std::string{"Заблокировано"} : usable.locked_message;
        }
        if (!usable.required_item.empty() && !has_inventory_item(usable.required_item))
        {
            if (!usable.denied_message.empty()) return usable.denied_message;
            const auto& requirement = usable.required_item_name.empty() ? usable.required_item : usable.required_item_name;
            return "Требуется: " + requirement;
        }
        if (const auto pump = pump_instruction(usable.target, activated_target_ids_))
            return pump->detail;
        return {};
    }

    auto GameWorldRuntime::interaction_query_distance() const noexcept -> float
    {
        RELAYCORE_PROFILE_FUNCTION();
        float max_use_radius = 2.25F;
        for (const RelayCore::gameplay::RuntimeUsable& usable : usables_)
        {
            if (!usable.enabled)
            {
                continue;
            }
            max_use_radius = std::max(max_use_radius, usable.use_radius);
        }

        return std::clamp(max_use_radius, 2.25F, 3.0F);
    }

    auto GameWorldRuntime::build_inventory_summary() const -> std::string
    {
        RELAYCORE_PROFILE_FUNCTION();
        std::string summary{};
        for (const std::string& id : inventory_item_ids_)
        {
            // A receiving level may require a carried item without containing its pickup.
            std::string_view label;
            for (const RelayCore::gameplay::RuntimeUsable& usable : usables_)
            {
                if (usable.action_kind == RelayCore::gameplay::UsableActionKind::PickupItem && usable.item_id == id)
                {
                    label = usable.item_name.empty() ? id : usable.item_name;
                    break;
                }
                if ((label.empty() || label == id) && usable.required_item == id)
                {
                    label = usable.required_item_name.empty() ? id : usable.required_item_name;
                }
            }

            if (label.empty())
            {
                continue;
            }

            if (!summary.empty())
            {
                summary += ", ";
            }
            summary += label;
        }

        return summary;
    }
} // namespace RelayGame
