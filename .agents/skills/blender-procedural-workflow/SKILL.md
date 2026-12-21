---
name: blender-procedural-workflow
description: Build and test editable Blender Geometry Nodes, scatter, instancing and parameterized generators.
---

# Procedural Blender systems

Use [RelayCore integration](../relaycore-blender/SKILL.md) for execution and game constraints. For substantial form changes use [reference guidance](references/astra-workflow.md#gather-references-that-answer-modeling-questions).

## Define what may vary

Keep source assets separate from generated output. Expose meaningful controls with units, ranges and defaults. Name groups, sockets, modifiers, instances and materials. Preserve dependent constants and seeds in durable source. Where revisions need stable instances, derive randomness from stable IDs instead of evaluation order.

Prove the main placement or shape rule from multiple views before layering variation. For terrain and scatter check normal alignment, slope, exclusion zones, falloff, overlaps, clipping, scale and silhouette. For animated or simulated inputs identify evaluation order and cache boundaries.

## Check the parameter range

Inspect the default, applicable limits and a seeded variation. Exercise empty or dense inputs when they can break the contract. Compare evaluated output, transforms, material assignment and triangle or memory cost against the intended budget. Keep instances until an operation or export requires realization. Verify the realized result separately.

For delivered generators include editable source, scene, controls, seed, dependencies and tested configurations. GLB cannot preserve the editable graph. When delivering an export use [validation](../blender-asset-validation/SKILL.md) on the fresh import. For art-directed images use [rendering](../blender-rendering-workflow/SKILL.md).
