# RelayCore — материалы, освещение и вывод изображения

Текущие настройки, authoring и проверки material/HDR/probe paths. GPU ownership и device contract — [ARCHITECTURE](ARCHITECTURE.md), capture/profiling — [DEVELOPMENT](DEVELOPMENT.md#vulkan-capture-и-validation), [датированные проверки VK14](renderer/).

## Освещение материалов и сглаживание

Local lighting retains up to 32 active sources, ordered by camera distance divided
by radius. The nearest eight keep point shadow maps (six faces each); sources beyond
the shadow budget still contribute direct and volumetric light. Maps exceeding 32
sources emit the existing budget warning and select the nearest 32. This avoids
dropping small visible lights in the current rooms merely because they leave the
eight-source shadow budget. Emissive materials are independent of this selection.

`render.msaa_samples` принимает `1`, `2`, `4`; все три игровые конфигурации
(`engine`, `native_lab_hdr`, `occult_lab_b17`) используют `4`. Отсутствующий ключ
сохраняет `1` для прежних конфигураций и изолированных fixtures. Неподдерживаемый
GPU sample count отклоняется с диагностикой; смена MSAA требует перезагрузки
renderer. Цвет и depth сцены multisampled, shadows остаются single-sample.
Resolve выполняется для мира и viewmodel до HDR tone mapping и UI;
HUD/RmlUi/ImGui остаются в финальном single-sample target.

Metallic/roughness материалы получают мягкую environment specular составляющую:
hemisphere ambient и восстановленные низкочастотные SH radiance из существующих
irradiance probes, с roughness-фильтром и аналитической
[environment BRDF](https://www.unrealengine.com/blog/physically-based-shading-on-mobile).
Это fallback вне authored reflection probe. IMG-02 добавляет статический cubemap
с GGX mip chain и box projection; внутри bounds он заменяет hemisphere/SH specular.
Diffuse probes, прямой GGX, shadows и authored texture data
сохраняются. MSAA сглаживает покрытие геометрии. Опциональные TAA, spatial upscale
и dynamic resolution: [контракт, настройки и проверки VK14-08](renderer/VK14-08.md#selected-contract).

IMG-05 broadens GGX roughness on native normal-mapped PBR surfaces using the
screen-space variance of the mapped normal. The addition to squared GGX alpha is
bounded at .04; flat normals and non-PBR materials retain their existing response.
This filters specular lighting and reflection LOD, without filtering base color,
text or UI and without storing frame history. Matched 48-frame camera arcs are
captured by `relaycore_containment_loop_graphics --hdr --motion` (omit `--hdr` for SDR).

Проверки: `graphics.msaa` (1/2/4×, HDR/SDR, диагональное покрытие, viewmodel,
resize и settled allocations), `graphics.hdr_pipeline`, `graphics.irradiance_probes`,
`graphics.player_ui`, `graphics.containment_loop(_hdr)` и engine config cases.
[Одинаковые игровые кадры до/после](art/g019-lighting-aa-before-after.png).


## HDR scene rendering with SDR output — N3.1

В игровом меню и паузе: «Настройки» → «Режим изображения» → SDR / HDR.
Выбор применяется сразу и сохраняется вместе с настройками игрока; перезапуск
и F7 его сохраняют. Старые settings без `hdr_enabled` наследуют startup config.
При включении HDR меню само выбирает hardware_srgb и подготавливает сцены игры,
редактора и сохранённой editor-return сессии; аргументы запуска не нужны.
При возврате в SDR восстанавливается цветовой путь, выбранный при запуске, и
отключается отдельный FP16/fullscreen pass. Игра, редактор и editor-return сцены подготавливаются
заново при смене color pipeline. Явный startup hardware_srgb также сохраняется.
Ошибка подготовки сохраняет рабочий режим и отображается в меню.

`assets/config/native_lab_hdr.toml` явно включает `render.hdr_enabled = true` и
`exposure_ev = 0`. HDR требует `hardware_srgb` (теперь default запуска); с `legacy_gamma`
startup завершается понятной ошибкой. Default `engine.toml` сохраняет SDR;
обычный запуск теперь выбирает `hardware_srgb`, а `--color-pipeline legacy_gamma`
остаётся явным режимом совместимости. Exposure задаётся в stops: +1 удваивает linear radiance; допустимы
finite значения [-10,10]. Это ручная экспозиция, auto-exposure не добавлен.

```powershell
./build/msvc-debug/src/relaygame/RelayCore.exe --config assets/config/native_lab_hdr.toml --color-pipeline hardware_srgb
```

World/transparent/viewmodel пишутся в `R16G16B16A16_SFLOAT`; lighting/emissive не
обрезаются до 1. Прозрачность смешивается в linear space. Отдельный fullscreen pass
применяет exposure и тот же highlight shoulder, что линейный SDR, затем
существующий postfx в display brightness space (contrast/saturation/grain),
затем возвращает linear RGB и пишет
в sRGB attachment над RGBA8 UNORM storage. UI загружается после tone mapping через
UNORM view в прежних display-space semantics; exposure/postfx не затрагивают его.
Readback/presentation используют encoded RGBA8 без второй sRGB-конверсии. HDR здесь
относится к scene radiance; swapchain/display остаётся SDR.

SDR сохраняет свой lighting path, но плавно сжимает значения выше 0.65 до postfx,
вместо обрезания lighting до 1: яркие поверхности сохраняют градации и детали.
Общий shoulder оставляет значения до 0.65 неизменными, непрерывно по значению и
производной сжимает более яркие значения к 1. HDR больше не добавляет ACES toe и
скрытый множитель 0.6, затемнявшие слабые сигналы; exposure 0 остаётся штатным.
В SDR classic hardware-sRGB и MR postfx также работают после linear → sRGB,
с обратным преобразованием перед sRGB attachment. Legacy classic сохраняет
encoded lighting и UNORM attachment; его арифметика не служит linear reference.

Ambient и `local_light_gain` — скалярные коэффициенты освещения, а не sRGB-цвета;
они одинаковы в SDR/HDR. Их прежнее HDR-only декодирование удалено: оно затемняло
поверхности вне прямого света. Postfx contrast применяется после linear → display
conversion, чтобы не обрезать слабую linear radiance. `graphics.hdr_pipeline`
проверяет тёмные значения и diffuse hemisphere для classic/MR материалов.
`graphics.vulkan_color_baseline` проверяет разделение ярких SDR-значений выше 1,
`graphics.hdr_pipeline` — разделение теней/полутонов и ярких diffuse-значений.
`graphics.hdr_settings` запускает эпизод и сравнивает enabled/disabled shadows
при одинаковой камере; пустое изображение без заметного влияния теней считается ошибкой.
HDR должен сохранять минимум половину суммарного hardware-sRGB SDR shadow contrast.
Legacy SDR записывается отдельно, его lighting arithmetic отличается.
`graphics.containment_color` (`relaycore_containment_loop_graphics --color-audit`)
сравнивает три фиксированных вида G-019 в hardware-sRGB SDR/HDR при EV 0 и
проверяет HDR EV −1/0/+1 через prepared reload. Метрики печатаются как `color_view`,
кадры — `containment-captures/color-*-ev*-hdr.bmp`; это encoded SDR readback.
Captures: `hdr-settings-shadow-{SDR,HDR,hardware-SDR}.bmp`,
`hdr-settings-{door,fan,ceiling}.bmp` в test working directory.

Путь вывода во всех режимах — `B8G8R8A8_UNORM`/`R8G8B8A8_UNORM` с
`VK_COLOR_SPACE_SRGB_NONLINEAR_KHR`. HDR10/PQ/scRGB presentation, BT.2020 и HDR
metadata отсутствуют. Включение Windows HDR оставляет RelayCore SDR-приложением;
DWM выполняет системное преобразование и SDR white mapping. Дополнительная
компенсация white level в renderer не нужна. См. [Microsoft Advanced Color](https://learn.microsoft.com/en-us/windows/win32/direct3darticles/high-dynamic-range)
и [численный аудит цветового пути](color_pipeline_baseline.md#vulkan-sdrhdr-audit--2026-10-08).

HDR format attachment/blend/sampling support проверяется при startup. Изменение
`hdr_enabled` требует prepared backend reload; exposure можно обновлять через
`set_config`. Shader reload атомарно включает mesh/shadow/tone pipelines; resize
пересоздаёт обе color images и descriptor после завершения GPU work. Synchronous
ownership и submission policy сохранены. Fullscreen shader использует
[`SV_VulkanVertexID`](https://docs.shader-slang.org/en/latest/external/slang/docs/user-guide/a2-01-spirv-target-specific.html#using-sv_instanceid-and-sv_vertexid-with-spir-v-target),
поэтому новые device feature bits для DrawParameters не нужны.

```powershell
ctest --preset graphics-debug -R '^graphics\.(hdr_pipeline|hdr_episode)$' --output-on-failure --no-tests=error
ctest --preset graphics-debug -R '^graphics\.(hdr_settings|game_lifecycle)$' --output-on-failure --no-tests=error
# Из build/msvc-debug/tests, RELAYCORE_ASSET_ROOT — staged assets:
./relaycore_vulkan_mesh_tests.exe --profile-native-hdr
```

Irradiance `.rcprobe` и статический reflection `.rcreflection` уже используются;
их bake/runtime contracts описаны выше и в разделе Static reflection probes.


## Вода отстойника

Водная поверхность использует отдельный диэлектрический материал
`scene_water.slang`: IOR 1.333, Schlick Fresnel, GGX-блики, четыре аналитические
волны с подавлением субпиксельных составляющих. Оптическая длина ограничена
глубиной чаши, передаваемой масштабом оси нормали, и opaque depth; цвет
преломления фильтруется по глубине и не должен брать пиксели перед водой.
Поглощение и рассеяние Beer–Lambert имитируют взвесь; отражение — box-projected
запечённая кубическая карта и screen-space trace. Glass остаётся отдельным.

Receiver с `independentBlend` включает immutable opaque source и pass inputs
даже в SDR. Прозрачный проход сохраняет opaque normal/depth и помечает
пиксели непригодными для истории TAA/lens. Без feature или валидного
экранного образца остаётся probe/alpha. HDR композится до tone mapping,
вывод остаётся SDR. Сцены без receiver сами не включают новые проходы.
Стоимость на аппаратном GPU требует измерения.

### Гидравлический перелив

Для общего колодца `transfer_drives` и `transfer_valves` задают два
взаимоисключающих направления. При подготовке уровня из объёма каждой
прямоугольной чаши исключается **объединение** пересечённых статических
AABB (ступени, стены, конструктивные опоры); кусочно-линейная кривая объём–высота
обеспечивает равный перенос массы без двойного вычитания пересечений.
Нативная геометрия B14 вмещает 227,782 м³ в каждую боковую чашу.

Расход `Q = Cd · A(open) · sqrt(2g · (pump_head + h_source - h_receiver))`
берёт истинный ход створки, положительный напор насоса и перепад уровней.
Затухание у сухого забора ограничивает расход, а интегратор ограничивает
перенос остатком объёма. Напор нужен, поскольку заполненная боковая чаша
выше осушённого колодца. Время гидравлики ускорено в 34 раза относительно
игрового времени; это явно настроенная модель расхода, не CFD, не расчёт
турбулентности/плавучести. Динамические объекты и мельчайшая геометрия
в объёмной кривой не учитываются.

Поплавок выражает положение уровня и остаётся авторитетным сохранённым
приводом; новая створка сохраняется, прежние B13/B14/optics снимки
переводятся из точного состава объектов. При занятом ходе поплавка перенос
останавливается. Спуск до осушения не открывается на высоту игрока,
выбранный отвод и сухой возврат остаются неизменными. При 120 Hz
обычный перелив занимает 2,20 с игрового времени, безопасный доступ 3,57 с.

Короткая рябь усиливается в колодце и выбранной чаше по объёму,
фактически перенесённому за шаг. При блокировке поплавка или остановке
перелива она затухает. Интенсивность ряби вычисляется заново после Continue.
На поверхности приёмной чаши из точки над створкой расходятся полосы пены.
Они ориентированы по створке, рассеивают свет помещения и затухают вместе с рябью.
Три частоты интегрирования и оба направления проверены нативной симуляцией;
максимальный численный остаток массы в этом сценарии менее 0,025 л.


## Spatial quality effects — VK14-07

Bloom, SSAO, SSR and homogeneous volumetric lighting are optional renderer
effects, disabled by default and selectable in the saved player settings.
Bloom and SSR use the internal HDR path; output remains SDR. Selecting SDR
disables those two effects. SSAO combines with authored AO on indirect light,
SSR retains reflection probes on rejected/missing hits, and volumetrics replace
opaque distance fog. Player/developer UI is composed after the effects.
The authored controls, resource/pass contract, diagnostic views, captures,
budgets and limitations belong to [VK14-07](renderer/VK14-07.md).

SSAO visibility uses an R32_SFLOAT attachment when the device supports sampled
and color-attachment usage, with RGBA32F retained as the format fallback. Both
store the same float32 red-channel value; consumers do not read the other
components. The existing two scene slots retain the same AO extent and lifetime,
and disabled SSAO allocates no AO target. Measurements and comparisons belong
to [H-008-07f](profiling/H-008-07-2026-10-15.md#h-008-07f-outcome).

## Advanced lighting and lens effects — VK14-09

Optional `[render]` controls `ssgi_quality`, `reflection_quality`, `dof_quality`
and `motion_blur_quality` accept integer 0/1/2. All default to 0. For reflections,
0 retains the existing SSR technique; 1/2 select roughness cone sampling and
require `ssr_enabled`. SSGI and lens effects require internal HDR/hardware sRGB.
Player settings persist these qualities and the menu applies them through a
prepared renderer reload. Selecting SDR disables them; disabling SSR resets its
quality. `dof_focus_distance` is authored in world units, default 8, range
[0.25,100]; quality changes require reload, focus changes reset history.

SSGI replaces the covered fraction of ambient/SH diffuse using four/six
cosine-weighted rays up to three world units, a half-resolution history and
bilateral reconstruction. The source contains current opaque radiance without
SSGI/SSR feedback or volumetrics. Misses retain ambient/probes; material and
screen AO are combined by minimum and applied once to indirect illumination.
Geometry/eligibility rejection, current radiance/coverage clipping and the
existing history-reset contract bound temporal reuse. It cannot recover hidden
or off-screen light and does not replace baked irradiance.

Reflections retain probes for missing/unreliable hits; low/high use two/four
deterministic cone rays. Existing optional TAA filters their final composition.
DoF and motion blur run after TAA, before bloom/tone mapping, with four/eight
depth/normal/motion-compatible taps. DoF radius is capped at three/six internal
pixels; half-frame shutter motion at six/twelve. Invalid history/unknown motion,
transparent/overlay/weapon pixels retain the sharp source. UI is appended at
native resolution afterwards. Small kernels deliberately preserve depth edges
instead of producing cinematic foreground bokeh. Controls default off pending
owner visual preference; [execution evidence](renderer/VK14-09.md) owns local
budgets, checks, captures and limitations.

## Player graphics presets — VK14-14

The player menu offers Low, Balanced, High and Custom. Low disables scene HDR and
optional post effects. Balanced enables internal HDR, bloom, SSAO and TAA. High
also enables SSR, volumetrics, SSGI quality 2 and reflection quality 2. Presets use
native scene resolution and disable dynamic resolution, DoF and motion blur;
individual controls remain available. They preserve volume, sensitivity, FOV,
camera motion, VSync and authored MSAA/shadows. Optional GPU extension paths are
independent of the quality selection.

The existing prepared renderer reload applies the complete selection together.
Only individual settings are saved; the menu derives the preset name from them,
so manual changes show Custom and older settings files remain compatible. These
are explicit user choices, not automatic hardware recommendations. Internal HDR
still presents SDR; physical display HDR is a separate capability. Local evidence
and external acceptance gates: [VK14-14](renderer/VK14-14.md).

## Descriptor indexing — VK14-11a

`render.descriptor_indexing = true` selects the optional scene material table at
prepared-renderer creation. Runtime arrays, nonuniform sampled-image indexing,
partially bound descriptors and sufficient limits are required; unavailable
support uses the pooled material path and logs the selection. The table has a
device-bounded capacity (128 minimum, 512 maximum), including retired materials;
exhaustion reports an actionable error. Defaults remain pooled.

Each slot owns a texture array and surface buffer, updated after its final GPU
completion. Material indices remain stable until retirement; adjacent compatible
opaque instances may share a batch across materials while retaining order.
Transparent/overlay/viewmodel, temporal and shadow rules retain their existing
owners. No update-after-bind or asset-format change is required. Changing the
setting requires prepared renderer reload. [Evidence and budgets](renderer/VK14-11.md).

## Mesh shaders — VK14-11b

`render.mesh_shaders = true` requests EXT mesh shading for opaque camera and
reflection-source geometry at prepared-renderer creation. Availability includes
the extension, enabled mesh-shader feature, output/storage/workgroup limits and
five descriptor sets. Unsupported devices, single-cluster meshes and the existing
`gpu_culled` command path use indexed geometry. The shipped engine config enables
mesh shaders; omitted settings default off. Toggling requires
prepared renderer reload. Logs and `VulkanDrawUsage::mesh_draws/mesh_workgroups`
identify the actual path.

RMDL v6 contains ordered meshlets; procedural and legacy meshes generate them once
at GPU preparation. Conservative local bounds are transformed by each instance's
actual MVP for clip-plane rejection. No occlusion or LOD selection is introduced.
Normals/materials use the existing math, while shadows, temporal inputs,
transparents, overlays and viewmodels retain their indexed passes. The indexed
vertex/index data remains authoritative for picking and other existing consumers.
[Product layout](MODEL_ASSETS.md#meshlets--rmdl-v6) · [Evidence and budgets](renderer/VK14-11.md).

<a id="scene-submission--vk14-10ab"></a>
## Scene submission — VK14-10a/b/c

The Vulkan backend batches adjacent opaque items sharing immutable CPU geometry,
material descriptors and draw flags. It keeps submitted order, including
coplanar opaque surfaces; overlays, transparents and viewmodels remain individual
ordered draws. Single-object batches keep the existing push-constant vertex
transform path. Shadow passes batch adjacent compatible geometry after their
existing caster/range/frustum filters. Each GPU instance retains its own current
transform and original temporal-record index. CPU scene culling and inspector
picking retain their existing owners.

`RELAYCORE_VULKAN_SCENE_SUBMISSION=direct|instanced|indirect|gpu_culled` selects a diagnostic
path when the renderer is created; unknown values fail explicitly. `instanced`
is the default. `direct` issues one indexed draw per item. `indirect` consumes
CPU-authored `VkDrawIndexedIndirectCommand` records, one command per compatible
batch. It uses zero first-instance with a push-constant record offset, requiring
no additional optional device feature. It does not add multi-draw geometry
packing. The two scene slots own mapped instance/command buffers,
flush writes before submission and wait for their final GPU use before reuse or
growth. Storage limits and command-buffer bounds fail explicitly.

`gpu_culled` uses graphics-queue compute to classify transformed opaque mesh AABB
corners against the current pass frustum, compact visible instances in their
original order and generate one indexed indirect command per batch. Shadow
passes retain the existing caster/range filters and also test their own frusta.
Transparent, overlay and viewmodel records are copied without culling or
reordering. Temporal correspondence remains the original submitted record index;
there is no delayed visibility history. Mirroring, nonuniform scale and shear
are included in the actual MVP bound test, with a conservative floating-point
margin at clip planes.

Each slot retains mapped input/metadata and device instance/command output
buffers. A compute command buffer precedes raster in the same timeline
submission; a storage-write barrier makes the outputs visible to vertex and
indirect-command reads. Slot completion protects reuse, growth and reload.
Commands use zero first-instance and the existing push-constant record offset;
no multi-draw, indirect-first-instance or bindless feature is required. Dispatch
sizes and storage/command capacities are checked. CPU grouping and bindings
remain; this path adds neither occlusion nor LOD selection.

The path requires graphics-queue compute, 64-thread groups and four compute
storage bindings. Unavailable support selects the CPU `indirect` path, reported
by the startup capability log and `scene_submission()`. The verification
override `RELAYCORE_VULKAN_DISABLE_GPU_CULLING=1` exercises that fallback;
unknown override/submission values fail explicitly. `draw_usage()` reports
candidate counts without waiting; `capture_draw_usage()` waits and validates
GPU commands to report actual surviving/culled instances.

The renderer fixture offers `--scene-submission` and
`--scene-submission-profile`, `--scene-culling` and `--scene-culling-profile`;
[VK14-10 evidence](renderer/VK14-10.md#vk14-10c-implementation--2026-10-13) owns parity,
performance and the historical map-baseline exceptions.

## Static reflection probes (IMG-02)

The engine accepts one `reflection_probe` per level. Its `origin` is the capture
position; `mins`/`maxs` define world-space influence and box projection. Required
`resolution` is a power of two from 8 to 256, `samples` is 32–1024, and `product`
is a relative `.rcreflection` asset path. The first authored consumer is the central
containment hall. Other levels use SH/ambient specular until a probe is authored
and declared in `cmake/RelayCoreReflectionAssets.cmake`.

`relaycore_reflection_bake level.toml render_authoring.toml output.rcreflection`
uses prepared static opaque geometry, mean linear diffuse reflectance,
unconditional local lights and ambient floor. Six linear radiance faces are GGX
prefiltered into a complete roughness mip chain. Dynamic actors/doors, conditional
lights, transparent geometry, directional light, emission maps and recursive
specular transport are excluded. It is a coarse static room snapshot.

RREF stores position/bounds, resolution/sample count, the baked scene signature
and mip-major +X,-X,+Y,-Y,+Z,-Z RGBA32F radiance. The GPU uploads authored mips
without ordinary box-filter regeneration. `relaycore_reflection_assets` generates
under the native asset root; `relaycore_demo_assets` stages the product, and the
existing `runtime-assets.txt` manifest owns its path.

Version 2 of `.rcprobe` and `.rcreflection` also stores a signature of the
authored geometry, static lights and compiled prop model contents. Runtime and
bakers compare this signature and probe settings without rebuilding lighting
triangles. Rebuilding the asset target upgrades version 1 products. The baker
can keep the old radiance when the prepared scene still matches.

Both probe bakers accept an optional final `[depfile]` argument. CMake waits for
`relaycore_model_assets` before the first bake. Each invocation records the
prepared scene's compiled prop models in `generated/bake-deps/`, even when the
existing product matches. Ninja tracks those files alongside the level, render
authoring, baker and build scripts. If a baker starts reading another asset,
include that input in its dependencies as well as the source signature.

Diffuse and reflection rays traverse a shared CPU BVH. Equal-distance hits
retain the original triangle order for diffuse probes and the historical
traversal order for reflections. Development and final builds use the same
authored sampling settings and product formats.

Verification: `graphics.material_maps_reflections`, `graphics.vulkan_upload`,
`graphics.irradiance_probes`, `graphics.hdr_pipeline`, containment HDR/SDR and native
material/import/reflection cases. [Source and visual evidence](art/img01-03-materials-reflections-ao.md).
