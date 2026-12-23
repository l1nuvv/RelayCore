# Движок — архив проверок

Исходные требования и результаты на момент работы. Все приоритеты, ожидания и диагнозы ниже относятся к прежним срезам. [Действующие решения](../PLAYABLE_SLICE_ROADMAP.md).

<a id="e-001"></a>
## E-001 — полный локальный повтор встречи

**Трек / приоритет / scope:** Engine/runtime tooling / P2 / S–M. **Зависимости:** H-001 и конкретная встреча для проверки. **Риск:** смешать debug snapshot и дисковое сохранение.

**Контекст:** F9/F10 используют `RuntimeLevelSnapshot`; позиция/controller state и rover state хранятся отдельно в полном `SavedGame`. Сегодня такой snapshot не восстанавливает всю встречу.

**Цель:** разработчик может повторять бой с прежними игроком, врагами, дверями и заданиями. **Для обычного игрока:** штатное save/continue не меняется.

**Направление реализации:**

1. Уточнить контракт снимка: player pose/motion, combat, rover health/mode/timer/position, doors, mission и нужное presentation state.
2. Переиспользовать существующее полное состояние. Не создавать универсальный serializer или новый object framework.
3. Подготовить восстановление до применения, где существующий API это позволяет; явно отвергать несовместимую карту.
4. Сохранить изоляцию preview и player progress. F9/F10 не должны писать `progress.toml`.
5. Уточнить сообщения инструмента так, чтобы частичный и полный snapshot нельзя было перепутать.

**Вероятные файлы:** `src/relaygame/demo_game_snapshot_commands.cpp`, `demo_game.h`, `game_world_runtime.*`, `save_game.*`, ближайшие snapshot/lifecycle tests. Capability остаётся в game/runtime tooling; перенос в engine не требуется.

**Проверки:** snapshot → движение, выстрелы, изменение врага и двери → restore; сравнить существенное состояние. Проверить incompatible snapshot и неизменность дискового save.

**Definition of Done:** одна реальная встреча воспроизводимо возвращается к исходному состоянию, в том числе во время windup врага; ошибка restore не скрывается; дисковый прогресс не затронут.

Выполнено 2026-09-27 независимо от ожидающего плейтеста G-001. F9 сохраняет в памяти `SavedGame` и состояние эффектов окружения/время сцены; F10 восстанавливает player pose/motion, combat, rover, doors, mission, simulation tick и фонарик. Короткие трассеры и подтверждения взаимодействий от отброшенной попытки очищаются. Восстановление готовится на копии runtime с проверкой камеры до замены активного состояния. Команды не записывают `progress.toml`; штатное сохранение при дальнейшей игре и выходе сохраняет прежние правила. Editor preview не использует снимок кампании; смена сессии сбрасывает локальный снимок. Проверка встречи использует робота резервного узла `power_restoration` в Windup.

<a id="e-002"></a>
## E-002 / G-007 — испытательный полигон

Запрос автора 28 сентября: улучшить инструменты разработки и создать большую тестовую карту, на которой развивать механики, врагов и оружие перед сборкой игры.

- E-002: `relaycore_level_check MAP.toml [--entry NAME]` использует `LevelSessionBuilder`, проверяет назначения переходов и выдаёт JSON с геометрией, объектами, связями, исходными строками и предупреждениями. Ошибка загрузки возвращает код 1; неправильные аргументы — 2. Это проверка подготовки сессии, а не доказательство достижимости и качества всех игровых маршрутов.
- G-007: безопасный зал, движение/ступени/прыжки, лаборатория устройств, мишени и турель за укрытием, арена существующих rover. Независимые двери отделяют бой; свободный порядок без обязательной миссии. Отдельный `relaycore_sandbox` и конфигурация CLion, отдельные сохранения и настройки. F7/F9/F10 используют существующий цикл итерации.
- Проверки: сборка инструментов и demo, headless CLI fixtures, content validation проходов/связей/стрельбы/повтора, реальные GL-виды и запуск/редактор. Удобство движения и масштаб помещений затем оценивает автор вручную.
- Следующий блок определяется конкретной механикой и её наблюдаемым результатом на полигоне; не открывать одновременно каталог оружия, кампанию и переписывание редактора.

Реализовано: карта около 64×34 м, 56 solids, 4 двери, 9 usables, один датчик, 4 турели, 2 rover, hazard и статическая модель с collider. `RelayCore — Sandbox` и `RelayCore — Check Map` сохранены в `.run`. Исправлено подтверждённое ложное предупреждение о сигнале без mission-step: лампы, audio zones и world effects учитываются как потребители activate_target. Настоящие неразрешённые ссылки по-прежнему предупреждаются.

Проверено 28 сентября: Debug configure и сборка семи затронутых targets; `relaycore_content_validation.exe --no-colors` — 22/22 (в том числе три sandbox-сценария); `tests/level_check_tests.ps1 -Executable build/msvc-debug/src/relaygame/relaycore_level_check.exe` — успешно; `ctest --preset test-debug -R '^relaycore\.level session builder' --output-on-failure` — 5/5; `ctest --preset graphics-debug -R 'graphics\.(power_restoration|game_lifecycle)$' --output-on-failure` — 2/2. Headless-отчёт полигона: valid, 0 предупреждений. Просмотрены пять GL-снимков `build/msvc-debug/tests/power-captures/sandbox-*.bmp`; запуск, отдельный progress и editor preview проверены в graphics test. clang-format и `git diff --check` — успешно. Ошибки окружения vcpkg/7-Zip и временный отказ test discovery устранены; итоговая сборка завершилась с кодом 0.

G-007 принята автором 28 сентября: «полигон я проверил все ок». Это приёмка исходной рабочей версии на существующих механиках; новая смешанная встреча G-008 оценивается отдельно. Новые виды оружия и противников G-007 не добавляла.

<a id="e-003"></a>
## E-003 — первый static MeshAsset/ModelAsset slice

**Статус / приоритет / объём:** `done` / P2 / M. **Зависимость:** VK-013/014 выполнены;
автор 2026-10-02 явно перенёс этот scope вперёд после отложения blind playtest/другого GPU.

**Результат:** Blender GLB компилируется CLI в native `.rcmodel`; immutable CPU meshes,
opaque base-color материалы и transforms частей подаются в текущий Vulkan renderer.
Несколько primitives/materials, hierarchy, nonuniform/mirrored instances, embedded
PNG/JPEG; ошибки неподдерживаемых/повреждённых данных называют source. В Sandbox
service cylinder `[29,0,2.5]` использует две части/два материала; модель доступна
в каталоге редактора. Collision остаётся независимым AABB. Bounds обновляются при
reset/reload карты, неудачная подготовка сохраняет предыдущие bounds/resources.

fastgltf `0.9.0` и simdjson `5.0.1` разрешены прежним manifest baseline и принадлежат
только compiler tool/tests; importer/Vulkan types не входят в native/game contracts.
Это base-color static slice: skins/animation/PBR/HDR/streaming/общий asset compiler
не реализуются этим ticket. При закрытии E-003 source GLB перекомпилировался явным
CLI; E-004 ниже заменяет этот ручной шаг сборкой. Workflow/format/limitations — в `DEVELOPMENT.md`.

**Проверки 2026-10-02:** Debug unit/audio/tooling 260/260, content 31/31;
graphics Debug/RelWithDebInfo по 4/4. После bounds fix — focused editor/model 19/19,
graphics/lifecycle 2/2 и ASan model/OBJ 10/10, включая scale 0.01 для DCC units. После добавления map capture graphics
повторён 1/1; native cylinder и кадр Sandbox просмотрены. В JUnit нет skip.
Debug/optimized CLI дают одинаковый product; ZIP `224440-223`: 94 файла/хеши,
внешний standalone exit 0, lifecycle/episode на внешних assets и Sandbox exit 0.
Runtime DLL inspection, clang-format, local links и diff-check прошли.
Точные commands/logs — ниже; G-011/H-008/H-009 остаются незавершёнными.

<a id="e-004"></a>
## E-004 — сборка и доставка native моделей из GLB

**Статус / приоритет / объём:** `done` / P2 / S–M. **Зависимость:** E-003;
автор поручил продолжить инженерный трек. Цель — изменение GLB доходит до игры
через обычную сборку, без ручного обновления native файла в source tree.

**Результат:** явный список в `cmake/RelayCoreModelAssets.cmake`; GLB компилируется
перед staging игры/Sandbox/Check Map и tests. Products и SHA256 receipts принадлежат
каждому build preset. Модель убрана из authored `assets`; runtime path прежний.
GLB/importer/compiler rules — file dependencies. Повторная сборка не переписывает
неизменившийся product; неудачный импорт сохраняет предыдущие product/receipt/staging.
Снятые с регистрации модели удаляются из runtime assets; двойное владение путём
отклоняется. Packaging сверяет source/tool/rules/product/staged bytes до создания ZIP.
Формат/material contract не меняется, Blender export остаётся явным; content-addressed
cache и новые dependencies не добавлены. Workflow — `DEVELOPMENT.md`.

