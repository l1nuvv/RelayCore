# RelayCore

Windows 11, C++20, MSVC/CMake presets, Ninja, vcpkg, CLion. SDL3 and direct Vulkan 1.4. In this indoor FPS the player reads a working industrial facility, survives combat and changes the world through equipment. Keep a playable route one developer can maintain. Countercurrent is an isolated experiment.

## Evidence and scope

- Work solo unless the user requests delegation. Leave model and effort to the user. Reviews and analysis are read-only. For implementation carry the requested outcome through verification and local commit. Resolve routine choices from the project, ask about material ambiguity and honor explicit approval points.
- For direction or milestone work, find the ID in the [single roadmap](docs/PLAYABLE_SLICE_ROADMAP.md). It owns order, status, dependencies and acceptance. Follow only the relevant evidence link. Update the existing row briefly with status, result and open gates. Extend linked evidence only when it is needed to reproduce a result or assess acceptance. An old plan, example or pending gate gives no authorization to expand scope.
- Start mechanics and encounters with [game vision](docs/GAMEPLAY_PLAN.md). For campaign missions check [the distinct mechanic per map](docs/CAMPAIGN_NARRATIVE.md#ритм-кампании) and [level scale](docs/CAMPAIGN_NARRATIVE.md#масштаб-одной-миссии). Existing short maps are starting scenes. Test the fastest route and report only observed durations as measurements. For enemies, equipment and spaces check [world rules](docs/WORLD_LORE.md), then [art direction](docs/ART_DIRECTION.md) for models and sensory cues. Keep proposals separate from [established canon](docs/GAMEPLAY_PLAN.md#установлено-игрой-и-авторскими-решениями).
- For implementation choose one owner from the [task index](docs/README.md) or go directly to the known code. Prefer current source, presets, test registrations and runtime evidence. Confirm defects before changing behavior. Keep technical checks, player observations, author decisions and measurements distinct.

## Context and tool use

- For each task, use the [task index](docs/README.md) to automatically select and apply the relevant project skills without waiting for the user to name them. Reassess when the task changes scope. Keep the skill list in the index only.
- Use `agent-skills:context-engineering` for substantial investigations, subsystem switches and instruction changes. Load each relevant skill once. Start with scoped `rg --files` and `rg -n`, direct callers and nearest tests. Respect ignores, address generated files by exact path, avoid recursive root scans and widen for a specific question.
- Group independent reads and searches in one tool batch. Read only the ranges needed for the current decision. Reuse confirmed facts. Repeat a command only when its inputs changed, its output was insufficient, or the next run tests a different hypothesis. Name that reason before rerunning. Wait on the existing process handle for long commands. Inspect progress separately only when it can change an action.
- Use native `rg` and a scoped read for known files, literal strings and small lookups. For unfamiliar C++ symbols across files, use jCodeMunch when available. Reuse the relevant local index, search by symbol and retrieve only the necessary definitions. With the compact MCP catalog, use `order` for `search_symbols` and `get_symbol_source`. Verify changed code against the working tree, and refresh only the affected scope if needed. Use Graphify for unclear cross-module relationships and Repomix only for bounded joint inspection.
- Use Context Mode explicitly for large logs and multi-command output when its MCP tools are available. Save full output locally and bring back relevant error lines, status, counts and the log path. Follow [verification](.agents/skills/relaycore-verify/SKILL.md) for PowerShell and MSVC. For short output use native commands. If Context Mode is unavailable, read scoped ranges from the saved log or use RTK when available. Preserve failures, skips and exit codes. No routine installs, external code uploads or repository-wide bundles.

## Implementation

Use `ponytail:ponytail` for implementation, refactoring and code review. Follow [implementation constraints](docs/AGENT_TASK_GUIDE.md#implementation) and [anti-slop rules](docs/AGENT_TASK_GUIDE.md#anti-slop-rules). Preserve module boundaries, explicit ownership, RAII, authored behavior, compatibility and actionable validation. Cover affected callers, fixtures and observable behavior. Measure before optimizing.

## Build and verification

- Reuse the configured tree. Default to one incremental targeted build and one representative runtime check. Combine checks, reuse the executable, repeat for changed inputs or unresolved evidence. Multiple graphics presets only on request. For nontrivial selection or failures use [verification](.agents/skills/relaycore-verify/SKILL.md) and the [build guide](docs/AGENT_TASK_GUIDE.md#build-and-verification).
- Before building, identify the affected targets and required checks and verify new test calls against their declarations. Run the smallest selection that covers the change. A passing check counts through handoff while its inputs stay unchanged. After an error, diagnose the failure before retrying and carry forward unaffected passing results.
- For prose and instructions check links, anchors and skill metadata. Validate changed tool configuration with its own tooling. Skip engine builds and baking for documentation. Inspect the diff and run `git diff --check`.
- Create ZIPs, packages and standalone candidates only on direct packaging or release requests. Publication requires separate authorization.

## Git and handoff

- Preserve unrelated changes, including staged work. Stage only task-owned paths or hunks, inspect the staged diff and automatically make coherent local commits. Never use `git add .`. Push or rewrite history only on request.
- Use Conventional Commits for every commit, including automated commits. Write `type: short imperative summary` or `type(scope): short imperative summary`. Use a lowercase type such as `feat`, `fix`, `game`, `docs`, `build`, `test`, `perf`, `refactor`, `ci`, `chore`, `style` or `revert`. Keep the subject concise and put details in the body. Examples include `fix(audio): restore the intake loop` and `game(b05): animate the bridge levers`. Respect the `.githooks/commit-msg` check.
- Report the result, changed paths, checks run and remaining risks. For blocked checks include the exact command, blocker and unverified behavior.
- Automatically use the installed `caveman` skill for routine progress and final chat summaries unless the user requests detail or has opted out. Keep precise diagnostics, caveats and permission messages. Use normal project style for code, commits, documentation and other artifacts.
- For a real handoff to another chat use its [continuation format](docs/AGENT_TASK_GUIDE.md#task-and-continuation-formats). For routine changes, report in chat and keep build and test logs in the local build tree. Edit project docs only when requested, when an existing documented contract changed, or when a milestone needs the roadmap or evidence update above. Avoid separate reports and duplicated evidence.
