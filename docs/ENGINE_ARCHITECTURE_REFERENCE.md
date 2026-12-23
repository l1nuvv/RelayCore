# RelayCore — границы развития движка

Этот документ определяет архитектурные ограничения при расширении возможностей игры. Реализованные runtime-контракты находятся в [ARCHITECTURE](ARCHITECTURE.md), [RENDERING](RENDERING.md), [MODEL_ASSETS](MODEL_ASSETS.md) и [COLLISION_ASSETS](COLLISION_ASSETS.md). Очередь, критерии приёмки и зависимости между работами принадлежат [roadmap](PLAYABLE_SLICE_ROADMAP.md).

## Направление

- RelayCore развивает собственную игру и нативные возможности indoor FPS. GoldSrc — ориентир ощущений от FPS и читаемости помещений. Source 1 — пример сущностей, связей и поверхностей. Source 2 — ориентир возможностей авторинга и представления сложного мира.
- Код движка владеет платформой, рендерингом, загрузкой нативных ресурсов, геометрическими запросами и общими механизмами. Кампания, тактика врагов, правила оружия и миссий принадлежат игре. Сохранять существующие границы и расширять их под конкретный используемый сценарий.
- Данные представления извлекаются из уровня и runtime state. Backend рендера управляет Vulkan, синхронизацией, дескрипторами и GPU memory. Игровой код описывает материалы, пространственные объекты и эффекты через CPU-side contracts.
- Старые blockout/OBJ paths и простая AABB-коллизия остаются частью нативной игры. Замена допустима после проверки реального контента, сохранения управления и требуемой совместимости.
- Подбор библиотек и воспроизводимые зависимости определяет [DEPENDENCY_STACK](DEPENDENCY_STACK.md).

## 7. Asset pipeline contract

```text
Авторинг / обменные форматы
          ↓ offline import / validation
Версионированные runtime products + provenance/receipts
          ↓ runtime loader
Проверенные CPU data
          ↓ prepared session / renderer upload / physics world
```

- Open source/third-party инструменты компиляции изолированы от обязательных зависимостей игры. GLB обрабатывается в инструменте импорта fastgltf, рендер получает нативные модели.
- Стабильная логическая идентичность ресурсов отделена от SHA-256/content digest, runtime indices и адресов памяти. Product version выражает семантику и совместимость, а build receipt фиксирует зависимости, входы и актуальность продукта.
- Форматы должны быть детерминированны, иметь проверяемые версии, bounds и ошибки загрузки. Производные tangents, LOD, mip и компрессия по возможности вычисляются offline, когда есть подтверждённая потребность. Метаданные стороннего формата попадают в runtime API только при наличии собственной игровой семантики.
- Код уровня и редактора использует читаемые authored data. Нативный runtime product отделяет данные ресурсов от размещения и состояния экземпляров; сериализованные Vulkan/Jolt handles не являются продуктами или прогрессом.
- [Модельный контракт и staging](MODEL_ASSETS.md) и [коллизия](COLLISION_ASSETS.md) описывают действующий формат, выбор material paths, размеры и авторинг. Схема потенциального общего компилятора не заменяет эти контракты до появления необходимого потребителя.

## 8. Capability targets

| Направление | Действующая опора | Граница расширения |
| --- | --- | --- |
| Model/mesh/material | Нативные индексы, normals/tangents, UV, submeshes, PBR и emissive; GLB → .rcmodel | UV для lightmaps, LOD, vertex color, alpha/cutoff/two-sided, скелеты лишь при потребности проверяемого контента. |
| Lighting/environment | Linear HDR/SDR paths, локальные/направленные источники и тени, baked SH irradiance, ограниченный static reflection probe | Дополнительные lightmaps, probes, sky/fog и динамические отражения меняют renderer-owned контракт, проверяются на authored сцене. |
| Collision/physics | Независимый static mesh product + box path, WorldQuery | Добавлять convex/динамику под игровые взаимодействия. Управление игроком и правила поверхностей сохраняют проверяемые семантики. |
| AI/navigation | Авторские точки/маршруты, проходы/LOS через WorldQuery | При потребности произвольной геометрии строить navmesh из нативной проходимой коллизии, runtime path через собственные query results. |
| Animation/FX/audio | Авторские модели, procedural poses, gameplay effects, miniaudio cues/loops | При необходимости skeletal animation, particles и geometry-aware acoustics получают общие нативные контракты; не импортировать целые сторонние runtime graphs. |
| Большие сцены | Native blockout/static props, renderer culling и instancing | Spatial chunking/streaming, visibility и дополнительные GPU techniques требуют измеренного bottleneck и карты, на которой эффект проверяется. |