**Проверки 2026-10-02:** Debug unit/tooling/audio 261/261, content 31/31;
graphics Debug/RelWithDebInfo по 4/4, ASan model/OBJ/tooling 11/11 без skip.
Дополненный tooling test повторён отдельно 1/1: реальный importer, Ninja fixture
с пробелами в пути, GLB/material update, сохранённый source timestamp, compiler/tool
invalidation, неудачный импорт, повреждённые product/staging, регистрация/удаление
второй модели и конфликт владельцев. Debug product побайтово совпадает с E-003.
ZIP `230246-770`: 94 файла/хеши, внешний standalone/device/WM_CLOSE exit 0,
lifecycle/episode на распакованных assets и Sandbox exit 0. Кадр баллона просмотрен;
formatting/PowerShell parser/diff-check прошли. G-011/H-008/H-009 сохраняют прежние статусы.

<a id="e-005"></a>
## E-005 — native-комната N1

**Статус / приоритет / объём:** `done` / P2 / S–M. **Зависимость:** E-003/E-004;
автор отдельно поручил N1 из `docs/history/project-planning-2026-09-29--10-10.md`.

**Результат:** `assets/levels/native_lab.toml` — небольшая лаборатория на существующих
индустриальных материалах. Три стола, два шкафа и три баллона используют три общих
model products, разные yaw и positive/nonuniform scale. `lab_bench` и `power_cabinet`
созданы/экспортированы Blender 5.2.2 LTS; editable `.blend`, GLB и воспроизводимый
export script сохранены. По три base-color материала в новых моделях; 12/15 parts.
Один шкаф управляет рабочим светом и дверью кладовой; route и grounded entries
проверены. Коллизия остаётся отдельным authored AABB, renderer/importer/editor
capabilities и dependencies не менялись. Отсутствие mission/exit намеренно даёт
предупреждение редактора «Нет задания или зоны выхода.»

**Проверки 2026-10-02:** Debug content 33/33 и целевые model/editor/tooling 18/18;
graphics Debug 1/1, RelWithDebInfo lifecycle/episode 2/2, без skip. Tooling теперь
проверяет GLB/material update и failed import rollback нового стола при трёх declared
sources. Реальный editor open/save → preview → возврат → F7, изменение материала,
отказ damaged product, сохранение рабочей сцены и восстановление прошли; framebuffer
сравнивается с допуском 1/255 из-за временной scanline post-processing. Исходные
эпизоды, Sandbox и campaign lifecycle сохранили поведение. Debug/optimized products
стола и шкафа побайтово совпадают. Кадры комнаты и редактора просмотрены.
ZIP и внешний standalone/native startup, graphics/lifecycle на распакованных assets
проверены; candidate paths/hash — `build/n1-package.json`, logs — `build/n1-*.log`,
JUnit — `n1-*.xml` в build presets. G-011/H-008/H-009 не закрываются; phase C и N2
не считаются выполненными.

Команды в Visual Studio x64 environment, с `VCPKG_ROOT` для текущего build tree:

```powershell
Blender --background --disable-autoexec --python scripts/export-native-lab-glb.py
cmake --preset msvc-debug
cmake --build --preset demo-debug --target relaycore_demo relaycore_sandbox relaycore_tests relaycore_content_validation relaycore_power_restoration_graphics -j 2
ctest --preset validation-debug --output-on-failure --no-tests=error --output-junit n1-content.xml
ctest --preset test-debug -R '^relaycore\.(native|GLB|Blender|Static props|editor|tooling.model_assets)' --output-on-failure --no-tests=error --output-junit n1-unit.xml
ctest --preset graphics-debug -R '^graphics.power_restoration$' --output-on-failure --no-tests=error --output-junit n1-graphics-debug.xml
cmake --build --preset demo-relwithdebinfo --target relaycore_demo relaycore_power_restoration_graphics relaycore_game_lifecycle -j 2
ctest --test-dir build/msvc-relwithdebinfo -R '^graphics\.(game_lifecycle|power_restoration)$' --output-on-failure --no-tests=error --output-junit n1-graphics-optimized.xml
pwsh -NoProfile -File scripts/package-playtest.ps1 -Preset msvc-relwithdebinfo -PassThru
pwsh -NoProfile -File build/n1-standalone-check.ps1
git diff --check
```

Первый Debug build встретил повреждённые файлы локального build tree: два GLM
headers и один generated receipt содержали нули. Headers восстановлены из
RelWithDebInfo с той же GLM 1.0.3, receipt пересоздан обычной сборкой. Кеши/build trees,
версии зависимостей и исходники runtime не удалялись/не менялись для обхода ошибки;
все итоговые проверки выполнены после восстановления.

<a id="e-006"></a>
## E-006 — tangent/normal map, первый шаг N2

**Статус / приоритет / объём:** `done` / P2 / M. **Зависимость:** E-005/N1;
автор поручил продолжить последовательность `docs/history/project-planning-2026-09-29--10-10.md`. N2 целиком остаётся
`in_progress`: roughness/metalness и нужные дополнительные semantics — следующие slices.

**Результат 2026-10-03:** окрашенная сталь `power_cabinet` получила сдержанный рельеф
покрытия. Blender source, PNG, GLB и export script воспроизводимы; GLB содержит normal
image и tangents. Compiler пишет `.rcmodel` v2, loader продолжает читать v1 как
base-color-only. В v2 явно хранятся tangent presence/vec4, optional normal RGBA и scale;
старый runtime v1 не поддерживает v2. Products пересобираются обычной сборкой.

Importer требует TEXCOORD_0 и экспортированные unit/orthogonal tangents с w = ±1;
при reflection меняет tangent.x/w и winding. Renderer учитывает nonuniform/mirrored
transform, Gram–Schmidt basis, normal scale и linear UNORM texture в обоих color modes.
Shadow bias/offset остаётся на геометрической нормали. Кеш учитывает обе textures и
scale, освобождает устаревшие resources; ownership/GPU upload остаются в renderer.
Модель освещения прежняя; roughness/metalness ещё не используются. TextureAsset/KTX2,
новые dependencies, HDR, alpha, physics и игровой трек не входят в этот шаг.

**Проверки:** Debug build demo/importer/unit/content/mesh/episode targets успешен;
model/editor/tooling 21/21, content 33/33, graphics mesh/color baseline/episode 3/3,
без skip. Проверены чтение фиксированного v1 fixture, детерминизм v2, точные linear
normal bytes, scale, mirrored handedness, unsupported semantics, staged cabinet
recompile и обе color encodings. GPU normal output сравнивается с отдельной geometry
с явно вычисленной world normal; negative/nonuniform transforms, два normal resources
при общей base color, settled allocations и прежние OBJ/color/shadow scenes прошли.
Editor/preview/F7 и failed-reload rollback комнаты проверены episode fixture.

Просмотрен кадр шкафа до/после. RenderDoc `build/n2-native_frame8.rdc` снят через
`--profile-native` (120 кадров комнаты с shadows/UI/presentation): fragment binding 9
использует normal image 256×256 `R8G8B8A8_UNORM`, scene target — `R8G8B8A8_SRGB`.
Replay debug messages отсутствуют; core/synchronization validation чистая.
Evidence: `build/n2-renderdoc-analysis.json`, `build/n2-build-debug.log`,
`build/msvc-debug/n2-{unit,content,graphics}.xml`,
`build/msvc-debug/tests/vulkan-mesh-captures/native-cabinet-{normal,flat}-*.bmp`.
`git diff --check`, formatting и Python syntax check прошли. Optimized/ASan/Release
в этом шаге не запускались; архивы и release packages не создавались.

```powershell
cmake --build --preset demo-debug --target relaycore_demo relaycore_tests relaycore_content_validation relaycore_vulkan_mesh_tests relaycore_power_restoration_graphics -j 2
ctest --preset test-debug -R '^relaycore\.(native|GLB|Blender|Static props|editor|tooling.model_assets)' --output-on-failure --no-tests=error --output-junit n2-unit.xml
ctest --preset validation-debug --output-on-failure --no-tests=error --output-junit n2-content.xml
ctest --preset graphics-debug -R '^graphics\.(vulkan_mesh|vulkan_color_baseline|power_restoration)$' --output-on-failure --no-tests=error --output-junit n2-graphics.xml
```

<a id="e-007"></a>
## E-007 — roughness/metalness, N2

**Статус / приоритет / объём:** `done` / P2 / M, 2026-10-03. По команде автора
продолжен N2: native-шкаф использует roughness/metalness factors из GLB. Краска —
roughness 0.68, metalness 0; открытая сталь ручки — 0.38/1; приборы — 0.6/0.
Это завершает N2 для выбранного потребителя: отдельная material data texture для
равномерных покрытий не нужна. MR/AO/emissive maps и alpha явно отклоняются;
TextureAsset/KTX2 и новые dependencies не добавлены.

Импорт новой модели освещения включён только для `power_cabinet` через декларацию
CMake и `--metallic-roughness`. Cylinder/bench сохраняют прежнее освещение. Compiler
пишет `.rcmodel` v3 с flags/factors; loader читает v1–v3, старые products не получают
новую BRDF при чтении или перезаписи. SHA256 декларации покрывает смену режима.

