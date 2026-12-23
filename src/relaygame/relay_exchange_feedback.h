#pragma once

#include <algorithm>
#include <glm/vec3.hpp>
#include <utility>

namespace RelayGame
{
    // Presentation only: both feet positions are the already accepted destinations.
    // Never consulted by swap selection, movement, damage or cooldown.
    struct RelayExchangeFeedback {
        static constexpr float duration = .42F;
        glm::vec3 departure{}, arrival{};
        float age = duration;
        bool sound_pending = false;

        void begin(glm::vec3 from, glm::vec3 to) noexcept
        {
            departure = from;
            arrival = to;
            age = 0;
            sound_pending = true;
        }

        [[nodiscard]] auto active() const noexcept -> bool { return age < duration; }

        void advance(float seconds) noexcept
        {
            age = std::min(duration, age + std::max(0.F, seconds));
            if (!active())
                sound_pending = false;
        }

        [[nodiscard]] auto consume_sound() noexcept -> bool
        {
            return std::exchange(sound_pending, false);
        }
    };
} // namespace RelayGame
