#pragma once

#include "relaygame/player_weapon.h"

#include <algorithm>
#include <cmath>
#include <glm/vec3.hpp>

namespace RelayGame
{
    inline constexpr float pistol_recovery_seconds = .18F;
    inline constexpr float shotgun_recovery_seconds = .44F;
    inline constexpr float shotgun_extract_seconds = .18F;
    inline constexpr float shotgun_chamber_seconds = .45F;
    inline bool crossed_pump_phase(float before, float after, float phase) noexcept
    {
        const float threshold = shotgun_refire_seconds - phase;
        return before > threshold && after <= threshold;
    }

    // Analytic envelopes keep the mechanical phases identical at every render rate.
    inline auto weapon_phase(float time, float begin, float end) noexcept -> float
    {
        const float t = std::clamp((time - begin) / (end - begin), 0.F, 1.F);
        return t * t * (3.F - 2.F * t);
    }

    inline auto weapon_kick(float age, float peak, float recovery) noexcept -> float
    {
        if (age < 0.F || age >= recovery)
            return 0.F;
        if (age < peak)
            return weapon_phase(age, 0.F, peak);
        const float t = (age - peak) / (recovery - peak);
        return (1.F - t) * (1.F - t) * (1.F - t);
    }

    inline auto pistol_slide_travel(float age) noexcept -> float
    {
        return .028F * weapon_phase(age, 0.F, .025F) * (1.F - weapon_phase(age, .025F, .10F));
    }

    inline auto shotgun_pump_travel(float age) noexcept -> float
    {
        return .07F * weapon_phase(age, shotgun_extract_seconds, .34F)
               * (1.F - weapon_phase(age, shotgun_chamber_seconds, .62F));
    }

    struct ViewmodelMotion {
        glm::vec3 offset{0};
        glm::vec3 angles{0};
        glm::vec3 previous_forward{0};
        float switch_age = 1;
        float idle_phase = 0;
        bool initialized = false;
        bool shotgun = false;

        void update(
            float dt,
            glm::vec3 forward,
            float phase,
            float stride,
            float landing,
            bool selected_shotgun,
            bool grounded = true,
            float vertical_speed = 0
        )
        {
            if (dt <= 0)
                return;
            if (!initialized)
            {
                previous_forward = forward;
                shotgun = selected_shotgun;
                initialized = true;
            }
            if (shotgun != selected_shotgun)
            {
                switch_age = 0;
                shotgun = selected_shotgun;
            }
            switch_age += dt;
            idle_phase = std::fmod(idle_phase + dt * 1.7F, 6.2831853F);
            const auto turn = (forward - previous_forward) / dt;
            previous_forward = forward;
            const float blend = 1.F - std::exp(-14.F * dt);
            const glm::vec3 target{
                std::sin(phase) * stride * .006F,
                std::cos(phase * 2.F) * stride * .004F - landing * .012F + std::sin(idle_phase) * .001F
                    - (grounded ? 0.F : std::clamp(vertical_speed * .0015F, -.009F, .009F)),
                stride * .004F
            };
            offset += (target - offset) * blend;
            const glm::vec3 target_angles{
                std::clamp(-turn.y * .018F, -.035F, .035F),
                std::clamp((forward.z * turn.x - forward.x * turn.z) * .014F, -.04F, .04F),
                std::sin(phase) * stride * .008F
            };
            angles += (target_angles - angles) * blend;
        }

        auto switch_drop() const noexcept -> float
        {
            return .065F * weapon_phase(switch_age, 0.F, .04F) * (1.F - weapon_phase(switch_age, .06F, .26F));
        }
    };
} // namespace RelayGame
