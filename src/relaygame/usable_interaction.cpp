#include "relaygame/usable_interaction.h"

#include "relaycore/core/profiling.h"
#include "relaycore/gameplay/interaction_runtime_detail.h"

#include <algorithm>
#include <array>
#include <utility>

namespace RelayGame
{
    using namespace RelayCore::gameplay;
    namespace
    {
        struct PumpLine {
            std::string_view inlet;
            std::string_view vent;
            std::string_view primed;
            std::string_view discharge;
            std::string_view started;
            std::string_view label;
            bool inlet_initially_open;
        };

        constexpr std::array pump_lines{
            PumpLine{
                "pump_i_inlet",
                "pump_i_vent",
                "pump_i_primed",
                "pump_i_discharge",
                "pump_i_started",
                "Насос I",
                false
            },
            PumpLine{
                "pump_ii_inlet_closed",
                "pump_ii_vent",
                "pump_ii_primed",
                "pump_ii_discharge",
                "pump_ii_started",
                "Насос II",
                true
            },
        };

        void set_pump_target(std::vector<std::string>& targets, std::string_view id, bool active)
        {
            if (active)
                RelayCore::gameplay::detail::append_unique_string(targets, id);
            else if (const auto found = std::ranges::find(targets, id); found != targets.end())
                targets.erase(found);
        }

        enum class PumpCondition { InletClosed, AirInBody, VentOpen, Ready };

        auto pump_condition(const PumpLine& line, const std::span<const std::string> targets) -> PumpCondition
        {
            if ((std::ranges::find(targets, line.inlet) != targets.end()) == line.inlet_initially_open)
                return PumpCondition::InletClosed;
            if (std::ranges::find(targets, line.primed) == targets.end())
                return PumpCondition::AirInBody;
            if (std::ranges::find(targets, line.vent) != targets.end())
                return PumpCondition::VentOpen;
            return PumpCondition::Ready;
        }

        auto pump_problem_text(PumpCondition state) -> const char*
        {
            switch (state)
            {
                case PumpCondition::InletClosed: return "подача воды закрыта. Откройте входной клапан.";
                case PumpCondition::AirInBody: return "в корпусе воздух. Откройте воздушник и проверьте поплавок.";
                case PumpCondition::VentOpen: return "из воздушника идёт вода. Закройте воздушник перед пуском.";
                case PumpCondition::Ready: return nullptr;
            }
            return nullptr;
        }

        auto pump_start_problem(const PumpLine& line, const std::vector<std::string>& targets) -> const char*
        {
            return pump_problem_text(pump_condition(line, targets));
        }

        auto pump_condition_id(PumpCondition state) -> std::string_view
        {
            switch (state)
            {
                case PumpCondition::InletClosed: return "inlet-closed";
                case PumpCondition::AirInBody: return "air";
                case PumpCondition::VentOpen: return "vent-open";
                case PumpCondition::Ready: return "ready";
            }
            return "unknown";
        }

        auto pump_next_target(const PumpLine& line, PumpCondition state) -> std::string_view
        {
            if (state == PumpCondition::InletClosed) return line.inlet;
            if (state == PumpCondition::AirInBody || state == PumpCondition::VentOpen) return line.vent;
            return line.started;
        }

        enum class PumpUse {
            Default,
            ValveMoved,
            Rejected
        };

        auto apply_pump_priming(RuntimeUsable& usable, std::vector<std::string>& targets) -> PumpUse
        {
            const auto active = [&targets](std::string_view id) {
                return std::ranges::find(targets, id) != targets.end();
            };
            for (const auto& line : pump_lines)
            {
                if (usable.target == "pump_running")
                {
                    if (!active(line.started))
                    {
                        const char* problem = pump_start_problem(line, targets);
                        usable.locked_message =
                            std::string{line.label} + " · " + (problem ? problem : "нажмите пуск у этого насоса.");
                        return PumpUse::Rejected;
                    }
                    continue;
                }
                if (usable.target != line.started && usable.target != line.inlet && usable.target != line.vent)
                    continue;
                if (active("pump_running"))
                {
                    usable.locked_message = "Рабочий ход под нагрузкой. Арматура зафиксирована.";
                    return PumpUse::Rejected;
                }
                if (usable.target == line.started)
                {
                    if (const char* problem = pump_start_problem(line, targets))
                    {
                        usable.locked_message = std::string{line.label} + " · " + problem;
                        return PumpUse::Rejected;
                    }
                    return PumpUse::Default;
                }

                set_pump_target(targets, usable.target, !active(usable.target));
                const bool inlet_open = active(line.inlet) != line.inlet_initially_open;
                const bool vent_open = active(line.vent);
                const bool primed = inlet_open && (vent_open || active(line.primed));
                set_pump_target(targets, line.primed, primed);
                set_pump_target(targets, line.discharge, primed && vent_open);
                if (!inlet_open || vent_open)
                    set_pump_target(targets, line.started, false);

                const char* state = !inlet_open ? "входной клапан закрыт, поплавок опустился."
                                    : !primed   ? "входной клапан открыт. Выпустите воздух."
                                    : vent_open ? "сплошная струя. Закройте воздушник."
                                                : "поплавок поднят, воздушник закрыт. Можно дать ход.";
                usable.success_message = std::string{line.label} + " · " + state;
                return PumpUse::ValveMoved;
            }
            return PumpUse::Default;
        }

