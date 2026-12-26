"""Write rigid security parts with separate position, UV and normal indices."""


def write_mesh(path, corners, description):
    assert corners and len(corners) % 3 == 0
    indices = []
    with path.open("w", encoding="ascii", newline="\n") as output:
        output.write(f"# RelayCore {description}, front +Z, Y up\n")
        for component, tag in enumerate(("v", "vt", "vn")):
            table = {}
            stream = []
            for corner in corners:
                key = " ".join(f"{n:.6f}" if abs(n) >= .0000005 else "0" for n in corner[component])
                if key not in table:
                    table[key] = len(table) + 1
                    output.write(f"{tag} {key}\n")
                stream.append(table[key])
            indices.append(stream)
        face = []
        for p, t, n in zip(*indices):
            face.append(f"{p}/{t}/{n}")
            if len(face) == 3:
                output.write("f " + " ".join(face) + "\n")
                face.clear()
    print(f"{path.name}: {len(corners)//3} triangles, {path.stat().st_size} bytes")
