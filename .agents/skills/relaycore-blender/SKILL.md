---
name: relaycore-blender
description: Coordinate RelayCore Blender production, from requested model or render to native-compatible game export.
---

# RelayCore Blender production

Determine the requested output and work through the applicable checks. Use [art direction](../relaycore-art-direction/SKILL.md) for visual decisions and [asset sources](../../../docs/ASSET_SOURCES.md) for external models, maps and HDRIs. Preserve supplied references, accepted shapes and user files.

| Request | Applicable workflow |
| --- | --- |
| Explain or fix a Python API issue | [Blender API](../blender/SKILL.md) |
| Build a prop, assembly or interior | [Modeling](../blender-modeling-workflow/SKILL.md) |
| Build an editable generator | [Geometry Nodes and procedural systems](../blender-procedural-workflow/SKILL.md) |
| Deliver a still, sequence or requested build timelapse | [Authored rendering](../blender-rendering-workflow/SKILL.md). Plan a timelapse before modeling. Render-only work ends at reproducible source, scene, images or video and render evidence. |
| Inspect geometry, fixed views or a fresh import | [Asset validation](../blender-asset-validation/SKILL.md) |
| Critique or repair a completed candidate | [Refinement](../blender-iterative-refinement/SKILL.md). A critique alone is read-only. |

Use only relevant specialists. Their links back here provide shared project constraints. Reuse sections already read. Standalone scripts are installed locally. MCP, SceneIR and separate character or benchmark plugins are optional and cannot be assumed available.

## Run locally

Resolve Blender through `BLENDER_EXECUTABLE`, PATH or the Windows installation including Steam's uninstall `InstallLocation`. Record `--version`. Imported helpers target Blender 5.2 LTS. Preserve the installed version. With the resolved executable assigned to `$env:BLENDER_EXECUTABLE`, run from the repo root and substitute the actual script and arguments.

```powershell
& $env:BLENDER_EXECUTABLE --background --factory-startup --disable-autoexec `
  --threads 2 --python-exit-code 1 --python scripts/<generator>.py
```

Run one Blender job at a time on the shared desktop. Use a verified GPU for substantial renders. Keep review output in `build/blender-review/<asset>/<revision>/` and durable source in existing project locations. Reproduce the final deliverable from clean inputs. Open the relevant views and report actual evidence paths.

## Native model delivery only

Use the [model family](../../../docs/ART_DIRECTION.md#семейства-моделей) to decide what has to read at gameplay distance. Follow [supported import](../../../docs/MODEL_ASSETS.md#поддерживаемый-импорт) and the existing exporter for meter scale, origin, basis and per-model options. Inspect evaluated geometry after realization. Keep collision separate.

- Use static opaque core glTF, opaque base-color texels, embedded PNG/JPEG, `TEXCOORD_0`, repeat wrapping and supported linear/trilinear or omitted filters. Bake procedural surfaces and tiling into supported maps and UVs. Avoid extensions, texture transforms, skins, animation, morphs, alpha and double-sided materials.
- Inspect seams, grain, stretching, texel density, mirrored winding and tangent handedness. Base color and emissive RGB use sRGB. Normal, MR and AO maps are linear. Export tangents for +Y normals. Preserve UV and green-channel orientation.
- Metallic/roughness uses the per-model `--metallic-roughness` opt-in. G roughness and B metallic multiply factors. R occlusion strength affects indirect light. Use independent linear emissive factors in [0,1]. Check the intended [SDR/HDR exposure](../../../docs/RENDERING.md). Emission alone cannot illuminate neighboring geometry.

Inspect the GLB in a fresh process, then use [asset delivery](../relaycore-assets/SKILL.md) for native compilation, staging and a representative game view. State any gap between Blender, native import and runtime evidence.
