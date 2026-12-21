---
name: blender-asset-validation
description: Inspect evaluated Blender meshes, reference fit, fixed multiview renders, motion samples or fresh exports.
---

# Blender asset validation

Use [RelayCore integration](../relaycore-blender/SKILL.md) for the executable, output locations and delivery contract. Review existing artifacts read-only. For new output use a separate directory per revision. Apply [quality gates](references/quality-gates.md) to the requested artifact. For interrupted reviews use [continuity guidance](references/astra-workflow.md#preserve-continuity-during-long-work).

## Inspect the mesh

From the repository root, with `$asset` and `$out` set to the actual input and a fresh review directory, use the local helpers.

```powershell
$scripts = '.agents/skills/blender-asset-validation/scripts'
$flags = @('--background', '--factory-startup', '--disable-autoexec', '--threads', '2', '--python-exit-code', '1')
& $env:BLENDER_EXECUTABLE @flags --python "$scripts/inspect_asset.py" -- --input $asset --output "$out/metrics.json"
```

Check process status and inspect the report. Compare authored and evaluated density, modifiers, triangles, coordinate validity, transforms, world bounds, hierarchy, connected components, UVs, normals, materials, images and actions as relevant. Use aggregate bounds for overall size limits. Open boundaries or multiple components can be intentional.

For collapsed faces or zero-length edges use [diagnose_topology.py](scripts/diagnose_topology.py) with `--input`, `--output` and optional `--object` or `--limit` after the same Blender prefix. Locate the region in evaluated space before repairing source. For joints, check each real connector. Separated bounds can establish a gap. Overlapping bounds or coincident anchors leave physical contact unproven. Inspect world-space endpoints and transform corrections back to local space.

## Fixed views

```powershell
& $env:BLENDER_EXECUTABLE @flags --python "$scripts/render_evidence.py" -- --input $asset --output-dir "$out/views"
```

Read `evidence.json` for paths. Open the perspective image and `contact_sheet` covering perspective, front, back, left, right and top for final model review. Inspect silhouettes, orientation, proportions, functional connections, gaps, intersections, texture seams, material clarity, faceting and detail at intended scale. Open full-size views where uncertain. For people check whole-body proportions, fitted garments, hands, feet, face and skin continuity against references and required poses.

- For a repair use `--views perspective,front --resolution 256` or two revealing angles. Add `bottom` for underside joints or `--focus-objects '["Leg_FL","Seat"]'` for detail. Partial and detail previews supplement the complete view set.
- Inspect the automatic presentation for contrast. For comparisons pin the same `--presentation neutral`, `dark` or `light`, framing and settings version. This renderer replaces scene lighting and cameras. Use [authored rendering](../blender-rendering-workflow/SKILL.md) for the intended look.

## Reference fit

Run [compare_reference.py](scripts/compare_reference.py) with `--input`, `--reference`, `--camera` and `--output-dir`. Freeze pose and crop across geometry edits. Use `--mask` only with a reviewed same-size white subject on black. A silhouette score measures coverage, leaving depth, occlusion and transparent appearance to inspect separately.

For framing errors use [fit_reference_camera.py](scripts/fit_reference_camera.py) with `--input`, `--camera`, `--output-dir`, `--width`, `--height` and `--landmarks-json`. Supply 3–32 separated points with `name`, `objectName`, normalized top-left `referenceUv` and optional object-local `localPoint`. The fit adjusts scale or focal length and lens shift only. Verify the overlay before retaining camera settings.

## Motion and export

Use [inspect_motion.py](scripts/inspect_motion.py) with `--input`, `--output`, `--frames 1,12,24 --targets Body` for sampled deformation, transforms and cache metadata. Verify cache coverage. Check critical frames and playback for timing, contact and continuity. Sampled hashes alone cannot prove continuous motion.

When export is part of delivery, inspect and render the exported file in a fresh Blender process. Compare required names, hierarchy, dimensions, materials, UVs, shading and any supported actions against the authored scene. Report metrics separately, with paths, defects and unverified properties. Native RelayCore GLB is static and needs its own importer and runtime checks.
