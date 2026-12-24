---
name: relaycore-enemy-ai
description: Design or debug RelayCore rover and mobile shooter perception, pursuit, authored enemy routes, blocked paths, attack warnings and recovery. Route turret fire and player weapons to relaycore-combat.
---

# Enemy decisions and movement

Reproduce one [threat](../../../docs/GAMEPLAY_PLAN.md#бой-движение-взаимодействия) from a known spawn. Identify the first wrong decision. Trace sight, remembered position, mode, intended destination, actual displacement and attack timing around that tick.

- **Perception.** In [enemy_runtime](../../../src/relaygame/enemy_runtime.cpp), break sight and move behind cover. Compare two hidden destinations after the same last sighting. Search should follow available evidence. Check reacquisition before changing detection range.
- **Routing.** Inspect the [authored route](../../../docs/EDITOR_AND_CAMPAIGN.md#chapter-enemy-routes-g-019-c) first. Shooters need a route. A rover can pursue directly. Check route names, feet height, point limits and footprint clearance. Keep Countercurrent swap routes isolated.
- **Blockage.** Compare the prepared links in [enemy_navigation](../../../src/relaygame/enemy_navigation.cpp) with live doors, bodies and floor support. Close and reopen a door during pursuit. Distinguish an unreachable destination from a valid path where movement stalls. Verify progress resumes without using a stale link.
- **Attack.** Trace windup, commitment, strike and recovery. Sidestep a rover. Move off the shooter's locked aim or put a blocker in the line of fire. Check the warning against the actual strike. Keep [turrets](../relaycore-combat/SKILL.md) and the [Guardian](../../../src/relaygame/containment_encounter.cpp) with their own owners.

Use [enemy regression cases](../../../tests/enemy_runtime_tests.cpp) for the affected transition. For persistent state changes, [restore](../relaycore-saves/SKILL.md) during windup and compare aim, remaining time and first action. Rebuild transient paths. Distinguish a measured dodge window from a player's ability to notice it.

[Adapted sources](../GAMEDEV_SOURCES.md#relaycore-enemy-ai)
