# RelayCore — зависимости и границы интеграции

Открывать при изменении зависимости или выборе средства для конкретной подсистемы. Канонический состав устанавливаемых библиотек/фич задают [vcpkg.json](../vcpkg.json), [vcpkg-configuration.json](../vcpkg-configuration.json) и [overlays](../vcpkg-overlays/). Очередь работ определяет [roadmap](PLAYABLE_SLICE_ROADMAP.md).

## Политика

- vcpkg manifest mode, проверяемый `builtin-baseline`, pinned overlay при подтверждённой необходимости. Host tool и runtime dependency имеют различные обязанности.
- Библиотека добавляется вместе с кодом, который её использует. Выбор предпочтительного кандидата в этом документе не добавляет новую задачу или обязательство.
- Типы внешней реализации остаются за границей владельца, кроме осознанных общепроектных типов (например GLM). Библиотека обслуживает нужную операцию, собственные правила игры остаются у RelayCore.
- Изменение baseline отдельно от функциональной миграции. Стабильные версии, закреплённые хешем; без unpinned FetchContent, случайной системной установки или upstream HEAD. Отклонения требуют конкретного блокера.
- Профили до и после обновления сравнимы при одинаковом инструментарии/настройках. При существенном обновлении начать новый baseline.
- При новой библиотеке проверить лицензию, exact source/pin, configure/build используемого Windows/MSVC preset, целевые tests/runtime, изменение runtime DLL/размера при необходимости и устранение заменённого пути. Владелец фиксирует результат в задаче. Обычные проверки описаны в [DEVELOPMENT](DEVELOPMENT.md#узкие-проверки).

## Действующий состав

| Ответственность | Библиотека и контракт |
| --- | --- |
| Platform, window, input, Vulkan surface | SDL3 со включённым `vulkan`. |
| GPU | Direct Vulkan 1.4 и обычный loader, vk-bootstrap для device/WSI, VMA для размещения/учёта memory. [Device/lifetime contract](ARCHITECTURE.md#graphics-backend-direction). |
| Shaders | Slang host compiler → SPIR-V при сборке; Vulkan validation layers и RenderDoc — dev tools. |
| Math, config, logging | GLM, toml++, spdlog; TOML — authored/config/save data. |
| Sound | miniaudio playback/mixer; spatial cues и смысл событий задаёт игра. |
| UI | RmlUi 6.3 + FreeType, официальный SDL adapter с MIT notice в `extern/rmlui` и собственная renderer-owned Vulkan integration; ImGui + SDL3/Vulkan — developer tools. Lua/SVG/Lottie и upstream demo render backend не включены. [Действующий UI contract](ARCHITECTURE.md#player-ui-ownership-rmlui-63). |
| Physics | Jolt за PhysicsWorld/WorldQuery, static collision. |
| DCC model interchange | fastgltf, offline GLB import, [native model contract](MODEL_ASSETS.md). |
| Verification | doctest; Tracy CPU/GPU profiling, Vulkan validation, RenderDoc inspection. |

### Manifest refresh for H-008 (2026-12-17)

[Baseline](https://github.com/microsoft/vcpkg/commit/128b6e2fda15c95abecae4d5185bdb97510e2903) обновил десять прямых зависимостей с теми же manifest features. Разрешённые версии на x64-windows зафиксированы для этого замера.

| Area | Updated | Unchanged |
| --- | --- | --- |
| Profiling and tests | [Tracy 0.15.0](https://github.com/wolfpld/tracy/releases/tag/v0.15.0) | doctest 2.5.3 |
| Window, audio and UI | SDL3 3.4.22, miniaudio 0.11.26, ImGui 1.93.1 | RmlUi 6.3 |
| Vulkan | vk-bootstrap 1.4.363, Vulkan Memory Allocator 3.5.0, host Slang 2026.24.1 | |
| World and tools | [Jolt 5.7.0](https://github.com/jrouwe/JoltPhysics/releases/tag/v5.7.0), fastgltf 1.0.2, toml++ 3.5.1 | GLM 1.0.3, spdlog 1.17.0#1 |

Vulkan headers/loader 1.4.363.0. Использовать соответствующий [Tracy](DEVELOPMENT.md#профилирование).

Проверка 2026-12-17, MSVC 14.52, `msvc-dev`: игра, containment profiler, mesh tests, audio lifetime, game lifecycle, physics и model/collision asset fixtures. Из 38 CTest cases 36 прошли сразу. Две ошибки исправлены копированием всех объявленных входных ресурсов collision fixture и допустимым roundoff менее 1 μm для контакта одного weapon trace из лучей разных длин. Object kind, surface и normal остались точными проверками. Повтор обеих ошибок успешен, четыре reader выполняют 4000 ray/cast/overlap sequences на одном static mesh. Локальные логи — `build/h008-dec17/{deps-check,collision2,query}.log`. Полная карточка [H-008](tickets/H-008.md).

## 4. Physics — Jolt Physics

[Overlay](../vcpkg-overlays/joltphysics/portfile.cmake) и [manifest](../vcpkg-overlays/joltphysics/vcpkg.json) закрепляют 5.7.0 (upstream SHA512), сохраняя x64 SSE2 floor: отключены SSE4.1/4.2, AVX/AVX2/AVX512, FMA/F16C/LZCNT/TZCNT. Single precision, shared DLL, dynamic MSVC CRT, CPU compute, object streams включены. Опциональные profiler/RTTI/debug renderer выключены.

Jolt static world публикуется целиком. Ray, box cast и overlap используют non-locking narrow phase и обращаются к идентификаторам тел в том же неизменяемом мире. Будущая мутация/симуляция потребует пересмотра обоих путей до совмещения с readers. JPH types остаются внутри реализации PhysicsWorld. [Collision owner](COLLISION_ASSETS.md) фиксирует размещение, движение и gameplay masks/surfaces. Использовать Jolt для динамики только при реальном игровом потребителе, CharacterVirtual требует movement parity прежде, чем менять управление.

## 13. Staged vcpkg manifest policy

Потенциальные зависимости ниже закрепляют назначение и интеграционные ограничения. Точные версии и необходимость проверяются при появлении потребителя.

| Направление | Предпочтительное решение | Когда пересмотреть |
| --- | --- | --- |
| Offline mesh processing | [meshoptimizer](https://github.com/zeux/meshoptimizer) | Когда модели требуют измеренной оптимизации геометрии, LOD или формата mesh compression. |
| Texture products | [KTX2/libktx](https://github.com/KhronosGroup/KTX-Software) | См. специализированный контракт ниже. |
| Compiled assets | [BLAKE3](https://github.com/BLAKE3-team/BLAKE3), [zstd](https://github.com/facebook/zstd) | BLAKE3 предпочтителен для общего content fingerprint, если существующих SHA256/receipts недостаточно. Zstd только при измеренной выгоде I/O/storage для соответствующего продукта, не для уже сжатых payloads. |
| Navigation | [Recast + Detour](https://github.com/recastnavigation/recastnavigation) | Recast — offline navmesh по нативной walkable geometry, Detour — runtime queries через RelayCore results. Tile Cache/Crowd только при требовании динамики/streaming. Проверить актуальность порта, при необходимости закрепить overlay. |
| Spatial acoustics | [Steam Audio](https://valvesoftware.github.io/steam-audio/) поверх miniaudio | После зрелой arbitrary geometry/material audio semantics и слышимого целевого сценария с performance budget. Сохранить playback/mixer и game events. Закрепить релиз в отдельной интеграции. |
| Skeletal animation | Оценить [ozz-animation](https://github.com/guillaumeblanc/ozz-animation) | При первом требуемом наборе анимаций сравнить с минимальным своим runtime. Skeleton/model/animation IDs и game state принадлежат RelayCore. Интегрировать через проверяемый pinned механизм. |

## 7. Texture products — KTX2/libktx

KTX2 — предпочтительный формат при доказанной потребности mip chains, BC compression, normal/data textures, cubemaps/arrays и HDR products. Начинать с базового `ktx`, сохраняя ответственность Vulkan image allocation и submission у renderer. `ktx[vulkan]` допустим при полезном renderer-owned adapter с той же границей. Встроенный Zstandard для supercompression KTX не определяет архитектуру других продуктов. Учитывать VRAM/I/O и качество на реальной сцене, сохранять линейные данные и sRGB metadata. Действующие текстуры и модели описаны в [MODEL_ASSETS](MODEL_ASSETS.md).

## Отложенные альтернативы

Решения прежних обзоров сохраняются до новых аргументированных потребностей.

| Library/approach | Current decision |
| --- | --- |
| GLFW, SDL_GPU | Platform SDL3 и direct Vulkan уже решают эти задачи. |
| OpenAL Soft, FMOD/Wwise | miniaudio закрывает действующий playback/mixer и сохраняет простое развёртывание. |
| Bullet/PhysX | Jolt выбран фундаментом physics. |
| Assimp, Draco | glTF/fastgltf — основной путь авторинга. Draco требует реального импортируемого материала. |
| volk, Vulkan-Hpp | Обычный Vulkan loader, raw handles с явными RAII owners. Пересматривать loader отдельно. |
| shaderc/glslang, SPIRV-Reflect | Slang compiler и его reflection при потребности. |
| EnTT/Flecs, job-system libraries, allocators, generic render graphs | Новая ECS/общая job infrastructure/memory allocator/render graph требуют конкретной задачи и evidence (в том числе профиль, если мотив — производительность). |
| FlatBuffers/Cap'n Proto/cereal | Сначала определить необходимые versioned product semantics и стоимость поддержки. |

История миграции Vulkan и прежних версий сохранена в [отчётах renderer](renderer/), [history](history/) и Git. Точные API выборов проверяются по установленным заголовкам выбранной версии.
