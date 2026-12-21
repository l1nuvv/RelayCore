---
name: relaycore-assets
description: Trace RelayCore assets from source through import, bake, receipts and staging to runtime consumption.
---

# RelayCore asset delivery

Identify the changed source, declaration, compiler or generator, product, receipt or fingerprint, staged path and consumer. Verify only the affected chain. Each runtime path has one owner. Keep generated native products out of source `assets/`. Resolve stale inputs by regenerating through the owning target. Preserve generated receipts and manifests as evidence.

## Select the pipeline

| Product | Contract and checks |
| --- | --- |
| GLB → `.rcmodel` | [Supported import](../../../docs/MODEL_ASSETS.md#поддерживаемый-импорт), `cmake/RelayCoreModelAssets.cmake`, importer diagnostics and `scripts/check-model-assets.ps1`. Check the per-model flags and native receipt even for valid glTF. |
| Collision | [Collision assets](../../../docs/COLLISION_ASSETS.md), `cmake/RelayCoreCollisionAssets.cmake` and `cmake/check_collision_assets.cmake`. Verify explicit model pairing and staleness. Render triangles do not supply collision. |
| Irradiance | `cmake/RelayCoreIrradianceAssets.cmake` and affected bake inputs. Verify current fingerprints before reuse. |
| Reflection | [Static reflection probes](../../../docs/RENDERING.md#static-reflection-probes-img-02) and `cmake/RelayCoreReflectionAssets.cmake`. Check level `reflection_probe` and settings signatures. `relaycore_reflection_assets` uses `relaycore_reflection_bake` to produce `.rcreflection`. `relaycore_demo_assets` stages it via `runtime-assets.txt`. Inspect probe placement and lighting in a rendered view. |
| Texture, UI or sound | Check the adjacent README, generator and loader for format, units, channels, color, alpha and naming. Check the generator's output set before running it. For player UI use [RmlUi](../relaycore-rmlui/SKILL.md). |

For [external assets](../../../docs/ASSET_SOURCES.md) inspect the downloaded mesh/maps against the actual consumer. For visual decisions use [art direction](../relaycore-art-direction/SKILL.md).

## Verify delivery

Select product and loader checks via [verification](../relaycore-verify/SKILL.md). Serialize builds sharing a tree and avoid locked runtime DLLs. Isolated physics fixtures avoid shader and irradiance work. Check dependencies before triggering demo bakes.

CTest supplies asset roots. Manual runtime checks require the full staged root including SPIR-V and native products. Restage before F7 and distinguish editor saves from source maps. Check the affected map, rendered view or sound in context. For images inspect seams, alpha edges, consumed channels and unintended baked lighting. Report source, product and staged paths and which consumer checks ran.
