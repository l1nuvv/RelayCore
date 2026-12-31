"""VIS-08/09 render skins in runtime metres; existing map collision owns play.

Blender --background --factory-startup --disable-autoexec --threads 2 --python
scripts/export-bench-cooling-glb.py [-- --model=cooling_exchanger]
"""
from pathlib import Path
from math import sin, cos, pi
import importlib.util
import sys
import tomllib

import bpy
import bmesh
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("power", ROOT / "scripts/export-power-restoration-glb.py")
p = importlib.util.module_from_spec(spec)
spec.loader.exec_module(p)
h = p.h
h.GRAPHICS = ROOT / "content/graphics/bench_cooling"
h.GRAPHICS.mkdir(parents=True, exist_ok=True)
B, R, S = h.bay_box, p.rod, p.sign
SELECTED = {a.split("=", 1)[1] for a in sys.argv if a.startswith("--model=")}


def bench(m):
    h.sector_portal(0, 15, "PRESSURE BYPASS", m)
    level = tomllib.loads((ROOT / "assets/levels/bench_relay.toml").read_text(encoding="utf-8"))
    for group in level["solid_group"]:
        for solid in group["boxes"]:
            x, y, z = solid["origin"]
            w, height, d = solid["size"]
            if height != 3.4 or z == -4 or z > 15 or solid["material"] == "Post":
                continue
            B("Workshop sealed plaster", (x, y, z), (w+.026, height, d+.026), m["wall"], .002)
            B("Workshop enamel dado", (x, .55, z), (w+.040, 1.1, d+.040), m["paint"], .002)
            B("Dado folded cap", (x, 1.12, z), (w+.054, .035, d+.054), m["steel"], .003)
            B("Workshop skirting", (x, .065, z), (w+.058, .13, d+.058), m["dark"], .003)
    for z in (1, 12.5):
        for x in (-1.55, 1.55):
            B("Gate folded jamb", (x, 1.30, z), (.095, 2.60, .29), m["steel"])
        B("Gate lintel", (0, 2.65, z), (3.2, .10, .29), m["paint"])
        for side in (-1, 1):
            S("01 / REPAIR BAY" if z == 1 else "SERVICE / EXIT", (0, 2.94, z+side*.16), 2.8, m,
              "+z" if side > 0 else "-z")
    for z in (-1.5, 5.5, 10.5):
        B("Fluorescent mounting tray", (0, 3.365, z), (2.02, .06, .48), m["steel"])
        for x in (-.97, .97):
            B("Fluorescent end cap", (x, 3.30, z), (.10, .10, .43), m["paint"])
        for dz in (-.205, .205):
            B("Fluorescent folded edge", (0, 3.30, z+dz), (1.90, .08, .045), m["steel"])
    for z in (-2, 2.5, 6.5, 10, 14):
        B("Ceiling cross tee", (0, 3.388, z), (7.78, .022, .035), m["steel"], .002)
    for x in (-2, 2):
        B("Ceiling runner", (x, 3.388, 5.5), (.035, .022, 18.78), m["steel"], .002)
    p.cabinet(-2.6, 4, 1.4, .8, 2.1, m, "B-01 / TOOL STORE")
    S("RELAY / 02", (-3.865, 2.12, 11.2), 1.55, m, "+x")
    S("BAY RELEASE", (2.3, 1.99, .84), 1.4, m)
    S("EXIT RELEASE", (2.3, 1.99, 12.34), 1.4, m)
    # Keep the wall fit-out clear of the open rover workbench.
    S("BENCH / LOW CLEARANCE", (3.87, 2.1, 7), 2.4, m, "-x")
    R("Relay conduit", (-3.84, 1.7, 11.2), (-3.84, 3.1, 11.2), .022, m["steel"])
    R("Relay overhead conduit", (-3.84, 3.1, 11.2), (-3.84, 3.1, 1), .022, m["steel"])
    # The open test bench sits under a travelling pick-up for relay blocks.
    for x in (-1.48, 1.48):
        for y, width, depth in ((2.93, .16, .034), (3.07, .16, .034), (3, .04, .12)):
            B("Relay hoist runway", (x, y, 6.64), (width, depth, 8.64), m["steel"])
        for z in (2.5, 6.5, 10.75):
            B("Runway bracket", (x, 3.23, z), (.12, .34, .18), m["paint"])
            B("Ceiling pad", (x, 3.35, z), (.34, .055, .34), m["dark"])
    B("Relay trolley bridge", (0, 2.81, 7), (3.21, .20, .24), m["ochre"])
    for x in (-1.48, 1.48):
        B("Travelling carriage", (x, 2.87, 7), (.30, .12, .51), m["dark"])
    B("Bridge terminal block", (.65, 2.62, 7), (.49, .20, .38), m["blue"], .023)
    for x in (.51, .65, .79):
        R("Test plug", (x, 2.38, 7), (x, 2.53, 7), .032, m["steel"], 16)
    B("Relay board frame", (-3.831, 1.69, 9.18), (.119, 1.61, 1.9), m["dark"])
    for z in (8.43, 8.93, 9.43, 9.93):
        for y in (1.17, 1.57, 1.97):
            B("Relay socket", (-3.73, y, z), (.116, .285, .39), m["paint"])
            B("Relay cartridge", (-3.63, y, z), (.106, .19, .23), m["steel"])
            B("Number tag", (-3.571, y, z), (.015, .052, .14), m["ivory"], .002)
    S("TEST / B-01", (-3.74, 2.32, 9.18), 1.59, m, "+x")
    for z in (8.43, 9.93):
        R("Relay bank feed", (-3.8, 2.42, z), (-3.8, 3.1, z), .034, m["steel"])


