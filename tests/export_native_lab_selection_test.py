"""Run with blender -b --factory-startup --disable-autoexec --python-exit-code 1 --python."""

import json
from pathlib import Path
import runpy
import shutil
import struct
import sys
from tempfile import TemporaryDirectory
from unittest.mock import patch


def run():
    source = Path(__file__).resolve().parents[1] / "scripts/export-native-lab-glb.py"
    with TemporaryDirectory(prefix="native-lab-selection-") as directory:
        root = Path(directory)
        script = root / "scripts" / source.name
        script.parent.mkdir()
        shutil.copyfile(source, script)
        output = root / "content/models"
        output.mkdir(parents=True)
        cabinet_normal = output / "power_cabinet_normal.png"
        cabinet_normal.write_bytes(b"untouched")

        def export(*args):
            with patch.object(sys, "argv", [str(script), "--", *args]):
                runpy.run_path(str(script), run_name="__main__")

        # A mixed request must not publish the valid part before finding the typo.
        for args, message in ((("--model=fluorescent_fixture", "--model=typo"), "typo"),
                              (("--cabinet-only", "--model=facility_sign"), "--cabinet-only")):
            try:
                export(*args)
            except ValueError as error:
                assert message in str(error), error
            else:
                raise AssertionError(f"Invalid selection was accepted: {args}")
            assert set(output.iterdir()) == {cabinet_normal}

        # Neither asset needs source textures or the scientist authoring script.
        # Those inputs are deliberately absent in this isolated repository.
        names = ("fluorescent_fixture", "facility_sign")
        export(*(f"--model={name}" for name in names))
        expected = {output / f"{name}.{ext}" for name in names for ext in ("blend", "glb")}
        assert set(output.iterdir()) == expected | {cabinet_normal}
        assert cabinet_normal.read_bytes() == b"untouched"
        for name in names:
            glb = (output / f"{name}.glb").read_bytes()
            assert glb[:4] == b"glTF"
            size, = struct.unpack_from("<I", glb, 12)
            document = json.loads(glb[20:20 + size])
            assert document["meshes"] and document["materials"]


if __name__ == "__main__":
    run()
    print("export_native_lab_selection_test: passed")
