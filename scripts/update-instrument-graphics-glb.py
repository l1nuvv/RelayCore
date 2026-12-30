"""Texture-only update for the four live instrument graphics in campaign 01–04.

The regular Blender exporter remains the geometry authoring path and reads the
same PNGs. Use this path when only the printed reference changes: keep every
other embedded buffer-view payload, accessor, node and material unchanged.
"""
from pathlib import Path
import argparse
import copy
import json
import struct

ROOT = Path(__file__).resolve().parents[1]
MODELS = {
    "control_console": "electrical",
    "electrical_notes_board": "electrical_paper",
    "pressure_notes_board": "pressure",
    "cooling_notes_board": "cooling",
}


def glb_read(path):
    raw = path.read_bytes()
    magic, version, size = struct.unpack_from("<4sII", raw)
    if (magic, version, size) != (b"glTF", 2, len(raw)):
        raise ValueError(f"{path}: invalid GLB")
    json_size, chunk = struct.unpack_from("<I4s", raw, 12)
    if chunk != b"JSON":
        raise ValueError("Missing JSON chunk")
    header_end = 20 + json_size
    bin_size, chunk = struct.unpack_from("<I4s", raw, header_end)
    if chunk != b"BIN\0" or header_end + 8 + bin_size != len(raw):
        raise ValueError("Expected exactly one embedded binary buffer")
    document = json.loads(raw[20:header_end])
    if len(document["buffers"]) != 1 or "uri" in document["buffers"][0]:
        raise ValueError("Expected a single embedded buffer")
    return document, raw[header_end + 8:]


def payload(document, binary, index):
    view = document["bufferViews"][index]
    if view["buffer"] != 0:
        raise ValueError("External buffer view")
    start = view.get("byteOffset", 0)
    end = start + view["byteLength"]
    if start < 0 or end > len(binary):
        raise ValueError("Buffer view outside BIN")
    return binary[start:end]


def png_size(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        raise ValueError("Expected embedded PNG")
    return struct.unpack_from(">II", data, 16)


def glb_encode(document, binary):
    encoded = json.dumps(document, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    encoded += b" " * (-len(encoded) % 4)
    if len(binary) % 4:
        raise ValueError("BIN must be padded")
    total = 12 + 8 + len(encoded) + 8 + len(binary)
    return (struct.pack("<4sII", b"glTF", 2, total)
            + struct.pack("<I4s", len(encoded), b"JSON") + encoded
            + struct.pack("<I4s", len(binary), b"BIN\0") + binary)


def update(model, graphic, check_only, image_path=None):
    path = ROOT / "content/models" / (model + ".glb")
    image_path = image_path or ROOT / "content/graphics/instruments" / (graphic + ".png")
    image = image_path.read_bytes()
    before, binary = glb_read(path)
    matches = [i for i in before["images"] if i.get("name") == graphic and i.get("mimeType") == "image/png"]
    if len(matches) != 1:
        raise ValueError(f"{model}: expected one named embedded PNG")
    index = matches[0]["bufferView"]
    previous = payload(before, binary, index)
    if previous == image:
        print(f"{model}: exact embedded source PNG, no change")
        return
    if check_only:
        raise ValueError(f"{model}: stale graphic")
    if png_size(previous) != png_size(image):
        raise ValueError(f"{model}: texture size changed")
    if any(i.get("bufferView") == index for i in before.get("accessors", [])):
        raise ValueError(f"{model}: image buffer also used by an accessor")
    if sum(i.get("bufferView") == index for i in before["images"]) != 1:
        raise ValueError(f"{model}: shared image buffer")
    view = before["bufferViews"][index]
    start = view.get("byteOffset", 0)
    old_end = start + view["byteLength"]
    old_padded_end = old_end + (-old_end % 4)
    if start % 4 or any(binary[old_end:old_padded_end]):
        raise ValueError(f"{model}: unexpected alignment/padding")
    replacement = image + b"\0" * (-len(image) % 4)
    delta = len(replacement) - (old_padded_end - start)
    after = copy.deepcopy(before)
    for i, entry in enumerate(after["bufferViews"]):
        offset = entry.get("byteOffset", 0)
        if i == index:
            entry["byteLength"] = len(image)
        elif offset >= old_padded_end:
            entry["byteOffset"] = offset + delta
        elif offset + entry["byteLength"] > start:
            raise ValueError(f"{model}: image overlaps another buffer view")
    after["buffers"][0]["byteLength"] += delta
    new_binary = binary[:start] + replacement + binary[old_padded_end:]
    # Exact, byte-level validation for all mesh/index/accessor/material texture data.
    for i in range(len(before["bufferViews"])):
        expected = image if i == index else payload(before, binary, i)
        if payload(after, new_binary, i) != expected:
            raise ValueError(f"{model}: unexpected change in buffer view {i}")
    for key in before:
        if key not in ("bufferViews", "buffers") and before[key] != after[key]:
            raise ValueError(f"{model}: asset contract changed: {key}")
    path.write_bytes(glb_encode(after, new_binary))
    print(f"{model}: updated one PNG; {len(before['bufferViews'])-1} other buffer views byte-identical")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify embedded PNGs, write nothing")
    args = parser.parse_args()
    for model, graphic in MODELS.items():
        # Parse only the tracked model set; repeat runs are idempotent.
        update(model, graphic, args.check)