def cover_finish(name, color, roughness, metal):
    """Periodic rolled steel or stippled enamel, at service distance."""
    mat = h.material(name, color, roughness, metal, sheet="content/graphics/prop_materials_source.png",
                     cell=2 if metal else 0, variation=.78)
    h.surface_normal(mat, .48, .055 if metal else .11)
    rng = np.random.default_rng(901 if metal else 902)
    grain = rng.normal(size=(512, 512))
    # Long rolling marks on bare metal, shorter mottling on the coating.
    for axis, length in ((0, 3), (1, 48 if metal else 4)):
        grain = sum(np.roll(grain, offset, axis) for offset in range(length)) / length**.5
    pixels = np.ones((512, 512, 4), dtype=np.float32)
    pixels[:, :, 1] = np.clip(roughness + .085 * grain, .19, .85)
    pixels[:, :, 2] = metal
    image = bpy.data.images.new(name + "_mr", width=512, height=512)
    image.colorspace_settings.name = "Non-Color"
    image.pixels.foreach_set(pixels.ravel())
    image.pack()
    tree = mat.node_tree
    texture = tree.nodes.new("ShaderNodeTexImage")
    texture.image = image
    channels = tree.nodes.new("ShaderNodeSeparateColor")
    tree.links.new(texture.outputs["Color"], channels.inputs[0])
    shader = tree.nodes.get("Principled BSDF")
    tree.links.new(channels.outputs[1], shader.inputs["Roughness"])
    tree.links.new(channels.outputs[2], shader.inputs["Metallic"])
    return mat


def service_cover(x, z, end, steel, enamel, gasket, m):
    # Removable water box and pipe union. Depth measured from the bulkhead.
    def disc(name, start, stop, radius, material, bevel=0):
        obj = R(name, (x, 1.14, z+end*start), (x, 1.14, z+end*stop), radius, material, 80)
        if bevel:
            mesh = bmesh.new()
            mesh.from_mesh(obj.data)
            rims = [edge for edge in mesh.edges if edge.calc_face_angle() > 1]
            bmesh.ops.bevel(mesh, geom=rims, offset=bevel, segments=4, affect="EDGES")
            mesh.to_mesh(obj.data)
            mesh.free()

    disc("Fixed tube sheet", .012, .046, .637, steel, .006)
    disc("Compressed seal", .046, .059, .625, gasket)
    disc("Cover flange", .059, .094, .632, steel, .007)
    disc("Enamel water box", .089, .144, .493, enamel, .024)
    disc("Raised bearing land", .14, .154, .403, steel, .005)
    disc("Recess surround", .15, .164, .388, enamel, .006)
    disc("Connection boss", .16, .195, .205, steel, .009)
    disc("Union gasket", .195, .206, .192, gasket)
    disc("Pipe flange", .206, .231, .204, m["ochre"], .005)
    disc("Weld neck", .228, .256, .104, steel, .009)
    for count, radius, depth, size in ((16, .558, .094, .034), (8, .155, .231, .021)):
        for index in range(count):
            angle = (index + .5) * 2*pi/count
            bx, by = x + radius*cos(angle), 1.14 + radius*sin(angle)
            for title, a, b, width, finish, sides in (
                ("Washer", 0, .24, 1.35, gasket, 24),
                ("Hex nut", .24, 1.08, 1, steel, 6),
                ("Stud", 1.08, 1.33, .54, m["dark"], 16),
            ):
                R(title, (bx, by, z+end*(depth+a*size)), (bx, by, z+end*(depth+b*size)), width*size, finish, sides)


