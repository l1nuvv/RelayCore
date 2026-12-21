#pragma once

#include "relaycore/app/frame_timer.h"
#include "relaycore/core/profiling.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace RelayGame
{
    class FixedSimulationLoop {
    public:
        constexpr FixedSimulationLoop(const double step_seconds, const std::uint32_t max_steps_per_frame) noexcept :
            step_seconds_(step_seconds), max_steps_per_frame_(max_steps_per_frame)
        {}

        void reset(std::uint64_t tick = 0) noexcept
        {
            RELAYCORE_PROFILE_FUNCTION();
            accumulator_seconds_ = 0.0;
            tick_index_ = tick;
            last_steps_executed_ = 0;
        }

        template<typename Callback>
        auto advance(const RelayCore::FrameInfo& frame, Callback&& callback) -> std::uint32_t
        {
            RELAYCORE_PROFILE_FUNCTION();
            accumulator_seconds_ = std::min(
                accumulator_seconds_ + frame.delta_seconds,
                step_seconds_ * static_cast<double>(max_steps_per_frame_)
            );

            // Summing frame deltas can leave an exact tick boundary slightly short.
            // At 120 Hz the tolerance is below one picosecond, not a time step.
            const double rounding_slack = step_seconds_ * 1.0e-10;
            std::uint32_t steps_executed = 0;
            while (steps_executed < max_steps_per_frame_ && accumulator_seconds_ + rounding_slack >= step_seconds_)
            {
                const double remaining_seconds = std::max(0.0, accumulator_seconds_ - step_seconds_);
                const RelayCore::FrameInfo sim_frame{
                    .delta_seconds = step_seconds_,
                    .elapsed_seconds = frame.elapsed_seconds - remaining_seconds,
                    .frame_index = tick_index_++,
                };
                callback(sim_frame);
                accumulator_seconds_ = remaining_seconds;
                ++steps_executed;
            }

            last_steps_executed_ = steps_executed;
            return steps_executed;
        }

        [[nodiscard]] auto step_seconds() const noexcept -> double
        {
            RELAYCORE_PROFILE_FUNCTION();
            return step_seconds_;
        }

        [[nodiscard]] auto max_steps_per_frame() const noexcept -> std::uint32_t
        {
            RELAYCORE_PROFILE_FUNCTION();
            return max_steps_per_frame_;
        }

        [[nodiscard]] auto pending_seconds() const noexcept -> double
        {
            RELAYCORE_PROFILE_FUNCTION();
            return accumulator_seconds_;
        }

        [[nodiscard]] auto tick_index() const noexcept -> std::uint64_t
        {
            RELAYCORE_PROFILE_FUNCTION();
            return tick_index_;
        }

        [[nodiscard]] auto last_steps_executed() const noexcept -> std::uint32_t
        {
            RELAYCORE_PROFILE_FUNCTION();
            return last_steps_executed_;
        }

    private:
        double step_seconds_ = 1.0 / 120.0;
        std::uint32_t max_steps_per_frame_ = 8;
        double accumulator_seconds_ = 0.0;
        std::uint64_t tick_index_ = 0;
        std::uint32_t last_steps_executed_ = 0;
    };
} // namespace RelayGame
