# H-008 — локальная инженерная оптимизация, 23 декабря 2026

База: чистая `origin/main` `3344aeed5a9406e2ca7bc225d8fb472697d492e3`. Отдельная ветка `cloud/perf-engineering`. Игровой контент G-037–041 и ожидание человеческого G-042 сохранены. Никакого push, запуска игры, полной сборки, Blender, baking или упаковки. Один sparse partial checkout, без крупных исходных моделей; Linux, GCC 14, 9 доступных CPU, около 10 ГБ RAM, 19 ГБ свободного места. Для изолированных проверок использованы только CMake/Ninja и лёгкие заголовки GLM/spdlog/doctest, без SDK/vcpkg. Результаты не являются измерением RTX 4060 Ti или Windows.

## Результаты

| Категория | До → после | Тип доказательства |
| --- | --- | --- |
| Инкрементальная проверка коллизий | 40 → 23 SHA-256 чтения для 4 receipts и их staged копий; 168,13 → 133,42 мс, −20,6% | Изолированный CMake workload |
| Инкрементальная сборка/подготовка освещения | Правка только gameplay: 2 → 0 relink baker, 4 → 0 запусков bake rules | Изолированный Ninja граф; полный Windows build не измерен |
| Запуск/подготовка уровня | 39 → 1 проверка корневого каталога для 39 prop_static; 60,08 → 30,26 мкс, −49,6% в batch | CPU микробенчмарк данных Pressure Transfer |
| Подготовка кадра | 1,136 → 0,605 мкс, −46,7% для выбранных масок local light | CPU микробенчмарк; FPS и GPU не измерены |
| RAM подготовки lighting inputs | 2 003 520 → 1 671 680 байт удерживаемых mesh payload (−16,56%); 5 576 912 → 5 244 912 байт отслеживаемого peak (−5,95%) | Малый синтетический native mesh workload |
| Runtime assets и поставка | −14 232 006 байт (13,57 МиБ), пять исходных PNG; 141 → 136 authored runtime paths | Точные Git blob sizes, без generated assets и сжатия; общий размер игры/ZIP не измерен |
| Чистая сборка, общее время загрузки и FPS, RAM gameplay, VRAM | Не измерено | Нужны штатная Windows сборка/профиль |

### 1. Проверка receipts — `3bf0ff3`

`../../cmake/check_collision_assets.cmake`: compiler/rule/declaration неизменны в рамках прохода, а product/model уже сверены с receipt. Общие digest вычисляются однократно, но каждый receipt проверяется отдельно; staged bytes сверяются с тем же проверенным digest. Сокращены повторные чтения без доверия к mtime. 4 синтетических receipts (2 МиБ compiler, четыре модели по 1 МиБ), 12 пар чередующихся замеров, trace 40 → 23 SHA-256, 6 случаев разрыва целостности/неверного второго receipt отклонены и до, и после. Добавлен `relaycore.tooling.collision_receipt_reuse`, исполняемая CMake проверка.

### 2. Footprint — `fa2e1c4`

`../../cmake/runtime-authoring-only.txt` — закрытый перечень двух source-model PNG и трёх авторских источников атласа. Не wildcard: проверены исходные ссылки на Blender/export/atlas scripts и runtime BMP/RCModel, editor выбирает BMP, branding PNG и лицензии оставлены. Source дерево не меняется. `sync_runtime_assets.cmake` исключает только эти authored paths, удаляет устаревшие staging копии только по предыдущему ownership manifest. `package-playtest.ps1` читает тот же список для обязательного preflight; фактическая упаковка не запускалась. CMake-тест `runtime_asset_list_changes` прошёл: миграция старого staging, zero-copy no-op, сохранение источника, других PNG и unmanaged local file. Пять blob размеров: 3 134 769 + 2 279 529 + 3 106 201 + 3 170 776 + 2 540 731 = 14 232 006 байт. Это 41,76% исходных authored asset bytes, **не** доля конечной игры. PowerShell preflight на Windows ещё не запускался.

### 3. Загрузка — `add467a`

`static_props.cpp`: ленивое разрешение абсолютного asset root один раз на batch, вместо каждого model/texture/collision path. Не process-global cache; новый вызов учитывает текущий override. Из актуального Pressure Transfer взяты 39 записей prop_static (entity + entity_group), 9 пар × 1000 проходов на GCC -O2. Матрицы, все пути, collider bounds/material, shadow и entity indices совпали. Проверены смена root, отказ относительного пути, отсутствие лишней проверки пустой карты. Harness компилировал настоящие paths/static_props, SDL fallback заглушён и не использован (все проверки с абсолютным override). Измерен только batch, не суммарное время загрузки. Не откладывает загрузку на игровой кадр.

### 4. Build/C++ — `d995b2a`

