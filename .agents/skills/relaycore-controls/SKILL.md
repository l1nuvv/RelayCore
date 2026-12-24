---
name: relaycore-controls
description: Tune or debug RelayCore SDL3 gameplay input, mouse look, FPS camera, fixed-step movement, jumping, crouching and player collisions. Use relaycore-rmlui for menu widgets and focus navigation.
---

# From input to player motion

Identify the first divergent value along the path from device event to rendered eye pose. Reproduce from the same spawn with the active bindings, sensitivity, stance and frame timing.

## Lost or repeated action

- Check [binding resolution](../../../src/relaygame/player_controller_config.cpp), [device ownership](../../../src/relaygame/gameplay_input_ownership.h) and [controller events](../../../src/relaygame/player_controller.cpp). Distinguish keyboard capture from mouse capture, relative mode from cursor mode, and [RmlUi menus](../relaycore-rmlui/SKILL.md) from passive HUD.
- Separate press edges, held state and accumulated mouse displacement. Follow [pending actions](../../../src/relaygame/game_world_runtime_update.cpp) into [fixed simulation](../../../src/relaygame/game_world_runtime.cpp). Try a frame with zero ticks followed by several ticks. A pending press survives until consumed once. Holding movement continues across ticks. A consumed shot request can still fail [weapon readiness](../relaycore-combat/SKILL.md).
- Repeat across focus loss, cursor release or pause as relevant. Check for a stale jump, click or turn on return. Use the [ownership tests](../../../tests/gameplay_input_ownership_tests.cpp).

## Aim or traversal

Compare equal total SDL relative motion split across frames. Apply sensitivity and inversion once, clamp pitch and check the resulting aim against the view. Mouse displacement already includes movement over the interval. Avoid a second multiplication by frame time.

For movement, compare equal simulated ticks at different frame groupings within the [step cap](../../../src/relaygame/game_world_runtime.h). Record displacement, support, velocity and stance before and after contact. Check [game collision candidates](../../../src/relaygame/player_controller_motion.cpp) and [shared motion](../../../src/relaycore/physics/player_motion.cpp) separately. Test the failing threshold on both sides, such as a climbable step and a slightly higher obstacle, or a low roof followed by open space. Choose [controller](../../../tests/player_controller_tests.cpp) or [motion](../../../tests/player_motion_tests.cpp) cases accordingly.

[Adapted sources](../GAMEDEV_SOURCES.md#relaycore-controls)
