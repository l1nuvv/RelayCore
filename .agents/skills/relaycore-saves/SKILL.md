---
name: relaycore-saves
description: Implement or diagnose RelayCore progress.toml, autosave, Continue, campaign history, save compatibility, map fingerprints and F9/F10 encounter snapshots.
---

# Restore the same playable state

Identify which state crossed a boundary. Reproduce in an isolated user directory with copies of the relevant map version and save. Keep the original intact, including on read failure.

- [DemoGame progress](../../../src/relaygame/demo_game_progress.cpp) owns disk progress. Inspect the session's permission to write. Editor preview and trial routes must leave the campaign slot untouched.
- [Local replay](../../../src/relaygame/demo_game_snapshot_commands.cpp) is session memory. Check command ordering against autosave, invalidation on session change and normal later saves in [lifecycle cases](../../../tests/game_lifecycle_tests.cpp). Death and respawn have [their own semantics](../../../docs/ARCHITECTURE.md#сохранение-и-локальный-повтор-встречи).
- For a [map transition](../../../src/relaygame/demo_game_transition.cpp), track the outgoing snapshot, incoming entry, inventory and previously visited state. On failure verify which session remains playable.

## Change data deliberately

Trace a field from live state through capture, [TOML write and parse](../../../src/relaygame/save_game.cpp), validation, restore and the first resumed tick. Preserve durable identities and timers. Reconstruct derived paths and presentation. Distinguish a format version mismatch from changed level content or registry identity. For a migration, constrain the source identity and test an adjacent incompatible case. Keep fingerprint checks intact.

## Verify the boundary

Select the relevant [save tests](../../../tests/save_game_tests.cpp). Compare semantic state after a round trip. For format changes include a supported older fixture, malformed and future data, and preservation of valid progress after a failed write. Retain temporary-file replacement.

For history, exercise [leave, return and Continue](../../../tests/campaign_route_tests.cpp). For disk lifecycle changes quit and relaunch with the same isolated profile. Check the next action, remaining delay or respawn point. An in-memory restore alone leaves disk behavior untested.

[Adapted sources](../GAMEDEV_SOURCES.md#relaycore-saves)
