---
name: blender-modeling-workflow
description: Construct or refine Blender forms, topology, UVs and materials from references for props, assemblies or interiors.
---

# Blender modeling

Use [RelayCore integration](../relaycore-blender/SKILL.md) for project constraints, CLI and delivery type. For a requested [modeling timelapse](../blender-rendering-workflow/references/modeling-timelapse.md), enable real checkpoint capture before the first operation. For a whole room use [scene composition](references/whole-scene-workflow.md) to cover secondary zones and reverse views.

## Establish the form

Derive the required parts, dimensions, relationships, pivots, finish, viewing distance, budget and deliverables from the brief. Use the [contract example](references/modeling-contract.md) for complex assemblies only. Its animation and limits are illustrative. Keep subjective requirements visible in review questions.

For new recognizable subjects or significant shape changes use [reference selection](references/astra-workflow.md#gather-references-that-answer-modeling-questions). For supplied photos follow [image to 3D](references/image-to-3d.md). Establish named cameras, pose, lens and crop, then compare the graybox with matched views. Use [reference overlays](../blender-asset-validation/SKILL.md#reference-fit) when helpful. Check other angles for depth, hidden supports and negative space.

## Build for the requested finish

Use the [stage criteria](references/staged-quality-workflow.md) for finished models. Adjacent stages can share evidence. Review the affected stages of a repair. Wait only at user-requested approval points.

- Keep a deterministic Python entry point for scripted work. Name parts, materials, anchors, dimensions, frames and seeds. Preserve editable scene inputs. Use [procedural patterns](references/procedural-patterns.md) for reusable helpers.
- Resolve profiles, thickness, proportions and connections before surface detail. Choose extrusion, inset, bridge, sweeps, revolved profiles, booleans or controlled subdivision to suit each form. Support moving parts through plausible hinges, rails or guides. Give inspectable secondary areas comparable finish.
- At radius zero use a single pole vertex with a triangle fan. [lathe_mesh.py](scripts/lathe_mesh.py) handles poles and caps. Keep helper dependencies reproducible. Inspect an evaluated prototype after bevels or subdivision before replication. Fix repeated defects in the generator and preserve intended seams.
- Keep curves and silhouette smooth at the intended distance unless deliberate faceting is requested. A triangle ceiling is a limit. Inspect bevel widths, normals, supports and material breaks. Match UV scale, grain direction, roughness and contact detail. Preserve intentional low-poly styling.

## Review the result

Inspect inexpensive views after coherent changes. Compare with the references and open detail views for ambiguous edges, intersections and supports. A blockout is deliverable only when requested. For completed models use [fixed multiview validation](../blender-asset-validation/SKILL.md) and reproduce the result from a clean process. For a local repair preserve the accepted source, compare matched views and regenerate from the source.

For render-only work use [authored renders](../blender-rendering-workflow/SKILL.md). For game delivery export GLB, inspect a fresh import and complete the native checks in project integration. Link the requested source, artifacts and actual evidence. Identify any unresolved visual or export constraint.
