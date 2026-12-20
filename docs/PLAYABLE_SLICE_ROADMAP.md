# RelayCore — gameplay/content roadmap

Этот файл — единственный реестр текущих статусов G/E/H/IMG/VIS. Требования, implementation details и датированные проверки находятся по ссылке каждой строки. Карточка сохраняет историю исполнения; прежний статус в её записи не переопределяет таблицу ниже. VK14 milestones принадлежат [renderer-плану](RENDERER_MODERNIZATION_PLAN.md), стратегия — [PROJECT_PLAN](PROJECT_PLAN.md).

## Точка продолжения

**2026-12-20. [H-009](tickets/H-009.md) в работе, CONDITIONALLY READY.** Стабилизация проверена локально. Кандидат не создан. G-022 принята пользователем, G-023 ждёт проверки игроком. [Первая итерация H-008](tickets/H-008.md#dec17) завершена. Дальнейшие шаги H-008 выбирать по измеренному вкладу. Новое наполнение начинается после устранения основных подтверждённых просадок.

### Порядок после аудита

| Шаг | ID | Приоритет | Статус | Результат и проверка |
| --- | --- | --- | --- | --- |
| 1 | [H-008](tickets/H-008.md#dec17) | P1 | Первая итерация завершена | Проверен прямой обход глубины для многолучевых отражений. Общая задача остаётся открытой. |
| 2 | [G-021](#g-021) | P1 | `done` | Согласовать маркер удара с радиусом 1,5 м, убрать повтор звука подготовки атаки и дублирование задания. Подсказки учитывают инвентарь, оба порядка ремонта и установки, приоритет угрозы. Проверить границу урона, один сигнал на событие, Continue, пропуск окна и повтор. |
| 3 | [VIS-51](#vis-51) | P1 | `done` | После стабилизации производительности и G-021 довести пост наблюдения и зал. Читаемые силуэт Хранителя, захват, кнопка и выход без HUD. Проверить ракурсы входа и возврата в движении на Low, Balanced и High, повторить замер кадра. |
| 4 | [G-022](#g-022) | P1 | `done` | На базе VIS-51 связать привод, готовность, удар, восстановление и захват с движением механизма, светом и позиционным звуком. Проверить распознавание состояний без подписи, синхронность удара и восстановление после загрузки. |
| 5 | [G-023](tickets/G-023.md) | P2 | `awaiting_playtest` | После G-022 довести отдачу, работу цевья, разгон ровера и попадания по разным поверхностям. Сверить в движении ближний и дальний бой, видимость цели и предупреждений. Сохранить баланс G-020 до конкретного наблюдения. |
| 6 | [VIS-52](tickets/VIS-52.md) | P2 | `done` | Мастерская, архив и лаборатория получили собственные силуэты, свет и звуковые зоны. Проверены прямые и обратные виды, стоимость кадра, проходимость и Continue. Независимого прохождения не было. |

До подготовки кандидата сверить впечатления игрока по [сценарию H-009](PLAYTEST_GUIDE.txt) и учесть результат G-023. Повторная приёмка старых задач не требуется.

### G-022

18 декабря 2026 пользователь подтвердил проверку и приёмку G-022. Состав участников и результаты отдельных испытаний не сообщались.

18 декабря 2026, база `b907f41`, MSVC Dev. Прежняя отсечка по X оставляла подвижным фрагмент шириной 6,4 см. В `scripts/export-guardian-glb.py` руку отделяют веса плечевой цепи исходного FBX. Стальной шарнир закрывает шов. Blender 5.3.1, OptiX, повторное запекание через `scripts/bake-img-materials.py` для guardian_arm и guardian_body. После нового импорта GLB высота руки 1,67 м, тела 3,55 м. Обе модели скомпилированы в rcmodel.

В `src/relaygame/containment_encounter.cpp` поза следует за таймером и ходом привода. Подъём руки переходит в бросок за последние 0,24 с замаха. В точке проверки урона рука задерживается, затем опускается. Сохранены 0,9 с замаха, 32 урона, строгая граница 1,5 м, восстановление 4 с, подготовка захвата 3 с и фиксация 2 с. При пуске траверса проходит свободный ход и прижимает Хранителя. В сохранение добавлены необязательные `yaw` и `recovery_at_capture` для поворота и продолжения позы после пуска. Карта и коллизии прежние.

Индикаторы привода, кассеты, START и губок работают вместе с существующим светом у стойки. Новых источников с тенями нет. Девять оригинальных моно PCM16 44,1 кГц воспроизводятся из `assets/audio/combat`. Генератор — `python scripts/build-combat-audio.py --containment-only`. Гидравлика звучит у привода и траверсы, при замахе тише, вне движения громкость нулевая. Одноразовые звуки привязаны к взаимодействию или пересечению границы фазы.

Проверки в `build/msvc-dev` с изолированным прогрессом. Команда `ctest --test-dir build/msvc-dev --no-tests=error --output-on-failure -R '^validation\.containment |^graphics\.containment_(loop|loop_hdr|color)$'` прошла 15/15 без пропусков. Охвачены оба порядка ремонта и установки, повтор после пропуска окна и смерти, контакт, граница урона, пауза, диск, выход, одиночные сигналы Хранителя и стрелка. На Balanced miniaudio инициализирован, вызовы атаки прошли с выводом на устройство. Независимой оценки слышимости нет.

С `RELAYCORE_ASSET_ROOT`, указывающим на абсолютный путь к `build/msvc-dev/src/relaygame/assets`, запускать `relaycore_containment_loop_graphics --sequence balanced` из отдельного каталога на пресет, также с `low` и `high`. По 69 кадров 1920×1080 SDR в `build/g022/{low,balanced,high}/containment-captures`. Без HUD проверены пост, вход, привод, пульт, замах, контакт, восстановление, ход траверсы и Continue на половине хода. На High дымка снижает дальний контраст. На Low кадры перед загрузкой и после совпали попиксельно. На Balanced и High сохранилась поза с небольшими различиями изображения.

Парный замер `--sequence timing` на RTX 4060 Ti, Vulkan driver 2588573696, Balanced, внутренний кадр 1280×720 в окне 1920×1080, VSync, validation и звук выключены. Кэши не сбрасывались. Обновление встречи 1/120 с и вывод кадра с одной камеры без чтения пикселей. После одного прогрева по 3×480 кадров в `build/g022/{before,after}/run.txt`. Это замер сцены удара и захвата, без полного маршрута, стоимости микширования и разделения CPU/GPU.

| мс | p50 | p95 | p99 | max | max удар | max пуск | max фиксация |
| --- | --- | --- | --- | --- | --- | --- | --- |
| До | 2,126 | 2,746 | 3,022 | 3,439 | 2,668 | 2,886 | 2,696 |
| После | 2,170 | 2,761 | 2,933 | 3,402 | 2,845 | 3,248 | 2,162 |

Максимумы событий взяты на кадрах 104–113, 214–223 и 451–460 каждого прохода. Выбросов за пределы исходного максимума нет. Первоначальный протокол для нового игрока без объяснения механики предлагал проверить, замечает ли он питание и готовность, успевает ли уклониться по движению и звуку, распознаёт ли окно START, фиксацию и путь к выходу после Continue.

### VIS-51

17 декабря 2026, база `c5fc63c`. Из поста тёмный силуэт Хранителя терялся на фоне серой двери. Рама окна теперь оставляет свободной центральную ось от входа, стол освещён отдельно. Холодная подсветка лифта выделяет силуэт и обозначает выход за ним. Тёплый свет объединяет захват, стойки с предупреждающими полосами и жёлтую платформу. У пульта видны красная кнопка и маркировка `START` вместо `DOOR`. Логика состояний остаётся в G-022.

На Low, Balanced и High проверены [два движения камеры без HUD](DEVELOPMENT.md#профилирование), по 25 кадров на ракурс в 1920×1080 SDR. На входе видны захват над Хранителем и светлый проём за ним. При возврате пуск отделён от гнезда кассеты и остаётся в поле зрения при повороте. На High объёмный свет снижает контраст на дальнем плане. Это визуальная проверка записанных кадров. Независимого прохождения с новым игроком не было.

Низкий светильник над пуском менял траекторию Хранителя. На маршруте с установкой кассеты до ремонта игрок погибал. На копии карты без этого светильника маршрут проходил. После переноса нижней кромки выше 4 м прошли оба порядка, повтор, Continue и выход. Изменился отпечаток карты. При `--previous-level` сохранение с прежней карты отклонено с сообщением о новом эпизоде, текущее состояние сохранено.

Проверки в `build/msvc-dev` из x64 VS Developer Shell. Карта прошла без предупреждений, CTest 14/14 без пропусков. Для ручных запусков `RELAYCORE_ASSET_ROOT` указывал на `build/msvc-dev/src/relaygame/assets`. В каждом пресете съёмка и замер запускались из отдельных каталогов.

```powershell
cmake --build build/msvc-dev --target relaycore_containment_profile relaycore_containment_loop_graphics relaycore_content_validation relaycore_level_check --parallel 4
build/msvc-dev/src/relaygame/relaycore_level_check.exe assets/levels/containment_loop.toml
ctest --test-dir build/msvc-dev --no-tests=error --output-on-failure -R '^validation\.containment |^graphics\.containment_(loop|loop_hdr|color)$'
```

Время кадра до и после VIS-51. RTX 4060 Ti, драйвер 617.42, 2560×1440 SDR, масштаб 1, VSync и validation отключены, кэши не сбрасывались. Для каждого пресета один запуск `relaycore_containment_profile --quality-preset high --native-2k --no-captures --scripted-input-only --passes 3` с соответствующим значением `high`, `balanced`, `low`. В каждом проходе первые 0,5 с этапа исключены. Указаны сумма кадров, медианы p50, p95 и p99 по трём проходам и общий максимум в мс. Последняя колонка показывает p95 по порядку проходов. Локальные логи в `build/vis51/{before,after}-*/run.txt`.

| Пресет и этап | Кадры | p50 | p95 | p99 | Максимум | p95 по проходам |
| --- | --- | --- | --- | --- | --- | --- |
| Low · observation | 2455 → 2345 | 4,98 → 4,62 | 5,76 → 5,35 | 6,05 → 5,69 | 16,38 → 18,02 | 5,76 / 6,09 / 4,27 → 5,32 / 5,48 / 5,35 |
| Low · return | 2399 → 1914 | 5,00 → 5,25 | 6,62 → 7,10 | 7,31 → 7,62 | 13,12 → 243,90 | 6,62 / 6,82 / 4,70 → 7,08 / 7,24 / 7,10 |
| Balanced · observation | 1013 → 972 | 10,20 → 9,80 | 11,97 → 11,21 | 12,46 → 12,06 | 12,80 → 27,87 | 12,33 / 11,92 / 11,97 → 17,68 / 10,92 / 11,21 |
| Balanced · return | 934 → 770 | 11,01 → 11,59 | 12,89 → 12,83 | 13,10 → 13,21 | 15,69 → 38,02 | 12,89 / 12,92 / 12,67 → 28,13 / 12,83 / 12,81 |
| High · observation | 313 → 279 | 45,24 → 44,60 | 52,06 → 48,61 | 86,03 → 51,29 | 590,68 → 265,42 | 118,81 / 52,06 / 20,42 → 27,36 / 48,61 / 55,66 |
| High · return | 244 → 202 | 43,96 → 60,30 | 48,58 → 68,27 | 49,54 → 75,57 | 129,83 → 960,35 | 117,00 / 48,58 / 29,38 → 39,00 / 70,77 / 68,27 |

В `return` на Low все три p95 выше исходного диапазона. На Balanced два прохода близки к исходным, первый заметно медленнее. На High медиана выросла и в мастерской (33,62 → 50,52 мс). Разброс и пики до 960 мс требуют отдельного разбора в H-008. Эти замеры не позволяют выделить стоимость нового света или установить причину пиков.

### G-021

17 декабря 2026, база `9984dbe`, локальные изменения, MSVC Dev. В `src/relaygame/containment_encounter.*` и `world_scene_renderer*` диск из 64 секторов и урон используют один радиус. Проверка по центру игрока в XZ сохраняет условия видимости, высоты и дальности. На 1,499 м снимается 32 здоровья, на 1,5 и 1,501 м и в углу прежнего квадрата урона нет.

В `src/relaygame/game_world_runtime*` задание остаётся в карточке HUD, отдельный звук завершения сохранён. Подготовка атаки стрелка больше не озвучивается повторно при обработке турелей. В `assets/levels/containment_loop.toml` подтверждения ремонта и установки не навязывают порядок. Подсказка пуска учитывает кассету, привод и окно захвата. Предупреждение об ударе имеет приоритет.

Проверки в `tests/containment_loop_tests.cpp`, `containment_loop_route.h` и `containment_loop_graphics.cpp` охватили оба порядка, Continue, повторную атаку после пропуска окна без загрузки и возврат после смерти. При старте атаки стрелка зарегистрирован один запрос на `threat_windup.wav`, при восстановлении подготовки — ноль. Звуковой вывод отключён в тесте. Проверены кадры SDR 1280×720 до и после изменения маркера, готовность и восстановление. Оценка на слух и независимый плейтест не проводились.

Команды из x64 VS Developer Shell. Первый прогон 19/19, после уточнения подсказки и теста повтора 12/12, без пропусков и ошибок.

```powershell
cmake --build build/msvc-dev --target relaycore_containment_loop_graphics relaycore_tests --parallel 4
cmake --build build/msvc-dev --target relaycore_containment_loop_graphics relaycore_content_validation --parallel 4
ctest --test-dir build/msvc-dev --no-tests=error --output-on-failure -R '^validation\.containment |^relaycore\.(mission runtime |rover signals windup|mobile shooter locks warning|combat threats apply hazard)|^graphics\.containment_loop$'
cmake --build build/msvc-dev --target relaycore_containment_loop_graphics relaycore_content_validation --parallel 4
ctest --test-dir build/msvc-dev --no-tests=error --output-on-failure -R '^validation\.containment |^graphics\.containment_loop$'
```

### Первая итерация H-008

[Результаты на Tracy 0.15](tickets/H-008.md#dec17). Ниже сохранены исходные данные и процедура сравнения.

Аудит 7ae0e79, RTX 4060 Ti, msvc-dev, 2560×1440, масштаб 1, VSync и validation выключены, звук включён. Два прохода на пресет без захвата. В сцене `return` p95 High составил 29,26 и 27,22 мс, Balanced — 15,97 и 10,73 мс. Пресеты меняют сразу несколько эффектов. Причина единичного кадра 1,4 с на паузе не установлена.

1. Воспроизвести High через `relaycore_containment_profile --quality-preset high --native-2k --no-captures --scripted-input-only`. Зафиксировать сборку, драйвер и кэши. Сопоставить минимум три повтора с одинаковыми условиями.
2. В Tracy разделить CPU, ожидания и GPU. Сопоставить World, Source, SSGI и локальные тени с [предыдущими измерениями](profiling/H-008-07-2026-10-15.md#native-2k-timing-results). Вложенные интервалы не суммировать.
3. Проверить одну причину с наибольшим подтверждённым вкладом. Оставить изменение при воспроизводимом выигрыше сверх разброса, без регрессии других сцен, изображения в движении и графических тестов. Иначе отклонить эксперимент и записать результат в H-008.

2026-12-17 автор отменил фиксированные цели FPS и времени кадра. Сцена return служит для диагностики движка. Оптимизацию конкретной геометрии и расстановки света отложить до VIS-51, затем повторить профиль обновлённого зала.

### Решение по плейтестам

2026-12-17 автор подтвердил, что плейтесты проведены без отдельных протоколов. По решению автора статус `done` получила 41 задача (10 G, 6 IMG, 25 VIS). Это включает визуальную приёмку наполнения G-019. Исторические отметки об ожидании в карточках и протоколах больше не требуют действий. Длительность первого прохождения, состав участников и результаты на другом оборудовании из этого решения не выводятся.

### История H-008 за октябрь (прежние цели отменены)

2026-10-14 автор сообщил о завершении VK14 без RT и успешном плейтесте, но
отдельно указал на неудовлетворительную производительность. Следующая выбранная
работа — [H-008: оптимизация runtime](tickets/H-008.md#implementation-plan);
новый контент отложен до устранения главных подтверждённых проблем.
Продолжение H-008 — [этапы H-008-05…08](tickets/H-008.md#h-008-remaining):
H-008-01…03 приняты локально, H-008-04 завершена с отклонённой оптимизацией;
весь H-008 и [текущая цель производительности](tickets/H-008.md#implementation-plan) остаются открытыми.
[H-008-05: baseline и бюджет кадра](profiling/H-008-05-2026-10-15.md) завершён
2026-10-15: три automated повтора, непрерывный grounded sound-on маршрут автора
и отдельный ручной death/retry записаны и разобраны.
[H-008-06](profiling/H-008-06-2026-10-15.md) выполняется: instrumentation
проверено и закоммичено; final overhead/long-session retention ещё предстоят.
H-008-07 возобновлён по поручению автора: связанные GPU-изменения шагов 1–7 внесены.
[Полный порядок работ по всем runtime-подсистемам](tickets/H-008.md#h-008-remaining)
включает отдельные подзадачи H-008-07a…07l. По поручению автора
[H-008-07a…07f](profiling/H-008-07-2026-10-15.md) выполняются: прежнее закрытие
по одному прототипу на область отозвано. Scalar float32 AO target принят за
снижение GPU allocations на 50,625 MiB; полного выполнения 07a…07f ещё нет.
Автор уточнил желаемый результат: 200–300 FPS в 2K при сохранении качества.
[Первый GPU-заход](profiling/H-008-07-2026-10-15.md#gpu-implementation-batch): 27 графических проверок прошли;
полная приёмка и цель 200–300 FPS ещё не достигнуты. Итоговые замеры выполнены
в Full HD после отключения автором 2K дисплея и не закрывают native-2K gate.
Legacy shadow baseline и итоговая stability/hardware приёмка остаются
открытыми; один неповторившийся device-loss incident сохранён в evidence.
[CPU-заход шагов 8–9](profiling/H-008-CPU-2026-10-16.md): устранены
allocations индекса usables, mission/audio copies и временного light list;
79 профильных и 10 итоговых интеграционных проверок прошли. CPU owners
укладываются в 5 мс, но GPU и итоговый FPS gate остаются за бюджетом;
выявленный stall локализован в обработке оконных событий. Интегрированная
приёмка не пройдена, H-008-06 сохраняет ограничения своего evidence.

[GPU-продолжение 2026-10-18](profiling/H-008-07-2026-10-15.md#gpu-continuation-2026-10-18)
содержит принятые локальные исправления hierarchy/shadow sampling и native-2K
before/after. Цель FPS/p95 и общая приёмка H-008 остаются открытыми.

## Статусы и приоритеты

| Статус | Значение |
| --- | --- |
| `ready` | Зависимости выполнены; можно брать по поручению |
| `pending` | Запланировано; ещё нужны предпосылки |
| `in_progress` | Работа начата, критерии завершения ещё не выполнены |
| `blocked` | Указан конкретный блокер |
| `done` | Выполнены критерии задачи в записанных границах приёмки |
| `deferred` | Отложено с условием возврата |

P0 — crash/UB/broken build/corrupt state; P1 — приёмка slice; P2 — gameplay/iteration; P3 — полезное engine improvement; P4 — research. S/M/L — относительный объём, а не срок.

## Gameplay, engine и engineering health

Порядок строк сохраняет происхождение tickets; порядок реализации определяется их зависимостями.

| ID | Задача | Приоритет | Статус | Карточка / evidence |
| --- | --- | --- | --- | --- |
| H-001 | Актуальный test baseline | P1 | `done` | [Детали](tickets/H-001.md) |
| G-001 | Наблюдаемый полный проход | P1 | `done` | [Детали](tickets/G-001.md) |
| G-002 | Начало и ориентирование | P1 | `done` | [Детали](tickets/G-002.md) |
| E-001 | Полный локальный повтор встречи | P2 | `done` | [Детали](tickets/E-001.md) |
| G-003 | Обратная связь оружия и угроз | P1 | `done` | [Детали](tickets/G-003.md) |
| G-004 | Три разные встречи | P1 | `done` | [Детали](tickets/G-004.md) |
| G-005 | Смерть, повтор и продолжение | P1 | `done` | [Детали](tickets/G-005.md) |
| G-006 | Согласованная презентация | P2 | `done` | [Детали](tickets/G-006.md) |
| H-002 | Standalone-кандидат и performance baseline | P1 | `done` | [Детали](tickets/H-002.md) |
| H-003 | Документация принятого состояния | P2 | `done` | [Детали](tickets/H-003.md) |
| H-004 | Сетевые обновления standalone | P1 | `done` | [Детали](tickets/H-004.md) |
| H-005 | Автоматизация выпуска и Release-сборка | P1 | `done` | [Детали](tickets/H-005.md) |
| H-006 | Проверки staged-содержимого и полный отчёт форматирования | P2 | `done` | [Детали](history/playable-slice-2026-09--10.md#13-журнал-выполнения-и-точка-продолжения) |
| H-007 | Проверка конфигурации выпуска после сохранения CLion | P2 | `done` | [Детали](history/playable-slice-2026-09--10.md#13-журнал-выполнения-и-точка-продолжения) |
| E-002 | Проверка карты без запуска игры | P1 | `done` | [Детали](tickets/E-002.md) |
| G-007 | Большой полигон для развития механик | P1 | `done` | [Детали](tickets/E-002.md) |
| G-008 | Три повторяемых боевых сценария на полигоне | P2 | `done` | [Детали](tickets/G-008.md) |
| G-009 | Второе оружие с отдельной боевой ролью | P2 | `done` | [Детали](tickets/G-009.md) |
| G-010 | Один новый противник по результатам испытаний | P2 | `done` | [Детали](tickets/G-010.md) |
| G-011 | Следующий короткий игровой эпизод | P2 | `done` | [Детали](tickets/G-011.md) |
| H-008 | Полный аудит производительности и очередь оптимизаций | P1 | `in_progress` | [Детали](tickets/H-008.md), [H-008-01](profiling/H-008-2026-10-14.md#h-008-01-implementation), [H-008-02](profiling/H-008-2026-10-14.md#h-008-02-implementation), [H-008-03](profiling/H-008-2026-10-14.md#h-008-03-implementation), [H-008-04](profiling/H-008-2026-10-14.md#h-008-04-implementation) |
| H-009 | Проверяемый кандидат следующего эпизода | P2 | `in_progress` | [Проверки и условия создания](tickets/H-009.md) |
| VK-014 | Ревью архитектуры после Vulkan cutover | P2 | `done` | [Детали](VULKAN_MIGRATION_PLAN.md) |
| VK-F01 | Диагностические строки Vulkan mesh backend | P3 | `done` | [Детали](VULKAN_MIGRATION_PLAN.md) |
| E-003 | Статический GLB → native MeshAsset/ModelAsset | P2 | `done` | [Детали](tickets/E-003.md) |
| E-004 | Сборка и доставка native моделей из GLB | P2 | `done` | [Детали](tickets/E-004.md) |
| E-005 / N1 | Проверочная native-комната и полный content workflow | P2 | `done` | [Детали](tickets/E-005.md) |
| E-006 / N2.1 | Tangent/normal map для окрашенной стали native-шкафа | P2 | `done` | [Детали](tickets/E-006.md) |
| E-007 / N2.2 | Roughness/metalness факторов native-шкафа | P2 | `done` | [Детали](tickets/E-007.md) |
| E-008 / N3.1 | FP16 HDR, exposure, tone mapping и UI composition | P2 | `done` | [Детали](tickets/E-008.md) |
| E-009 / N3.2 | Baked diffuse SH9 irradiance probes | P2 | `done` | [Детали](tickets/E-009.md) |
| E-010 / N4.1 | Общие world queries поверх AABB | P2 | `done` | [Детали](tickets/E-010.md) |
| E-011 / N4.2 | Jolt static world на изолированном fixture | P2 | `done` | [Детали](tickets/E-011.md) |
| E-012 / N4.3 | Native collision product и build/staging | P2 | `done` | [Детали](tickets/E-012.md) |
| E-013 / N4.4 | Mesh-world movement/query parity и lifecycle | P2 | `done` | [Детали](tickets/E-013.md) |
| E-014 / N4.5 | Collision authoring/debug и asset inspection | P2 | `done` | [Детали](tickets/E-014.md) |
| G-012 / N4.6 | Короткий игровой участок с native collision | P2 | `done` | [Детали](tickets/G-012.md) |
| E-015 / N5 | Surface-aware impact feedback по потребности | P2 | `done` | [Детали](tickets/E-015.md) |
| G-013 | Два тактических решения native-встречи | P2 | `done` | [Детали](tickets/G-013.md) |
| E-016 | Обход препятствий rover под встречи главы | P2 | `done` | [Детали](tickets/E-016.md) |
| G-014 | Native-встреча в существующем эпизоде | P2 | `done` | [Детали](tickets/G-014.md) |
| E-017 | Переиспользование актуальных irradiance products | P2 | `done` | [Детали](tickets/E-017.md) |
| G-015 | Локальный retry смешанной встречи | P2 | `done` | [Детали](tickets/G-015.md) |
| E-018 | Подготовка GPU-ресурсов до первого игрового кадра | P2 | `done` | [Детали](tickets/E-018.md) |
| G-016 | Доводка существующих сценариев по слепому тесту | P1 | `done` | [Детали](tickets/G-016.md) |
| G-017 / D4 | Контур охлаждения: следующий эпизод и production loop | P2 | `done` | [Детали](tickets/G-017.md) |
| G-018 | Сквозное прохождение семи готовых игровых карт | P2 | `done` | [Детали](tickets/G-018.md) |
| G-019 | Полноценная глава: связный маршрут, угроза и задача | P1 | `done` | [Детали](tickets/G-019.md) |
| G-020 | Живучесть врагов и роли двух оружий | P2 | `done` | [Баланс и проверки](tickets/G-020.md) |

## Изображение, окружение и UI

Результаты и ограничения каждой строки — в [visual results](art/visual-slice-results.md); для VIS-43–46 есть [общая карточка UI](tickets/VIS-43-46.md).

| ID | Задача | Статус | Evidence |
| --- | --- | --- | --- |
| IMG-01 | Metallic/roughness maps | `done` | [Отчёт](art/img01-03-materials-reflections-ao.md) |
| IMG-02 | Static reflection probes | `done` | [Отчёт](art/img01-03-materials-reflections-ao.md) |
| IMG-03 | Material AO | `done` | [Отчёт](art/img01-03-materials-reflections-ao.md) |
| IMG-04 | Свет containment hall | `done` | [Отчёт](art/img04-06-lighting-stability-emission.md) |
| IMG-05 | Стабильность mapped-normal highlights | `done` | [Отчёт](art/img04-06-lighting-stability-emission.md) |
| IMG-06 | Native emissive maps | `done` | [Отчёт](art/img04-06-lighting-stability-emission.md) |
| VIS-03 | Выход pressure_transfer | `done` | [Отчёт](art/pressure-transfer-visual-slice.md) |
| VIS-04 | Стыки и обратные виды маршрута | `done` | [Отчёт](art/pressure-transfer-visual-slice.md) |
| VIS-05 | Вход power_restoration | `done` | [Отчёт](art/power-restoration-visual-slice.md) |
| VIS-06 | Служебные крылья power | `done` | [Отчёт](art/power-restoration-visual-slice.md) |
| VIS-07 | Насосная power | `done` | [Отчёт](art/power-restoration-visual-slice.md) |
| VIS-08 | Bench relay | `done` | [Отчёт](art/bench-cooling-visual-slice.md) |
| VIS-09 | Cooling loop | `done` | [Отчёт](art/bench-cooling-visual-slice.md) |
| VIS-10 | Cooling signage | `done` | [Отчёт](art/bench-cooling-visual-slice.md#vis-10--cooling-signage-2026-10-08) |
| VIS-11 | Foundation intake | `done` | [Отчёт](art/foundation-intake-visual-slice.md) |
| VIS-12 | Foundation pump | `done` | [Отчёт](art/foundation-pump-visual-slice.md) |
| VIS-13 | Occult lab B-17 | `done` | [Отчёт](art/b17-visual-slice.md) |
| VIS-14 | Отделка B-17 и входного коридора | `done` | [Отчёт](art/vis14-16-facility-finish.md) |
| VIS-15 | Соединения труб и вентиляции | `done` | [Отчёт](art/vis14-16-facility-finish.md) |
| VIS-16 | Детали шкафов и насосных корпусов | `done` | [Отчёт](art/vis14-16-facility-finish.md) |
| VIS-17 | Двери | `done` | [Отчёт](art/vis17-19-interactive-hardware.md) |
| VIS-18 | Интерактивное оборудование | `done` | [Отчёт](art/vis17-19-interactive-hardware.md) |
| VIS-19 | Service key | `done` | [Отчёт](art/vis17-19-interactive-hardware.md) |
| VIS-20 | Материалы архитектуры | `done` | [Отчёт](art/vis20-22-material-pass.md) |
| VIS-21 | Масштаб UV и повтор текстур | `done` | [Отчёт](art/vis20-22-material-pass.md) |
| VIS-22 | Normal maps и material factors | `done` | [Отчёт](art/vis20-22-material-pass.md) |
| VIS-23 | Причинный износ | `done` | [Отчёт](art/vis23-causal-wear.md) |
| VIS-24 | Особые материалы | `done` | [Отчёт](art/vis24-special-materials.md) |
| VIS-25 | Sector signage | `done` | [Отчёт](art/vis25-sector-signage.md) |
| VIS-26 | Route signage | `done` | [Отчёт](art/vis26-route-signage.md) |
| VIS-27 | Экраны и схемы | `done` | [Отчёт](art/vis27-28-instruments-language.md) |
| VIS-28 | Язык обозначений | `done` | [Отчёт](art/vis27-28-instruments-language.md) |
| VIS-29 | Свет помещений | `done` | [Отчёт](art/vis29-room-lighting.md) |
| VIS-30 | Корпуса и состояния светильников | `done` | [Отчёт](art/vis30-light-fixtures.md) |
| VIS-31 | Контакт и тени | `done` | [Отчёт](art/vis31-33-contact-atmosphere-focus.md) |
| VIS-32 | Атмосфера маршрута | `done` | [Отчёт](art/vis31-33-contact-atmosphere-focus.md) |
| VIS-33 | Визуальный фокус | `done` | [Отчёт](art/vis31-33-contact-atmosphere-focus.md) |
| VIS-34 | Служебный пистолет | `done` | [Отчёт](art/vis34-service-pistol.md) |
| VIS-35 | Дробовик | `done` | [Отчёт](art/vis35-shotgun.md) |
| VIS-36 | Pickups | `done` | [Отчёт](art/vis36-38-pickups-security-scientist.md) |
| VIS-37 | Противники | `done` | [Отчёт](art/vis36-38-pickups-security-scientist.md) |
| VIS-38 | Учёный | `done` | [Отчёт](art/vis36-38-pickups-security-scientist.md) |
| VIS-39 | Тело игрока | `done` | [Отчёт](art/vis39-player-body.md) |
| VIS-40 | Боевые эффекты | `done` | [Отчёт](art/vis40-41-combat-environment-effects.md) |
| VIS-41 | Эффекты окружения | `done` | [Отчёт](art/vis40-41-combat-environment-effects.md) |
| VIS-42 | Состояния оборудования | `done` | [Отчёт](art/vis42-equipment-states.md) |
| VIS-43 | Player HUD / RmlUi integration | `done` | [Отчёт](tickets/VIS-43-46.md), [health feedback: done](tickets/VIS-43-46.md#health-hud-feedback--2026-10-18) |
| VIS-44 | Меню и настройки | `done` | [Отчёт](tickets/VIS-43-46.md) |
| VIS-45 | Игровые экраны | `done` | [Отчёт](tickets/VIS-43-46.md) |
| VIS-46 | Разделение игры и developer UI | `done` | [Отчёт](tickets/VIS-43-46.md) |
| VIS-47 | Asset chain | `done` | [Отчёт](VISUAL_REVAMP_AUDIT.md#vis-47--vis-50--проверка-pipeline-и-документации-2026-10-09) |
| VIS-48 | Стоимость kit | `done` | [Отчёт](art/vis48-49-cost-and-review.md#vis-48-one-current-measurement) |
| VIS-49 | Graphics regression / art review | `done` | [Отчёт](art/vis48-49-cost-and-review.md) |
| VIS-50 | Pipeline documentation | `done` | [Отчёт](VISUAL_REVAMP_AUDIT.md#vis-47--vis-50--проверка-pipeline-и-документации-2026-10-09) |

## Проверки и обновление evidence

Workflow и автоматические логические коммиты задаёт [AGENTS](../AGENTS.md#git-and-handoff); выбор build/tests — [DEVELOPMENT](DEVELOPMENT.md#узкие-проверки) и [verify skill](../.agents/skills/relaycore-verify/SKILL.md). После работы обновите статус здесь, а в карточке запишите дату, изменённые пути, точные команды, результат и оставшиеся gates. Не копируйте полный лог в обзорные документы.

Человеческий протокол фиксирует идентичность сборки, знакомство игрока с картой, время/смерти/затруднения, обычное движение и sprint, звук, Continue/retry и решение каждого открытого критерия. Scripted routes и технические кадры не доказывают pacing или понятность. Performance требует сопоставимого measured before/after.

## История

[Исходный scope, baseline и журнал](history/playable-slice-2026-09--10.md), [предыдущие стратегии D/N/M](history/project-planning-2026-09-29--10-10.md), [завершённая Vulkan migration](VULKAN_MIGRATION_PLAN.md). Исторические упаковки и полные проверки не являются обязательным workflow для новой узкой задачи.

<details>
<summary>Ссылки на прежние разделы</summary>

<a id="vis-43--переход-на-игровой-hud-и-ui"></a>[VIS-43 — переход на игровой HUD и UI](tickets/VIS-43-46.md#vis-43--переход-на-игровой-hud-и-ui)

<a id="rmlui-migration--inventory-2026-10-09"></a>[RmlUi migration — inventory, 2026-10-09](tickets/VIS-43-46.md#rmlui-migration--inventory-2026-10-09)

<a id="implementation-and-evidence--2026-10-09"></a>[Implementation and evidence — 2026-10-09](tickets/VIS-43-46.md#implementation-and-evidence--2026-10-09)

<a id="focus-cancellation-follow-up--2026-10-09"></a>[Focus cancellation follow-up — 2026-10-09](tickets/VIS-43-46.md#focus-cancellation-follow-up--2026-10-09)

<a id="ui-art-direction-pass--2026-10-09"></a>[UI art-direction pass — 2026-10-09](tickets/VIS-43-46.md#ui-art-direction-pass--2026-10-09)

<a id="2-исходное-состояние-и-доказательства"></a>[2. Исходное состояние и доказательства](history/playable-slice-2026-09--10.md#2-исходное-состояние-и-доказательства)

<a id="подтверждённая-основа"></a>[Подтверждённая основа](history/playable-slice-2026-09--10.md#подтверждённая-основа)

<a id="выполненная-проверка-2026-09-27"></a>[Выполненная проверка 2026-09-27](history/playable-slice-2026-09--10.md#выполненная-проверка-2026-09-27)

<a id="4-игровое-направление-и-границы-v1"></a>[4. Игровое направление и границы v1](history/playable-slice-2026-09--10.md#4-игровое-направление-и-границы-v1)

<a id="relaycore-vertical-slice-v1"></a>[RelayCore Vertical Slice v1](history/playable-slice-2026-09--10.md#relaycore-vertical-slice-v1)

<a id="5-milestones-и-зависимости"></a>[5. Milestones и зависимости](history/playable-slice-2026-09--10.md#5-milestones-и-зависимости)

<a id="h-001--восстановить-проверки-текущего-эпизода"></a>[H-001 — восстановить проверки текущего эпизода](tickets/H-001.md#h-001--восстановить-проверки-текущего-эпизода)

<a id="g-001--измерить-самостоятельное-прохождение"></a>[G-001 — измерить самостоятельное прохождение](tickets/G-001.md#g-001--измерить-самостоятельное-прохождение)

<a id="g-002--сделать-начало-и-маршрут-понятными"></a>[G-002 — сделать начало и маршрут понятными](tickets/G-002.md#g-002--сделать-начало-и-маршрут-понятными)

<a id="e-001--полный-локальный-повтор-встречи"></a>[E-001 — полный локальный повтор встречи](tickets/E-001.md#e-001--полный-локальный-повтор-встречи)

<a id="g-003--закончить-feedback-оружия-и-угроз"></a>[G-003 — закончить feedback оружия и угроз](tickets/G-003.md#g-003--закончить-feedback-оружия-и-угроз)

<a id="g-004--три-встречи-с-разными-решениями"></a>[G-004 — три встречи с разными решениями](tickets/G-004.md#g-004--три-встречи-с-разными-решениями)

<a id="g-005--принять-правило-смерти-и-продолжения"></a>[G-005 — принять правило смерти и продолжения](tickets/G-005.md#g-005--принять-правило-смерти-и-продолжения)

<a id="g-006--согласованный-визуальный-и-звуковой-эпизод"></a>[G-006 — согласованный визуальный и звуковой эпизод](tickets/G-006.md#g-006--согласованный-визуальный-и-звуковой-эпизод)

<a id="h-002--проверить-standalone-кандидат"></a>[H-002 — проверить standalone-кандидат](tickets/H-002.md#h-002--проверить-standalone-кандидат)

<a id="h-004--обновления-standalone-сборок-по-сети"></a>[H-004 — обновления standalone-сборок по сети](tickets/H-004.md#h-004--обновления-standalone-сборок-по-сети)

<a id="h-005--автоматизация-выпуска-и-release-сборка"></a>[H-005 — автоматизация выпуска и Release-сборка](tickets/H-005.md#h-005--автоматизация-выпуска-и-release-сборка)

<a id="h-003--закрепить-фактический-статус"></a>[H-003 — закрепить фактический статус](tickets/H-003.md#h-003--закрепить-фактический-статус)

<a id="e-002--g-007--испытательный-полигон"></a>[E-002 / G-007 — испытательный полигон](tickets/E-002.md#e-002--g-007--испытательный-полигон)

<a id="g-008--три-повторяемых-боевых-сценария"></a>[G-008 — три повторяемых боевых сценария](tickets/G-008.md#g-008--три-повторяемых-боевых-сценария)

<a id="g-009--второе-оружие-с-отдельной-ролью"></a>[G-009 — второе оружие с отдельной ролью](tickets/G-009.md#g-009--второе-оружие-с-отдельной-ролью)

<a id="g-010--один-новый-противник-если-текущих-угроз-недостаточно"></a>[G-010 — один новый противник, если текущих угроз недостаточно](tickets/G-010.md#g-010--один-новый-противник-если-текущих-угроз-недостаточно)

<a id="g-011--следующий-короткий-эпизод-из-проверенных-механик"></a>[G-011 — следующий короткий эпизод из проверенных механик](tickets/G-011.md#g-011--следующий-короткий-эпизод-из-проверенных-механик)

<a id="e-003--первый-static-meshassetmodelasset-slice"></a>[E-003 — первый static MeshAsset/ModelAsset slice](tickets/E-003.md#e-003--первый-static-meshassetmodelasset-slice)

<a id="e-004--сборка-и-доставка-native-моделей-из-glb"></a>[E-004 — сборка и доставка native моделей из GLB](tickets/E-004.md#e-004--сборка-и-доставка-native-моделей-из-glb)

<a id="e-005--native-комната-n1"></a>[E-005 — native-комната N1](tickets/E-005.md#e-005--native-комната-n1)

<a id="e-006--tangentnormal-map-первый-шаг-n2"></a>[E-006 — tangent/normal map, первый шаг N2](tickets/E-006.md#e-006--tangentnormal-map-первый-шаг-n2)

<a id="e-007--roughnessmetalness-n2"></a>[E-007 — roughness/metalness, N2](tickets/E-007.md#e-007--roughnessmetalness-n2)

<a id="e-008--linear-hdr-exposure-и-ui-первый-шаг-n3"></a>[E-008 — linear HDR, exposure и UI, первый шаг N3](tickets/E-008.md#e-008--linear-hdr-exposure-и-ui-первый-шаг-n3)

<a id="e-009--baked-diffuse-irradiance-probes-n32"></a>[E-009 — baked diffuse irradiance probes, N3.2](tickets/E-009.md#e-009--baked-diffuse-irradiance-probes-n32)

<a id="e-010--общие-world-queries-поверх-aabb-n41"></a>[E-010 — общие world queries поверх AABB, N4.1](tickets/E-010.md#e-010--общие-world-queries-поверх-aabb-n41)

<a id="e-011--jolt-static-world-на-изолированном-fixture-n42"></a>[E-011 — Jolt static world на изолированном fixture, N4.2](tickets/E-011.md#e-011--jolt-static-world-на-изолированном-fixture-n42)

<a id="e-012--native-collision-product-и-buildstaging-n43"></a>[E-012 — native collision product и build/staging, N4.3](tickets/E-012.md#e-012--native-collision-product-и-buildstaging-n43)

<a id="e-013--mesh-world-movementquery-parity-и-lifecycle-n44"></a>[E-013 — mesh-world movement/query parity и lifecycle, N4.4](tickets/E-013.md#e-013--mesh-world-movementquery-parity-и-lifecycle-n44)

<a id="e-014--collision-authoringdebug-и-asset-inspection-n45"></a>[E-014 — collision authoring/debug и asset inspection, N4.5](tickets/E-014.md#e-014--collision-authoringdebug-и-asset-inspection-n45)

<a id="g-012--короткий-игровой-участок-с-native-collision-n46"></a>[G-012 — короткий игровой участок с native collision, N4.6](tickets/G-012.md#g-012--короткий-игровой-участок-с-native-collision-n46)

<a id="e-015--surface-aware-impact-feedback-по-потребности-n5"></a>[E-015 — surface-aware impact feedback по потребности, N5](tickets/E-015.md#e-015--surface-aware-impact-feedback-по-потребности-n5)

<a id="e-017--переиспользование-актуальных-irradiance-products"></a>[E-017 — переиспользование актуальных irradiance products](tickets/E-017.md#e-017--переиспользование-актуальных-irradiance-products)

<a id="g-013--два-тактических-решения-native-встречи"></a>[G-013 — два тактических решения native-встречи](tickets/G-013.md#g-013--два-тактических-решения-native-встречи)

<a id="e-016--обход-препятствий-rover-под-встречи-главы"></a>[E-016 — обход препятствий rover под встречи главы](tickets/E-016.md#e-016--обход-препятствий-rover-под-встречи-главы)

<a id="g-014--native-встреча-в-существующем-эпизоде"></a>[G-014 — native-встреча в существующем эпизоде](tickets/G-014.md#g-014--native-встреча-в-существующем-эпизоде)

<a id="g-015--локальный-retry-смешанной-встречи"></a>[G-015 — локальный retry смешанной встречи](tickets/G-015.md#g-015--локальный-retry-смешанной-встречи)

<a id="e-018--подготовка-gpu-ресурсов-до-первого-игрового-кадра"></a>[E-018 — подготовка GPU-ресурсов до первого игрового кадра](tickets/E-018.md#e-018--подготовка-gpu-ресурсов-до-первого-игрового-кадра)

<a id="h-008--актуальный-профиль-нового-маршрута"></a>[H-008 — актуальный профиль нового маршрута](tickets/H-008.md#implementation-plan)

<a id="h-009--кандидат-следующего-эпизода"></a>[H-009 — кандидат следующего эпизода](tickets/H-009.md#h-009--кандидат-следующего-эпизода)

<a id="g-016--доводка-существующих-сценариев-по-слепому-тесту"></a>[G-016 — доводка существующих сценариев по слепому тесту](tickets/G-016.md#g-016--доводка-существующих-сценариев-по-слепому-тесту)

<a id="g-017--d4--контур-охлаждения-и-повторяемое-производство"></a>[G-017 / D4 — контур охлаждения и повторяемое производство](tickets/G-017.md#g-017--d4--контур-охлаждения-и-повторяемое-производство)

<a id="g-019--полноценная-глава-связный-маршрут-угроза-и-задача"></a>[G-019 — полноценная глава: связный маршрут, угроза и задача](tickets/G-019.md#g-019--полноценная-глава-связный-маршрут-угроза-и-задача)

<a id="13-журнал-выполнения-и-точка-продолжения"></a>[13. Журнал выполнения и точка продолжения](history/playable-slice-2026-09--10.md#13-журнал-выполнения-и-точка-продолжения)

<a id="e-003--команды-и-артефакты"></a>[E-003 — команды и артефакты](history/playable-slice-2026-09--10.md#e-003--команды-и-артефакты)

<a id="e-004--команды-и-артефакты"></a>[E-004 — команды и артефакты](history/playable-slice-2026-09--10.md#e-004--команды-и-артефакты)

<a id="g-018--связать-готовые-главы-комплекса-2026-10-08"></a>[G-018 — связать готовые главы комплекса (2026-10-08)](tickets/G-018.md#g-018--связать-готовые-главы-комплекса-2026-10-08)

</details>
