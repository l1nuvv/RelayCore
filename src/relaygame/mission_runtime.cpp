#include "relaygame/mission_runtime.h"

#include "relaycore/core/profiling.h"
#include "relaycore/world/blockout_level.h"
#include "relaygame/usable_interaction.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace RelayGame
{
    using namespace RelayCore::gameplay;
    using RelayCore::BlockoutLevel;
    using RelayCore::EntitySpawnData;
    namespace physics = RelayCore::physics;

    namespace
    {
        [[nodiscard]] auto find_mission_property(const EntitySpawnData& entity, std::string_view key)
            -> const std::string*
        {
            RELAYCORE_PROFILE_FUNCTION();
            const auto it = entity.properties.find(std::string{key});
            if (it == entity.properties.end())
            {
                return nullptr;
            }
            return &it->second;
        }

        [[nodiscard]] auto
        mission_property_or(const EntitySpawnData& entity, std::string_view key, std::string fallback) -> std::string
        {
            RELAYCORE_PROFILE_FUNCTION();
            if (const std::string* value = find_mission_property(entity, key); value != nullptr && !value->empty())
            {
                return *value;
            }

            return fallback;
        }

        [[nodiscard]] auto parse_mission_float_property(const EntitySpawnData& entity, std::string_view key)
            -> std::optional<float>
        {
            RELAYCORE_PROFILE_FUNCTION();
            const std::string* value = find_mission_property(entity, key);
            if (value == nullptr || value->empty())
            {
                return std::nullopt;
            }

            float result = 0.0F;
            const auto [ptr, ec] = std::from_chars(value->data(), value->data() + value->size(), result);
            if (ec != std::errc{} || ptr != value->data() + value->size())
            {
                return std::nullopt;
            }
            return result;
        }

        [[nodiscard]] auto parse_mission_vec3_property(const EntitySpawnData& entity, std::string_view key)
            -> std::optional<glm::vec3>
        {
            RELAYCORE_PROFILE_FUNCTION();
            const std::string* value = find_mission_property(entity, key);
            if (value == nullptr || value->empty())
            {
                return std::nullopt;
            }

            std::string normalized = *value;
            std::replace(normalized.begin(), normalized.end(), ',', ' ');

            std::istringstream stream(normalized);
            glm::vec3 result{};
            if (!(stream >> result.x >> result.y >> result.z))
            {
                return std::nullopt;
            }

            stream >> std::ws;
            if (!stream.eof())
            {
                return std::nullopt;
            }

            return result;
        }

        [[nodiscard]] auto parse_step_kind(const EntitySpawnData& entity) -> MissionStepKind
        {
            RELAYCORE_PROFILE_FUNCTION();
            const std::string* kind = find_mission_property(entity, "kind");
            if (kind == nullptr || kind->empty())
            {
                throw std::runtime_error("mission_step.kind is required");
            }

            std::string normalized = *kind;
            std::ranges::transform(normalized, normalized.begin(), [](const unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });

            if (normalized == "door_open" || normalized == "door-open" || normalized == "door")
            {
                return MissionStepKind::DoorOpened;
            }
            if (normalized == "zone" || normalized == "enter_zone" || normalized == "enter-zone")
            {
                return MissionStepKind::EnterZone;
            }
            if (normalized == "pickup" || normalized == "pickup_item" || normalized == "pickup-item"
                || normalized == "collect_item" || normalized == "collect-item" || normalized == "item")
            {
                return MissionStepKind::AcquireItem;
            }
            if (normalized == "activate_target" || normalized == "activate-target" || normalized == "activate")
            {
                return MissionStepKind::ActivateTarget;
            }
            if (normalized == "signal" || normalized == "signal_target" || normalized == "signal-target")
            {
                return MissionStepKind::SignalTarget;
            }

            throw std::runtime_error("Unsupported mission_step.kind value: " + *kind);
        }

        [[nodiscard]] auto parse_zone_bounds(const EntitySpawnData& entity) -> physics::Aabb
        {
            RELAYCORE_PROFILE_FUNCTION();
            glm::vec3 size{
                parse_mission_float_property(entity, "width").value_or(2.4F),
                parse_mission_float_property(entity, "height").value_or(2.2F),
                parse_mission_float_property(entity, "depth").value_or(2.4F),
            };
            if (const auto compact_size = parse_mission_vec3_property(entity, "size"); compact_size.has_value())
            {
                size = *compact_size;
            }

            if (size.x <= 0.0F || size.y <= 0.0F || size.z <= 0.0F)
            {
                throw std::runtime_error("mission_step.size values must be positive");
            }

            const glm::vec3 half_extents = size * 0.5F;
            const glm::vec3 center = entity.origin + glm::vec3{0.0F, half_extents.y, 0.0F};
            return {center - half_extents, center + half_extents};
        }

        [[nodiscard]] auto aabb_overlaps(const physics::Aabb& a, const physics::Aabb& b) -> bool
        {
            RELAYCORE_PROFILE_FUNCTION();
            return a.mins.x < b.maxs.x && a.maxs.x > b.mins.x && a.mins.y < b.maxs.y && a.maxs.y > b.mins.y
                   && a.mins.z < b.maxs.z && a.maxs.z > b.mins.z;
        }
    } // namespace

    MissionBuilder::MissionBuilder(const BlockoutLevel& level) noexcept : level_(level) {}

    auto MissionBuilder::build() const -> MissionDefinition
    {
        RELAYCORE_PROFILE_FUNCTION();
        MissionDefinition definition{};

        for (const EntitySpawnData& entity : level_.entities)
        {
            if (entity.classname == "mission_settings")
            {
                definition.completion_title =
                    mission_property_or(entity, "completion_title", definition.completion_title);
                definition.completion_detail =
                    mission_property_or(entity, "completion_detail", definition.completion_detail);
                continue;
            }

            if (entity.classname != "mission_step")
            {
                continue;
            }

            MissionStep step{};
            step.kind = parse_step_kind(entity);
            step.title = mission_property_or(entity, "title", "Задача");
            step.detail = mission_property_or(entity, "detail", std::string{});
            if (const auto* entry = find_mission_property(entity, "retry_entry"))
            {
                if (entry->empty())
                    throw std::runtime_error("mission_step.retry_entry must name a level_entry");
                step.retry_entry = *entry;
            }

            if (step.kind == MissionStepKind::DoorOpened || step.kind == MissionStepKind::AcquireItem
                || step.kind == MissionStepKind::ActivateTarget || step.kind == MissionStepKind::SignalTarget)
            {
                step.target = mission_property_or(entity, "target", mission_property_or(entity, "item", std::string{}));
                if (step.target.empty())
                {
                    throw std::runtime_error(
                        "mission_step target is required for door_open, pickup, activate_target and signal steps"
                    );
                }
            } else
            {
                step.bounds = parse_zone_bounds(entity);
            }

            if (find_mission_property(entity, "pipe_knock_origin"))
            {
                const auto origin = parse_mission_vec3_property(entity, "pipe_knock_origin");
                if (step.kind != MissionStepKind::EnterZone || !origin || !std::isfinite(origin->x)
                    || !std::isfinite(origin->y) || !std::isfinite(origin->z))
                    throw std::runtime_error(
                        "mission_step.pipe_knock_origin requires a zone and three finite coordinates"
                    );
                step.pipe_knock_origin = origin;
            }

            definition.steps.push_back(std::move(step));
        }

        return definition;
    }

    void MissionRuntime::reset(MissionDefinition definition)
    {
        RELAYCORE_PROFILE_FUNCTION();
        definition_ = std::move(definition);
        current_step_index_ = 0;
        completed_ = false;
    }

    auto MissionRuntime::update(
        const physics::Aabb& player_bounds,
        const std::span<const RuntimeDoor> doors,
        const std::span<const std::string> inventory_items,
        const std::span<const std::string> activated_targets,
        const std::span<const std::string> signaled_targets
    ) -> MissionMilestone
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (definition_.steps.empty() || completed_)
        {
            return MissionMilestone::None;
        }

        bool earned_retry = false;
        while (current_step_index_ < definition_.steps.size()
               && step_complete(
                   definition_.steps[current_step_index_],
                   &player_bounds,
                   doors,
                   inventory_items,
                   activated_targets,
                   signaled_targets
               ))
        {
            RELAYCORE_PROFILE_FUNCTION();
            earned_retry = earned_retry || !definition_.steps[current_step_index_].retry_entry.empty();
            ++current_step_index_;
        }

        completed_ = current_step_index_ >= definition_.steps.size();
        if (completed_)
            return MissionMilestone::Completed;
        return earned_retry ? MissionMilestone::RetryPoint : MissionMilestone::None;
    }

    auto MissionRuntime::retry_progress(
        const std::span<const RuntimeDoor> doors,
        const std::span<const std::string> inventory_items,
        const std::span<const std::string> activated_targets,
        const std::span<const std::string> signaled_targets
    ) const -> std::size_t
    {
        // Select the retry pose from durable actions only; never credit the dead player's zone overlap.
        auto step = current_step_index_;
        while (step < definition_.steps.size()
               && step_complete(
                   definition_.steps[step],
                   nullptr,
                   doors,
                   inventory_items,
                   activated_targets,
                   signaled_targets
               ))
            ++step;
        return step;
    }

    auto MissionRuntime::status() const -> MissionStatus
    {
        RELAYCORE_PROFILE_FUNCTION();
        MissionStatus result{};
        result.active = !definition_.steps.empty();
        result.completed = completed_;
        result.total_steps = static_cast<std::uint32_t>(definition_.steps.size());

        if (!result.active)
        {
            return result;
        }

        if (completed_)
        {
            result.current_step = result.total_steps;
            result.title = definition_.completion_title;
            result.detail = definition_.completion_detail;
            return result;
        }

        result.current_step = static_cast<std::uint32_t>(current_step_index_ + 1);
        const MissionStep& step = definition_.steps[current_step_index_];
        result.title = step.title;
        result.detail = step.detail;
        return result;
    }

    auto guide_campaign_objective(
        MissionStatus status,
        const MissionStep& step,
        const std::string_view level_path,
        const std::span<const RuntimeDoor> doors,
        const std::span<const std::string> inventory,
        const std::span<const std::string> activated
    ) -> MissionStatus
    {
        if (!status.active || status.completed)
            return status;
        const auto active = [&](std::string_view target) {
            return std::ranges::find(activated, target) != activated.end();
        };
        const auto have = [&](std::string_view item) {
            return std::ranges::find(inventory, item) != inventory.end();
        };
        const auto state = [&](std::string_view name) {
            const auto found = std::ranges::find(doors, name, &RuntimeDoor::name);
            return found == doors.end() ? DoorState::Closed : found->state;
        };
        const auto show = [&](std::string title, std::string detail) {
            status.title = std::move(title);
            status.detail = std::move(detail);
        };

        if (level_path.ends_with("power_restoration.toml"))
        {
            if (step.target == "damper_open")
            {
                if (!active("power_load_exhaust"))
                    show(
                        "Включите вытяжку 01",
                        "В щитовой подайте питание на вытяжку. Для неё нужна одна из двух ячеек."
                    );
                else
                    show(
                        "Поверните заслонку вытяжки",
                        "В машинном зале найдите её над фильтром. Можно пройти через мост или дальнюю галерею."
                    );
            } else if (step.target == "filter_flushed")
            {
                if (!active("power_load_exhaust"))
                    show("Верните питание вытяжке 01", "Без вытяжки промывка не запустится.");
                else if (!active("power_load_pump"))
                {
                    const bool bridge = active("power_load_bridge") || state("power_load_bridge") == DoorState::Closing;
                    show(
                        "Подайте ток на насос 03",
                        bridge ? "У фильтра освободите ячейку моста. Дождитесь его подъёма; затем включите насос."
                               : "Спуститесь к фильтру и включите промывочный насос на местном посту."
                    );
                } else
                    show(
                        "Нажмите «Промыть фильтр»",
                        "Вытяжка и насос включены. Используйте пускатель рядом с местным постом."
                    );
            } else if (step.target == "bypass_open")
                show(
                    "Откройте вентиль потока",
                    "Пройдите через открытый затвор. Вентиль на правой стене рядом с решёткой."
                );
            else if (step.target == "cooling_running")
                show("Запустите охлаждение", "Поднимитесь по лестнице под окном; пускатель находится в насосной.");
        } else if (level_path.ends_with("foundation_intake.toml"))
        {
            if (step.target == "service_key")
            {
                if (state("intake_carriage") == DoorState::Opening)
                    show("Дождитесь движения каретки", "Получен оптический допуск. Дождитесь, пока откроется проход.");
                else if (state("intake_carriage") == DoorState::Open)
                    show("Заберите ключ у табеля", "Каретка освободила проход в контору за сеткой.");
                else if (state("intake_front_holder") != DoorState::Open)
                    show(
                        "Сверьте тень калибра",
                        "Возьмите деталь на рабочем стенде. Вращайте мышью, совмещая реальную тень с контуром; ЛКМ — "
                        "сверить."
                    );
                else if (state("intake_hoist_blank") != DoorState::Open)
                    show(
                        "Припаркуйте груз талью",
                        "Переместите подвешенную заготовку влево к упору на балке. Доступен нижний обход через "
                        "ремонтную яму."
                    );
                else
                    show(
                        "Отведите каретку",
                        "Оптический допуск получен, груз припаркован. Используйте пускатель на приёмном пути."
                    );
            } else if (step.target == "intake_door")
                show(
                    "Откройте дверь в насосную",
                    "Возьмите ключ с собой и используйте пульт рядом с дверью сектора 02."
                );
        } else if (level_path.ends_with("foundation_pump.toml"))
        {
            if (step.target == "pump_running")
                if (const auto hint = pump_instruction("pump_running", activated))
                {
                    const bool first = hint->next_target.starts_with("pump_i_");
                    const std::string number = first ? " I" : " II";
                    if (hint->next_target == "pump_running")
                    {
                        if (!have("service_key"))
                            show("Возьмите сервисный ключ", "Вернитесь в мастерскую за ключом для общего пульта P-02.");
                        else
                            show(
                                "Вставьте ключ в пульт P-02",
                                "Оба насоса готовы. Общий пуск находится у западной стены напротив привода."
                            );
                    } else if (hint->next_target.ends_with("_inlet") || hint->next_target.ends_with("_inlet_closed"))
                        show(
                            "Откройте подачу воды насоса" + number,
                            first && !active("pump_train_filled")
                                ? "На балконе есть учебный стенд. Спуститесь к стояку I с зелёной маркировкой у лестницы на мост."
                                : hint->detail
                        );
                    else if (hint->next_target.ends_with("_vent"))
                    {
                        if (hint->state_id.ends_with("/vent-open"))
                            show(
                                "Закройте воздушник насоса" + number,
                                "Из клапана идёт вода: воздух вышел из корпуса. Закройте клапан."
                            );
                        else
                            show(
                                "Выпустите воздух из насоса" + number,
                                "Откройте верхний воздушник и дождитесь воды и подъёма поплавка."
                            );
                    } else
                        show(
                            "Нажмите пуск насоса" + number,
                            first ? "Пуск I на настиле у перил. Он откроет затвор в нижней галерее."
                                  : "За пуском I поверните на поперечную лестницу. Пуск II под мостом на опоре у стены."
                        );
                }
        } else if (level_path.ends_with("foundation_settling.toml"))
        {
            const bool west = active("settling_fill_west") || state("settling_fill_west") != DoorState::Closed;
            const bool east = active("settling_fill_east") || state("settling_fill_east") != DoorState::Closed;
            if (step.target == "settling_drain")
            {
                if (!west && !east)
                    show(
                        "Выберите чашу для перелива",
                        "Малый карман показывает подъём настила. На верхнем проходе выберите один бассейн: другой "
                        "останется сухим."
                    );
                else
                    show(
                        "Дождитесь осушения лестницы",
                        west ? "Вода поступает в чашу I. Обратный путь через чашу II останется сухим."
                             : "Вода поступает в чашу II. Обратный путь через чашу I останется сухим."
                    );
            } else if (step.target == "settling_grille")
                show(
                    "Поднимите решётку лебёдкой",
                    "Спуститесь по открытой лестнице. Лебёдка на островке перед решёткой."
                );
            else if (step.kind == MissionStepKind::EnterZone && status.current_step == 4)
                show(
                    "Вернитесь на верхнюю галерею",
                    west ? "Идите через сухую чашу II и поднимитесь по лестнице."
                         : "Идите через сухую чашу I и поднимитесь по лестнице."
                );
        }
        return status;
    }

    auto MissionRuntime::completed() const noexcept -> bool
    {
        RELAYCORE_PROFILE_FUNCTION();
        return completed_;
    }

    auto MissionRuntime::snapshot() const -> MissionRuntimeSnapshot
    {
        RELAYCORE_PROFILE_FUNCTION();
        MissionRuntimeSnapshot snapshot{};
        snapshot.active = !definition_.steps.empty();
        snapshot.completed = completed_;
        snapshot.current_step = completed_ ? static_cast<std::uint32_t>(definition_.steps.size())
                                           : static_cast<std::uint32_t>(current_step_index_);
        return snapshot;
    }

    auto MissionRuntime::restore(const MissionRuntimeSnapshot& snapshot, std::string& out_error) -> bool
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (snapshot.active != !definition_.steps.empty())
        {
            out_error = "Snapshot mission activity does not match the current level mission";
            return false;
        }

        if (!snapshot.active)
        {
            current_step_index_ = 0;
            completed_ = false;
            return true;
        }

        const std::size_t total_steps = definition_.steps.size();
        if (snapshot.completed)
        {
            if (snapshot.current_step != total_steps)
            {
                out_error = "Completed mission snapshot has an invalid current step";
                return false;
            }
            current_step_index_ = total_steps;
            completed_ = true;
            return true;
        }

        if (snapshot.current_step >= total_steps)
        {
            out_error = "Mission snapshot current step is out of range";
            return false;
        }

        current_step_index_ = snapshot.current_step;
        completed_ = false;
        return true;
    }

    auto MissionRuntime::step_complete(
        const MissionStep& step,
        const physics::Aabb* player_bounds,
        const std::span<const RuntimeDoor> doors,
        const std::span<const std::string> inventory_items,
        const std::span<const std::string> activated_targets,
        const std::span<const std::string> signaled_targets
    ) -> bool
    {
        RELAYCORE_PROFILE_FUNCTION();
        if (step.kind == MissionStepKind::DoorOpened)
        {
            const auto it = std::ranges::find_if(doors, [&step](const RuntimeDoor& door) {
                return door.name == step.target;
            });
            return it != doors.end()
                   && (it->state == DoorState::Opening || it->state == DoorState::Open || it->open_fraction > 0.001F);
        }
        if (step.kind == MissionStepKind::AcquireItem)
        {
            return std::ranges::find(inventory_items, step.target) != inventory_items.end();
        }
        if (step.kind == MissionStepKind::ActivateTarget)
        {
            return std::ranges::find(activated_targets, step.target) != activated_targets.end();
        }
        if (step.kind == MissionStepKind::SignalTarget)
        {
            return std::ranges::find(signaled_targets, step.target) != signaled_targets.end();
        }

        return player_bounds != nullptr && aabb_overlaps(*player_bounds, step.bounds);
    }
} // namespace RelayGame
