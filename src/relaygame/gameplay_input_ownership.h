#pragma once

#include <SDL3/SDL_events.h>

namespace RelayGame
{
    class GameplayWindowFocus {
    public:
        [[nodiscard]] constexpr auto update(const Uint32 event_type) noexcept -> bool
        {
            switch (event_type)
            {
                case SDL_EVENT_WINDOW_FOCUS_LOST:
                    focused_ = false;
                    break;
                case SDL_EVENT_WINDOW_FOCUS_GAINED:
                    focused_ = true;
                    break;
                case SDL_EVENT_WINDOW_MINIMIZED:
                    minimized_ = true;
                    break;
                case SDL_EVENT_WINDOW_RESTORED:
                    minimized_ = false;
                    break;
                default:
                    return false;
            }
            return true;
        }

        [[nodiscard]] constexpr auto active() const noexcept -> bool
        {
            return focused_ && !minimized_;
        }

    private:
        bool focused_ = true;
        bool minimized_ = false;
    };

    struct GameplayInputOwnership {
        bool keyboard_blocked = false;
        bool mouse_blocked = false;
    };

    class GameplayJumpInput {
    public:
        constexpr void press() noexcept
        {
            pending_press_ = true;
            held_allowed_ = true;
        }

        constexpr void clear_pending() noexcept { pending_press_ = false; }

        constexpr void clear_for_keyboard_handoff() noexcept
        {
            clear_pending();
            held_allowed_ = false;
        }

        [[nodiscard]] constexpr auto consume(const bool held) noexcept -> bool
        {
            // Keep short presses and ordinary held jumps, but never inherit a menu's held key.
            const bool jump = pending_press_ || (held && held_allowed_);
            clear_pending();
            return jump;
        }

    private:
        bool pending_press_ = false;
        bool held_allowed_ = true;
    };

    [[nodiscard]] constexpr auto resolve_gameplay_input_ownership(
        const bool window_focused,
        const bool window_minimized,
        const bool relative_mouse_mode,
        const bool imgui_wants_keyboard,
        const bool imgui_wants_mouse,
        const bool imgui_wants_text_input
    ) noexcept -> GameplayInputOwnership
    {
        const bool window_unavailable = !window_focused || window_minimized;
        return {
            .keyboard_blocked = window_unavailable || (imgui_wants_keyboard && imgui_wants_text_input),
            .mouse_blocked = window_unavailable || (!relative_mouse_mode && imgui_wants_mouse),
        };
    }

    [[nodiscard]] constexpr auto should_clear_pending_gameplay_mouse_input(
        const bool relative_mouse_mode,
        const GameplayInputOwnership previous,
        const GameplayInputOwnership current
    ) noexcept -> bool
    {
        return !relative_mouse_mode || (!previous.mouse_blocked && current.mouse_blocked);
    }
} // namespace RelayGame