Renderer передаёт typed optional factors и учитывает их в material cache. BRDF —
GGX/Smith/Schlick/Lambert; directional/local/spot и shadows используют существующие
владельцы. Valid roughness=0 хранится без изменения; shader ограничивает сингулярный
lobe perceptual roughness 0.05. Shading/fog/postfx выполняются в linear space в обоих
color modes. Ambient остаётся приближением diffuse irradiance без environment
specular: металл без прямого света тёмный. HDR/exposure/IBL относятся к N3.

**Проверки:** Debug build demo/importer/unit/content/mesh/episode targets успешен;
model/editor/tooling 23/23, native content 2/2, graphics mesh/color baseline/episode
3/3, без skip. Проверены independent v1/v2 fixtures, детерминизм v3, invalid factors,
opt-in recompilation/receipts, оба color modes, аналитическая BRDF reference,
roughness response, material cache и settled allocations, local/spot lights.
Прежние OBJ/color/shadow scenes, editor/preview/F7 и reload/rollback прошли.

Просмотрены шкаф и кадр native-комнаты. RenderDoc `build/n2-mr-native_frame8.rdc`
снят через `--profile-native`: normal image 256×256 UNORM на fragment binding 9,
binding 10 содержит `[normalScale=1, roughness=0.68, metalness=0, hardwareSrgb=1]`,
scene target — `R8G8B8A8_SRGB`. Replay debug messages отсутствуют; core/synchronization
validation чистая. Evidence: `build/n2-mr-renderdoc-analysis.json`,
`build/n2-mr-build-debug.log`, `build/n2-mr-focused.log`,
`build/msvc-debug/n2-mr-{unit,content,graphics}.xml`,
`build/msvc-debug/tests/vulkan-mesh-captures/{mr-*,native-cabinet-*}.bmp`,
`build/msvc-debug/tests/power-captures/native-lab.bmp`.
Formatting, Python/PowerShell syntax и `git diff --check` прошли. Optimized/ASan/Release
в этом шаге не запускались; архивы не создавались. G-011/H-008/H-009 остаются открыты.

```powershell
cmake --build --preset demo-debug --target relaycore_demo relaycore_vulkan_mesh_tests relaycore_tests relaycore_content_validation relaycore_power_restoration_graphics -j 2
ctest --preset test-debug -R '^relaycore\.(native|GLB|Blender|Static props|editor|tooling.model_assets)' --output-on-failure --no-tests=error --output-junit n2-mr-unit.xml
ctest --preset validation-debug -R '^validation\.native lab' --output-on-failure --no-tests=error --output-junit n2-mr-content.xml
ctest --preset graphics-debug -R '^graphics\.(vulkan_mesh|vulkan_color_baseline|power_restoration)$' --output-on-failure --no-tests=error --output-junit n2-mr-graphics.xml
## Из build/msvc-debug/tests, с RELAYCORE_ASSET_ROOT из staged runtime:
./relaycore_vulkan_mesh_tests.exe --metallic-roughness
```

**Коррекция материалов по отзыву автора (2026-10-03):** общий bare-metal материал
рамы/цоколя/окантовок без environment specular давал почти чёрные полосы, похожие на
cel outlines. Материалы разделены по конструкции: рама и bezels — окрашенная сталь
(roughness 0.75, metalness 0), цоколь — тёмное покрытие (0.9/0), вент-прорези и стрелки
— отдельная тёмная поверхность; открытая сталь оставлена на ручке. BRDF, геометрия,
normal map и освещение комнаты сохранены. GLB/Blender source и staged product обновлены.
Debug build demo/tests успешен; cabinet import/staged-product fixture 1/1, native content
2/2, graphics mesh/episode 2/2 без skip. Fixture проверяет, что bare-metal части остаются
компактной фурнитурой. Просмотрены новые кадры шкафа и комнаты: чёрные рамки устранены.
Evidence: `build/cabinet-material-build.log`, `build/cabinet-material-export.log`,
`build/msvc-debug/cabinet-material-{unit,content,graphics}.xml` и текущие native BMP
из каталогов выше. Formatting/Python syntax/diff-check прошли; архивы не создавались.

<a id="e-008"></a>
## E-008 — linear HDR, exposure и UI, первый шаг N3

**Статус / приоритет / объём:** `done` / P2 / M, 2026-10-03. Автор поручил продолжить
план после коррекции шкафа. N3 целиком остаётся `in_progress`: выбранный способ
lighting/environment с reproducible bake/import и invalidation ещё не реализован.

Opt-in `RendererConfig::hdr_enabled` включает отдельную FP16 scene image
`R16G16B16A16_SFLOAT`, linear blending world/transparent/viewmodel без раннего clipping
lighting/emissive, manual `exposure_ev` [-10,10] и fullscreen Reinhard + postfx.
Display output — SRGB attachment над UNORM storage; ImGui после tone mapping загружает
UNORM view, сохраняя display-space цвета и alpha blending. Presentation/readback
остаются SDR RGBA8. HDR требует hardware_srgb; legacy_gamma даёт понятный отказ.

Новый `config/native_lab_hdr.toml` явно выбирает native-комнату и EV 0; существующие
карты/engine.toml сохраняют SDR. Политика цвета не меняется автоматически при выборе
другой карты. Текущие dynamic lights/shadows и authored материалы используются без
environment specular. HDR format features проверяются; shader reload атомарно
покрывает tone pipeline, resize обновляет HDR/display resources и descriptor после
GPU completion. F7 меняет HDR через prepared backend, failure сохраняет рабочий.
Frame ownership/submission, зависимости и форматы model products сохранены.

**Проверки:** Debug build demo/importer/unit/content/mesh/episode targets успешен;
engine config 9/9, content 33/33, graphics mesh/color baseline/HDR pipeline/episode/
HDR episode 5/5 без skip. HDR reference использует radiance 0.25/1/4 и EV -1/0/+1;
яркий metallic GGX highlight >1 также проходит analytical reference. Проверены clear
decode/encode, linear transparent RGB/alpha, UI в обоих submission paths, resize,
settled allocations, shader reload rollback и recovery. HDR episode проверяет
shadows, glass/steam sorting, UI/presentation, native editor/preview/F7/model rollback,
оба игровых эпизода. Empty test scenes теперь явно наследуют выбранный color mode.

Просмотрены native-комната до/после, HDR captures и UI. RenderDoc
`build/n3-hdr-native_frame8.rdc` подтверждает 86 HDR draws, sample FP16 image в
`VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL`, tone pass → `R8G8B8A8_SRGB`, последующий UI
→ UNORM. Все sampled radiance values finite; максимум этого native кадра 0.7158203
(значения >1 проверяются отдельным GPU fixture). Replay debug messages отсутствуют;
core/synchronization validation чистая. Evidence: `build/n3-hdr-renderdoc-analysis.json`,
`build/n3-hdr-build-debug.log`, `build/msvc-debug/n3-hdr-{unit,content,graphics,focused}.xml`,
`build/n3-native-before.bmp`, текущий `build/msvc-debug/tests/power-captures/native-lab.bmp`
и `build/msvc-debug/tests/vulkan-mesh-captures/hdr-exposure-*.bmp`.
Formatting/TOML/diff-check прошли. Optimized/ASan/Release и другой GPU в этом шаге
не проверялись; архивы не создавались. G-011/H-008/H-009 сохраняют прежние статусы.

Дополнение по поручению автора 2026-10-03: меню «Настройки» получило
«Режим изображения» SDR / HDR. Смена применяется без перезапуска и сохраняется в
`player_settings.toml`; HDR автоматически выбирает hardware_srgb. Подготовка
backend и сцен игры/editor/editor-return предшествует публикации; ошибка сохраняет
рабочий режим. F7 сохраняет выбор игрока. Debug demo/Sandbox/unit/lifecycle targets
собраны; focused player settings и `graphics.hdr_settings` прошли. Новый GPU check
активирует реальные menu widgets, проверяет отказ при missing tone shader,
pause/resume, editor/preview/return, сохранение обоих режимов и F7. Evidence:
`build/hdr-settings-build.log`, `build/msvc-debug/hdr-settings-{unit,focused,graphics}.xml`
и `build/msvc-debug/tests/hdr-settings-menu.bmp`. Общий `graphics.game_lifecycle`
также прошёл; core/synchronization validation без сообщений. Кадр меню просмотрен.

Коррекция HDR по снимку автора 2026-10-03: point shadows строились, но старые SDR
ambient/gain коэффициенты применялись как linear irradiance. В стартовой комнате
`power_restoration` сумма shadow/no-shadow RGB differences упала с 1,670,694 в SDR
до 483,261 в HDR. `mesh.slang` переводит authored ambient/local gain через sRGB curve
только для HDR; после исправления HDR сумма 1,501,929, максимальная разница 49 вместо
18 RGB bytes. Кадры одинаковой камеры SDR/HDR просмотрены; тени стола читаются.
`graphics.hdr_settings` теперь проверяет вклад теней без UI в обоих режимах и
защищает их контраст, вместо одного факта изменения кадра после toggle. Debug
demo/Sandbox/lifecycle/mesh targets собраны; settings и mesh/color/HDR/lifecycle
GPU checks прошли. Evidence: `build/hdr-shadow-{diagnosis,fix}.log`,
`build/msvc-debug/hdr-shadow-{settings,graphics}.xml`,
`build/msvc-debug/tests/hdr-settings-shadow-{SDR,HDR}.bmp`. Архивы не создавались.
Полный `graphics.hdr_episode` также прошёл: итог 6/6 GPU checks без skips или
validation messages. Native HDR кадр просмотрен, чёрные рамки шкафа не вернулись.
Дополнительное evidence: `build/msvc-debug/hdr-shadow-episode.xml`.

