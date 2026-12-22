"""Run in Blender with --background --factory-startup --disable-autoexec --python-exit-code 1 --python."""

import importlib.util
import os
import shutil
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace

import bpy


def check_transform_batches(exporter):
    # The stock room exporters have many independent, transformed mesh parts.
    # Apply them together without moving world vertices; keep parented parts on
    # Blender's original one-at-a-time path.
    for parented in (False, True):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        mat = exporter.material("metal", (.4, .4, .4), .5)
        root = bpy.data.objects.new("origin", None)
        bpy.context.collection.objects.link(root)
        root.location = (4, 2, -1)
        for i in range(3):
            bpy.ops.mesh.primitive_cube_add(size=1, location=(3*i, 1, -2))
            obj = bpy.context.object
            obj.data.materials.append(mat)
            obj.scale = (.5, 2, 1)
            obj.rotation_euler.z = .12 * (1+i)
            if parented:
                obj.parent = root
        bpy.context.view_layer.update()

        def world_vertices():
            return sorted(tuple(round(v, 4) for v in obj.matrix_world @ vertex.co)
                          for obj in bpy.context.scene.objects if obj.type == "MESH"
                          for vertex in obj.data.vertices)

        original = world_vertices()
        calls = []

        def apply(**options):
            calls.append(len(bpy.context.selected_objects))
            return bpy.ops.object.transform_apply(**options)

        exporter.bpy = SimpleNamespace(
            context=bpy.context, ops=SimpleNamespace(
                wm=bpy.ops.wm, export_scene=bpy.ops.export_scene,
                object=SimpleNamespace(select_all=bpy.ops.object.select_all,
                                       join=bpy.ops.object.join, transform_apply=apply)))
        try:
            exporter.export("transformed")
        finally:
            exporter.bpy = bpy
        assert world_vertices() == original
        assert calls == ([1, 1, 1] if parented else [3]), calls


def check_panel_meshes(exporter):
    def reference(name, pos, size, material, bevel):
        bpy.ops.mesh.primitive_cube_add(size=1, location=pos)
        obj = bpy.context.object
        obj.name = name
        obj.dimensions = size
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        obj.data.materials.append(material)
        if bevel:
            modifier = obj.modifiers.new("Manufactured edge", "BEVEL")
            modifier.width = min(bevel, min(size) * .2)
            modifier.segments = 2
            bpy.ops.object.modifier_apply(modifier=modifier.name)
        return obj

    def authored_product(box, detached):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        mat = exporter.material("panel enamel", (.4, .45, .5), .7)
        for i, (size, bevel) in enumerate((((2, .7, .1), .01), ((.002, .1, 3), .04), ((2, 1, .2), 0))):
            # Detached construction must not use a scene-wide operator even to apply the bevel.
            if detached:
                exporter.bpy = SimpleNamespace(context=bpy.context, data=bpy.data)
            try:
                obj = box(f"panel {i}", (.3*i, 1.5, 2), size, mat, bevel)
            finally:
                exporter.bpy = bpy
            assert bpy.context.object == obj and bpy.context.selected_objects == [obj]
            assert tuple(obj.scale) == (1, 1, 1) and obj.data.uv_layers.active is not None
            obj.rotation_euler.z = .13 * i
        exporter.export("panels")
        return (exporter.OUT / "panels.glb").read_bytes()

    assert authored_product(reference, False) == authored_product(exporter.box, True)


def run():
    repository = Path(__file__).resolve().parents[1]
    with TemporaryDirectory(prefix="relaycore-glb-publication-") as directory:
        root = Path(directory)
        scripts = root / "scripts"
        scripts.mkdir()
        copy = scripts / "export-pressure-transfer-glb.py"
        shutil.copyfile(repository / "scripts" / copy.name, copy)
        spec = importlib.util.spec_from_file_location("relaycore_test_export", copy)
        exporter = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(exporter)
        exporter.OUT.mkdir(parents=True)
        product = exporter.OUT / "fixture.glb"

        def make_scene(uv_metres=2.0, height=1.0):
            bpy.ops.wm.read_factory_settings(use_empty=True)
            material = exporter.material("fixture", (0.3, 0.5, 0.7), 0.7)
            exporter.surface_normal(material, uv_metres, 0.1)
            exporter.mesh_object("fixture surface", [(0, 0, 0), (0, 1, 0), (0, 0, height)], [(0, 1, 2)], material)

        def reject(expected_exception, expected_message):
            try:
                exporter.export("fixture")
            except expected_exception as error:
                assert expected_message in str(error), error
            else:
                raise AssertionError(f"Expected {expected_message}")
            assert product.read_bytes() == good_bytes, "Failed export corrupted the preceding authored GLB"
            assert product.stat().st_mtime_ns == good_mtime, "Failed export touched the preceding authored GLB"
            assert sorted(path.name for path in exporter.OUT.iterdir()) == ["fixture.blend", "fixture.glb"]

        make_scene()
        exporter.export("fixture")
        good_bytes = product.read_bytes()
        assert good_bytes.startswith(b"glTF")
        # Use a fixed old timestamp so the check also works on coarse filesystems.
        os.utime(product, (1600000000, 1600000000))
        good_mtime = product.stat().st_mtime_ns

        # Actual Blender: collapse UV precision on a vertical face to provoke tangent repair failure.
        make_scene(1.0e45)
        reject(ValueError, "degenerate UV triangle cannot supply a tangent")

        # Exercise non-exceptional addon status independently of the Blender version.
        def cancelled(filepath, **_options):
            Path(filepath).write_bytes(b"partial output")
            return {"CANCELLED"}

        def finished_without_output(**_options):
            return {"FINISHED"}

        for incomplete in (cancelled, finished_without_output):
            make_scene()
            exporter.bpy = SimpleNamespace(
                context=bpy.context,
                ops=SimpleNamespace(object=bpy.ops.object, wm=bpy.ops.wm,
                                    export_scene=SimpleNamespace(gltf=incomplete)),
            )
            try:
                reject(RuntimeError, "Blender did not complete the GLB export")
            finally:
                exporter.bpy = bpy

        make_scene()
        exporter.export("fixture")
        assert product.read_bytes() == good_bytes, "Successful repeat changed GLB bytes"
        assert sorted(path.name for path in exporter.OUT.iterdir()) == ["fixture.blend", "fixture.glb"]
        assert product.stat().st_mtime_ns == good_mtime, "Unchanged export dirtied the model build input"

        make_scene(height=2.0)
        exporter.export("fixture")
        assert product.read_bytes() != good_bytes, "Changed geometry was not published"
        assert product.stat().st_mtime_ns != good_mtime
        check_transform_batches(exporter)
        check_panel_meshes(exporter)
        print("export_glb_publication_test: passed")


if __name__ == "__main__":
    run()
