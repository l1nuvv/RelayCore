---
name: blender-iterative-refinement
description: Critique a completed Blender candidate or compare a requested source repair against its preserved baseline.
---

# Review a completed candidate

Use [RelayCore integration](../relaycore-blender/SKILL.md) for project constraints. Routine construction already includes visual review. For critique alone report findings and leave the source and artifacts unchanged.

## Establish evidence

Identify the brief's critical requirements, excluded work and hard limits. Preserve the candidate, editable source, relevant exports, metrics and matched views. Record the invariants that matter, such as overall world bounds, orientation, approved forms, names, hierarchy, materials, editable controls and frame range. Use [continuity guidance](references/astra-workflow.md#preserve-continuity-during-long-work) if interrupted.

Open the actual images or sequence. Mark critical requirements pass, fail or unclear with a view or timestamp. Distinguish observed problems from hypotheses. Prioritize missing subjects and relationships, failed technical gates, construction or shading defects, then polish.

For mechanisms trace driver, connector, guide, attachment and final state through the required frames. Anchor agreement cannot prove visible contact. For glass and emission verify that the enclosed silhouette and color remain readable under the target exposure.

## When repair is requested

Fix the highest-impact demonstrated cause in editable source. Rebuild a wrong primary form before polishing it. Regenerate affected outputs in a separate location. Compare using the same Blender build, selection, cameras, lighting, frames, resolution, export path and [validation](../blender-asset-validation/SKILL.md). Check whole-assembly limits as well as individual parts.

Retain the repair only if the defect improves, critical requirements pass and no hard gate or approved invariant regresses. Preserve the original on failure and explain any unresolved tradeoff. Never roll back unrelated work.

When a benchmark requires `iteration_review.json`, include the contract, original and final evidence paths, requirement judgments, defect, cause, repair, invariants and decision (`retain_repair`, `retain_candidate` or `blocked`). Keep creator review independent of hidden judging criteria and other submissions.
