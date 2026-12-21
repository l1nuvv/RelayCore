#include "relaygame/containment_encounter.h"

#include "relaycore/gameplay/entity_spawn_parsing.h"
#include "relaycore/gameplay/interaction_runtime_detail.h"
#include "relaycore/world/blockout_level.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <stdexcept>

namespace RelayGame
{
    namespace
    {
        auto has(std::span<const std::string> values, std::string_view name) -> bool
        {
            return std::ranges::find(values, name) != values.end();
        }

        auto has_recovery_phase(GuardianMode mode) noexcept -> bool
        {
            return mode == GuardianMode::Recovery || mode == GuardianMode::Capturing;
        }

        auto recovery_remaining(const ContainmentState& state) noexcept -> float
        {
            return state.mode == GuardianMode::Recovery ? state.timer
                                                        : state.recovery_at_capture - 2 * state.capture_fraction;
        }

        auto visible(RelayCore::physics::WorldQuery world, glm::vec3 from, glm::vec3 to) -> bool
        {
            const auto delta = to - from;
            const auto distance = glm::length(delta);
            return distance < .01F || !world.raycast(from, delta / distance, distance - .01F);
        }
    } // namespace

    auto containment_pose(const ContainmentState& state) -> ContainmentPose
    {
        const auto ease = [](float t) {
            t = std::clamp(t, 0.F, 1.F);
            return t * t * (3 - 2 * t);
        };
        const float drive = state.grip_fraction;
        const float stroke = state.capture_fraction;
        // Fast approach, then a short loaded stroke against the shoulder restraint.
        const float press = ease((stroke - .48F) / .48F);
        const float travel = 1.4F * ease(drive) + 1.2F * ease(stroke / .52F) + 1.04F * press;
        const float load =
            drive < 1 ? ease(drive * 5) * ease((1 - drive) * 5) : ease(stroke * 6) * ease((1 - stroke) * 7);
        float lift = 0, impact = 0;
        if (state.mode == GuardianMode::Windup)
        {
            const float elapsed = .9F - state.timer;
            lift = ease(elapsed / .63F);
            impact = ease((elapsed - .66F) / .24F);
        } else if (has_recovery_phase(state.mode))
        {
            const float age = 4 - recovery_remaining(state);
            lift = 1 - ease((age - .18F) / 2.9F);
            impact = lift;
        }
        return {
            6.5F - travel,
            press,
            (-.14F * lift + .61F * impact) * (1 - press),
            (-2.03F * lift + .86F * impact) * (1 - press) - .32F * press,
            load
        };
    }

    auto containment_pressure_release_due(const ContainmentState& before, const ContainmentState& state)
        noexcept -> bool
    {
        constexpr float kReleaseRemaining = 3.75F;
        // Engaging the clamp clears the general timer, but the guardian's recovery phase continues.
        return has_recovery_phase(before.mode) && has_recovery_phase(state.mode)
               && recovery_remaining(before) > kReleaseRemaining && recovery_remaining(state) <= kReleaseRemaining;
    }

    auto ContainmentEncounter::head() const -> glm::vec3
    {
        auto center = (trap.mins + trap.maxs) * .5F;
        center.y = containment_pose(state).grip_y;
        return center;
    }

    void ContainmentEncounter::begin_capture()
    {
        state.recovery_at_capture = state.timer;
        state.mode = GuardianMode::Capturing;
        state.timer = 0;
    }

    auto ContainmentEncounter::bounds() const -> RelayCore::physics::Aabb
    {
        return {state.position + glm::vec3{-1.05F, 0, -1.05F}, state.position + glm::vec3{1.05F, 3.6F, 1.05F}};
    }

    auto ContainmentEncounter::collider() const -> RelayCore::physics::WorldCollider
    {
        return {
            bounds(),
            RelayCore::SurfaceMaterial::Rubber,
            {RelayCore::physics::WorldObjectKind::Enemy, 0, entity_index}
        };
    }

