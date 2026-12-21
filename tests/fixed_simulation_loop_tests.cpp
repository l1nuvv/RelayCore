#include "relaycore/core/profiling.h"
#include "relaygame/fixed_simulation_loop.h"

#include <chrono>
#include <doctest/doctest.h>

TEST_CASE("fixed simulation loop exposes step budget, backlog and tick progress")
{
    RelayGame::FixedSimulationLoop loop{1.0 / 60.0, 4};

    CHECK(loop.step_seconds() == doctest::Approx(1.0 / 60.0));
    CHECK(loop.max_steps_per_frame() == 4);
    CHECK(loop.pending_seconds() == doctest::Approx(0.0));
    CHECK(loop.tick_index() == 0);
    CHECK(loop.last_steps_executed() == 0);

    std::uint32_t callback_count = 0;
    const RelayCore::FrameInfo hitch_frame{
        .delta_seconds = 0.20,
        .elapsed_seconds = 0.20,
        .frame_index = 1,
    };
    const std::uint32_t hitch_steps = loop.advance(hitch_frame, [&callback_count](const RelayCore::FrameInfo&) {
        ++callback_count;
    });

    CHECK(hitch_steps == 4);
    CHECK(callback_count == 4);
    CHECK(loop.last_steps_executed() == 4);
    CHECK(loop.pending_seconds() == doctest::Approx(0.0));
    CHECK(loop.tick_index() == 4);

    const RelayCore::FrameInfo partial_frame{
        .delta_seconds = 0.025,
        .elapsed_seconds = 0.225,
        .frame_index = 2,
    };
    const std::uint32_t partial_steps = loop.advance(partial_frame, [&callback_count](const RelayCore::FrameInfo&) {
        ++callback_count;
    });

    CHECK(partial_steps == 1);
    CHECK(callback_count == 5);
    CHECK(loop.last_steps_executed() == 1);
    CHECK(loop.pending_seconds() == doctest::Approx(0.025 - (1.0 / 60.0)).epsilon(0.0001));
    CHECK(loop.tick_index() == 5);
}

TEST_CASE("fixed simulation loop consumes an exact boundary from uneven render frames")
{
    using namespace std::chrono_literals;
    const RelayCore::FrameTimer::Clock::time_point start{};
    RelayCore::FrameTimer timer{start};
    RelayGame::FixedSimulationLoop loop{1.0 / 120.0, 8};
    double last_tick_time = 0.0;
    const auto observe_tick = [&](const RelayCore::FrameInfo& step) {
        CHECK(step.elapsed_seconds > last_tick_time);
        last_tick_time = step.elapsed_seconds;
    };

    CHECK(loop.advance(timer.begin_frame(start + 3ms), observe_tick) == 0);
    const auto exact_boundary = timer.begin_frame(start + 25ms);
    CHECK(loop.advance(exact_boundary, observe_tick) == 3);
    CHECK(loop.tick_index() == 3);
    CHECK(last_tick_time <= exact_boundary.elapsed_seconds);
    CHECK(loop.pending_seconds() < 1e-12);
}

TEST_CASE("fixed simulation loop does not consume a tick one nanosecond early")
{
    using namespace std::chrono_literals;
    const RelayCore::FrameTimer::Clock::time_point start{};
    RelayCore::FrameTimer timer{start};
    RelayGame::FixedSimulationLoop loop{1.0 / 120.0, 8};
    const auto ignore_tick = [](const RelayCore::FrameInfo&) {};

    CHECK(loop.advance(timer.begin_frame(start + 3ms), ignore_tick) == 0);
    CHECK(loop.advance(timer.begin_frame(start + 25ms - 1ns), ignore_tick) == 2);
    CHECK(loop.advance(timer.begin_frame(start + 25ms), ignore_tick) == 1);
    CHECK(loop.tick_index() == 3);
}

TEST_CASE("fixed simulation loop keeps exact ticks on a 144 Hz render cadence")
{
    using namespace std::chrono_literals;
    const RelayCore::FrameTimer::Clock::time_point start{};
    RelayCore::FrameTimer timer{start};
    RelayGame::FixedSimulationLoop loop{1.0 / 120.0, 8};
    const auto ignore_tick = [](const RelayCore::FrameInfo&) {};
    for (std::int64_t render_frame = 1; render_frame <= 1440; ++render_frame)
    {
        const auto elapsed = std::chrono::nanoseconds{(render_frame * 1'000'000'000 + 72) / 144};
        loop.advance(timer.begin_frame(start + elapsed), ignore_tick);
        if (render_frame % 18 == 0)
        {
            CAPTURE(render_frame);
            CHECK(loop.tick_index() == static_cast<std::uint64_t>(render_frame * 120 / 144));
        }
    }
}

TEST_CASE("fixed simulation loop keeps the gameplay hitch budget")
{
    using namespace std::chrono_literals;
    const RelayCore::FrameTimer::Clock::time_point start{};
    RelayCore::FrameTimer timer{start};
    RelayGame::FixedSimulationLoop loop{1.0 / 120.0, 8};
    const auto frame = timer.begin_frame(start + 250ms);
    CHECK(frame.wall_delta_seconds == doctest::Approx(0.25));
    CHECK(frame.delta_seconds == doctest::Approx(0.10));

    std::uint64_t next_tick = 0;
    CHECK(loop.advance(frame, [&](const RelayCore::FrameInfo& step) {
        CHECK(step.frame_index == next_tick++);
        CHECK(step.elapsed_seconds <= frame.elapsed_seconds);
    }) == 8);
    CHECK(next_tick == 8);
    CHECK(loop.pending_seconds() < 1e-12);
}
