#pragma once

#include "relaygame/enemy_runtime.h"

namespace RelayGame
{
    struct Discharge {
        enum class Phase {
            Idle,
            Tracking,
            Locked,
            Recovering
        };
        static constexpr glm::vec3 electrode{1.65F, 4.52F, -.55F};
        static constexpr float radius = 1.7F;
        static constexpr double tracking_seconds = .6;
        static constexpr double delay_seconds = 1.2;
        static constexpr double recovery_seconds = 4;

        Phase phase = Phase::Idle;
        glm::vec3 center{};
        double age = 0;

        void step(
            double dt,
            glm::vec3 feet,
            RelayCore::gameplay::PlayerCombatState& player,
            std::span<RuntimeEnemy> enemies
        );
    };
} // namespace RelayGame