def exchanger(m):
    # One continuous insulated casing replaces the three stretched cabinet props.
    steel = cover_finish("ch01_machined", (.63, .65, .66), .34, .88)
    enamel = cover_finish("ch01_enamel", (.24, .43, .44), .41, 0)
    gasket = h.material("ch01_graphite", (.018, .022, .023), .86)
    B("CH-01 insulated shell", (0, 1.1, 13), (3.23, 2.22, 10.03), m["blue"])
    for x in (-1.55, 1.55):
        B("Continuous skid rail", (x, .13, 13), (.16, .26, 10.08), m["dark"])
    for z in (8.15, 10.5, 13, 15.5, 17.85):
        B("Skid cross member", (0, .10, z), (3.25, .20, .13), m["steel"])
    for side in (-1, 1):
        x = side*1.635
        for i, z in enumerate((9.25, 11.75, 14.25, 16.75)):
            facing = "+x" if side > 0 else "-x"
            B("Cassette pan", (x, 1.14, z), (.033, 1.50, 2.38), enamel)
            B("Fin backing", (x+side*.02, 1.17, z), (.018, 1.14, 2.04), gasket)
            for index in range(32):
                blade = B("Angled fin", (x+side*.053, 1.17, z-.961+index*.062),
                          (.054, 1.12, .012), steel, .0015)
                blade.rotation_euler.z = side*.48
            for y in (.606, 1.734):
                B("Fin channel", (x+side*.055, y, z), (.078, .052, 2.11), steel)
            for edge in (-1, 1):
                post = z+edge*1.09
                B("Retainer", (x+side*.044, 1.14, post), (.07, 1.43, .135), enamel)
                for y in (.49, 1.81):
                    R("Lock stud", (x+side*.078, y, post), (x+side*.097, y, post), .033, steel, 6)
                for y in (1.01, 1.33):
                    B("Pull foot", (x+side*.107, y, post), (.067, .044, .058), steel)
                B("Cassette pull", (x+side*.14, 1.17, post), (.044, .36, .049), m["ochre"])
            B("Fin brace", (x+side*.089, 1.17, z), (.018, .043, 2.06), enamel)
            S("HX / %02d" % (i+1), (x+side*.032, .40, z), .72, m, facing)
            for dz in (-.8, .8):
                B("Skid isolator", (side*1.59, .106, z+dz), (.25, .19, .28), gasket)
                B("Foot plate", (side*1.61, .025, z+dz), (.32, .043, .37), steel)
        R("Insulated longitudinal header", (side*1.57, 2.04, 8.12), (side*1.57, 2.04, 17.88), .105, m["dark"], 40)
        for z in (8.2, 10.5, 13, 15.5, 17.8):
            R("Header band", (side*1.57, 2.04, z-.047), (side*1.57, 2.04, z+.047), .119, steel)
            B("Header saddle", (side*1.54, 1.95, z), (.23, .24, .10), m["steel"])
        for z in (11.85, 14.15):
            B("Nameplate stand-off", (side*1.68, 2.04, z), (.06, .095, .08), steel)
        S("CH-01 / PROCESS COOLING", (side*1.715, 1.96, 13), 2.7, m, "+x" if side > 0 else "-x")
    for x, z in ((1.63, 19.35), (-1.63, 6.65)):
        for dx in (-.39, .39):
            R("Lamp hanger", (x+dx, 2.77, z), (x+dx, 3.8, z), .013, steel)
        B("Lamp backplate", (x, 2.78, z), (1.02, .06, .24), m["dark"])
    for end in (-1, 1):
        z = 13+end*5.04
        B("End service bulkhead", (0, 1.14, z), (3.18, 1.97, .035), m["paint"])
        for x in (-.77, .77):
            service_cover(x, z, end, steel, enamel, gasket, m)
            side = 1 if x > 0 else -1
            points = [(x, 1.14, 13+end*5.085), (x, 1.14, 13+end*5.12)]
            points += [(x, 1.14+.12*(1-cos(i*pi/16)), 13+end*(5.12+.12*sin(i*pi/16)))
                       for i in range(1, 9)]
            points.append((x, 1.84, 13+end*5.24))
            points += [(x+side*.2*(1-cos(i*pi/16)), 1.84+.2*sin(i*pi/16), 13+end*5.24)
                       for i in range(1, 9)]
            points.append((side*1.37, 2.04, 13+end*5.24))
            points += [(side*(1.37+.2*sin(i*pi/16)), 2.04, 13+end*(5.24-.2*(1-cos(i*pi/16))))
                       for i in range(1, 9)]
            points = [(a, b, c+end*.18) for a, b, c in points]
            points.append((side*1.57, 2.04, 13+end*4.88))
            h.sweep("Continuous flanged water return", [(a, -c, b) for a, b, c in points], .075, m["steel"], 32)
        facing = "+z" if end > 0 else "-z"
        S("CH-01 / COOLING", (0, 1.94, z+end*.04), 1.32, m, facing)
        S("ISOLATE BEFORE SERVICE", (0, .36, z+end*.04), 2.4, m, facing)
    # Top covers have explicit seams and lifting eyes, without raising the cover.
    for z in (9.25, 11.75, 14.25, 16.75):
        B("Insulated roof cassette", (0, 2.221, z), (2.8, .018, 2.40), m["blue"], .002)