`world_scene_data.{h,cpp}` владеют подготовкой сцены; четыре CPU TU собраны в `relaygame_scene_data`, которую используют и runtime, и оба baker. Код подготовки перенесён без изменения вычислений, заголовки offline tools больше не зависят от WorldSceneRenderer. Правка gameplay/renderer submission больше не заставляет их relink и запускать проверку четырёх probe products. Engine, scene inputs, authoring и model depfiles остаются зависимостями; правка scene data запускает оба инструмента. Изолированный Ninja fixture на реальных декларациях link (фиктивные маленькие TU и probe outputs, не сборка игры): game-only edit 2→0 relink, 4→0 bake rules; scene edit 6/6 обновлений в обоих вариантах. Добавлен тест `scene_baker_link` для фактического графа Windows/Ninja. Syntax-only GCC C++20 четырёх scene TU, обоих entrypoint baker и объединённой Unity-единицы прошли. Windows MSVC link и clean build не выполнены, долгие кэши не изменены, GPU/engine relink по-прежнему возможен при правке движка.

### 5. RAM подготовки probe scene — `fec3071`

`world_irradiance.cpp`: native loader валидирует meshlets полностью; затем bake model cache освобождает три GPU-only массива каждого mesh, которые генерация IrradianceTriangle не читает. Reader, renderer и продукты остаются прежними. Небольшой synthetic fixture: 8 разных native моделей (48×48 quad grid), по две инстанции; 73 728 выходных треугольников, все позиции, winding и diffuse совпадают. Отслеживаемый C++ heap peak и retained payload приведены в таблице (не RSS/VRAM). 9 чередующихся пар, 2,093 → 2,117 мс — ускорение не заявляется. Более агрессивное сжатие vertex cache дало ниже RAM, но ухудшило время 1,90 → 2,04 мс; отклонено. Добавлена и отдельно исполнена точная регрессия двух инстанций native model, 10/10 проверок.

### 6. Подготовка light tiles — `5c586bf`

`light_tiles.cpp`: внутри выровненных прямоугольных рядов OR записывается сразу в четыре packed tile values; границы обновляются по одной. Размерность, conservative projection, near-plane full-screen path, выбранные light bits и GPU-контракт прежние. 2000 случайных and edge workloads + 48 сочетаний authored lights четырех карт и контролируемых матриц совпали **bit-for-bit**. 9 пар, 180 повторов по 48 сочетаниям, GCC -O2. Существующие тесты и новый тест unaligned ends/overlap: 4/4, 7676/7676 проверок. Микросекунды относятся только к light tile CPU function.

## Ограничения и окончательная проверка

- Render/GPU: проверены только CPU маски. Не изменены synchronization, barriers, descriptors, GPU caches, shader algorithms, эффекты и качество графики; VRAM, GPU-время и нагрузка кадров отсутствуют. Нужны настоящий профиль Windows с маршрутами и настройками.
- Runtime AI, physical simulation, audio и редактор: штатный вход запрещён заданием, репрезентативный hot-path профиль отсутствует; поведение не менялось. I/O проверен на receipts и повторном asset root; формат сохранений, native products, логирование и атомарность не изменены.
- Shader dependency rule уже использует depfile, стейджинг сверяет bytes; без измеренного узкого места не менялся. Конфигурация моделей и коллизий, освещение и инструменты baking сохранены. Ни один обязательный этап не отключён. Число generated/runtime и фактический установленный размер не измерены из-за запрета полного build. Упаковка/обновления, чистая сборка и Windows/Msvc остаются открыты.
- Отдельный G-042 и прежние acceptance остаются открыты; проверка CPU не служит человеческим плейтестом.

На Windows, Developer PowerShell, после применения патча к актуальной базе, отдельно от сохранённой сборки плейтеста G-042:

```powershell
cmake --preset msvc-dev
cmake --build --preset demo-dev
cmake --build --preset demo-dev
cmake --build --preset tests-dev
ctest --preset test-dev -R 'relaycore.tooling.(runtime_asset_list_changes|collision_receipt_reuse|scene_baker_link|shader_dependencies|probe_cache_recovery)' --output-on-failure --no-tests=error
ctest --preset test-dev -R 'light tiles|full-screen light bits|packed tile runs|probe preparation retains' --output-on-failure --no-tests=error
cmake --build --preset validation-dev
ctest --preset validation-dev --output-on-failure --no-tests=error
```

Первую и вторую сборки измерять раздельно; убедиться, что правка только gameplay TU не запускает relink baker и probe rules, а правка world_scene_data — запускает. На одинаковых настройках сравнить существующим H-008 профилированием начальную загрузку, переходы и непрерывный маршрут, CPU/GPU intervals, process peak RSS и VMA. Отдельно проверить staging/output bytes и упаковочный preflight на целевом ПК только при соответствующем разрешении. H-008 сохраняет статус in_progress.
