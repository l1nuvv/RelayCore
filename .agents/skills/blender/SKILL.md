---
name: blender
description: Write or debug Blender Python scripts and add-ons using bpy, BMesh, operators and evaluated geometry.
---

# Blender Python API

Run `bpy` inside Blender. Match version-sensitive calls to the installed [Python API](https://docs.blender.org/api/current/). For RelayCore paths, execution and game export use [project integration](../relaycore-blender/SKILL.md).

## Choose the data you need

- **Scene data.** Use `bpy.data` and direct RNA properties. Link new objects into the intended collection and check the scene and view layer. Use `mathutils` for transforms, normals and coordinate conversions.
- **Topology.** Use [BMesh](https://docs.blender.org/api/current/bmesh.html) for connected edits. In Object Mode write an owned `bmesh.new()` back with `bm.to_mesh(mesh)`, free it in `finally` and update the mesh. In Edit Mode use `bmesh.from_edit_mesh(mesh)` and `bmesh.update_edit_mesh(mesh)`. Blender owns that live mesh.
- **Modifiers, animation and constraints.** Set the intended frame and inspect `obj.evaluated_get(bpy.context.evaluated_depsgraph_get())` for final transforms and geometry. Release temporary `to_mesh()` results with `to_mesh_clear()` on the same evaluated object. Keep durable edits in original data.
- **Add-ons.** Keep logic separate from `Operator` and `Panel` classes. Pair class registration, `bpy.props`, handlers and drawing callbacks with cleanup in reverse order. Check enable, disable and re-enable. Use `gpu` for viewport drawing only.

## Operator failures

For an [operator](https://docs.blender.org/api/current/info_gotchas_operators.html) check its mode, active object, selection, view layer and any required area or region. Context varies during execution. Set only the state the operation needs, check `poll()`, pass properties by keyword and inspect the returned status set. Restore affected user state. Background automation cannot rely on a viewport.

Exercise the changed script in its intended context on a disposable scene or copy. Verify the resulting objects, geometry or file independently of operator status. Preserve unrelated scene data and identify any UI-only step that could not run.