    auto ContainmentEncounter::capture_available(std::span<const std::string> activated) const -> bool
    {
        const auto& p = state.position;
        return state.mode == GuardianMode::Recovery && state.timer > 0 && state.grip_fraction == 1
               && has(activated, "limiter_ready") && p.x > trap.mins.x + 1.05F && p.x < trap.maxs.x - 1.05F
               && p.z > trap.mins.z + 1.05F && p.z < trap.maxs.z - 1.05F;
    }

    void ContainmentEncounter::sync_usables(
        std::span<RelayCore::gameplay::RuntimeUsable> usables,
        std::span<const std::string> activated,
        std::span<const std::string> inventory
    ) const
    {
        for (auto& usable : usables)
            if (usable.name == "containment_fire")
            {
                usable.locked = !capture_available(activated);
                usable.locked_message = status_text(activated, inventory);
            }
    }

    void ContainmentEncounter::update(
        RelayCore::physics::WorldQuery world,
        const RelayCore::physics::Aabb& player_bounds,
        const glm::vec3& eye,
        RelayCore::gameplay::PlayerCombatState& player,
        float dt,
        std::vector<RelayCore::gameplay::RuntimeDoor>& doors,
        std::vector<std::string>& activated,
        std::span<const RelayCore::physics::WorldCollider> actors
    )
    {
        if (!player.alive || dt <= 0)
            return;
        if (has(activated, "grip_ready"))
            state.grip_fraction = std::min(1.0F, state.grip_fraction + dt / 3);
        if (has(activated, "containment_engaged") && state.mode != GuardianMode::Contained
            && state.mode != GuardianMode::Capturing)
        {
            begin_capture();
        }
        if (state.mode == GuardianMode::Capturing)
        {
            state.capture_fraction = std::min(1.0F, state.capture_fraction + dt / 2);
            if (state.capture_fraction == 1)
            {
                state.mode = GuardianMode::Contained;
                static_cast<void>(RelayCore::gameplay::activate_target("containment_exit", doors));
                RelayCore::gameplay::detail::append_unique_string(activated, "guardian_contained");
            }
            return;
        }
        if (state.mode == GuardianMode::Contained)
            return;

        state.timer = std::max(0.0F, state.timer - dt);
        const auto chest = state.position + glm::vec3{0, 2, 0};
        const bool sees = visible(world, chest, eye);
        const auto target = (player_bounds.mins + player_bounds.maxs) * .5F;
        auto delta = target - state.position;
        delta.y = 0;
        const auto distance = glm::length(delta);
        if (state.mode == GuardianMode::Windup || (state.mode == GuardianMode::Pursuing && sees && distance > .01F))
        {
            const auto aim = state.mode == GuardianMode::Windup ? state.strike_target - state.position : delta;
            const float turn = std::remainder(std::atan2(aim.x, aim.z) - state.yaw, 6.2831853F);
            state.yaw = std::remainder(state.yaw + std::clamp(turn, -6.F * dt, 6.F * dt), 6.2831853F);
        }
        if (state.mode == GuardianMode::Windup)
        {
            if (state.timer == 0)
            {
                auto strike_delta = target - state.strike_target;
                strike_delta.y = 0;
                if (sees && distance < 3.6F && glm::length(strike_delta) < strike_radius
                    && player_bounds.mins.y < state.position.y + 2)
                    static_cast<void>(RelayCore::gameplay::apply_player_damage(player, 32, "Хранитель", state.position)
                    );
                state.mode = GuardianMode::Recovery;
                state.timer = 4;
            }
            return;
        }
        if (state.mode == GuardianMode::Recovery || state.mode == GuardianMode::Suppressed)
        {
            if (state.timer > 0)
                return;
            state.mode = GuardianMode::Watching;
        }
        const bool in_hall =
            target.x > -8 && target.x < 8 && target.z > 23 && target.z < 38 && player_bounds.mins.y < 2;
        if (!sees || !in_hall)
        {
            state.mode = GuardianMode::Watching;
            return;
        }
        if (distance < 2.7F)
        {
            state.mode = GuardianMode::Windup;
            state.strike_target = target;
            state.timer = .9F;
            return;
        }
        state.mode = GuardianMode::Pursuing;
        const auto velocity = delta / distance * std::min(2.1F, (distance - 2.4F) / dt);
        const auto blocker = RelayCore::physics::WorldCollider{player_bounds};
        const RelayCore::physics::CollisionConfig collision{.radius = 1.05F, .height = 3.6F, .step_height = .3F};
        const auto moved = RelayCore::physics::move_and_collide(
            world.with_actors(
                actors.empty() ? std::span<const RelayCore::physics::WorldCollider>{&blocker, 1} : actors
            ),
            state.position,
            velocity + glm::vec3{0, -3, 0},
            dt,
            collision,
            true
        );
        state.position = moved.position;
    }

