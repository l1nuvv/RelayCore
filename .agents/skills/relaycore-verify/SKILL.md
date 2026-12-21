---
name: relaycore-verify
description: Select RelayCore build and test targets or diagnose failed, empty or skipped CMake/CTest checks.
---

# RelayCore verification

For uncertain coverage, use the affected row of the [check matrix](references/check-matrix.md). Confirm commands in `CMakePresets.json`, target dependencies and test registrations. See [narrow checks](../../../docs/DEVELOPMENT.md#узкие-проверки) for local examples.

- **Build.** For MSVC check the developer environment and `VCPKG_ROOT`. Reuse the configured tree. Build the target supplying each selected test and its inputs. Similarly named build and test presets can cover different targets.
- **Select.** CTest filters match registered names. Doctest filters select cases inside a binary. Preview an uncertain selection with `ctest -N` and the same filters. Use `--no-tests=error` when running it and confirm the intended cases actually ran.
- **Interpret.** Check the summary or JUnit for failures and skips. Graphics exit 77 means `Skipped` even with CTest exit zero. A graphics gate needs executed cases, no failures or skips and clean expected validation output. Compilation and loader/layer probes leave device and presentation behavior unverified.
- **Recover.** Distinguish a missing executable, stale staging or unavailable desktop from a product failure. Correct the affected prerequisite and rerun the affected selection. For GPU failures use [Vulkan investigation](../relaycore-vulkan-investigate/SKILL.md).

Record the command and executed, skipped and failed counts against the tested revision and local changes. Stop when the affected contract is covered. Old captures cannot validate changed behavior.
