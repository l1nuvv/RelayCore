# Документация RelayCore

Игрок исследует научно-промышленный комплекс, переживает бой и решает задачу оборудованием. В «Контуре сдерживания» понять устройство зала не менее важно, чем попасть в цель. Чтобы понять игру, начните с [игрового цикла](GAMEPLAY_PLAN.md#игровой-цикл-и-прогрессия) и [кадров](ART_DIRECTION.md#игровые-визуальные-ориентиры). Для конкретного изменения выберите одну строку ниже.

[План кампании](PLAYABLE_SLICE_ROADMAP.md)

## Выбор документа по задаче

| Задача | Где принимается решение | Как выполнить или проверить |
| --- | --- | --- |
| Запуск, ввод и маршруты | [Быстрый старт и управление](../README.md) | [Инструкция игроку без решения](PLAYTEST_GUIDE.txt) |
| Сюжет и устройство мира | [Замысел и границы канона](GAMEPLAY_PLAN.md#границы-лора-и-решения-автора) | [Утверждённая идентичность и глоссарий](WORLD_LORE.md), [Lore-first](GAMEPLAY_PLAN.md#lore-first), [сценарий 15 миссий](CAMPAIGN_NARRATIVE.md) |
| Миссия кампании, масштаб карты, длительность | [Механика каждой миссии](CAMPAIGN_NARRATIVE.md#ритм-кампании), [масштаб](CAMPAIGN_NARRATIVE.md#масштаб-одной-миссии), [приёмка](PLAYABLE_SLICE_ROADMAP.md#приёмка-кампании) | [Проектирование уровня](../.agents/skills/relaycore-level-design/SKILL.md), [проверка прохождения](../.agents/skills/relaycore-playtest/SKILL.md) |
| Бой, исследование, новая встреча | [Игра и мир](GAMEPLAY_PLAN.md), [граница канона](GAMEPLAY_PLAN.md#границы-лора-и-решения-автора) | [Оружие и попадания](../.agents/skills/relaycore-combat/SKILL.md), [поведение противников](../.agents/skills/relaycore-enemy-ai/SKILL.md), [плейтест](../.agents/skills/relaycore-playtest/SKILL.md), [дизайнерские источники](DESIGN_REFERENCES.md) |
| Помещение, противник, предмет, звук | [Назначение в мире](GAMEPLAY_PLAN.md#логика-помещений-и-предметов), [семейство модели](ART_DIRECTION.md#семейства-моделей) | [Art direction](../.agents/skills/relaycore-art-direction/SKILL.md), [приёмка в игре](ART_DIRECTION.md#художественная-приёмка) |
| Создать и поставить модель | [Модели и импорт](MODEL_ASSETS.md), [коллизия](COLLISION_ASSETS.md) | [Правила авторинга](AGENT_TASK_GUIDE.md#authored-content-and-assets), [Blender](../.agents/skills/relaycore-blender/SKILL.md) для формы, [Assets](../.agents/skills/relaycore-assets/SKILL.md) для поставки, [источники](ASSET_SOURCES.md) для внешних ресурсов |
| Карта, редактор, переход, Continue | [Кампания и сохранения](EDITOR_AND_CAMPAIGN.md) | [Планировка и проходимость](../.agents/skills/relaycore-level-design/SKILL.md), [сохранения и повтор](../.agents/skills/relaycore-saves/SKILL.md), [технический полигон](DEVELOPMENT.md#испытательный-полигон) |
| Игровой ввод, движение, камера, звук | [Симуляция и звук](ARCHITECTURE.md#gameplay-runtime-ai-и-audio) | [Управление и коллизии игрока](../.agents/skills/relaycore-controls/SKILL.md), [звуковые события и окружение](../.agents/skills/relaycore-audio/SKILL.md) |
| Gameplay runtime, AI, физика, границы кадра | [Владельцы кода](ARCHITECTURE.md#где-реализовать-изменение) | [Ограничения расширений](ENGINE_ARCHITECTURE_REFERENCE.md), [зависимости](DEPENDENCY_STACK.md) при смене стека |
| HUD, меню и ввод в интерфейсе | [Авторинг RmlUi](DEVELOPMENT.md#игровой-ui-rmlui-63) | [RmlUi](../.agents/skills/relaycore-rmlui/SKILL.md) |
| Материал, свет, тени, отражения и HDR | [Рендеринг](RENDERING.md) | [Шейдеры Slang](../.agents/skills/relaycore-shaders/SKILL.md), [эталоны](../tests/graphics-baselines/README.md), [цветовые замеры](color_pipeline_baseline.md) |
| Ошибка GPU или вывода кадра | [Владение Vulkan](ARCHITECTURE.md#graphics-backend-direction) | [Vulkan investigation](../.agents/skills/relaycore-vulkan-investigate/SKILL.md), [проверки Vulkan](renderer/) |
| Производительность | [Метод измерения](AGENT_TASK_GUIDE.md#performance), [профилирование](DEVELOPMENT.md#профилирование) | [Tracy](../.agents/skills/relaycore-profile/SKILL.md), [опыт с SSR](tickets/H-008.md#dec17) |
| Сборка, диагностика, тесты | [Разработка](DEVELOPMENT.md) | [Выбор проверок](../.agents/skills/relaycore-verify/SKILL.md) |
| Кандидат, выпуск, updater | [Процедура выпуска](UPDATES.md) | [протоколы](playtests/) |

## Где искать доказательства

- [Карточки](tickets/) содержат специальные сценарии, матрицы и результаты. [Плейтесты](playtests/), [профили](profiling/), [проверки Vulkan](renderer/) и [аудиты](audits/) относятся к указанным версиям. Не переносите на новую сборку ни успех, ни диагноз без проверки. Архивные «следующие шаги» действовали на дату записи.
- [История](history/) хранит [D/N/M и исходный замысел главы](history/project-planning-2026-09-29--10-10.md), [переход с GL](history/vulkan-migration.md), отчёты по [игре](history/gameplay-evidence.md), [движку](history/engine-evidence.md), [доставке](history/delivery-evidence.md) и [доводке зала](history/containment-2026-12.md). Для конкретной проверки открывайте ссылку из реестра.
- [Рабочие кадры](art/) и [авторские ориентиры](art-references/) выполняют разные роли. Происхождение и экспорт записываются рядом с [моделями](../assets/models/README.md), [текстурами](../assets/textures/README.md), [графикой](../content/graphics/README.md), [звуком](../assets/audio/player/README.md) и [внешними источниками](../content/third_party/).
- [AGENTS](../AGENTS.md) задаёт порядок работы. [Руководство](AGENT_TASK_GUIDE.md) уточняет отдельные ограничения. [Версии Blender Skills](../.agents/skills/BLENDER_SOURCES.md) относятся к инструментам. Doxygen генерирует справочник API. Команды выполняются от корня проекта, если не указан другой каталог.
