#include "relaygame/gameplay_input_ownership.h"

#include <doctest/doctest.h>
#include <initializer_list>

TEST_CASE("gameplay input ownership preserves relative mouse gameplay through ImGui hover")
{
    const RelayGame::GameplayInputOwnership ownership =
        RelayGame::resolve_gameplay_input_ownership(true, false, true, false, true, false);

    CHECK_FALSE(ownership.keyboard_blocked);
    CHECK_FALSE(ownership.mouse_blocked);
}

TEST_CASE("gameplay input ownership blocks ImGui mouse interaction in cursor mode")
{
    const RelayGame::GameplayInputOwnership ownership =
        RelayGame::resolve_gameplay_input_ownership(true, false, false, false, true, false);

    CHECK_FALSE(ownership.keyboard_blocked);
    CHECK(ownership.mouse_blocked);
}

TEST_CASE("gameplay input ownership enters ImGui mouse ownership after F1 switches to cursor mode")
{
    const RelayGame::GameplayInputOwnership relative_mode =
        RelayGame::resolve_gameplay_input_ownership(true, false, true, false, true, false);
    const RelayGame::GameplayInputOwnership cursor_mode =
        RelayGame::resolve_gameplay_input_ownership(true, false, false, false, true, false);

    CHECK_FALSE(relative_mode.mouse_blocked);
    CHECK(cursor_mode.mouse_blocked);
}

TEST_CASE("gameplay input ownership only blocks keyboard for ImGui text input")
{
    const RelayGame::GameplayInputOwnership navigation_ownership =
        RelayGame::resolve_gameplay_input_ownership(true, false, true, true, false, false);
    const RelayGame::GameplayInputOwnership text_input_ownership =
        RelayGame::resolve_gameplay_input_ownership(true, false, true, true, false, true);

    CHECK_FALSE(navigation_ownership.keyboard_blocked);
    CHECK(text_input_ownership.keyboard_blocked);
}

TEST_CASE("gameplay input ownership blocks both devices when the window is unavailable")
{
    const RelayGame::GameplayInputOwnership focus_lost =
        RelayGame::resolve_gameplay_input_ownership(false, false, true, false, false, false);
    const RelayGame::GameplayInputOwnership minimized =
        RelayGame::resolve_gameplay_input_ownership(true, true, true, false, false, false);

    CHECK(focus_lost.keyboard_blocked);
    CHECK(focus_lost.mouse_blocked);
    CHECK(minimized.keyboard_blocked);
    CHECK(minimized.mouse_blocked);
}

TEST_CASE("keyboard handoff drops pending and held jumps until a fresh gameplay press")
{
    RelayGame::GameplayJumpInput jump;
    CHECK(jump.consume(true));
    jump.press();
    jump.clear_for_keyboard_handoff();
    CHECK_FALSE(jump.consume(true));
    CHECK_FALSE(jump.consume(true));
    CHECK_FALSE(jump.consume(false));
    jump.press();
    CHECK(jump.consume(false)); // A fresh press/release before the simulation step.
    CHECK_FALSE(jump.consume(false));
    CHECK(jump.consume(true)); // Ordinary held-key jumping still works after rearming.
}

TEST_CASE("pending gameplay mouse input clears on cursor mode without ImGui capture")
{
    const RelayGame::GameplayInputOwnership captured =
        RelayGame::resolve_gameplay_input_ownership(true, false, true, false, false, false);
    const RelayGame::GameplayInputOwnership cursor =
        RelayGame::resolve_gameplay_input_ownership(true, false, false, false, false, false);
    const RelayGame::GameplayInputOwnership focus_lost =
        RelayGame::resolve_gameplay_input_ownership(false, false, true, false, false, false);

    REQUIRE_FALSE(cursor.mouse_blocked);
    CHECK(RelayGame::should_clear_pending_gameplay_mouse_input(false, captured, cursor));
    CHECK(RelayGame::should_clear_pending_gameplay_mouse_input(false, cursor, cursor));
    CHECK(RelayGame::should_clear_pending_gameplay_mouse_input(true, captured, focus_lost));
    CHECK_FALSE(RelayGame::should_clear_pending_gameplay_mouse_input(true, captured, captured));
}

TEST_CASE("window focus and minimization notifications are independent")
{
    for (const bool restore_first : {false, true})
    {
        RelayGame::GameplayWindowFocus window;
        CHECK(window.active());
        REQUIRE(window.update(SDL_EVENT_WINDOW_FOCUS_LOST));
        REQUIRE(window.update(SDL_EVENT_WINDOW_MINIMIZED));
        const auto first = restore_first ? SDL_EVENT_WINDOW_RESTORED : SDL_EVENT_WINDOW_FOCUS_GAINED;
        const auto second = restore_first ? SDL_EVENT_WINDOW_FOCUS_GAINED : SDL_EVENT_WINDOW_RESTORED;
        REQUIRE(window.update(first));
        CHECK_FALSE(window.active());
        CHECK_FALSE(window.update(SDL_EVENT_MOUSE_MOTION));
        CHECK_FALSE(window.active());
        REQUIRE(window.update(second));
        CHECK(window.active());
    }
}
