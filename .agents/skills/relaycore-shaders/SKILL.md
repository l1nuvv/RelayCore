---
name: relaycore-shaders
description: Author or change RelayCore Slang shaders, material response, lighting and post-processing effects for Vulkan. Use relaycore-vulkan-investigate for pipeline failures, validation errors or unexplained image corruption.
---

# Change a rendered effect

Define the visible change at a known camera, distance and light state. Use [art direction](../relaycore-art-direction/SKILL.md) for the target appearance and [rendering](../../../docs/RENDERING.md) for the supported paths. Check whether the existing material or light parameters already express it.

## Follow one pixel

- Start at the affected pass in [Vulkan Slang sources](../../../assets/shaders/vulkan/) and locate its entry point, stage, defines and shared includes in [CMake](../../../CMakeLists.txt). Identify the producer of each input and the next consumer of the output. Compare bindings, layout, units and packing with the host data before changing an interface.
- Work in a consistent coordinate space. Check normal transforms, depth conventions and UV orientation as relevant. For lighting, follow texture decoding, linear operations, [HDR tone mapping](../../../assets/shaders/vulkan/tone_mapping.slang) and output encoding. Preserve UI composition and the affected fallback.
- Isolate the effect with neutral and extreme inputs. For a view-dependent highlight, hold the light still and move the camera, then reverse the experiment. For a temporal effect, compare a stationary view, a pan and a history reset.

## Verify the shipped path

Use [verification](../relaycore-verify/SKILL.md) to rebuild the affected consumer and stage its SPIR-V. `relaycore_vulkan_shaders` checks compilation. Confirm the runtime loaded the changed variant. For dependency tracking changes see `relaycore.tooling.shader_dependencies` in [CTest](../../../tests/CMakeLists.txt).

Compare the same scene, settings, exposure and action before and after. Choose the closest registered graphics case, such as `graphics.special_materials` for surface changes. Inspect motion when relevant. Explain unexpected differences through [Vulkan investigation](../relaycore-vulkan-investigate/SKILL.md) before touching baselines. Use [profiling](../relaycore-profile/SKILL.md) for cost claims.

[Adapted sources](../GAMEDEV_SOURCES.md#relaycore-shaders)
