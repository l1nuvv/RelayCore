---
name: relaycore-rmlui
description: Edit or debug RelayCore player HUD, menus and finale in RmlUi, including bindings, input and Vulkan composition.
---

# Player UI

Start with [UI authoring and staging](../../../docs/DEVELOPMENT.md#игровой-ui-rmlui-63) and the affected screen. Player UI uses RmlUi 6.3. ImGui owns editor and developer tools. For migration history use [VIS-43–46](../../../docs/tickets/VIS-43-46.md) and its protocol. Check the [roadmap](../../../docs/PLAYABLE_SLICE_ROADMAP.md#решение-по-плейтестам) for subsequent acceptance.

## Layout and assets

- Edit `assets/ui/{hud,menu,finale}.rml` and `player.rcss`. Follow the screen's vocabulary, focus, hover, pressed, disabled and error states. Keep gameplay sightlines clear. For style decisions use [player UI direction](../../../docs/ART_DIRECTION.md#player-facing-ui--owner-direction-2026-10-09).
- Verify [RML](https://mikke89.github.io/RmlUiDoc/pages/rml.html) and [RCSS](https://mikke89.github.io/RmlUiDoc/pages/rcss.html) against the installed release. Online examples can track master. Rectangular scissor and transforms are supported. Rounded overflow, transformed clipping, layers and filters are outside the current adapter.
- Check font family, weights and Cyrillic coverage. Use UTF-8. Images resolve relative to the RML file. Supply straight-alpha BMP for the SDL loader, which premultiplies on upload. Keep PNG/SVG for authoring.
- Build `relaycore_demo` to sync changed documents, styles, fonts and UI shaders. Restart the game to reload persistent documents. Verify the staged root when source edits seem to have no effect.

## Behavior and integration

For ownership changes see [Player UI](../../../docs/ARCHITECTURE.md#player-ui-ownership-rmlui-63) and the relevant [integration notes](references/integration.md). Use the installed headers and backend sources. For dependency changes follow [dependency policy](../../../docs/DEPENDENCY_STACK.md) and record the selected version, features and limitations. Preserve RelayCore's SDL window, Vulkan device and presentation ownership.

- `src/relaycore/render/player_ui.*` owns persistent documents, Rml types, bindings and callbacks. `player_ui_data.h` carries game-owned presentation and actions. Keep bound storage alive through model teardown. Register and bind before document load, then dirty changed top-level variables before `Context::Update()`. Update `data-for` via the model. Escape text passed to markup APIs.
- Apply game actions outside event dispatch. Check `src/relaygame/demo_game_menu.cpp` for Continue, saves and settings. Teardown must detach listeners and models before callback targets expire.
- Trace SDL dispatch through `src/relaycore/debug/imgui_overlay.cpp` and the active owner. Modal menus block gameplay even on unconsumed events. Verify release handling, focus, pause/resume and DPI-scaled hit targets.
- `src/relaycore/render/vulkan_rml_renderer.cpp` and `renderer.cpp` own resources and composition after scene display conversion, before ImGui. Preserve premultiplied alpha, draw order and GPU retirement.

## Choose evidence by change

Use [verification](../relaycore-verify/SKILL.md) for relevant `graphics.game_hud`, `graphics.player_ui`, `graphics.game_lifecycle`, HDR or color cases. Review actual before/after frames for appearance. Exercise changed states, long Russian text and multiline objectives. For shared layout cover 1280×720, 1920×1080, 2560×1440, resize and high DPI.

For integration changes exercise HUD and an interactive screen, ordinary play with tools off and editor/diagnostics transitions with tools on. Check repeated session transitions, presentation recreation and SDR/HDR composition where affected. Preserve ticket-specific gates including human readability in motion.
