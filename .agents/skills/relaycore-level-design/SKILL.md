---
name: relaycore-level-design
description: Design or review RelayCore campaign scale, distinct mission mechanics, room layouts, encounter pacing, equipment gates, alternate routes, exits and softlocks in authored TOML levels.
---

# A playable facility route

## Size a campaign mission

Before production apply [Lore-first](../../../docs/GAMEPLAY_PLAN.md#lore-first) to every mandatory action and mechanism. A plausible pre-accident function, actual fault, character motive and visible operating consequence are gates; redesign an artificial lock instead of adding decoration or instructions. The [setting and nomenclature](../../../docs/WORLD_LORE.md#идентичность-и-глоссарий) apply to every authored chapter.

For a whole campaign map, find its [distinct mechanic](../../../docs/CAMPAIGN_NARRATIVE.md#ритм-кампании), read that mission and compare adjacent decisions. Treat the existing map as a scene to build around. Preserve its purpose and required campaign connections. A local bug fix, isolated experiment or room review does not authorize a level rebuild.

- Sketch the [whole playable route](../../../docs/CAMPAIGN_NARRATIVE.md#масштаб-одной-миссии) before dressing a room. Show how the player discovers the rule, applies it independently and adapts when a condition changes. State the visible consequence, wrong move, recovery and saved state. A combat manoeuvre or inference can carry a mission without a new engine system.
- Remove prop names from the solution. If it still amounts to the same interaction sequence as another mission, redesign the decision. Test a knowledgeable player who skips optional combat and already knows every clue. Keep clever shortcuts. Identify what meaningful play remains and what prevents a straight sprint through prompts.
- For proposals, distinguish current TOML behaviour, planned changes and unverified runtime needs. For implementation, compare the old and new routes under equivalent conditions using [campaign acceptance](../../../docs/PLAYABLE_SLICE_ROADMAP.md#приёмка-кампании). Keep duration unmeasured until played.

## Design a room

Start with [one player decision](../../../docs/GAMEPLAY_PLAN.md#как-проектировать-следующую-игровую-ситуацию). Name the room's function, what changes, what the player can see before committing and where they can recover. Find the nearest authored example, such as [Cooling Loop](../../../assets/levels/cooling_loop.toml) for two approaches, equipment and retry.

## Test the route before dressing it

1. Sketch only the affected spaces and connections. For each gate track entry state, required item or action, producer, consumer, visible consequence and return route. Trace the shortest valid path and the likely first approach separately.
2. Use the [room workflow](../../../docs/EDITOR_AND_CAMPAIGN.md#создать-комнату) and active [controller dimensions](../../../src/relaygame/player_controller.h). Check standing and crouched clearance, step height, landings, reach and sightlines from player eye height. Walk it without noclip. Recheck after props or collision change.
3. Try to strand the player. Approach out of order, miss the pickup, operate twice, retreat across a door, die after activation and resume. Check that every reachable mandatory state still has a way forward or an intended retry. Include the correct return entry and retained inventory for [map transitions](../../../docs/EDITOR_AND_CAMPAIGN.md#соединить-карты).
4. Check the first view, safe observation point, threat warning, alternate path and breathing room after the encounter. For a visual cue use [art direction](../relaycore-art-direction/SKILL.md). For pursuit use [enemy routes](../relaycore-enemy-ai/SKILL.md).

## Verify the changed path

Use `relaycore_level_check` on the actual map and affected entry, then the nearest [session](../../../tests/level_session_builder_tests.cpp) or [campaign](../../../tests/campaign_route_tests.cpp) case as needed. A valid file can still contain a softlock. Check staged assets before F7 and keep [human pacing and discovery evidence](../relaycore-playtest/SKILL.md) separate from route completion.

[Adapted sources](../GAMEDEV_SOURCES.md#relaycore-level-design)