Коррекция возврата SDR по паре снимков автора 2026-10-03: переключатель сохранял
hardware_srgb после выключения HDR, поэтому исходный legacy SDR вид не возвращался.
`DemoGame` теперь запоминает startup color pipeline до применения player settings
и восстанавливает его при выборе SDR; prepared сцены игры/editor/editor-return
меняют encoding вместе с backend. HDR shadow correction сохранена. GPU regression
проверяет побайтное совпадение сцены до/после SDR → HDR → SDR для обоих startup
color pipelines и обратное переключение в editor. Debug demo/Sandbox/lifecycle
собраны; `graphics.hdr_settings` и `graphics.game_lifecycle` прошли 2/2 без skip
или validation messages. Команды: `cmake --build --preset demo-debug --target
relaycore_demo relaycore_sandbox relaycore_game_lifecycle -j 2`;
`ctest --preset graphics-debug -R '^graphics\.(hdr_settings|game_lifecycle)$'
--output-on-failure --no-tests=error --output-junit sdr-return-graphics.xml`.
Evidence: `build/sdr-return-build.log`, `build/msvc-debug/sdr-return-graphics.xml`.
Formatting/diff-check прошли; архивы не создавались.

Коррекция читаемости HDR по снимкам дверей/вентилятора 2026-10-03: прежнее
HDR-only sRGB-декодирование ambient/gain было ошибочным и удалено. Contrast/grain
теперь применяются к display brightness после tone mapping; слабая radiance больше
не обрезается linear contrast. Чёрная заглушка вентилятора заменена освещаемым
металлом. GPU regression проверяет тёмные значения и diffuse hemisphere classic/MR;
shadow contrast сравнивается с hardware-sRGB SDR при одинаковом lighting arithmetic.
Побайтный SDR round trip сохранён. Debug demo/Sandbox/два test targets собраны;
mesh/color baseline/HDR pipeline/settings/lifecycle прошли 5/5 без skip/validation
messages. Кадры двери, вентилятора и потолка просмотрены. Evidence:
`build/hdr-readability-build.log`, `build/msvc-debug/hdr-readability-graphics.xml`,
`build/msvc-debug/tests/hdr-settings-{door,fan,ceiling}.bmp`. N3 indirect lighting
остаётся незавершённым; текущий FP16 HDR scene выводится на SDR display.
После изоляции hemisphere fixture и уточнения камеры двери повторно прошли
`graphics.hdr_pipeline`/`graphics.hdr_settings` 2/2; `git diff --check` чистый.
Evidence: `build/hdr-readability-final{,-build}.log`,
`build/msvc-debug/hdr-readability-final.xml`.

```powershell
cmake --build --preset demo-debug --target relaycore_demo relaycore_vulkan_mesh_tests relaycore_tests relaycore_content_validation relaycore_power_restoration_graphics -j 2
ctest --preset test-debug -R '^relaycore\.engine config' --output-on-failure --no-tests=error --output-junit n3-hdr-unit.xml
ctest --preset validation-debug --output-on-failure --no-tests=error --output-junit n3-hdr-content.xml
ctest --preset graphics-debug -R '^graphics\.(vulkan_mesh|vulkan_color_baseline|hdr_pipeline|power_restoration|hdr_episode)$' --output-on-failure --no-tests=error --output-junit n3-hdr-graphics.xml
ctest --preset graphics-debug -R '^graphics\.hdr_pipeline$' --output-on-failure --no-tests=error --output-junit n3-hdr-focused.xml
```

<a id="e-009"></a>
## E-009 — baked diffuse irradiance probes, N3.2

**Статус / приоритет / объём:** `done` / P2 / M, 2026-10-03. По поручению
автора выбран один lighting primitive из N3: непрямой diffuse свет основной
комнаты `native_lab`. Новые зависимости и release packages не добавлены.

CPU baker использует 48 проб (4×3×4), 1024 детерминированных spherical Fibonacci
луча на пробу, 5318 статических треугольников и 3 постоянно включённые лампы.
Первое попадание и shadow rays дают один Lambert bounce. Albedo моделей — средний
linear base color × vertex color, с diffuse factor для metalness; blockout —
подготовленный linear vertex color. Texture/normal detail, emissive, environment,
specular и последующие bounce в bake не входят. Подвижные двери и переключаемые
лампы исключены. Существующий hemisphere/ambient сохраняется; вклад bake небольшой.