## 9. Source 2 importer boundary

Сохранённое долгосрочное направление из первоначального архитектурного решения — воспроизводимый импорт репрезентативной карты Source 2 / CS2 в обычный уровень RelayCore. Выбор конкретной карты и выпуск этой возможности зависят от roadmap и решения автора. Импортёр применяется offline, а поддержанные возможности используются и нативными картами игры.

```text
Разрешённые VPK / compiled resources
          ↓ extractor (например VRF, изолированное tooling)
RelayCore-oriented intermediate data
          ↓ native asset tools / validation
Native level + runtime products + import report
```

- Traversal зависимостей карты, meshes/models/instances, перевод materials/textures, независимой collision geometry, lights/probes/environment и entity metadata. Visibility/navigation могут быть данными для проверки, если из нативной геометрии строится собственное представление.
- VRF на C#/.NET допустим в offline tooling. Запуск игры остаётся C++ и работает на собственных форматах.
- Каждый импортируемый ресурс получает результат `exact`, `approximated` или `unsupported`. Неизвестные сущности фиксируются отдельно. Переиспользовать общую нативную семантику при обоснованном соответствии.
- Конвертация единиц и координат централизована. Проверять points, directions, normals, winding, transforms, rotations, AABB, tangent handedness и UV origin. В нативном runtime метры и +Y вверх.
- Report фиксирует source identity, input dependencies, версии tools, параметры, counts, unsupported/approximated features, загрузку типичного уровня и наблюдения по CPU/GPU/VRAM. CS2/VPK и извлечённые охраняемые ресурсы не добавляются в репозиторий. Использовать ресурсы с разрешённой лицензией либо локальные inputs автора.
- Для новых native features сначала получить тестируемый нативный пример, затем использовать его при переводе стороннего формата. Приёмка воспроизводимого импорта требует загрузки, корректности важных world/placement/material/collision данных, играбельного обхода и явного отчёта о потерях. Точное воспроизведение renderer Source 2 и чужой игровой логики не входит в этот контракт.

## Проверка архитектурного изменения

Определить реального потребителя и владельца данных, миграцию старых ресурсов/сохранений и observable invariant. Использовать [узкую верификацию](DEVELOPMENT.md#узкие-проверки) для изменённой границы. Состояние мира, управление и presentation проверяются в настоящем уровне. Изменения стоимости работы подтверждаются измерениями. Документы [history](history/) и [renderer](renderer/) сохраняют результаты предыдущих архитектурных этапов.

## Исследовательские ориентиры

- [ValveResourceFormat / Source 2 Viewer](https://github.com/ValveResourceFormat/ValveResourceFormat), [compiled resources](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/docs/guides/read-resource.md)
- [Vulkan specification](https://registry.khronos.org/vulkan/), [Khronos Vulkan Guide](https://github.com/KhronosGroup/Vulkan-Site/guide/latest/), [Khronos Vulkan Tutorial](https://docs.vulkan.org/tutorial/latest/)
- [Godot architecture](https://docs.godotengine.org/en/latest/engine_details/architecture/godot_architecture_diagram.html), [O3DE asset pipeline](https://docs.o3de.org/docs/user-guide/assets/pipeline/), [Unity Asset Database](https://docs.unity3d.com/6000.0/Documentation/Manual/AssetDatabase.html), [Bevy extraction](https://docs.rs/bevy/latest/bevy/render/struct.Extract.html)
- [Unreal asset management](https://dev.epicgames.com/documentation/en-us/unreal-engine/asset-management-in-unreal-engine), [World Partition](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine), [Doom 3 BFG](https://github.com/id-Software/DOOM-3-BFG)
