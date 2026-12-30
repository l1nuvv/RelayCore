#pragma once

#include "relaycore/gameplay/interaction_runtime.h"

#include <optional>

namespace RelayGame
{
    [[nodiscard]] auto
    pump_priming_produces(std::span<const RelayCore::gameplay::RuntimeUsable> usables, std::string_view target) -> bool;

    [[nodiscard]] auto is_pump_stage_starter(std::string_view target) -> bool;

    // A read-only view of the very same conditions enforced by pump priming.
    struct PumpInstruction {
        std::string state_id;
        std::string detail;
        std::string_view next_target;
        bool allowed = true;
    };
    [[nodiscard]] auto pump_instruction(
        std::string_view target,
        std::span<const std::string> activated_targets
    ) -> std::optional<PumpInstruction>;

    [[nodiscard]] auto usable_targets_met(
        const RelayCore::gameplay::RuntimeUsable& usable,
        std::span<const std::string> activated_targets,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors
    ) -> bool;

    [[nodiscard]] auto apply_usable_interaction(
        RelayCore::gameplay::RuntimeUsable& usable,
        std::vector<RelayCore::gameplay::RuntimeDoor>& doors,
        std::vector<RelayCore::gameplay::RuntimeUsable>& usables,
        std::vector<std::string>& inventory_item_ids,
        std::vector<std::string>& activated_target_ids,
        std::vector<std::string>& signaled_target_ids
    ) -> RelayCore::gameplay::InteractionEvent;

} // namespace RelayGame