    void ContainmentEncounter::suppress()
    {
        if (state.mode == GuardianMode::Watching || state.mode == GuardianMode::Pursuing)
        {
            state.mode = GuardianMode::Suppressed;
            state.timer = .65F;
        }
    }

    void ContainmentEncounter::reset_threat_after_death()
    {
        if (state.mode == GuardianMode::Capturing || state.mode == GuardianMode::Contained)
            return;
        state.position = home;
        state.yaw = 3.14159265F;
        state.strike_target = {};
        state.timer = 0;
        state.mode = GuardianMode::Watching;
    }

    auto
    ContainmentEncounter::validate_state(const ContainmentState& saved, std::span<const std::string> activated) const
        -> bool
    {
        const auto finite = [](glm::vec3 v) {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        };
        const bool timed = saved.mode == GuardianMode::Windup || saved.mode == GuardianMode::Recovery
                           || saved.mode == GuardianMode::Suppressed;
        const bool engaged = saved.mode == GuardianMode::Capturing || saved.mode == GuardianMode::Contained;
        const bool in_trap = saved.position.x > trap.mins.x + 1.05F && saved.position.x < trap.maxs.x - 1.05F
                             && saved.position.z > trap.mins.z + 1.05F && saved.position.z < trap.maxs.z - 1.05F;
        return std::isfinite(saved.yaw) && std::abs(saved.yaw) <= 3.142F && saved.recovery_at_capture >= 0
               && saved.recovery_at_capture <= 4 && finite(saved.position) && finite(saved.strike_target)
               && saved.position.x >= -9 && saved.position.x <= 9 && saved.position.z >= 16 && saved.position.z <= 39
               && saved.position.y >= -.01F && saved.position.y <= .31F
               && static_cast<unsigned>(saved.mode) <= static_cast<unsigned>(GuardianMode::Contained)
               && std::isfinite(saved.timer) && saved.timer >= 0 && saved.timer <= 4 && (timed || saved.timer == 0)
               && (saved.mode != GuardianMode::Windup || saved.timer <= .9F)
               && (saved.mode != GuardianMode::Suppressed || saved.timer <= .65F) && std::isfinite(saved.grip_fraction)
               && saved.grip_fraction >= 0 && saved.grip_fraction <= 1
               && (has(activated, "grip_ready") || saved.grip_fraction == 0) && std::isfinite(saved.capture_fraction)
               && saved.capture_fraction >= 0 && saved.capture_fraction <= 1 && (engaged || saved.capture_fraction == 0)
               && (saved.mode != GuardianMode::Capturing || saved.capture_fraction < 1)
               && (saved.mode != GuardianMode::Contained || saved.capture_fraction == 1)
               && engaged == has(activated, "containment_engaged")
               && (saved.mode == GuardianMode::Contained) == has(activated, "guardian_contained")
               && (!engaged || (in_trap && saved.grip_fraction == 1 && has(activated, "limiter_ready")));
    }

