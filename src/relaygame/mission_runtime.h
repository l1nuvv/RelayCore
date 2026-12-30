#pragma once

#include "relaycore/gameplay/interaction_runtime.h"
#include "relaycore/physics/collision.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace RelayCore
{
    struct BlockoutLevel;
}

namespace RelayGame
{
    enum class MissionStepKind : std::uint8_t {
        DoorOpened = 0,
        EnterZone,
        AcquireItem,
        ActivateTarget,
        SignalTarget,
    };

    struct MissionStep {
        MissionStepKind kind = MissionStepKind::EnterZone;
        std::string title{};
        std::string detail{};
        std::string target{};
        RelayCore::physics::Aabb bounds{};
        std::string retry_entry{};
        std::optional<glm::vec3> pipe_knock_origin{};
    };

    struct MissionDefinition {
        std::string completion_title{"Задача выполнена"};
        std::string completion_detail{"Фрагмент комплекса пройден."};
        std::vector<MissionStep> steps{};
    };

    struct MissionStatus {
        bool active = false;
        bool completed = false;
        std::uint32_t current_step = 0;
        std::uint32_t total_steps = 0;
        std::string title{};
        std::string detail{};
    };

    // Presentation of the current authored step. Does not advance or add mission steps.
    [[nodiscard]] auto guide_campaign_objective(
        MissionStatus status, const MissionStep& step, std::string_view level_path,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const std::string> inventory,
        std::span<const std::string> activated
    ) -> MissionStatus;

    struct MissionRuntimeSnapshot {
        bool active = false;
        bool completed = false;
        std::uint32_t current_step = 0;
    };

    class MissionBuilder {
    public:
        explicit MissionBuilder(const RelayCore::BlockoutLevel& level) noexcept;

        [[nodiscard]] auto build() const -> MissionDefinition;

    private:
        const RelayCore::BlockoutLevel& level_;
    };

    enum class MissionMilestone : std::uint8_t {
        None,
        RetryPoint,
        Completed
    };

    class MissionRuntime {
    public:
        void reset(MissionDefinition definition);

        // An edge for live feedback, not retained in snapshots. Completion supersedes a concurrent retry point.
        auto update(
            const RelayCore::physics::Aabb& player_bounds,
            std::span<const RelayCore::gameplay::RuntimeDoor> doors,
            std::span<const std::string> inventory_items,
            std::span<const std::string> activated_targets,
            std::span<const std::string> signaled_targets
        ) -> MissionMilestone;

        // A lethal tick can commit a world action before the next normal mission update.
        [[nodiscard]] auto retry_progress(
            std::span<const RelayCore::gameplay::RuntimeDoor> doors,
            std::span<const std::string> inventory_items,
            std::span<const std::string> activated_targets,
            std::span<const std::string> signaled_targets
        ) const -> std::size_t;

        [[nodiscard]] auto status() const -> MissionStatus;

        [[nodiscard]] auto completed_steps() const noexcept -> std::span<const MissionStep>
        {
            return std::span{definition_.steps}.first(current_step_index_);
        }

        [[nodiscard]] auto completed() const noexcept -> bool;

        [[nodiscard]] auto snapshot() const -> MissionRuntimeSnapshot;

        [[nodiscard]] auto restore(const MissionRuntimeSnapshot& snapshot, std::string& out_error) -> bool;

    private:
        [[nodiscard]] static auto step_complete(
            const MissionStep& step,
            const RelayCore::physics::Aabb* player_bounds,
            std::span<const RelayCore::gameplay::RuntimeDoor> doors,
            std::span<const std::string> inventory_items,
            std::span<const std::string> activated_targets,
            std::span<const std::string> signaled_targets
        ) -> bool;

        MissionDefinition definition_{};
        std::size_t current_step_index_ = 0;
        bool completed_ = false;
    };
} // namespace RelayGame
