#pragma once

#include "relaycore/gameplay/combat_runtime.h"
#include "relaygame/player_weapon.h"

#include <array>

namespace RelayGame
{
    inline constexpr float mobile_shooter_range = 12;
    inline constexpr RelayCore::physics::CollisionConfig enemy_collision{
        .radius = .42F,
        .height = .95F,
        .step_height = .15F
    };

    inline constexpr auto stair_collision = [] {
        auto config = enemy_collision;
        config.step_height = config.max_ground_snap_distance = .2F;
        return config;
    }();

    enum class EnemyMode : std::uint8_t {
        Idle,
        Chasing,
        Windup,
        Recovery,
        Dead,
        Lunging
    };

    struct EnemyState {
        int entity_index = -1;
        glm::vec3 position{};
        glm::vec3 last_seen{};
        float yaw = 0;
        float health = 60;
        float timer = 0;
        float vertical_speed = 0;
        EnemyMode mode = EnemyMode::Idle;
    };

    struct EnemyPresentation {
        bool initialized = false;
        float yaw = 0;
        float pitch = 0;
        float speed = 0;
        std::array<float, 4> wheel_angles{};
    };

    struct RuntimeEnemy {
        EnemyPresentation presentation{};
        EnemyState state;
        float detection_range = 10;
        float move_speed = 1.6F;
        float max_health = 60;
        bool lunge_attack = false;
        bool ranged_attack = false;
        std::vector<glm::vec3> route_points;
        std::size_t swap_point_count = 0;
        bool displaced = false;
        std::array<std::uint16_t, 16> static_route_links{};
        std::array<std::uint16_t, 16> static_route_known{};
        bool route_links_prepared = false;
        std::vector<RelayCore::physics::WorldCollider> route_colliders;
        std::array<glm::vec3, 18> route{};
        std::size_t route_count = 0;
        std::size_t route_cursor = 0;
        glm::vec3 route_goal{};
        float route_replan_seconds = 0;
        bool seeking_last_seen = false;
        RelayCore::gameplay::CombatShotTrace shot_trace;
        RelayCore::gameplay::CombatHitFeedback hit_feedback{};
    };

    void land_enemy_after_swap(RuntimeEnemy& enemy, glm::vec3 feet) noexcept;
    void update_enemy_presentation(RuntimeEnemy& enemy, const glm::vec3& displacement, float dt);

    [[nodiscard]] auto build_enemies(const RelayCore::BlockoutLevel& level) -> std::vector<RuntimeEnemy>;
    [[nodiscard]] auto enemy_bounds(const EnemyState& state) -> RelayCore::physics::Aabb;
    struct EnemyThreatResult {
        std::uint32_t windups = 0;
        std::uint32_t strikes = 0;
        std::uint32_t shots = 0;
        glm::vec3 windup_position{};
        glm::vec3 strike_position{};
        glm::vec3 shot_position{};
    };

    auto update_enemies(
        const RelayCore::physics::WorldQuery world,
        const RelayCore::physics::Aabb& player_bounds,
        const glm::vec3& player_eye,
        RelayCore::gameplay::PlayerCombatState& player,
        std::span<RuntimeEnemy> enemies,
        float dt,
        std::vector<RelayCore::physics::WorldCollider>& blockers,
        std::span<const RelayCore::physics::WorldCollider> additional_blockers = {},
        bool stabilize_swap_support = false
    ) -> EnemyThreatResult;

    struct PlayerAttackResult {
        RelayCore::gameplay::CombatFireResult combat;
        int enemy_index = -1;
        bool killed_enemy = false;
        std::array<RelayCore::gameplay::CombatFireResult, 7> rays{};
        std::array<RelayCore::gameplay::CombatShotTrace, 7> pellet_traces{};
        std::size_t ray_count = 0;
    };
    [[nodiscard]] auto fire_player_weapon(
        const RelayCore::physics::WorldQuery world,
        const glm::vec3& origin,
        const glm::vec3& direction,
        RelayCore::gameplay::PlayerCombatState& player,
        std::span<RelayCore::gameplay::RuntimeTurret> turrets,
        std::span<RuntimeEnemy> enemies,
        PlayerWeapon weapon = PlayerWeapon::Precise
    ) -> PlayerAttackResult;
} // namespace RelayGame