        void record_signaled_target(
            const std::string_view target,
            const bool signaled,
            std::vector<std::string>& signaled_target_ids
        )
        {
            RELAYCORE_PROFILE_FUNCTION();
            if (!signaled)
            {
                return;
            }

            RelayCore::gameplay::detail::append_unique_string(signaled_target_ids, target);
        }

        [[nodiscard]] auto make_usable_event(const RuntimeUsable& usable, const UseInteractionOutcome kind)
            -> InteractionEvent
        {
            RELAYCORE_PROFILE_FUNCTION();
            InteractionEvent event{};
            event.kind = kind;
            event.source_kind = InteractionEventSourceKind::Usable;
            event.source_name = usable.name;
            event.source_label = usable.label;
            event.target = usable.target;
            event.chain_target = usable.chain_target;
            for (const auto& target : usable.chain_targets)
            {
                if (!event.chain_target.empty())
                    event.chain_target += " ";
                event.chain_target += target;
            }
            event.item_id = usable.item_id;
            return event;
        }
    } // namespace

    auto pump_instruction(const std::string_view target, const std::span<const std::string> targets)
        -> std::optional<PumpInstruction>
    {
        const auto active = [&](std::string_view id) {
            return std::ranges::find(targets, id) != targets.end();
        };
        if (target == "pump_running")
        {
            if (active("pump_running"))
                return PumpInstruction{"running", "Обе ступени работают.", {}, false};
            for (const auto& line : pump_lines)
            {
                if (active(line.started)) continue;
                const auto state = pump_condition(line, targets);
                const char* problem = pump_problem_text(state);
                return PumpInstruction{
                    std::string{line.started} + "/" + std::string{pump_condition_id(state)},
                    std::string{line.label} + " · " + (problem ? problem : "нажмите местную клавишу пуска."),
                    pump_next_target(line, state), false
                };
            }
            return PumpInstruction{"both-ready", "Обе ступени запущены. Вставьте сервисный ключ в пульт P-02.",
                                   "pump_running", true};
        }
        for (const auto& line : pump_lines)
        {
            if (target != line.inlet && target != line.vent && target != line.started) continue;
            if (active("pump_running"))
                return PumpInstruction{"under-load", "Насосы уже работают. Клапаны зафиксированы.", {}, false};
            const auto state = pump_condition(line, targets);
            const char* problem = pump_problem_text(state);
            const auto next = pump_next_target(line, state);
            std::string key{pump_condition_id(state)};
            std::string text{line.label}; text += " · ";
            if (target == line.inlet)
            {
                const bool open = active(line.inlet) != line.inlet_initially_open;
                key += open ? "/inlet-on" : "/inlet-off";
                if (open)
                    text += line.inlet_initially_open
                        ? "Подача резерва уже открыта. Не закрывайте входной клапан."
                        : "Подача воды открыта.";
            }
            else if (target == line.vent)
            {
                const bool open = active(line.vent);
                key += open ? "/vent-on" : "/vent-off";
                text += open ? "Воздушник открыт." : "Воздушник закрыт.";
            }
            if (target == line.vent || (target == line.inlet && state != PumpCondition::InletClosed)) text += " ";
            text += problem ? problem : active(line.started) ? "Насос запущен." : "Вода в корпусе, воздушник закрыт. Пуск разрешён.";
            return PumpInstruction{std::move(key), std::move(text), next,
                                   target != line.started || state == PumpCondition::Ready};
        }
        return std::nullopt;
    }