`.rcprobe` v1 хранит little-endian bounds/grid/settings, content signature и SH9
linear RGB irradiance/π, уже convolved с cosine ([SH convention, Sloan](https://www.ppsloan.org/publications/StupidSH36.pdf)). X — быстрая ось; grid centres
отступают на 0.15 м от границ комнаты. Runtime делает trilinear interpolation и
оценивает SH по shading normal; MR учитывает diffuse metalness factor. Product
передаётся как immutable typed data; uniform/upload/descriptors принадлежат Vulkan
renderer. Overlay и оружие исключены, пустые кадры сбрасывают предыдущий volume.
Legacy SDR получает явную visual conversion вклада; hardware_srgb/HDR — linear.
Карты без `irradiance_volume` сохраняют прежний свет.

CMake target `relaycore_irradiance_assets` зависит от level, render authoring,
compiled model products, baker и bake scripts/declaration; обычная demo/Sandbox/test
сборка запекает и staging переносит только объявленный `lighting/native_lab.rcprobe`.
Content signature (FNV-1a canonical fields, не security digest) покрывает геометрию,
diffuse approximation, static lights и settings. Runtime/F7 отказывает при missing,
broken или stale product с указанием пересборки. Display-mode switching не требует
rebake. Editor сохраняет декларацию; stale reload удерживает рабочую сцену, rebake
и F7 публикуют модель/свет вместе. Для локальных preview fixtures допускаются
абсолютные product paths; shipped native level использует asset-relative путь.

**Проверки:** финальный Debug build demo/Sandbox/baker/unit/content/mesh/episode/lifecycle
успешен; unit/native 10/10, content 33/33, GPU probe reference и mesh/color/HDR/
SDR+HDR episode/settings/lifecycle regressions 8/8, без skip. Проверены
normal direction, interpolation/bounds, constant radiance, HDR coefficients >1,
MR diffuse/metal, overlay/viewmodel, цветной bounce/opaque blockers, deterministic
bake/product bytes, invalid products, stale geometry/prop/light/settings и F7
rollback/rebake. Просмотрены native кадры до/после: суммарная RGB-byte difference
363789, максимум 3/255; выбранный bake дополняет сильный существующий ambient.
Повторный native bake дал те же 5240 bytes и SHA256
`3fff895e93cb32babb7a2f3b9f166a26c9bdb69f8a25e3acfd178db7e5e7fd5b`;
incremental build без изменений — `ninja: no work to do`. Formatting/diff-check чистые.

RenderDoc `build/probes-native_frame8.rdc`: 86 HDR draws используют binding 11,
9264-byte uniform и grid [4,3,4,1]; SH coefficients finite/nonzero. FP16 target и
sampled layout → tone mapping в SRGB подтверждены; replay messages отсутствуют.
Evidence: `build/probes-renderdoc.json`, `build/probes-{unit,content,focused,regressions}.log`,
`build/msvc-debug/probes-{unit,content,focused,regressions}.xml`,
`build/probes-build-final.log`, `build/probes-incremental.log`,
`build/msvc-debug/probes-final-{unit,graphics}.xml`,
`build/msvc-debug/tests/vulkan-mesh-captures/irradiance-native-{before,after}.bmp`.

Ограничения slice: один regular volume, максимум 64 probes; без visibility-weighted
interpolation/relocation возможны утечки через тонкие препятствия. Support volume
не входит в кладовую за движущейся дверью. Bake предполагает статический свет и
геометрию; движение двери не меняет indirect. Debug CPU bake этой комнаты занимает
около шести минут; ускорение и multi-room GI не заявлены. Другой GPU и optimized
build в этом шаге не проверялись. G-011/H-008/H-009 сохраняют прежние статусы.

```powershell
cmake --preset msvc-debug
cmake --build --preset demo-debug --target relaycore_demo relaycore_sandbox relaycore_vulkan_mesh_tests relaycore_tests relaycore_content_validation relaycore_power_restoration_graphics relaycore_game_lifecycle -j 2
ctest --preset test-debug -R '^relaycore\.(irradiance|native)' --output-on-failure --no-tests=error --output-junit probes-unit.xml
ctest --preset validation-debug --output-on-failure --no-tests=error --output-junit probes-content.xml
ctest --preset graphics-debug -R '^graphics\.irradiance_probes$' --output-on-failure --no-tests=error --output-junit probes-focused.xml
ctest --preset graphics-debug -R '^graphics\.(vulkan_mesh|vulkan_color_baseline|hdr_pipeline|power_restoration|hdr_episode)$' --output-on-failure --no-tests=error --output-junit probes-regressions.xml
cmake --build --preset demo-debug --target relaycore_irradiance_assets -j 2
ctest --preset test-debug -R '^relaycore\.(irradiance|native)' --output-on-failure --no-tests=error --output-junit probes-final-unit.xml
ctest --preset graphics-debug -R '^graphics\.(irradiance_probes|hdr_settings|game_lifecycle)$' --output-on-failure --no-tests=error --output-junit probes-final-graphics.xml
git diff --check
```

<a id="e-010"></a>
## E-010 — общие world queries поверх AABB, N4.1

**Статус / приоритет / объём:** `done` / P2 / M. **Зависимость:** действующие AABB/query consumers и завершённые native slices N1–N3. Выполнено по поручению автора 2026-10-04.

Ввести один конкретный RelayCore-owned контракт запросов, сохранив текущую AABB реализацию. Мигрировать world blockers выстрелов, LOS, focus/interaction и collision inputs игрока/rover по небольшим шагам. Выбор actor targets и gameplay decisions остаются у текущих владельцев. Не создавать virtual backend hierarchy; raycast/sweep/overlap и masks добавлять ровно под текущие callers. Результат содержит нужные hit distance/fraction, position/normal, существующий `SurfaceMaterial` и authored/runtime identity с явным соответствием уровню. Сохранить отличия запросов к двери/акторам и существующий player spatial index.

**Начать с:** `src/relaycore/physics/collision.*`, `player_motion.*`, `src/relaycore/gameplay/combat_runtime.*`, `interaction_runtime_queries.cpp`, `src/relaygame/player_controller_motion.cpp`, `enemy_runtime.cpp` и `level_session_builder.*`; ближайшие player_motion/player_controller/combat/interaction/enemy tests.

**Готово, когда:** перечисленные world consumers используют общий контракт без повторных независимых обходов static/door blockers; движение, ближайшее попадание, LOS и focus сохраняют поведение. Проверены step/ground snap/thin-wall, закрытая/открытая/движущаяся дверь, блокирование выстрела и interaction. Authored/save formats, движение и dependencies не меняются; Jolt в этом шаге не добавляется. Ближайшие unit/runtime проверки и `git diff --check` пройдены.

**Результат 2026-10-04:** конкретный заимствующий `physics::WorldQuery` в `src/relaycore/physics/world_query.*` владеет алгоритмами raycast и прежнего AABB axis move. `world/world_collision.*` готовит typed collider records; `LevelSessionBuilder` добавляет исходный entity index для props, `GameWorldRuntime` владеет static records и обновляемыми door records. Hit содержит distance/fraction, position/normal, surface и object identity; нормаль попадания изнутри равна нулю. Combat, enemy LOS/fire, interaction focus и player/rover movement используют общий контракт. Сохранены player spatial index, step/substep/snap math, отдельный выбор actor targets и исключение closing door только при пересечении реального движущегося actor. Для rays closing door не исключается фиктивным actor в начале координат. Surface doors — Metal; actor records используются для movement, по умолчанию raycast выбирает только static/doors. General sweep/overlap, Jolt, audio occlusion и inspector picking не расширялись. Authored/save formats и manifest не менялись.

**Проверка:** MSVC Debug configure/build успешны; sandbox не видел установленный compiler, поэтому configure/build выполнены в существующем Visual Studio developer environment вне sandbox. После миграции двух оставшихся вызовов в `tests/acceptance_slice_harness.h` все выбранные targets собраны. Прошли 58 focused unit tests и отдельная rover windup regression (1/1), content 33/33, Vulkan lifecycle/episode 2/2; JUnit `build/msvc-debug/e010-{unit,enemy,content,runtime}.xml` содержит ноль failures/skips. Проверены новые hit/identity/mask/door cases, движение по thin walls/floors/ceilings, двери, LOS, combat, focus, save round trips, native_lab и pressure_transfer, reload/preview/respawn в реальном runtime. Команды:

```powershell
cmake --preset msvc-debug
cmake --build --preset demo-debug --target relaycore_demo relaycore_tests relaycore_content_validation relaycore_game_lifecycle relaycore_power_restoration_graphics -j 2
ctest --preset test-debug -R '^relaycore\.(world quer|static world query|Static props|small thresholds|player falls|jump gives|wall collision|diagonal move|noclip ignores|step-up|move_and_collide|grounded update|obstacle higher|player controller collision|combat runtime|player fire|combat threats|rover|shotgun|interaction respects|closing door|closed door|fully open door|panel focus|opened door|auto-generated usable|saved game|campaign save|version (one|two)|selected weapon|invalid save|malformed and unsupported saves|save compatibility|level session builder|disk and in-memory sessions|session validation)' --output-on-failure --no-tests=error --output-junit e010-unit.xml
ctest --preset test-debug -R '^relaycore\.nonlethal hits' --output-on-failure --no-tests=error --output-junit e010-enemy.xml
ctest --preset validation-debug --output-on-failure --no-tests=error --output-junit e010-content.xml
ctest --preset graphics-debug -R '^graphics\.(game_lifecycle|power_restoration)$' --output-on-failure --no-tests=error --output-junit e010-runtime.xml
```

Scoped clang-format check и `git diff --check` прошли; diff просмотрен. Новый human playtest, другой GPU, ASan/optimized suite и performance measurement не выполнялись. Routine build автоматически пересобрал native_lab irradiance продукт; архивы и release candidate не создавались. G-011/H-008/H-009 сохраняют статусы.

<a id="e-011"></a>
## E-011 — Jolt static world на изолированном fixture, N4.2

**Статус / приоритет / объём:** `done` / P2 / M. **Зависимость:** E-010 выполнена; runtime AABB backend остаётся принятой базой для сравнения.

Добавить утверждённый `joltphysics` по `DEPENDENCY_STACK.md` за RelayCore query contract. Начать со static boxes и одной triangle fixture с проёмом/неправильной формой; проверить rays, shape casts/overlaps и surface/layer mapping. Collision lifetime относится к loaded level: staged prepare в `LevelSessionBuilder`, activation/teardown у текущего world owner. `JPH::*` не выходят в gameplay, render, authored/save contracts. Нужные moving door blockers не означают свободную rigid-body simulation. Базовый hit/normal debug нужен для проверки fixture; итоговые editor tools относятся к E-014.

**Готово, когда:** casts корректны на известной геометрии, units/axes и query фильтры явно определены, failed prepare оставляет активную сцену, повторное создание/teardown не оставляет dangling body references. Focused query/lifetime tests и релевантная ASan проверка пройдены. Текущие игровые карты сохраняют принятый backend до E-013; controller replacement, dynamics и navmesh не входят в этот шаг. Версию/CPU build options проверять на owning milestone, не обновлять общий baseline без необходимости.

**Результат 2026-10-04:** добавлен изолированный `PhysicsWorld` за RelayCore query contract: static boxes/triangle meshes, rays, box casts/overlaps, query layers и per-triangle surface mapping. Fixture проверяет стену с проёмом, пол, попадания и normals; CLI выводит численные результаты и SVG. Metres, +Y up, right-handed axes и CCW winding заданы явно. Geometry/metadata принадлежат physics world; immutable fixture переносится из staged `LevelSession` в текущий world owner. Failed prepare сохраняет активную сцену; повторный teardown, одновременные staged/active worlds и истёкшие input spans покрыты тестами. Обычные игровые карты используют AABB; movement parity остаётся E-013.

Jolt 5.6.0#1 закреплён локальным overlay на том же release/hash, без изменения baseline; SSE2 minimum, дополнительные SSE/AVX/FMA/LZCNT/TZCNT и double precision отключены. Jolt types остаются в implementation; optimized imported config использует Release, ASan — Debug. Новые query/collision translation units исключены из unity batching, чтобы не менять прежние группы файлов.

**Проверки:** MSVC Debug build; focused unit/query/lifecycle 65/65, content 33/33, Vulkan lifecycle/episode 2/2, focused ASan 6/6; optimized unity build и focused queries/lifetime 6/6. CLI fixture exit 0; opening clear, panels/lintel hit distance 3 m, box cast 2.7 m. Scoped clang-format и diff-check прошли. JUnit: `build/msvc-debug/e011-unit.xml`, `e011-content.xml`, `e011-runtime.xml`; `build/msvc-asan/e011-asan.xml`; `build/msvc-relwithdebinfo/e011-optimized.xml`. ASan проверяет собственный adapter/lifetime, dependency DLL не инструментирована. Human playtest, другой GPU и performance не проверялись; архивы не создавались.

```powershell
cmake --build --preset demo-debug --target relaycore_physics_tests relaycore_physics_fixture relaycore_tests relaycore_content_validation relaycore_demo relaycore_game_lifecycle relaycore_power_restoration_graphics -j 1
ctest --preset test-debug -R '^relaycore\.physics\.' --output-on-failure --no-tests=error
ctest --preset validation-debug --output-on-failure --no-tests=error --output-junit e011-content.xml
ctest --preset graphics-debug -R '^graphics\.(game_lifecycle|power_restoration)$' --output-on-failure --no-tests=error --output-junit e011-runtime.xml
cmake --build --preset tests-asan --target relaycore_physics_tests -j 2
ctest --preset test-asan -R '^relaycore\.physics\.' --output-on-failure --no-tests=error --output-junit e011-asan.xml
cmake --build --preset tests-relwithdebinfo --target relaycore_physics_tests -j 2
ctest --preset test-relwithdebinfo -R '^relaycore\.physics\.' --output-on-failure --no-tests=error --output-junit e011-optimized.xml
build/msvc-debug/src/relaygame/relaycore_physics_fixture.exe build/msvc-debug/physics-fixture.svg
```

<a id="e-012"></a>
## E-012 — native collision product и build/staging, N4.3

**Статус / приоритет / объём:** `done` / P2 / M. **Зависимость:** E-011 и query/surface contract E-010 выполнены. Выполнено по поручению автора 2026-10-07.

Определить отдельный versioned `CollisionAsset` с collision geometry, bounds и surface mapping. Использовать authored или явно выбранный упрощённый source; не копировать render triangles автоматически. Зафиксировать units/axes, transforms, winding и отражённый/nonuniform scale. Compiler/runtime граница RelayCore-owned; если выбран cooked Jolt payload, совместимость compiler/backend входит в version/receipt и диагностируется при loading.

Встроить product в существующие CMake compile/receipts/staging. Явно связать model и collision; thin manifest/logical IDs вводить только если текущие declarations уже не выражают pairing/rename без дублирования. SHA256 receipts достаточно; database/daemon, BLAKE3/Zstd и общий N6 не являются prerequisites.

**Готово, когда:** повторный compile даёт одинаковые bytes, no-op build не перекомпилирует продукт; source/settings/compiler invalidation, removal и failed-update rollback проверены. Missing/stale/malformed geometry и material references дают actionable errors. Native fixture загружается из staged products без source/DCC/Jolt types в gameplay. Focused product/import/tooling/content checks пройдены; новый ZIP только по запросу.

**Результат 2026-10-07:** независимый `physics::CollisionAsset` v1 (`.rccollision`) содержит model-local triangles, bounds, per-triangle `SurfaceMaterial` и явный native model reference. Backend-independent little-endian payload не содержит Jolt cooked state. `tools/collision_compile.cpp` принимает отдельный TOML с boxes/triangles; metres, right-handed +Y up и CCW обязательны. Affine transform запекается, nonuniform scale поддерживается, отражение меняет winding. Первый source — явно упрощённый `content/collision/lab_bench.toml`: столешница и две опоры, просвет сохранён; render triangles не копируются. Формат и workflow: [COLLISION_ASSETS.md](../COLLISION_ASSETS.md).

`cmake/RelayCoreCollisionAssets.cmake`, `compile_collision_asset.cmake`, `check_collision_assets.cmake` развивают существующие manifests/receipts/staging: SHA256 source, compiler executable, compile rule, declaration, paired model product и collision product. Hash validation выполняется до изменения staging; source с сохранённым timestamp отклоняется. Bad compile сохраняет product/receipt/staged files; removed declaration убирает staged product. Package preflight учитывает весь generated manifest и проверяет collision receipts. Изолированный `relaycore_collision_fixture_assets` использует тот же synchronizer без shader/bake dependencies. `LevelSessionBuilder::build_collision_fixture` загружает staged product до activation; failure оставляет активный world. Обычные карты сохраняют AABB.

**Проверки:** serial MSVC Debug build успешен; physics/product/session 10/10 и importer/collision tooling 2/2 прошли, ноль failures/skips (`build/msvc-debug/e012-focused.xml`). В tooling проверены deterministic bytes, no-op timestamp, source/material/settings/compiler/declaration/model invalidation, removal, malformed/missing sources, pairing, degenerate geometry, corruption, rollback. Package asset preflight отдельно прошёл на isolated fixture, повреждённая коллизия отклонена, package directory/ZIP не создавались (`e012-package-preflight.xml`, 1/1). CLI на isolated и полном runtime staging: opening clear, 36 triangles, metal/tile hit distances 1.63/1.55 m и normal +Z. Scoped clang-format и `git diff --check` прошли; diff просмотрен.

```powershell
cmake --build --preset demo-debug --target relaycore_physics_tests relaycore_physics_fixture -j 1
ctest --preset test-debug -R '^relaycore\.(physics\.|tooling\.(collision_assets|model_assets)$)' --output-on-failure --no-tests=error --output-junit e012-focused.xml
ctest --preset test-debug -R '^relaycore\.tooling\.collision_assets$' --output-on-failure --no-tests=error --output-junit e012-package-preflight.xml
build/msvc-debug/src/relaygame/relaycore_physics_fixture.exe --collision build/msvc-debug/physics-fixture/assets
build/msvc-debug/src/relaygame/relaycore_physics_fixture.exe --collision build/msvc-debug/src/relaygame/assets
```

Sandbox не видел установленный MSVC/Git; успешные build/tests выполнены вне sandbox в VS developer environment. Попытки build с demo/content dependencies остановлены на длительном прежнем irradiance bake; одновременный bake удерживал DLL и помешал copy при link fixture. После выделения isolated staging и serial build focused checks успешны. Полный runtime staging проверен отдельным вызовом существующего `sync_runtime_assets.cmake` с generated/runtime-assets.txt, актуальными collision receipts и сохранённым probe product: lighting inputs не менялись. Preflight на старом Debug runtime отклонён из-за четырёх прежних вне-manifest `rc022_*_retuned_v2/v3` config/level captures; эти пользовательские generated files сохранены. Полные content/graphics, ASan/optimized, human playtest и performance не проверялись; dependency baseline/VERSION не менялись, архивы не создавались. Следующая задача — E-013; G-011/H-008/H-009 сохраняют статусы.

<a id="e-013"></a>
## E-013 — mesh-world movement/query parity и lifecycle, N4.4

**Статус / приоритет / объём:** `done` / P2 / M. **Зависимость:** E-011/E-012 выполнены.

Подключить mesh-world к основным consumers на одном fixture/уровне. Сначала зафиксировать текущие acceleration/friction/air movement/jump/step/ground probe/snap и fixed 120 Hz на существующих fixtures. Geometry/player collider policy описать явно; `CharacterVirtual` выбирать только если текущий movement solver требует этого и сравнение сохраняет game feel. Crouch и новое поведение склонов не являются автоматической backend parity.

**Готово, когда:** movement fixtures сохраняют ожидаемый результат; native проём/неправильная форма корректны для движения, shots и LOS. Door blocker transforms обновляются в определённом simulation order до запросов, reopen-on-overlap/trigger entry и focus сохранены. Проверены death/respawn, snapshot/disk continue, level transition, editor preview, reload rollback и teardown. Исходные карты проходят затронутые content/lifecycle regressions и реальный проход; расхождения movement явно рассмотрены до переключения backend. Скорость не объявлять улучшенной без измерения.

**Результат 2026-10-07:** `prop_static.collision_asset` явно связывает native model со staged collision product; AABB collision fields с ним несовместимы. Builder проверяет pairing/geometry, запекает instance transform и готовит immutable world до activation. Controller заимствует world у сессии; movement, shots, rover LOS/movement и focus используют общий query contract. Spawn/entry пересечения проверяются. Карты без нового свойства сохраняют AABB. Shared test fixture масштабирует bench по Y для standing clearance; игровая карта не добавлена.

До подключения пройдены 25 baseline checks. Прямой sweep боксов изменял air acceleration у стены из-за отличия contact skin от прежнего endpoint epsilon. Поэтому boxes сохраняют axis clipping, mesh использует box sweep; четыре 360-tick trajectories требуют точного равенства position/velocity/grounded. Mesh tests покрывают opening, thin panels, floor/ceiling, step, jump, probe/snap. Geometry/player policy и сохранённые door phases: [COLLISION_ASSETS.md](../COLLISION_ASSETS.md#authored-placement-and-movement). CharacterVirtual, crouch, slopes и dynamics не вводились.

**Проверки:** Debug build physics/game_lifecycle/content_validation/tests/demo успешен; 120 выбранных unit regressions, 31 physics и 33 content checks прошли. Финальный native/lifecycle прогон — 4/4: runtime движение через просвет из восстановленной скорости, GPU rendering, snapshot/disk continue, editor preview, transition, malformed config/missing collision reload rollback/recovery, death/continue/respawn и teardown. ASan physics — 31/31. Отдельный native irradiance fingerprint/staleness check — 1/1.

```powershell
cmake --build --preset demo-debug --target relaycore_game_lifecycle relaycore_content_validation relaycore_tests relaycore_demo -j 1
ctest --preset test-debug -R '^(relaycore\.physics\.|validation\.|graphics\.game_lifecycle$|relaycore\..*(world quer|player|movement|step|ground|wall|floor|ceiling|jump|rover|combat|turret|door|trigger|usable|save|snapshot|editor|level session|prop|fixed simulation))' --output-on-failure --no-tests=error --output-junit e013-runtime.xml
ctest --preset test-debug -R '^(graphics\.game_lifecycle$|relaycore\.physics\.native)' --output-on-failure --no-tests=error --output-junit e013-lifecycle.xml
ctest --preset test-debug -R '^relaycore\.native irradiance products reject stale geometry lights and settings in either display mode$' --output-on-failure --no-tests=error --output-junit e013-probe-reuse.xml
cmake --build --preset demo-asan --target relaycore_physics_tests -j 2
ctest --preset test-asan -R '^relaycore\.physics\.' --output-on-failure --no-tests=error --output-junit e013-physics.xml
```

Evidence: `build/msvc-debug/e013-before.xml`, `e013-runtime.xml` (184 passed, первый lifecycle fixture setup failed), финальные `e013-lifecycle.xml`, `e013-probe-reuse.xml`, `tests/native_collision_traversal.bmp`; `build/msvc-asan/e013-physics.xml`. Проверки выполнены вне sandbox в VS developer environment. Прежний native_lab rcprobe переиспользован при неизменных lighting inputs; fingerprint проверен в обоих display modes. Повторный bake остановлен, CLion/system CMake command mismatch и два output aliases исправлены configure/Ninja restat; DLL copy/discovery race устранён serial link. Optimized/full graphics suite, человеческий проход и performance не проверялись. VERSION/dependencies не менялись, ZIP не создавались. E-014 ready; G-011/H-008/H-009 сохраняют статусы.

<a id="e-014"></a>
## E-014 — collision authoring/debug и asset inspection, N4.5

**Статус / приоритет / объём:** `done` / P2 / S–M. **Зависимость:** E-012/E-013 выполнены; базовая диагностика доступна уже в E-011.

Расширить существующий editor/inspector: render/collision overlay, ray/shape hit и normal, surface/layer, выбранный collision объект и authored identity. Показать source/product/bounds/receipt version и ошибки pairing/staleness. Не создавать отдельный physics editor. Typed property schema вводить локально только при подтверждённой дублирующейся валидации/controls новых collision полей; общая reflection/schema миграция не входит в ticket.

**Готово, когда:** известный проём и неверно назначенная collision/surface видны и диагностируются; editor save/undo/preview/reload сохраняют product references. Проверены targeted editor/content tests и просмотр overlay на fixture; bake/lighting не перезапускаются без изменения их inputs.

**Выполнено 2026-10-07:** в существующую мастерскую добавлены выбор native collision product и взаимно исключающий AABB, проверка pairing до изменения документа, undo/redo/save/reload. Overlay рисует boxes и transformed mesh triangles поверх render scene, выделяет выбранный collider и поверхности; ray и box sweep показывают hit/normal/surface/layer/authored identity. Выбор щелчком использует collision geometry и сохраняет реальный проём. При невалидном edit устаревший collision preview выключается. Gameplay Inspector показывает native mesh hits и восстанавливает pin по authored source после reload.

Для выбранного prop доступны product/model/world bounds и read-only проверка build receipt: source, version, SHA-256 source/compiler/rule/declaration/model/product, staged collision и paired model. Использован текущий CMake checker, без второго hashing/receipt формата; проверка запускается по кнопке и требует developer build/checkout. Runtime geometry не требует source/CMake. Отдельный physics editor, reflection/schema framework и новые зависимости не добавлялись. Workflow — [COLLISION_ASSETS.md](../COLLISION_ASSETS.md#editor-and-inspection).

**Проверки:** Debug configure и build physics/game_lifecycle/tests/content_validation/demo успешны. Финальный targeted прогон — 106/106: 38 unit, 33 physics, 33 content, tooling и реальный SDL/Vulkan lifecycle. Новые tests проверяют opening, mesh bounds, metal/tile, normal/layer/authored source, pin restoration, shape hit, atomic assignment/pairing errors и undo/save/reload. Tooling проверяет receipt inspection, неизвестный product, timestamp-preserving stale source и повреждённую staged paired model. Lifecycle проверяет collision picking и сохранение native references; просмотрены GPU captures opening/support/selected.

```powershell
cmake --build --preset demo-debug --target relaycore_physics_tests relaycore_irradiance_bake -j 1
cmake --build --preset demo-debug --target relaycore_game_lifecycle relaycore_tests relaycore_content_validation relaycore_demo -j 1
ctest --preset test-debug -R '^(relaycore\.physics\.|relaycore\.tooling\.collision_assets$|relaycore\..*(editor|inspector|level session|prop|native irradiance products reject stale)|validation\.|graphics\.game_lifecycle$)' --output-on-failure --no-tests=error --output-junit e014-runtime.xml
```

Evidence: `build/msvc-debug/e014-runtime.xml`, focused `e014-focused.xml`, `e014-tooling.xml`; `tests/editor_collision_opening.bmp`, `editor_collision_support.bmp`, `editor_collision_selected.bmp`. Проверки выполнены в VS developer environment вне sandbox. Прежний native_lab rcprobe переиспользован при неизменных lighting inputs через Ninja restat; SHA-256 `3FFF895E93CB32BABB7A2F3B9F166A26C9BDB69F8A25E3ACFD178DB7E5E7FD5B` сохранён, fingerprint/staleness regression прошёл. Bake и ZIP не запускались. ASan/optimized/full graphics suite, человеческий проход и performance в E-014 не проверялись. G-012 ready; G-011/H-008/H-009 сохраняют статусы.

<a id="e-015"></a>
## E-015 — surface-aware impact feedback по потребности, N5

**Статус / приоритет / объём:** `done` / P2 / S–M. **Основание открытия 2026-10-07:** автор поручил дальнейшую разработку при отложенных внешних проверках. Consumer — metal/concrete укрытия `bench_relay`, оба оружия; исходный fire result терял surface semantics, отдельного world-impact cue не было.

Связать существующий `SurfaceMaterial` query hit с минимальным нужным impact sound/эффектом, например металл и бетон. Decals/particles/material maps добавлять только под выбранный результат; физика возвращает данные, game/audio/render владельцы выбирают feedback. Проверить occlusion/nearest hit, surface mapping, bounded effect lifetime и audio/visual fixture. Новый universal effects framework не нужен.

Выбранный slice: два коротких original mono PCM16 cues — металл и общий твёрдый материал. Сохранить полный optional world hit в результате каждого луча, исключить actor hits/промах/невыстрел. Game feedback выбирает ближайшее попадание каждого семейства; дробь создаёт максимум два world cues на выстрел. Miniaudio воспроизводит их из hit position с distance attenuation, переиспользуя по одному cached voice на путь; cues заранее декодируются при activation. Новых authored knobs, форматов и dependencies нет. Glass/breakage, decals, particles и геометрическая акустика — вне этого slice.

**Результат:** per-ray `world_impact` сохраняет hit semantics, actor hit не создаёт world cue. В `player_feedback` ограниченный выбор ближайших hard/metal hits; `AudioSystem::play_one_shot` принимает optional world position и переключает spatialization при повторном использовании voice. Generator `scripts/build-combat-audio.py --impacts-only` создаёт только `assets/audio/combat/impact_hard.wav` (0,11 с) и `impact_metal.wav` (0,19 с), mono PCM16/44100 Hz. Повторный запуск сохранил SHA-256; staged Debug WAV совпадают с source. Успешно выполнены tests дверей, ближайшего world hit, native mesh surface/normal/identity, actor occlusion, дроби и cooldown/miss. Lifecycle fixture проверил реальное событие mouse fire → world hit → нужный audio cue для обоих семейств. Audio engine и WAV decoder запускались; субъективная слышимость/баланс не проверялись. Общие команды и evidence — в E-017 ниже.

**Дополнение 2026-10-13 по запросу автора — следы пуль и дроби:** game runtime сохраняет каждый world hit, renderer размещает плоскую отметину по его нормали: тёмное ядро и неровный край, отдельный вариант для metal. Радиус пистолетного следа 0,032 м, дробины 0,014 м; дробовик оставляет до семи отдельных отметин. Следы не отбрасывают тень, на дверях учитывают их текущий сдвиг. Максимум 256 следов, старейшие вытесняются; они остаются после shot trace, очищаются при загрузке уровня/восстановлении snapshot и не входят в save. Новых ассетов, форматов и зависимостей нет.

Проверка: `cmake --build --preset demo-dev --target relaycore_demo relaycore_content_validation relaycore_power_restoration_graphics -j 2` — успешно. `ctest --preset validation-dev -R 'bullet and pellet|weapon_impacts|bench relay' --output-on-failure --no-tests=error` — 8/8 Passed, без Skipped. Runtime regression проверяет hit position/normal, cooldown, семь дробин, ceiling, сохранение после trace, лимит и reset. Graphics fixtures сравнивают кадр до/после выстрелов и сохраняют `build/msvc-dev/tests/power-captures/impact-marks-{sdr,hdr}.bmp`; оба кадра просмотрены, крупный пистолетный след и семь мелких отметин видны на стене. Это автоматическая техническая проверка Development Vulkan, без validation layers и без ручного игрового прогона.

<a id="e-016"></a>
## E-016 — обход препятствий rover под встречи главы

**Статус / приоритет / объём:** `done` / P2 / M–L, ограниченная техническая реализация G-019-C. Fixture воспроизводит остановку прямого pursuit перед шкафом и успешный обход того же укрытия с authored route points. В главе используются плоские маршруты мастерской, архива и лабораторного крыла, максимум 16 точек на route; связи проверяют footprint, опору и двери через текущий WorldQuery. Поиск маршрута ограничен этим encounter authoring, сохраняются прежние collider/скорость/attack timers. Закрытая дверь, открытие двери и недоступная высота проверены; transient route пересчитывается после restore. Это не native navmesh/автоматический обход любой геометрии: owning Recast/Detour milestone не открыт. Прежние карты без route сохраняют direct pursuit; G-013 не потребовал изменений. Evidence — checkpoint C ниже, человеческая ценность встреч остаётся в G-019/G-010.

Зафиксировать fixture: rover увидел игрока, путь огибает одно статическое укрытие, прямая перекрыта; отдельно закрытая дверь и недостижимая позиция. Выбрать минимальную устойчивую навигацию по требованиям этого участка. Если нужен navmesh, открыть owning milestone Recast/Detour по dependency/architecture reference; geometry, agents, products и runtime ownership определить до интеграции. JPH/Detour types не выходят в gameplay/save contracts. Не вводить универсальное поведение AI, новые состояния врагов или динамическую перестройку всей карты без consumer.

**Техническая приёмка:** rover обходит доступное укрытие, сохраняет принятые скорость/windup/recovery и collision; не проходит закрытую дверь, не зацикливается на недостижимой цели. LOS и hit occlusion остаются world-query задачей. Повтор встречи, respawn, snapshot, disk continue и editor/session replacement восстанавливают согласованное поведение; transient path можно пересчитать из восстановленного состояния. Проверки — fixture, ближайшие enemy/movement/save, затем consumer G-013. Сложность и стоимость replanning измерить до оптимизаций.

<a id="e-017"></a>
## E-017 — переиспользование актуальных irradiance products

**Статус / приоритет / объём:** `done` / P2 / S. Открыт при проверке E-015: изменение audio/combat перелинковало общий baker и запустило bake всех трёх карт. `bench_relay` занял около 202 секунд; оставшиеся повторные bake прерваны. Все Debug/RelWithDebInfo model products совпали побайтно, готовый optimized `bench_relay.rcprobe` совпал с новым Debug по SHA-256. Готовые native_lab/occult products переиспользованы для дальнейшей проверки.

Существующий baker перед транспортом света читает текущий product и проверяет ту же сигнатуру и grid settings, что runtime loader. Совпадение сохраняет bytes, несовпадение запускает обычный bake; malformed product остаётся диагностируемой ошибкой. Ревизия transport/sampling входит в сигнатуру отдельно от file version; обе исходно равны 1, текущие fingerprints/format не меняются. При изменении bake semantics необходимо повысить bake revision. CMake dependencies, presets, receipts и authored inputs сохраняются.

**Техническая приёмка:** current product не пересчитывается и не переписывается; geometry/light/material/grid/rays меняют fingerprint, stale inputs пересчитываются; повреждённые данные не принимаются как cache hit. Проверить deterministic irradiance и runtime staleness cases, маленький CLI fixture missing → baked → reused → changed inputs → baked → malformed failure; текущие три карты должны пройти runtime loading. Это ускорение workflow на подтверждённом случае, не заявление о runtime FPS.

**Результат и проверки E-015/E-017, 2026-10-07:** Debug targets ниже собраны в VS x64 environment с cache-compatible `VCPKG_ROOT`. Baker переиспользовал все три product с прежними signatures: native_lab `14886341886457994988`, bench_relay `14550697581208431987`, occult_lab_b17 `11698937278769134311`. Соответствующие logged check/preparation интервалы — примерно 0,19 / 0,73 / 5,69 с; полный bench bake выше — отдельный фактический запуск, это не benchmark runtime. Следующая такая же Debug build выполнила только три staging utility steps, bake не назначался.

```powershell
cmake --build --preset tests-debug --target relaycore_tests relaycore_audio_lifetime relaycore_game_lifecycle relaycore_content_validation relaycore_demo -j 2
cmake --build --preset demo-relwithdebinfo -j 2
ctest --test-dir build/msvc-debug -R '^relaycore\.(combat|player fire|shotgun|rover|nonlethal|weapon impacts|audio|irradiance|native irradiance|physics\.native opening|tooling\.irradiance_assets)|^validation\.|^graphics\.game_lifecycle$' --output-on-failure --no-tests=error --output-junit e015-e017-checks.xml
ctest --test-dir build/msvc-debug -R '^relaycore\.tooling\.irradiance_assets$' --output-on-failure --no-tests=error --output-junit e017-tooling.xml
git diff --check
```

Итог по 62 различным cases: unit **21/21**, content **37/37**, native query **1/1**, audio/lifecycle **2/2**, tooling fixture **1/1**; пропусков нет. Исходный combined JUnit содержит 61 pass и один failure ожидания текста диагностики в новом fixture: loader правильно отказал с `invalid irradiance product size`, тест ожидал `truncated irradiance product`. Исправлено только ожидание, final `e017-tooling.xml` — 1/1. Lifecycle исполнялся с Vulkan `validation=true`; новый input/audio fixture выполнен. Обычная RelWithDebInfo demo собрана, все три optimized probes тоже переиспользованы без пересчёта; optimized runtime отдельно не запускался. Source formatting и diff-check прошли. Проверены 55 локальных ссылок двух plan documents. ZIP, ASan, performance capture, внешний playtest и другой ПК не запускались.

<a id="e-018"></a>
## E-018 — подготовка GPU-ресурсов до первого игрового кадра

**Статус / приоритет / объём:** `done` / P2 / M. **Зависимость:** G-015 технически проверен; актуальный before/after снят 2026-10-07. Отдельный engine consumer — подготовка и повтор новой игровой сессии `pressure_transfer`.

**Основание:** Tracy G-014 показывает максимальный кадр index 0 во всех восьми состояниях: около 80 мс first-use и 13–19 мс последующих сессий. Mesh/texture uploads и upload waits приходятся на этот кадр; GPU scene p99 ≤0,293 мс, queries/frame mean ≤0,00184 мс. Это существующий расход пути подготовки ресурсов, не доказанная регрессия от одной модели. Точные границы/inputs — в [отчёте G-014](../profiling/G-014-2026-10-07.md).

Начать с текущих PreparedWorldSceneData/activation и render-owned mesh/texture acquisition. Цель — выполнить необходимые uploads до первого игрового кадра, сохраняя явные ожидания и прежнее владение; время не скрывать и отдельно учитывать loading/transition. Не вводить глобальный asset catalog, render graph, frames-in-flight или новый job/cache framework. Постоянный residency/cache допускается только после доказанного lifetime/invalidation решения; сначала проверить более локальный перенос работы.

**Техническая приёмка:** тот же optimized workload и Tracy before/after отделяют loading, первый кадр, GPU/upload/wait и warm states. Нет missing first-frame resources, stale handles, роста ресурсов при повторных session/menu/editor/failed-prepare rollback. Affected lifetime/graphics/validation checks исполняются без skips; общий startup/loading cost и цена памяти явно отражены. Не заявлять уменьшение полного времени загрузки только потому, что upload перенесён между фазами. H-008 непрерывного эпизода и другой ПК остаются отдельной приёмкой.

**Результат E-018, 2026-10-07:** `WorldSceneRenderer` перечисляет resources всех chunks/props/состояний/viewmodel/FX, renderer выполняет acquisition/uploads/waits до установки сессии, editor rebuild и commit reload/HDR backend. Существующие weak CPU identities, renderer ownership, rollback и очистка expired GPU entries сохранены. Измеренный промежуточный capture обнаружил 19 лишних texture uploads: shadow-caster preparation создавала материалы, хотя opaque depth passes используют только mesh buffers. Финальный shadow preparation готовит только геометрию; новых scheduling/residency frameworks нет.

Сопоставимый optimized workload: 14 161 before / 14 372 final CPU frames. В первом кадре всех восьми состояний и во всех warm frames — 0 mesh/texture uploads и 0 upload waits. Первый process first frame 122,943 → 13,638 мс; последующие session first frames 15,444–19,060 → 2,000–3,633 мс. Loading вырос: full resource set готовится раньше; total loading speedup не заявляется. VMA fixture добавляет 4,996 MiB относительно первого lazy render, затем три повтора сохраняют 323 allocations / 123 730 688 bytes без накопления. Pixel comparison и partial-failure cleanup прошли. Полные settings/intervals/GPU/loading/memory/identities — [отчёт E-018](../profiling/E-018-2026-10-07.md).

Проверки: Debug 36/36 targeted unit/content/graphics; после финальной shadow-material правки 6/6 affected graphics с validation. Optimized final — 14/14 pressure content/resource/shadow/lifecycle/HDR/bench/pressure без failures/skips. Check Map `valid=true`, warnings=[]; source и staged map hashes совпадают; обычная optimized игра обновлена. Дополнительный общий `graphics.vulkan_mesh` имеет прежнее расхождение `mesh-reload-0`, воспроизведённое на исходном backend из HEAD с теми же assets; baselines не ослаблялись и полный graphics suite не объявляется зелёным. Подробности и команды в отчёте. Человеческие G-011–G-015 и H-008/другой ПК остаются открытыми.