    auto ContainmentEncounter::status_text(
        std::span<const std::string> activated,
        std::span<const std::string> inventory
    ) const -> std::string
    {
        if (state.mode == GuardianMode::Windup)
            return "Хранитель готовит удар! Выйдите из круга.";
        if (state.mode == GuardianMode::Contained)
            return "Хранитель сдержан. Главный выход открыт.";
        if (state.mode == GuardianMode::Capturing)
            return "Захват опускается. Дождитесь открытия выхода.";
        if (capture_available(activated))
            return "ОКНО СДЕРЖИВАНИЯ! Нажмите пуск у рамы.";
        const bool repaired = has(activated, "grip_ready");
        if (!has(activated, "limiter_ready"))
        {
            if (!has(inventory, "limiter_cassette"))
                return repaired ? "Привод исправен. Найдите кассету в архиве." : "Кассета ограничителя лежит в архиве.";
            return repaired ? "Установите кассету у основания рамы."
                            : "Кассету можно установить у рамы до ремонта привода.";
        }
        if (!repaired)
            return "Кассета установлена. Восстановите привод на верхнем посту.";
        if (state.grip_fraction < 1)
            return "Захват выходит в рабочее положение.";
        if (state.mode == GuardianMode::Suppressed)
            return "Выстрел задержал Хранителя. Оружие не заменяет сдерживание.";
        if (state.mode == GuardianMode::Recovery)
            return "Хранитель вне зоны захвата. Подведите его ближе к центру платформы.";
        return "Пуск доступен, пока Хранитель восстанавливается в центре платформы.";
    }

    auto build_containment_encounter(
        const RelayCore::BlockoutLevel& level,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors
    ) -> std::optional<ContainmentEncounter>
    {
        std::optional<ContainmentEncounter> result;
        for (std::size_t i = 0; i < level.entities.size(); ++i)
        {
            const auto& entity = level.entities[i];
            if (entity.classname != "containment_apparatus")
                continue;
            const auto trap_origin = RelayCore::gameplay::detail::parse_vec3_property(entity, "trap_origin");
            const auto trap_size = RelayCore::gameplay::detail::parse_vec3_property(entity, "trap_size");
            if (result || !trap_origin || !trap_size || !std::isfinite(trap_size->x) || !std::isfinite(trap_size->y)
                || !std::isfinite(trap_size->z) || trap_size->x <= 2.1F || trap_size->y <= 0 || trap_size->z <= 2.1F
                || !std::isfinite(trap_origin->x) || !std::isfinite(trap_origin->y) || !std::isfinite(trap_origin->z))
                throw std::runtime_error("containment_apparatus requires one marker, finite trap_origin and positive "
                                         "trap_size wider than the Guardian");
            result = ContainmentEncounter{
                static_cast<int>(i),
                entity.origin,
                {*trap_origin - *trap_size * .5F, *trap_origin + *trap_size * .5F},
                {.position = entity.origin}
            };
            if (result->trap.mins.x < -8 || result->trap.maxs.x > 8 || result->trap.mins.z < 23
                || result->trap.maxs.z > 38 || result->trap.mins.y < 0 || trap_size->y < 3.6F)
                throw std::runtime_error("containment_apparatus trap must fit the central hall and the Guardian height"
                );
            for (const auto& [name, target] :
                 {std::pair{"grip_service", "grip_ready"},
                  {"limiter_socket", "limiter_ready"},
                  {"containment_fire", "containment_engaged"}})
            {
                const auto found = std::ranges::find(usables, name, &RelayCore::gameplay::RuntimeUsable::name);
                if (found == usables.end() || found->target != target
                    || found->action_kind != RelayCore::gameplay::UsableActionKind::ActivateTarget || !found->single_use
                    || (std::string_view{name} == "limiter_socket" && found->required_item != "limiter_cassette"))
                    throw std::runtime_error(
                        "containment_apparatus requires single-use activate_target binding: " + std::string{name}
                    );
            }
            const auto exit = std::ranges::find(doors, "containment_exit", &RelayCore::gameplay::RuntimeDoor::name);
            if (exit == doors.end() || !result->validate_state(result->state, {}))
                throw std::runtime_error("containment_apparatus has an invalid home or missing containment_exit");
        }
        return result;
    }
} // namespace RelayGame
