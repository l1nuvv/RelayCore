---
name: relaycore-vulkan-investigate
description: Diagnose RelayCore Vulkan startup, presentation, synchronization, validation or rendered-image failures.
---

# Vulkan investigation

Reproduce the first failing operation with the actual executable, assets, settings, GPU/driver, validation and desktop state. Use the [capture procedure](../../../docs/DEVELOPMENT.md#vulkan-capture-и-validation) and the affected [runtime owner](../../../docs/ARCHITECTURE.md). Select the branch that explains the symptom.

For long validation logs, use the [verification skill's output workflow](../relaycore-verify/SKILL.md). Retain the first failure, exact reproduction settings and raw log. For traces across unfamiliar C++ symbols use the project tool selection in [AGENTS.md](../../../AGENTS.md).

- **Startup or presentation.** Inspect `VulkanDevice` diagnostics. Both loader and selected device need Vulkan 1.4. Unsupported configurations must fail with actionable diagnostics. The former 1.3 override is gone. Check required features, queues, SDL surface and presentation independently of the loader/layer probe and optional capabilities.
- **Shader or pipeline.** Follow Slang compilation through staged SPIR-V to the failing pipeline. Confirm which file the process actually loaded.
- **Lifetime or synchronization.** Trace producer, consumer, queue, layout, stage/access and completion across recreation, failure and shutdown. Follow existing VMA, device and presentation ownership. Start with core and synchronization validation. Use process-local GPU-assisted validation only for unresolved shader access, restoring settings afterwards. Preserve the strict CTest warning gate.
- **Image.** Compare the affected accepted frame and [color, HDR and material path](../../../docs/RENDERING.md). For motion-only defects locate the failing frame or transition in a recording when available. Use RenderDoc for a remaining attachment, barrier, descriptor, draw or pixel question. Keep baselines unchanged until the difference is explained.

Use [verification](../relaycore-verify/SKILL.md) for the nearest registered regression and repeat the reproduction after an authorized fix. A locked desktop, failed readback, skip or empty selection leaves a gap. Report causal evidence, the affected contract and unavailable checks. For measured timing use [profiling](../relaycore-profile/SKILL.md) without GPU-AV. For migration evidence use the [VK14 register](../../../docs/PLAYABLE_SLICE_ROADMAP.md#vk14).
