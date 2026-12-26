# Статические модели

Текущий pipeline: GLB → native `.rcmodel` v6 (reader принимает v1–v6), с отдельными collision/probe products. Авторинг и staging описаны в [MODEL_ASSETS](../../docs/MODEL_ASSETS.md#статические-модели-glb--native-product). Ниже сохранены источники прежних OBJ/BMP и native-семейств; OBJ не задаёт материалы текущего native viewmodel.

`shotgun_body.obj` и `shotgun_pump.obj` — Stevens Model 520 из предоставленного
автором архива `low-poly-stevens-model-520a.zip` ([источник](https://sketchfab.com/3d-models/low-poly-stevens-model-520a-275af36ee49545f3bdf117329f72745f)).
Корпус — 1206 треугольников, цевьё — 380; патроны исключены. Общая длина 1,02 м,
+Y вверх, ствол по -Z. `shotgun.bmp` — 32×32, палитра цветов исходных материалов
без освещения и AO. Две жёсткие части используют одну палитру; помпа двигается
отдельным transform в игре. OBJ остаются исходной геометрией обоих представлений.
Руки и готовые анимации в supplied исходнике отсутствуют. VIS-35 использует эти
OBJ без замены геометрии для native viewmodel с перчатками/рукавами и отдельными
материалами: `scripts/export-shotgun-view-glb.py`,
`content/models/shotgun_view.blend` и `shotgun_view_{body,pump}.glb`.
VIS-36 экспортирует из тех же двух meshes и материалов `shotgun_world.glb` без
рук. Runtime pickup использует `models/shotgun_world.rcmodel`, лежит на боку и
сохраняет исходные 1,02 м. `pickup_surface_y` указывает render-only высоту опоры;
origin/size взаимодействия и save fingerprint от этого поля не меняются.

Для повторного экспорта открыть исходный `.blend` через Blender в background:

```powershell
blender --background --factory-startup --disable-autoexec 'Stevens Model 520.blend' --python scripts/export-shotgun.py
```

Для `enemy_rover` скрипт [build-security-rover.py](../../scripts/build-security-rover.py)
создаёт корпус с двумя объективами и четыре колеса. Игра загружает
`security_rover_body.obj` и `security_rover_wheel_0.obj`…`security_rover_wheel_3.obj`.
Собранный `security_rover.obj` служит образцом (0,95 м, 2 940 треугольников).
Колёса вращаются вокруг локальной оси X на высоте 0,20 м. Их центры расположены
при X = ±0,32 м и Z = ±0,22 м. У обломков `security_rover_destroyed.obj`
открыт приводной отсек, оптика сорвана. Все части используют прежнюю текстуру
`security_rover.bmp` из `security_rover_source.png`.

Для `gameplay_entity` с `kind = "turret"` скрипт
[build-security-turret.py](../../scripts/build-security-turret.py) создаёт
`security_turret.obj` и `security_turret_destroyed.obj` с одноимёнными BMP.
Размер задаёт сущность. В локальных координатах опорная плита лежит на Z = −0,50,
срез ствола находится в (0, 0,01, 0,49). После разрушения плита остаётся на стене,
головка поворачивается вниз на боковых шарнирах, индикатор гаснет.
Оба генератора запускаются системным Python и используют [security_obj.py](../../scripts/security_obj.py).

`power_fuse.obj` — керамический силовой картридж с металлическими контактами
для предмета `power_fuse` на столе входного помещения. Диффузная текстура
`power_fuse.bmp` и геометрия создаются скриптом `scripts/build-power-fuse.py`.

`service_cylinder.obj` — оригинальный баллон высотой 1.508 м с округлым плечом,
открытым маховиком и спицами, 832 треугольника. Исходник геометрии:
`scripts/build-service-cylinder.py`. Экземпляры стоят у стены стартовой комнаты
в `power_restoration.toml` и `test_room.toml`.

## Модули поста наблюдения

Ставьте их как `prop_static` с `model = "models/station_desk.rcmodel"` или другим
именем из таблицы. В игре +Y направлен вверх, +Z к оператору. Все размеры в метрах
при единичном масштабе. Пол, стены и потолок крепятся к твёрдым поверхностям
карты. Коллизия и материал для шагов остаются у этих поверхностей.

| Имя | Геометрия и привязка |
| --- | --- |
| `station_desk` | Стол с тумбой, 1,80 × 0,853. Центр на полу, столешница на высоте 0,770. |
| `station_crt` | ЭЛТ, системный блок и клавиатура, 0,564 × 0,748, высота 0,534. Ставить по центру столешницы. Осциллограмма статична. |
| `station_bench` | Верстак 2,40 × 0,90. Рабочая высота 1,10, верх борта 1,312. Указать `collision_asset = "collision/station_bench.rccollision"` для проезда ровера в проём 2,00 × 1,00. |
| `station_rack` | Стойка 0,78 × 0,829 с учётом кабелей, высота 2,05. Корпус занимает Z от −0,345 до +0,374. |
| `station_tile`, `station_tread` | Плитка и рифлёная сталь. Квадрат 2,40 × 2,40, начало в центре основания. Видимая поверхность на 0,004 выше основания. |
| `station_wall`, `station_hatch` | Панель 2,40 × 3,60. Начало посередине у пола, тыл на Z = 0. Выступ до 0,115, у неподвижного люка с ручкой оставить 0,32. |
| `station_ceiling` | Секция 2,40 × 2,40 с продольным кабельным лотком. Начало в центре верхней плоскости. Нижняя точка на 0,312 ниже. |
| `station_light` | Светильник 1,385 × 0,385. Начало в центре подвеса, нижняя точка на 0,423 ниже. Вдоль лотка поставить с `angles = [90, 0, 0]` и смещением +0,28 по X от центра секции. Освещение задаёт отдельный `render_light` под лампами. |

Например, если основание пола на Y = 0, стол ставится на Y = 0,004, компьютер
на Y = 0,774. Для расстановки мебели с коллизией используйте локальные
`collision_mins` и `collision_maxs` в пределах корпуса, у верстака нужен
[отдельный набор из четырёх боксов](../../content/collision/station_bench.toml).

[Генератор](../../scripts/export-station-kit.py) сохраняет редактируемые
`.blend` со встроенными текстурами и `.glb` в `content/models`.
Команда для Blender 5.3.1 из корня проекта, для всей серии убрать `-- --model=station_crt`.

```powershell
blender --background --factory-startup --disable-autoexec --threads 2 --python-exit-code 1 --python scripts/export-station-kit.py -- --model=station_crt
```

Для фактуры использованы [Blue Metal Plate](../../content/third_party/polyhaven/containment/README.md)
и [Concrete Wall 001](../../content/third_party/polyhaven/pressure_transfer/README.md)
из локальной библиотеки Poly Haven. На экране показан [сигнал C2](../../content/graphics/instruments/waveform.png).
Легенды и клавиатуру генератор печатает шрифтом [Roboto Mono](../fonts/RobotoMono-Regular.ttf).

## Лабораторный набор B-17

Исходники в `content/models`: `.blend` для редактирования и `.glb` для штатного
импортера `.rcmodel`. Размеры в метрах; в игре +Y вверх, лицевая сторона +Z.
`scripts/export-native-lab-glb.py` воспроизводит стол, силовой шкаф, CRT-терминал,
приборную стойку, вентиляцию, резонансную установку, вывеску, защитный костюм,
бетонную арку, трубы с клапаном, доску, предупреждения, принадлежности и пульт.
Фигура учёного статична. Вооружение использует существующий Stevens 520.
Микроскоп `lab_microscope`, мультиметр `lab_multimeter`, монитор
`surveillance_monitor` и прибор `analog_navigation_instrument` адаптированы из
CC0-моделей Poly Haven через `scripts/export-polyhaven-lab.py`. Источники,
авторы и преобразования перечислены в `content/third_party/polyhaven/README.md`.

```powershell
blender --background --factory-startup --disable-autoexec --python scripts/export-native-lab-glb.py
# Для одного изменённого исходника:
blender --background --factory-startup --disable-autoexec --python scripts/export-native-lab-glb.py -- --model=lab_notes_board
```

Печатная графика и её воспроизведение описаны в `content/graphics/README.md`.
Набор размещён в `occult_lab_b17.toml`, а служебные детали — на пяти игровых
картах. Стол сохраняет существующую нативную коллизию и открытый проход снизу.
`scripts/run-lab-b17.ps1` запускает существующую RelWithDebInfo-сборку с профилем
B-17 и `hardware_srgb`, как в проверочных кадрах.
Новые крупные предметы B-17 используют явно заданные AABB; настенные детали
и мелкие принадлежности не перекрывают маршруты.

## Импорт OBJ

Экспортировать OBJ с триангуляцией, UV и нормалями; Y вверх, размеры в метрах.
Поддерживаются `v x y z`, `vt u v`, `vn x y z`, треугольные `f v/vt/vn` с положительными
и отрицательными индексами. Сглаживание должно быть записано в нормалях.
`o`, `g`, `s`, `mtllib`, `usemtl` не меняют геометрию: карта явно назначает одну
diffuse-текстуру всему мешу; MTL и несколько материалов пока не импортируются.
Отсутствующие UV/нормали, вырожденные треугольники, полигоны и неподдерживаемые
геометрические команды отклоняются с именем файла и строкой.

Текстура — BMP RGB/RGBA, непрозрачный albedo. UV имеют начало снизу слева.
Применяются освещение, туман, тени и цветовой режим сцены; процедурный материал
стены поверх модели не накладывается. Alpha-cutout, скелет и анимации не поддерживаются текущим static importer.

```toml
[[entity]]
classname = "prop_static"
origin = [-4, 0, -3]
angles = [30, 0, 0] # yaw, pitch, roll, градусы
scale = [1, 1, 1]   # необязательно, положительные компоненты
model = "models/service_cylinder.obj"
texture = "models/service_cylinder.bmp"
collision_mins = [-0.25, 0, -0.25]
collision_maxs = [0.25, 1.52, 0.25]
collision_material = "Metal"
```

Пути относительны к `assets`. Коллизия необязательна; при её наличии все три
поля обязательны. Это отдельный локальный бокс, после трансформации превращаемый
в охватывающий мировой AABB. Он блокирует движение, выстрелы и взаимодействие;
его материал определяет шаги и приземление. Треугольники OBJ не становятся коллизией.

Для native `models/<имя>.rcmodel` доступен отдельный opt-in
`collision_asset = "collision/<имя>.rccollision"` вместо трёх box-полей выше.
Collision product явно связан с моделью, компилируется из отдельного authored source
и проверяется при подготовке сцены; render triangles не используются автоматически.
`lab_bench` сохраняет проход снизу через `content/collision/lab_bench.toml`.
Контракт, сборка, receipts и editor inspection описаны в
[COLLISION_ASSETS.md](../../docs/COLLISION_ASSETS.md), GLB import и scalar
metallic/roughness opt-in — в [MODEL_ASSETS](../../docs/MODEL_ASSETS.md#поддерживаемый-импорт).

## Владение и перезагрузка

`Renderer::static_models()` владеет кэшем модели и текстуры до уничтожения рендерера.
Подготовка `WorldSceneRenderer` получает общие неизменяемые ресурсы; экземпляры
хранят только ссылку и матрицу. В кадре нет загрузки или проверки файлов.
При подготовке/перезагрузке сцены сравниваются размер и время изменения обоих
файлов: неизменённая пара переиспользуется, изменённая загружается до замены записи.
Старые сцены сохраняют старый ресурс до освобождения ссылки. Ошибка загрузки
не заменяет рабочую сцену. При внешнем редактировании нужно сохранять новое время
изменения файла. Цветовые режимы используют разные GPU-текстуры.

Игра переводит сущности карты и текущее состояние в очередь отрисовки.
Движковый `Renderer` получает меш, матрицу, проход, необязательную diffuse-текстуру,
свет и камеру. Он не читает задания, инвентарь или условия открытия дверей.
`RelayGame::WorldSceneRenderer` — игровая подготовка представления, а не движковый рендерер.

## Текстура баллона

`service_cylinder_source.png` создан встроенным imagegen. `service_cylinder.bmp`
— уменьшенная до 256×256 копия для текущего загрузчика SDL. Это самостоятельный
материал окрашенного металла, не фрагмент атласа стен.

Prompt: “Create a seamless tileable square base-color diffuse texture for an original
retro industrial game asset: muted desaturated olive-green enamel painted metal on
a portable compressed-gas cylinder. Flat orthographic material scan, fills entire
image edge to edge, very restrained fine paint mottling, subtle small chips showing
gray steel, most paint intact, medium value olive gray-green. No lighting, no shadow,
no ambient occlusion, no highlights, no objects, no borders, no text, no logos, no
labels, no seams, no perspective. This is a pure albedo material for UV mapping a
1.4 meter high cylinder in a Half-Life-era inspired original indoor laboratory game;
readable at 256x256. Save the generated asset for use in the local project.”