def service_aisles(m, enamel):
    # Removable deck along the skid. The original open grating drains the walkways.
    deck = cover_finish("ch01_deck", (.34, .37, .38), .58, .52)
    lining = cover_finish("ch01_lining", (.58, .56, .49), .62, 0)
    # Removable access panels behind the isolation line, short of the centre doorway.
    for x in (-5.95, -4.4, -2.85):
        B("Service partition", (x, 1.83, 19.873), (1.52, 3.64, .05), lining)
        B("Kick panel", (x, .56, 19.836), (1.52, 1.09, .035), enamel)
        B("Return grille frame", (x, 2.85, 19.83), (1.26, .62, .07), deck)
        B("Air return", (x, 2.85, 19.79), (1.16, .52, .02), m["dark"])
        for row in range(6):
            B("Louvre blade", (x, 2.65+.08*row, 19.76), (1.15, .026, .065), deck, .003)
    B("Partition rail", (-4.4, 1.11, 19.8), (4.68, .085, .09), deck)
    for side in (-1, 1):
        for i in range(10):
            z = 8.5+i
            B("Service tread", (side*2.13, .003, z), (1.04, .012, .987), deck, .002)
            B("Deck boundary", (side*2.58, .01, z), (.075, .004, .98), m["ochre"], .0005)
            for dz in (-.39, .39):
                B("Panel lift pocket", (side*2.42, .01, z+dz), (.046, .005, .125), m["dark"], .001)
        for z in (7.6, 18.55):
            B("Union drip tray", (side*.82, .003, z), (1.63, .012, .84), deck, .002)
            for i in range(8):
                B("Drain slot", (side*(.4+i*.12), .009, z), (.035, .004, .48), m["dark"], 0)
        # Keep controls, pipe valves and existing signs in front of the liner.
        for i in range(6):
            z = 6.9+i*1.8
            B("Washable wall liner", (side*6.855, .585, z), (.038, .96, 1.78), enamel, .007)
            B("Upper liner", (side*6.869, 1.83, z), (.022, 1.34, 1.78), lining, .004)
            for dz in (-.8, .8):
                for y in (.21, .96):
                    R("Liner screw", (side*6.84, y, z+dz), (side*6.827, y, z+dz), .018, deck, 8)
        B("Wall protection rail", (side*6.81, 1.108, 11.4), (.14, .085, 10.82), deck)
        B("Rubber bumper", (side*6.734, 1.108, 11.4), (.024, .054, 10.78), m["dark"])
        for z in (6, 9.6, 13.2, 16.8):
            B("Wall pilaster", (side*6.814, 1.84, z), (.124, 1.37, .09), deck)
            B("Tray bracket", (side*6.48, 3.045, z), (.84, .064, .11), deck)
            B("Bracket cleat", (side*6.81, 3.32, z), (.12, .58, .11), deck)
            B("Ceiling bearer", (side*3.44, 3.72, z), (6.88, .14, .12), deck)
            B("Bearer flange", (side*3.44, 3.64, z), (6.88, .035, .21), enamel)
        for x, radius, finish in ((6.23, .094, enamel), (6.52, .135, deck)):
            R("Service main", (side*x, 3.08+radius, .1), (side*x, 3.08+radius, 19.91), radius, finish)
            for z in (6, 9.6, 13.2, 16.8):
                R("Split clamp", (side*x, 3.08+radius, z-.05), (side*x, 3.08+radius, z+.05),
                  radius+.016, m["steel"])
        for z in (8.9, 16.45):
            B("Inspection light housing", (side*2.48, 2.98, z), (.26, .088, 1.4), deck)
            for dz in (-.58, .58):
                R("Pendant stay", (side*2.48, 3, z+dz), (side*2.48, 3.8, z+dz), .014, m["steel"], 12)


