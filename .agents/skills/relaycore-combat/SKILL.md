---
name: relaycore-combat
description: Design or tune RelayCore FPS weapons, shot resolution, time to kill, hit feedback and turret combat. Use for firing rules and damage, including shotgun pellets and cover.
---

# Weapon behavior and feedback

Start with the [weapon roles](../../../docs/GAMEPLAY_PLAN.md#бой-движение-взаимодействия) and one reproducible shot. Record weapon, target, authored health, distance, aim, cover and readiness. The pistol rewards precise follow-ups. The shotgun rewards closing distance. Preserve the current cooldown economy unless the request changes it.

## Resolve the shot

- Trace selection and fire through [GameWorldRuntime](../../../src/relaygame/game_world_runtime.cpp), `fire_player_weapon` in [enemy_runtime](../../../src/relaygame/enemy_runtime.cpp) and the shared [combat runtime](../../../src/relaycore/gameplay/combat_runtime.cpp). Separate a lost [input](../relaycore-controls/SKILL.md) from an accepted press during cooldown. Keep damage and cooldown in fixed simulation.
- Check the first obstruction along the ray. Try a clear target, a door, and two targets in line. A shotgun discharge consumes one firing opportunity. Killing the front actor with an early pellet must keep the rear actor covered for that discharge.
- For balance, compare close and distant hits on the same target. Measure first accepted shot to lethal hit in ticks, including partial volleys. With constant damage and perfect aim the ideal interval count is `ceil(health / damage) - 1`. Compare with actual cadence and misses. Turret shutdown by equipment is a separate outcome from a kill.

## Check what the player reads

Follow resolved contacts to damage numbers, marks and [sound](../relaycore-audio/SKILL.md). Check miss after hit, repeated impacts and multiple actors in one blast. Count actual damage per actor and distinguish a wall strike from a kill. Presentation timers must leave aim and fire readiness intact.

Choose the affected cases in [combat](../../../tests/combat_runtime_tests.cpp) or [weapon contacts](../../../tests/enemy_runtime_tests.cpp). For changed impact rendering see `graphics.weapon_impacts` in [CTest](../../../tests/CMakeLists.txt). Use [playtest](../relaycore-playtest/SKILL.md) for perceived weapon choice and risk.

[Adapted sources](../GAMEDEV_SOURCES.md#relaycore-combat)
