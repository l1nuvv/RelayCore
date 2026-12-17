---
name: blender-rendering-workflow
description: Light, render or diagnose authored Blender stills, turntables, sequences and modeling timelapses.
---

# Authored Blender renders

Use [RelayCore integration](../relaycore-blender/SKILL.md) for the local executable and review paths. Preserve authored cameras, world, lights, materials, volumes and color management. For neutral geometry evidence use [fixed views](../blender-asset-validation/SKILL.md#fixed-views).

- For a requested [modeling timelapse](references/modeling-timelapse.md), capture the actual starting scene and construction milestones. A finished file cannot reconstruct that history.
- For full environments check [composition](../blender-modeling-workflow/references/whole-scene-workflow.md) and, where relevant, [interiors and atmosphere](references/interiors-and-atmosphere.md).
- For [scanned maps and HDRIs](references/poly-haven-materials.md), optional [Poly Haven CLI](scripts/poly-haven-cli.ts) lookup uses Bun or Node with TypeScript stripping. Keep the source manifest and inspect the downloaded material.

## Render the intended view

Set camera, resolution, engine, color management, alpha, samples, denoising, passes and frame range explicitly in durable source. Frame for the intended distance. Light the subject for silhouette separation, contact shadows and controlled highlights. Review low-cost frames for the required cameras before tuning effects. Preserve an uncomposited result for diagnosis where useful.

Run [render_scene.py](scripts/render_scene.py) from the repo root with a fresh output directory. When dependencies or camera names are unclear, use `--inspect-only` first.

```powershell
& $env:BLENDER_EXECUTABLE --background --factory-startup --disable-autoexec `
  --threads 2 --python-exit-code 1 --python .agents/skills/blender-rendering-workflow/scripts/render_scene.py -- `
  --input scene.blend --output-dir build/blender-review/scene/preview-01 `
  --max-edge 800 --samples 24 --denoise preview
```

- Select exact names with repeated `--camera` and space-separated `--frames`. Limit a call to six cameras and twelve camera/frame pairs. Defaults use the active view with caps of 1280 px and 64 samples. Set delivery values explicitly. `--max-edge` caps size while `--render-edge` sets the longest edge and preserves aspect.
- Prefer a verified GPU. Record the effective device and fallback. Keep CPU headroom with two threads and fixed scene thread settings for shared desktop work. GPU rendering and GPU denoising are independent.
- `--denoise preserve` keeps authored settings. Use `preview` for look development, `final` for noisy final stills and `off` for raw comparisons. Check the compositor for an existing denoiser. Inspect fine edges, textures, reflections and contact shadows at delivery size before increasing samples.

## Inspect delivery

Read `render-manifest.json` for actual settings, errors, fallbacks and `renders` paths. Open each required final view. Check composition, exposure, color, texture scale, clipping, noise and shadow grounding. For glass around emission check silhouette and color through the enclosure in the target engine. Resolve scene causes before grading.

Preview motion before committing to a sequence. Lock cameras and lighting, inspect adjacent frames for flicker and review the encoded result for pacing and sync when available. Identify sampled-only checks explicitly. Verify reproducibility from a clean process. Link source, scene, output and manifest. For an external handoff include dependencies, fonts, cache locations and machine limits.
