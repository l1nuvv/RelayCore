# Архитектура RelayCore

Текущие runtime owners, update/frame flow, paths и failure policies. Очередь и приёмка находятся в [roadmap](PLAYABLE_SLICE_ROADMAP.md), запуск и диагностика — в [DEVELOPMENT](DEVELOPMENT.md).

## Где реализовать изменение

| Задача | Владелец и граница | Ближайшая проверка |
| --- | --- | --- |
| Жизненный цикл приложения, настройки, события | `src/relaycore/app`, `src/relaycore/platform`, `EngineServices`; игровые переходы через `src/relaygame/demo_game*.cpp` | window/audio lifetime, graphics.game_lifecycle |
| Авторинг карты, связи сущностей | `src/relaycore/world/blockout_loader*` выдаёт `BlockoutLevel`; `src/relaygame/level_session_builder.cpp` строит типизированный runtime и валидирует игровые связи | level_check, content и game runtime tests |
| Игровой цикл, управление, интеракции, боевые правила | `src/relaygame/game_world_runtime*`, `player_controller*`, `mission_runtime`, `usable_interaction`, `src/relaycore/gameplay` для переиспользуемых door/trigger/combat primitives | game/physics tests и через настоящее окружение |
| AI, navigation, guardian, swap | `src/relaygame/enemy_runtime.cpp`, `enemy_navigation.cpp`, `containment_encounter.cpp`, `game_world_runtime_swap.cpp`, `discharge.h`; запросы через `physics::WorldQuery` | игровое состояние, траектория/LOS и combat invariants |
| Представление уровня и ресурсов | `world_scene_renderer*` и `world_environment` в игре; `src/relaycore/render` владеет GPU и нативными CPU model/texture data | graphics, модели, bake products и фактическая сцена |
| Collision | `src/relaycore/physics`, `world_collision`, `LevelSessionBuilder`; [контракт](COLLISION_ASSETS.md) | unit physics, lifecycle, collision products |
| Audio | `src/relaycore/audio/audio_system*` — playback; `world_audio_zones`, `game_world_runtime_feedback` — authored zones и gameplay cues | audio lifetime/gameplay tests и в сцене с наушниками |
| Player UI | `src/relaycore/render/player_ui*` и `vulkan_rml_renderer`; `demo_game_menu` и `game_world_runtime_hud` поставляют presentation/actions | graphics.player_ui, game lifecycle |
| Кампания/прогресс/редактор | `demo_game_progress`, `demo_game_transition`, `save_game`, `runtime_model`, `level_editor*`; [authoring](EDITOR_AND_CAMPAIGN.md) | level transition, content/editor round trip, save/game lifecycle |
| Asset build/install | `tools/model_import*`, `tools/collision_compile.cpp`, `tools/*_bake_main.cpp`, CMake staging; [модели](MODEL_ASSETS.md), [ошибки и пути](#runtime-paths) | tooling asset, shader, fixture tests |
| Выпуск и обновления | `scripts/release*.ps1`, `publish-release.ps1`, `package-playtest.ps1`, `game_updates`, `tools/updater` | [release contract](UPDATES.md) |

## Player UI ownership (RmlUi 6.3)

`Renderer` owns the RmlUi context, SDL platform/IME interface and
`VulkanRmlRenderer`. Game state supplies plain `HudPresentation` and queued menu
actions. `DemoGame::change_screen` derives document visibility from the existing
game screen; UI documents do not own a second game state machine. Actions execute
at the next game update, before session changes. The single SDL loop routes menus
to RmlUi, gameplay to the controller, and developer tools to ImGui. Passive HUD
does not capture input. Renderer appends UI after scene display conversion and
before the optional developer overlay, on its existing Vulkan device and VMA.
PlayerUi owns health fill/ghost/flash presentation state. Renderer passes frame wall
elapsed time at begin_ui and advances it once at end_ui, after the game supplies its
HUD snapshot and before RmlUi Update/Render. Screen changes and installed level
sessions reset feedback; HP text remains authoritative and immediate. Healing,
maximum changes, death and respawn snap both fills. Visual timers never enter saves.
Two scene slots retain RmlUi draw snapshots, geometry, atlases, descriptors and
pipelines through their final GPU use. Presentation drains before device/allocator
destruction; ImGui and readback remain synchronous.
Authored BMP images are decoded through SDL within `VulkanRmlRenderer`, converted
from straight to premultiplied RGBA and uploaded through the existing UI texture
path. They share the same descriptor and snapshot retirement as font atlases.
Renderer initialization and scene resource preparation also prepare the UI font
atlases at the window's current pixel density. PlayerUi resolves font faces from
the authored documents and a temporary damage-marker element, then prepares
Latin/Cyrillic, numeric and HUD-symbol glyphs once per resolved face. The existing
RmlUi font cache and Vulkan texture retirement still own their lifetime; no
preparation document or draw snapshot is submitted.
See [authoring and verification](DEVELOPMENT.md#игровой-ui-rmlui-63).

## Bootstrap

```text
main
→ make_demo_game() возвращает unique_ptr<AppDelegate>
→ run_application передаёт владение в Application
→ Application
→ EngineServices
→ callbacks DemoGame / AppDelegate
```

`Application` владеет `DemoGame` через `unique_ptr<AppDelegate>` и создаёт engine subsystems. Guard внутри `Application::run` вызывает `on_shutdown` до разрушения подсистем, в том числе при исключении из startup или frame callbacks. `EngineServices` — заимствующая facade к живым подсистемам `Application`, а не их владелец; через неё `DemoGame` получает доступ к этим подсистемам.

## Ownership

| Владелец | Ресурсы |
| --- | --- |
| `Application` | `AppDelegate`, SDL lifetime, config, `Window`, `Renderer`, `AudioSystem` |
| `Window` | SDL Vulkan window; surface создаёт и освобождает `VulkanDevice` |
| `Renderer` | `VulkanDevice`, `VulkanSwapchain`, scene backend, RmlUi player UI, ImGui developer overlay и кэш CPU-моделей; backend владеет GPU mesh/texture/shadow resources |
| `AudioSystem` | miniaudio backend |
| `DemoGame` | экран, текущая игровая сессия и её сцена, сохранение игрока, настройки, `LevelEditor`; на время редактора — приостановленная исходная сессия |
| `GameWorldRuntime` | gameplay/world runtime state |
| `WorldSceneRenderer` | подготовленная геометрия и представление объектов карты; общие ресурсы моделей заимствуются из кэша `Renderer` |
| `LevelEditor` | документ, история правок и подготовленная сцена редактора; документ живёт между пробными запусками |

`RelayGame::runtime` собирает игровой код один раз для приложения и проверок. Зависимость односторонняя: `RelayGame::runtime` использует `RelayCore::engine`, движок не включает заголовки игры. Задания (`mission_runtime`), снимки сессии (`runtime_model`) и правила предметов (`usable_interaction`) принадлежат игре; геометрические запросы, ввод и базовые механизмы дверей остаются в `relaycore`.

Экран задаёт режим ввода и паузы через `DemoGame::change_screen`. Обычный путь: меню → игра → пауза → игра/меню. При входе в редактор исходная сессия, сцена, время и фонарик временно сохраняются в `EditorReturnState`. Пробная сессия создаётся отдельно; F11 возвращает к документу, закрытие редактора возвращает к исходному экрану и сессии.

`prepare_level_session` загружает и проверяет уровень, применяет сохранение и готовит сцену до замены живой сессии. До установки `prepare_level_session_activation` проверяет применение камеры и подготавливает захват ввода. `replace_level_session` завершает предыдущую сессию, очищает локальный снимок встречи и диагностику, активирует подготовленную. Выход в меню освобождает игровые объекты и останавливает звуки.

`Renderer` уничтожается до `Window`. При shutdown сначала завершается presentation и освобождается swapchain, затем scene backend и его preview descriptors, затем RmlUi context/resources и ImGui. Vulkan device и SDL window остаются живы до освобождения этих ресурсов. CPU mesh/texture data общие и неизменяемые; backend хранит weak references к источникам и удаляет устаревшие GPU cache entries после завершения scene fence.

## Gameplay runtime, AI и audio

`BlockoutLevel` хранит авторские solids/entities, включая class, position, angles и properties. Builder преобразует эти данные в отдельные typed vectors дверей, триггеров, usable/pickup, опасностей, противников и выходов. `RuntimeObjectRegistry` связывает door/trigger/usable IDs с kind, storage index и authored source. Runtime/save применяет registry signature и fingerprint. При изменении исходной identity возможна несовместимость сохранения, поэтому проверять старый snapshot и точную семантику миграции.

`GameWorldRuntime` владеет `PlayerController` и фиксированной симуляцией. Дискретный ввод защёлкивается до ближайшего fixed step, который потребляет действие один раз. На tick сначала обновляется combat timing, у живого игрока при наличии допустимого swap revalidate выполняется обмен, затем movement, focus, выбор оружия и fire, use/trigger, продвижение дверей, guardian и обычные enemy threats; расчёт discharge и последующее состояние здоровья/миссии входят в тот же runtime. Камера и presentation обновляются на обычном frame после fixed steps. При паузе runtime не симулируется. Не делать правила боя зависимыми от количества кадров или shader/HUD timers.

`enemy_navigation` подготавливает bounded route graph из авторских точек, поддержанной геометрии и footprint. Двери и акторы остаются live blockers. `enemy_runtime` хранит здоровье, режим (включая windup/recovery), aim и pose; при восстановлении расчёт маршрута, поиск и визуальные traces пересчитываются. `containment_encounter` отдельно моделирует движение и состояния Хранителя/сдерживания. Правила размещения routes и pickup — в [EDITOR_AND_CAMPAIGN](EDITOR_AND_CAMPAIGN.md#chapter-enemy-routes-g-019-c). Текущая AI navigation ограничена авторскими маршрутами, без общей navmesh.

`game_world_runtime_swap.cpp` выбирает и проверяет цель по текущему миру, включая range, свободное место для обеих сторон и support. Повторная проверка непосредственно в fixed step защищает от изменения препятствий. При успешном swap обновляются оба размещения, cooldown и история рендера. Relay вооружается только при загрузке `countercurrent.toml`. Особые правила `Discharge` принадлежат этой механике. Проверяемые условия обмена включают 16 м дальности, LOS, устойчивую опору, свободные bounds обоих тел и повторную проверку цели. Cooldown после успеха — 4 секунды.

Audio backend владеет устройством, lifetime miniaudio, one-shots (включая эксклюзивные каналы источников), loop fades, отдельными пространственными loops, listener transform и master volume. Игровой runtime выбирает событие, cue, позицию и gain; шаги/приземление используют свойства поверхности, ambience zones принадлежат `world_audio_zones` (bounds, priority, targets, gain). Переходы и выход из gameplay останавливают one-shots/loops, пересоздание сессии заново применяет authored audio state. Служебные fade loops могут идти по PCM clock, чтобы загрузка не замораживала звук. Runtime работает без инициализированного audio backend. Geometry-aware acoustics остаётся дальнейшей возможностью.

## Сохранение и локальный повтор встречи

[`SavedGame`](../src/relaygame/save_game.h) содержит `RuntimeLevelSnapshot`, player pose/motion, отпечаток карты, время игры, фонарик, состояния подвижных противников и плоскую историю неактивных карт. Запись использует формат 5; parser принимает 1–5. Формат 5 добавляет состояние сдерживания G-019. Выбранное оружие входит в snapshot; форматы 1–3 выбирают точное оружие, форматы 4–5 требуют допустимый выбор и наличие дробовика в инвентаре при его выборе. Применение дополнительно проверяет fingerprint, состав противников и совместимость runtime snapshot. Поэтому поддержка чтения старой версии не означает возможность продолжить любую старую карту.

`DemoGame` владеет дисковым прогрессом и историей посещённых карт. `save_progress` записывает разрешённую игровую сессию; editor/preview и пробный запуск выбранного маршрута не записываются. История переходов пробного маршрута живёт только в памяти; он не создаёт и не заменяет слот кампании. Состояние смерти также сохраняется вместе с оставшимся временем до respawn: выход во время смерти не откатывает мир к предыдущему сохранению. После «Продолжить» завершается ожидание и игрок возвращается к spawn с полным здоровьем. Автосохранение срабатывает при смене задания, через 25 секунд, при паузе и выходе. Смерть сохраняет задачи, устройства и состояние врагов; это не откат к дисковому checkpoint. Для G-023 есть отдельная проверяемая миграция старого containment snapshot в `remap_pre_g023_containment_save`: ожидаемые fingerprints, registry identity и состав объектов проверяются до переноса IDs. Общий формат сохраняется.

F9 создаёт `EncounterSnapshot`: полный `SavedGame` текущей карты, время сцены и состояния эффектов окружения. F10 подготавливает восстановление на копии `GameWorldRuntime`, проверяет камеру и только затем заменяет runtime. Восстанавливаются движение и взгляд игрока, здоровье/тайминги боя, rover state, двери, предметы, миссия, simulation tick, фонарик и фазы оборудования. Краткие трассеры, hit confirmation и feedback устройств от отброшенной попытки очищаются. Ошибки подготовки публикуются в iteration diagnostics и сохраняют прежнюю активную сессию.

Локальный снимок принадлежит `DemoGame`, живёт только в памяти и сбрасывается при смене сессии или входе в редактор. Обработчики F9/F10 не вызываются в editor preview. Команда снимка обрабатывается до записи прогресса в этом кадре; после успешной команды синхронизируются счётчики autosave. Штатные последующие автосохранения и выход продолжают работать. Формат `progress.toml` ради локального повтора не менялся.

Ограничение Countercurrent: текущие `SavedGame` и `EncounterSnapshot` не содержат cooldown обмена, discharge phase и признак перемещённого врага `displaced`. Обычная подготовка сессии начинает эти состояния заново, restore сохраняет только существующие snapshot поля и сбрасывает `displaced`. Полное восстановление экспериментальной механики потребует отдельной проверяемой совместимости, если она станет частью кампании.

## Frame flow

```text
SDL events
→ update
→ renderer begin
→ game/world queue и viewmodel
→ reuse completed scene slot / Vulkan scene submit
→ RmlUi submit → optional synchronous ImGui developer submit
→ acquire / image blit on scene timeline / present
```

`GameWorldRuntime` ведёт fixed simulation: шаг `1/120` секунды, не более 8 fixed steps за frame. RmlUi menu захватывает игровой ввод; passive HUD/finale не захватывают его. Захваченное ImGui developer device также не передаёт соответствующий gameplay input.

Scene backend owns two slots with separate command pools/buffers, mutable UBOs, material/tone-mapping descriptor sets and color/depth targets. Scene, RmlUi and presentation copy signal the same serialized graphics timeline; slot reuse waits for its final copy. Shared shadows and pipelines remain ordered on that timeline. Mesh/material construction uses GPU upload dependencies, with 64 MiB/32-batch staging backpressure. Explicit scene preparation waits on the upload timeline and releases completed staging before publication. Readback, ImGui, reflection replacement, reload and shutdown retain deliberate waits. `frame_backend` retains the prepared backend through presentation during live reload; backend destruction drains both slots. There is no normal-frame `vkDeviceWaitIdle`.

The slot light UBO includes conservative 64×36 screen-tile masks in selected-light
index order. Both jittered and unjittered projections contribute; volume consumers
use the complete projected influence sphere. Source radiance has a separate image
and descriptor snapshot with black radiance/GI inputs. Its MSAA resolve writes
directly to radiance; final opaque loads its stored depth. Viewmodel still clears
depth independently. Diagnostic color history is allocated/copied only for its
history visualizers, independently of radiance and TAA history.
Opaque reordering preserves authored correspondence indices and only exchanges
projected depth intervals separated by the attachment's quantization guard.

SSR/SSGI share slot-owned min/max depth bounds reduced on the graphics compute
queue, when available. That reduction also copies the exact input depth into an
R32F sampled image; trace search/refinement read it without fetching normals.
Normal/hit consumers retain the original RGBA32F input. Unsupported compute/R32F
storage paths and uncertain intervals retain the original sample path.
GI reconstruction uses a current-frame float32 target;
different receiver normals or sample footprints retain per-fragment reconstruction.
These resources and descriptors retire with their scene slot.

Each shadow image owns per-layer validity, projection/light keys and ordered
weak mesh identities/transforms after conservative caster culling. Unchanged
layers remain sampled; changed layers transition, clear and render individually.
Inactive layers clear on state changes. Successful shader reload invalidates all
layers after the existing completion wait. Cached keys never retain CPU meshes.

Optional GPU culling gives each scene slot its own input/metadata and instance/indirect output buffers. Its compute command buffer executes before raster in the same scene submission and completion token; slot reuse/growth/reload waits for final use. Technique and fallback contracts belong to [RENDERING](RENDERING.md#scene-submission--vk14-10abc).

Material descriptor sets share renderer-owned persistent pools. Each material retains its two slot sets until scene/upload completion permits retirement; released sets can be reused, and collection reclaims empty extra pools while retaining one reusable block. Tone-mapping and UI descriptor ownership remain with their existing pass owners. The optional scene material table retains separate descriptor snapshots and surface buffers per slot; updates wait for slot completion and material indices retire with their final scene/upload use. [Technique contract](RENDERING.md#descriptor-indexing--vk14-11a).

`WorldSceneRenderer` получает подготовленные данные и состояния объектов от игры. `GameWorldRuntime::build_hud_presentation` читает combat/mission/inventory/usable state напрямую и передаёт минимальный `HudPresentation`; HUD не читает diagnostics. Обычный HUD показывает здоровье, действие, цель, предметы и актуальное предупреждение; счётчики боя остаются в diagnostics. Сообщения задач не перекрашивают весь кадр; попадание и урон имеют отдельные краткие сигналы. Более тяжёлые runtime/audio/inspector diagnostics зависят от видимости соответствующих инструментов.

## Live reload

F7 перечитывает engine/render authoring config и текущую карту по её runtime path, подготавливает renderer resources, level runtime, world scene и камеру во временном состоянии. Изменение `game.level_path` в конфиге не переключает текущую карту при F7. После подготовки выполняются renderer commit, замена сессии и commit применённого config. Сессия начинает карту заново, локальный снимок и время сбрасываются. При ошибке подготовки прежняя сессия сохраняется, ошибка публикуется в diagnostics. Этот порядок не означает полной транзакционности для всех ошибок после commit; параметры создания окна/device остаются startup-only.

## Runtime paths

- По умолчанию assets: `<exe-directory>/assets`.
- `RELAYCORE_ASSET_ROOT` — только абсолютный override asset root.
- Runtime root содержит скопированные authored assets и собранные `shaders/vulkan/*.spv`; исходный `assets/` сам по себе недостаточен для запуска renderer.
- Основной конфиг: `assets/config/engine.toml`.
- Прогресс и настройки: SDL preference directory `RelayCore/RelayCore` (`%APPDATA%/RelayCore/RelayCore` на Windows), файлы `progress.toml` и `player_settings.toml`.
- Логи: SDL preference directory `l1nuvv/RelayCore`, подкаталог `logs`.
- Нормальный запуск не зависит от source-tree paths.

## Failure policies

- Ошибка инициализации аудио оставляет приложение работающим без звука и записывает warning.
- Ошибка SDL3 ImGui binding отключает overlay; ошибка Vulkan ImGui binding освобождает частично созданные ресурсы и передаёт исключение вызывающему коду.
- Неподдерживаемый Vulkan device/presentation contract останавливает startup с диагностикой; fallback backend отсутствует.
- Неверный TOML type или нарушенный обязательный invariant в `engine.toml` вызывает явную ошибку с dotted key.

## Graphics backend direction

Direct Vulkan — единственный runtime backend после VK-013; с 2026-10-12 обязательный минимум loader/GPU — API 1.4. Instance/effective/VMA API — 1.4, версия видна в renderer-owned capabilities; fallback и forced-1.3 mode удалены. VK-014 завершил ревью ownership/error paths и снял локальный Tracy/RenderDoc baseline. Loader API 1.4 недостаточно: startup проверяет dynamic rendering, synchronization2, timeline semaphore, SDL graphics/present queues, `VK_KHR_swapchain`, `VK_KHR_get_surface_capabilities2` и пару расширений `surface_maintenance1` / `swapchain_maintenance1` с функцией `swapchainMaintenance1`. Runtime предпочитает пару KHR и использует пару EXT, когда она нужна для совместимого устройства. Tracy-сборка дополнительно требует host query reset и timestamp queries на graphics queue. Эти требования осознанно ограничивают совместимость; её подтверждает реальный запуск, не toolchain probe.

E-003 вводит первый native MeshAsset/ModelAsset product: GLB компилируется отдельным инструментом в `.rcmodel`, engine читает CPU geometry, opaque RGBA материалы и transforms частей. `StaticModelCache` разделяет неизменяемые ресурсы; game передаёт части в существующую очередь, backend владеет GPU uploads. OBJ/BMP остаются действующим путём прежних моделей.

`VulkanDevice` owns the shared scene/HDR/UI pipeline cache and VMA allocator.
The renderer persists the cache in its SDL preference directory; incompatible
identity/shader data or corrupt files leave a fresh cache. The swapchain owner
drains presentation and destroys its swapchain before asking the device to
recreate the SDL surface and recheck present support. Device loss requires restart.
Depth formats are selected once for the backend and shared by target allocation,
pipeline declarations and normalized shadow readback. The current policy is:

| Class | Capability | Alternative / failure |
|---|---|---|
| Required | Existing Vulkan 1.4 device/WSI contract above | Explicit startup rejection |
| Required | Scene depth attachment at selected MSAA; sampled shadow attachment, linear filtering, transfer source/destination, 48 layers and authored extents | Explicit format/extent diagnostic |
| Preferred | Scene D32 → D24 → D16; shadow D24 → D32 → D16, without stencil | Next compatible candidate; fail if none |
| Preferred | samplerAnisotropy | 1x sampling when unavailable |
| Optional | VK_EXT_memory_budget | Labelled VMA estimates; no device rejection |
| Preferred | HDR compute tone mapping on the selected graphics queue, mutable RGBA8 UNORM storage target | Existing raster tone mapping when queue/format support is missing |

HDR tone mapping uses an offline Slang compute shader with bounded 8x8 groups
when supported. It shares display mapping with the raster pass, reads resolved
FP16 color, writes encoded RGB through the UNORM view, then synchronizes UI and
readback/presentation. Both scene slots retain their own targets/descriptors;
there are no temporal inputs/history in this pass. Technique diagnostics and the
raster verification override are in [Development](DEVELOPMENT.md#vulkan-capture-и-validation),
with [06a evidence](renderer/VK14-06.md).

VK14-06 pass inputs are renderer-owned, opt-in diagnostics: a single-sample
geometry pass produces mapped world normals, view depth and previous-minus-current
top-down UV velocity. Explicit previous model transforms cross the existing
`RenderItem` boundary; missing/dynamic correspondence, transparents and viewmodels
reject history. Two scene slots retain pre-UI color and geometry for GPU
reprojection/acceptance views. Resize/projection/exposure, scene activation,
restore/respawn/camera cuts and successful reload invalidate history. The full
[input/history contract and evidence](renderer/VK14-06.md#06bc-contract--2026-10-12)
define encodings, resets and limitations. [VK14-08](renderer/VK14-08.md) consumes
them for HDR TAA and resolution scaling; [VK14-09](renderer/VK14-09.md) adds a
renderer-owned half-resolution diffuse GI history and bounded lens output.
Prepared reload owns quality changes. Current source radiance excludes screen
lighting feedback; GI replaces covered diffuse, while SSR retains probe fallback.
Lens output follows TAA and precedes bloom/tone mapping; UI remains outside it.

Memory statistics and retention counters are explicit diagnostic snapshots, with
no heap queries in the normal frame loop. [Development](DEVELOPMENT.md#vulkan-capture-и-validation)
owns the UI procedure; [VK14-05 evidence](renderer/VK14-05.md) owns the fixtures and
tested hardware limits.

IMG-01–03 extend native v4 materials with linear metallic/roughness and AO maps,
preserving v1–3 lighting. A game-owned prepared scene may supply one static
reflection cube with bounds; the engine owns its validated CPU product, Vulkan
upload and descriptors. Inside its bounds, box-projected GGX IBL replaces SH
specular; material AO attenuates indirect illumination only. Capture/staleness
inputs are documented in [RENDERING](RENDERING.md#static-reflection-probes-img-02). Lightmaps and dynamic reflections
remain separate capabilities. IMG-06 adds native v5 emissive
textures/factors. Compiler now writes v6 with validated meshlet data for optional mesh-shader submission; reader accepts products v1–6. [Model contract](MODEL_ASSETS.md).

Границы расширения возможностей описывает [engine reference](ENGINE_ARCHITECTURE_REFERENCE.md), решения по библиотекам — [dependency stack](DEPENDENCY_STACK.md). Датированные результаты migration/renderer работ находятся в [history](history/) и [renderer](renderer/).

`physics::WorldQuery` обслуживает combat/LOS/focus и movement. Карты без native collision сохраняют AABB backend. Если `prop_static` явно задаёт collision product, `LevelSessionBuilder::build()` загружает отдельный `.rccollision`, проверяет pairing с моделью, применяет placement transform и создаёт immutable Jolt `PhysicsWorld` вместе с world colliders. Render triangles не становятся коллизией автоматически. `GameWorldRuntime` получает shared ownership при activation; копии prepared session разделяют immutable collision data, queries не выносят Jolt handles за границу physics. `Application` collision сценой не владеет. Контракт авторинга, компиляции и staging — в [COLLISION_ASSETS.md](COLLISION_ASSETS.md).