def service(m):
    # Fitted finish sits just inside the four original room walls.
    h.sector_portal(0, 30, "B-17 / RESONANCE", m)
    for axis, coordinate, center, length in (("x", -6.888, 15, 29.8), ("x", 6.888, 15, 29.8),
                                              ("z", .112, -4, 5.8), ("z", .112, 4, 5.8),
                                              ("z", 29.888, -4, 5.8),
                                              ("z", 29.888, 4, 5.8)):
        position = lambda y: (coordinate, y, center) if axis == "x" else (center, y, coordinate)
        size = lambda depth, height: (depth, height, length) if axis == "x" else (length, height, depth)
        B("Cooling sealed plaster", position(2.45), size(.024, 2.70), m["wall"], .001)
        B("Cooling protective enamel", position(.55), size(.030, 1.10), m["paint"], .002)
        B("Cooling folded dado cap", position(1.115), size(.042, .030), m["steel"], .002)
        B("Cooling coved skirting", position(.075), size(.048, .15), m["dark"], .003)
    service_aisles(m, cover_finish("ch01_enamel", (.24, .43, .44), .41, 0))
    # Supply and return bridge above both aisles to wall sleeves. Clearance below
    # the pipes exceeds the existing player/rover envelopes and sightlines.
    for side in (-1, 1):
        x = side*1.31
        R("Insulated chiller main", (x, 2.94, .14), (x, 2.94, 8.99), .136, m["blue"])
        R("Chiller inlet drop", (x, 2.94, 8.99), (x, 2.20, 8.99), .136, m["blue"])
        for z in (.19, 3.3, 7.7, 8.93):
            R("Insulation ferrule", (x, 2.94, z-.043), (x, 2.94, z+.043), .165, m["steel"])
        for z in (1.54, 5.34, 8.34):
            B("Cold line clamp", (x, 2.78, z), (.44, .052, .086), m["steel"])
            for dx in (-.18, .18):
                R("Spring support", (x+dx, 2.78, z), (x+dx, 3.8, z), .016, m["steel"], 12)
        for y in (2.35, 2.67):
            R("Inlet coupling", (x, y-.034, 8.99), (x, y+.034, 8.99), .17, m["steel"])
    for side, height, text in ((-1, 3.18, "SUPPLY"), (1, 3.48, "RETURN")):
        x, z = side*1.17, 18.24
        points = [(x, -z, 2.04), (x, -z, height-.20)]
        points += [(x+side*.20*(1-cos(i*pi/16)), -z, height-.20+.20*sin(i*pi/16))
                   for i in range(1, 9)]
        points.append((side*6.85, -z, height))
        h.sweep(text + " overhead water feed", points, .075, m["steel"], 32)
        R(text + " return tee", (x, 2.04, z), (x, 2.04, 18.42), .085, m["steel"], 32)
        R(text + " branch union", (x, 2.02, z), (x, 2.12, z), .11, m["steel"])
        R(text + " wall sleeve", (side*6.83, height, z), (side*6.90, height, z), .13, m["dark"])
        for sx in (side*2.6, side*5.4):
            R("Pipe ceiling hanger", (sx, height+.075, z), (sx, 3.80, z), .015, m["dark"], 12)
            B("Pipe saddle", (sx, height, z), (.07, .19, .19), m["paint"])
        S(text, (side*1.95, height-.24, z-.02), .85, m)
    B("Service desk laminate", (-4.5, 1.033, 3.5), (1.94, .006, .94), m["ivory"], .001)
    B("Desk enamel housing", (-4.5, .49, 3.5), (1.83, .98, .83), m["paint"])
    for y in (.28, .54):
        B("Desk drawer front", (-4.5, y, 3.06), (1.67, .20, .025), m["steel"])
        B("Recessed drawer pull", (-4.5, y+.03, 3.04), (.25, .035, .025), m["dark"])
    S("CH-01 / SERVICE", (-4.5, .85, 3.028), 1.5, m)
    B("Isolator enclosure", (-6.80, 1.10, 18.5), (.225, 2.22, 1.53), m["paint"])
    B("Isolator removable panel", (-6.675, 1.25, 18.5), (.025, 1.65, 1.32), m["steel"])
    # Terminal face is at x=-6.555; keep the new plate behind it.
    S("01 / ISOLATE", (-6.65, 2.02, 18.5), 1.25, m, "+x")
    for z in (17.9, 19.1):
        for y in (.5, 1.90):
            R("Isolator captive screw", (-6.65, y, z), (-6.63, y, z), .018, m["dark"], 8)
    R("Isolator electrical drop", (-6.78, 2.22, 18.5), (-6.78, 3.35, 18.5), .026, m["dark"])
    R("Isolator cable return", (-6.78, 3.35, 18.5), (-6.78, 3.35, 13), .026, m["dark"])
    # Thin opaque replacement plates cover the shared props' pressure lettering;
    # the original cabinet/manifold meshes remain reusable on pressure_transfer.
    B("Coolant header identification", (-6.770, 3.35, 23), (.012, .26, 3.5), m["ivory"], .001)
    # Bring the lettering ahead of the receiver tops instead of hiding it behind
    # them at an ordinary standing eye height. The old nameplate stays covered.
    B("Coolant header stand-off fascia", (-6.120, 3.43, 23), (.035, .26, 3.5), m["ivory"], .002)
    for z in (21.36, 24.64):
        R("Header sign bracket", (-6.85, 3.43, z), (-6.137, 3.43, z), .025, m["steel"], 16)
    h.bay_label("COOLANT SUPPLY / RETURN", (-6.097, 3.37, 23), .16, m["dark"], "+x")
    B("Auxiliary cooling identification", (4.3, 1.86, 11.080), (1.7, .20, .012), m["ivory"], .001)
    h.bay_label("COOLING AUXILIARY", (4.3, 1.81, 11.091), .11, m["dark"], "+z")
    B("Cooling start identification", (6.332, 1.82, 23), (.012, .20, 1.66), m["ivory"], .001)
    h.bay_label("02 / COOLING START", (6.321, 1.77, 23), .11, m["dark"], "-x")
    S("03 / EXIT RELEASE", (3, 2.10, 25.84), 1.85, m)


if __name__ == "__main__":
    for name, build in (("bench_workshop", bench), ("cooling_exchanger", exchanger), ("cooling_service", service)):
        if SELECTED and name not in SELECTED:
            continue
        m = p.materials()
        build(m)
        h.export(name)
