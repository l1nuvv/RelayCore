"""Update only the five known station-kit images, retaining geometry and finish."""
import argparse
import importlib.util
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GRAPHICS = ROOT / "content/graphics/station_kit"
spec = importlib.util.spec_from_file_location("texture_update", ROOT / "scripts/update-instrument-graphics-glb.py")
update = importlib.util.module_from_spec(spec)
spec.loader.exec_module(update)

TARGETS = (
    ("station_crt", "Keycaps", "keycaps"),
    ("station_crt", "waveform", "waveform"),
    ("station_desk", "Equipment legends", "desk_legends"),
    ("station_rack", "Equipment legends", "rack_legend"),
    ("station_hatch", "Equipment legends", "hatch_legend"),
)

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    for model, graphic, source in TARGETS:
        update.update(model, graphic, args.check, GRAPHICS / (source + ".png"))