    auto pump_priming_produces(std::span<const RuntimeUsable> usables, std::string_view target) -> bool
    {
        return std::ranges::any_of(pump_lines, [&](const auto& line) {
            const auto produces = [&](std::string_view id) {
                return std::ranges::any_of(usables, [&](const auto& usable) {
                    return usable.action_kind == UsableActionKind::ActivateTarget && usable.target == id;
                });
            };
            return (line.primed == target || line.discharge == target) && produces(line.inlet) && produces(line.vent);
        });
    }

    auto is_pump_stage_starter(std::string_view target) -> bool
    {
        return std::ranges::any_of(pump_lines, [target](const auto& line) {
            return line.started == target;
        });
    }

    auto usable_targets_met(
        const RuntimeUsable& usable,
        std::span<const std::string> activated_targets,
        std::span<const RuntimeDoor> doors
    ) -> bool
    {
        return std::ranges::all_of(
                   usable.required_targets,
                   [&](const auto& target) {
                       return std::ranges::find(activated_targets, target) != activated_targets.end();
                   }
               )
               && std::ranges::all_of(usable.required_open_doors, [&](const auto& name) {
                      const auto door = std::ranges::find(doors, name, &RuntimeDoor::name);
                      return door != doors.end() && door->state == DoorState::Open && door->open_fraction == 1.F;
                  });
    }

    auto apply_usable_interaction(
        RuntimeUsable& usable,
        std::vector<RuntimeDoor>& doors,
        std::vector<RuntimeUsable>& usables,
        std::vector<std::string>& inventory_item_ids,
        std::vector<std::string>& activated_target_ids,
        std::vector<std::string>& signaled_target_ids
    ) -> InteractionEvent
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (!usable.enabled || usable.consumed)
        {
            return {};
        }

        if (usable.locked || !usable_targets_met(usable, activated_target_ids, doors))
        {
            return make_usable_event(usable, UseInteractionOutcome::Locked);
        }

        const bool has_required_item =
            usable.required_item.empty()
            || RelayCore::gameplay::detail::contains_string(inventory_item_ids, usable.required_item);
        usable.requirement_met = has_required_item;
        if (!has_required_item)
        {
            return make_usable_event(usable, UseInteractionOutcome::MissingRequiredItem);
        }

        if (usable.action_kind == UsableActionKind::PickupItem)
        {
            InteractionEvent event = make_usable_event(usable, UseInteractionOutcome::PickedUpItem);
            RelayCore::gameplay::detail::append_unique_string(inventory_item_ids, usable.item_id);
            usable.consumed = true;
            usable.enabled = false;
            event.primary_applied = true;
            event.source_consumed = true;
            if (!usable.chain_target.empty())
            {
                event.chain_applied = signal_target(usable.chain_target, doors, usables);
                record_signaled_target(usable.chain_target, event.chain_applied, signaled_target_ids);
            }
            for (const auto& target : usable.chain_targets)
            {
                const bool applied = signal_target(target, doors, usables);
                event.chain_applied |= applied;
                record_signaled_target(target, applied, signaled_target_ids);
            }
            return event;
        }

        const auto pump_use = apply_pump_priming(usable, activated_target_ids);
        if (pump_use == PumpUse::Rejected)
            return make_usable_event(usable, UseInteractionOutcome::Locked);
        if (pump_use == PumpUse::Default && !perform_usable_action(usable, doors, usables))
        {
            return {};
        }

        InteractionEvent event = make_usable_event(
            usable,
            usable.action_kind == UsableActionKind::SignalTarget ? UseInteractionOutcome::SignaledTarget
                                                                 : UseInteractionOutcome::ActivatedTarget
        );
        event.primary_applied = true;
        if (usable.action_kind == UsableActionKind::SignalTarget)
        {
            record_signaled_target(usable.target, true, signaled_target_ids);
        } else if (pump_use != PumpUse::ValveMoved)
        {
            RelayCore::gameplay::detail::append_unique_string(activated_target_ids, usable.target);
        }
        if (!usable.chain_target.empty())
        {
            event.chain_applied = signal_target(usable.chain_target, doors, usables);
            record_signaled_target(usable.chain_target, event.chain_applied, signaled_target_ids);
        }
        for (const auto& target : usable.chain_targets)
        {
            const bool applied = signal_target(target, doors, usables);
            event.chain_applied |= applied;
            record_signaled_target(target, applied, signaled_target_ids);
        }
        if (usable.single_use)
        {
            usable.consumed = true;
            usable.enabled = false;
            event.source_consumed = true;
        }
        return event;
    }

} // namespace RelayGame
