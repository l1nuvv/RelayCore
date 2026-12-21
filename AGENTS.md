# RelayCore

RelayCore is a C++20 engine and a GoldSource-inspired indoor FPS under one-developer direction. Favor a small playable slice that one person can debug, profile and ship. Windows 11, MSVC, CMake presets, Ninja, vcpkg manifest mode and CLion are primary. Runtime requires SDL3 and direct Vulkan 1.4. Tests use doctest and profiling uses Tracy.

## Evidence and scope

- Implement the requested outcome through verification and local commit. Reviews and analysis are read-only. Resolve routine choices from the existing product. Ask only when missing information changes the result materially. Honor explicit approval points and continue independent work.
- Work solo unless the user requests delegation. Leave model and effort selection to the user.
- Prefer current source, presets, test registrations and runtime evidence to historical plans. Confirm a suspected defect before changing behavior.
- For gameplay, milestones, architecture, rendering, dependencies, setup or design, use the [owner guide](docs/AGENT_TASK_GUIDE.md#evidence-and-scope). Consult the [docs index](docs/README.md) if ownership is unclear. Preserve acceptance criteria, decisions, provenance and evidence limits in the owning ticket. Plans and reference scenes confer no additional scope.

## Context and tool use

- Use `agent-skills:context-engineering` when starting a substantial investigation, switching subsystems or revising agent instructions. Keep the goal, constraints, owner and evidence in context. Reuse confirmed findings and recheck only affected facts after changes or interruptions. Load each relevant skill once per conversation.
- Start with `rg --files` and `rg -n` scoped to the affected owner, direct callers and nearest tests. Read matching ranges. Widen for a concrete unanswered question. Respect ignore files. Avoid repository-wide ignore bypasses and recursive PowerShell enumeration from the root. Address ignored build files by specific path.
- Use Graphify for unclear cross-module dependencies or impact analysis. Query a relevant local graph with `graphify explain "Symbol" --graph <graph.json>` or `graphify path "A" "B" --graph <graph.json>`. Check paths, overloads and edges against current source with `rg`. Missing edges do not prove absence.
- If repeated queries justify indexing and no current graph covers the task, copy only relevant tracked source files into a dedicated ignored directory under `build/`, preserving relative paths. From the project root run `graphify update <directory> --no-cluster` for local code extraction. Reuse `<directory>/graphify-out/graph.json` while inputs match. Keep generated data out of source and Git. Skip indexing for simple lookups and read-only reviews.
- Use `ponytail:ponytail` for implementation, refactoring and code review. Prefer existing helpers and the smallest complete change. Cover affected callers, fixtures and tests. The task's acceptance criteria and verification requirements still apply.
- If available, use RTK for verbose command summaries and Repomix for a bounded set of related files when joint inspection is necessary. Preserve original exit codes, failures, skips and diagnostics. Save large raw logs locally and report counts, relevant errors and paths. Never infer success from filtered output.
- When a tool or skill is unavailable, continue with scoped searches, direct reads and native commands. Do not install tools, send code to external services or generate repository-wide context bundles for routine work. Claim token savings only against a comparable baseline.

## Implementation

Follow nearby idioms, module boundaries, explicit ownership and RAII. Preserve authored behavior and actionable validation. Make format, path, preset, tool or dependency changes explicit. Test observable behavior and invariants. Introduce abstractions only for concrete needs.

Use the [implementation constraints](docs/AGENT_TASK_GUIDE.md#implementation) and [anti-slop rules](docs/AGENT_TASK_GUIDE.md#anti-slop-rules) for code changes. Consult only relevant sections and skills. Reuse context already read.

| Task | Start here |
| --- | --- |
| Player acceptance or gameplay ticket | [Playtest](.agents/skills/relaycore-playtest/SKILL.md) |
| Player HUD, menus or input | [RmlUi](.agents/skills/relaycore-rmlui/SKILL.md) |
| GPU correctness or presentation failure | [Vulkan investigation](.agents/skills/relaycore-vulkan-investigate/SKILL.md) |
| Performance | [Performance rules](docs/AGENT_TASK_GUIDE.md#performance) and [profiling](.agents/skills/relaycore-profile/SKILL.md). Measure before optimizing or claiming a speedup. |
| Art, assets or Blender | [Authored content](docs/AGENT_TASK_GUIDE.md#authored-content-and-assets) routes visual decisions, production and delivery separately. |

## Build and verification

- Default to one targeted build and one representative runtime check. Use multiple graphics presets only when explicitly requested. Reuse the same executable across settings, combine checks where possible, and repeat only the affected case when a specific failure or changed input requires it. Avoid repeated game launches and full preset sweeps during iteration.

- After a coherent change, run the narrowest relevant local checks. Reuse the existing build tree and build affected targets incrementally. Reconfigure only for a configuration or dependency need or a specific diagnostic. Preserve caches, user presets and generated data when troubleshooting.
- For nontrivial selection or failures use [verification](.agents/skills/relaycore-verify/SKILL.md) and the [build guide](docs/AGENT_TASK_GUIDE.md#build-and-verification). Expand for shared contracts, unresolved failures or requested coverage. Repeat successful checks only when inputs or evidence change.
- For prose and instructions check affected links, anchors and skill metadata. Validate tool configuration with its own tooling. Skip the engine build for these changes. Inspect the task diff and run `git diff --check`.
- Create ZIPs, packages and standalone candidates only on a direct packaging or release request, even when an older ticket mentions them.

## Git and handoff

- Preserve unrelated changes, including staged work. Stage only task-owned paths or hunks, inspect the staged diff and automatically make coherent local commits with concise imperative subjects. Never use `git add .`. Push or rewrite history only on request.
- Report the result, changed paths, checks run and remaining risks. For blocked checks include the exact command, blocker and unverified behavior.
- Update the owning ticket when executing one. For a real handoff to another chat use its [continuation format](docs/AGENT_TASK_GUIDE.md#task-and-continuation-formats). Skip extra plans and reports for routine changes.
