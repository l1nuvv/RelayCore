"""VIS-12 pump sector finish; the authored solids own all collision.

Blender --background --factory-startup --disable-autoexec --threads 2 --python
scripts/export-foundation-pump-glb.py [-- --model=foundation_pump_machine]
Room origin is world zero; pump skid origin is [1.6, 0, 2.6].
"""
from pathlib import Path
from math import sin, cos, pi
import importlib.util
import sys
import tomllib

import bpy

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("power", ROOT / "scripts/export-power-restoration-glb.py")
p = importlib.util.module_from_spec(spec)
spec.loader.exec_module(p)
h = p.h
# Reuse the accepted workshop textures byte-for-byte.
h.GRAPHICS = ROOT / "content/graphics/foundation_intake"
B, R, S = h.bay_box, p.rod, p.sign
SELECTED = {a.split("=", 1)[1] for a in sys.argv if a.startswith("--model=")}


def pipe(name, points, radius, mat):
    h.sweep(name, [(x, -z, y) for x, y, z in points], radius, mat, 24)


def flange(name, x, y, z, mat, axis="z", radius=.14):
    delta = {"x": (.035, 0, 0), "y": (0, .035, 0), "z": (0, 0, .035)}[axis]
    R(name, (x-delta[0], y-delta[1], z-delta[2]),
      (x+delta[0], y+delta[1], z+delta[2]), radius, mat, 48)


def machine(m):
    # A closed drive enclosure preserves the original full-height shelter.
    B("P-02 drive enclosure", (0, 1.1, 0), (1.624, 2.224, 1.624), m["blue"], .006)
    B("Skid plinth", (0, .09, 0), (1.65, .18, 1.65), m["dark"], .006)
    for x in (-.77, .77):
        B("Enclosure folded corner", (x, 1.15, -.824), (.055, 2.05, .035), m["steel"], .003)
    B("Drive service door", (0, 1.12, -.829), (1.36, 1.78, .026), m["paint"], .005)
    S("P-02 / PUMP DRIVE", (0, 1.91, -.857), 1.32, m)
    B("Service door latch", (.51, 1.15, -.86), (.045, .22, .035), m["dark"], .003)
    for y in (.30, .38, .46, .54):
        B("Drive intake louvre", (0, y, -.851), (1.12, .032, .012), m["dark"], .002)
    for side in (-1, 1):
        B("Enclosure side cover", (side*.824, 1.13, 0), (.026, 1.88, 1.36), m["paint"], .004)
        for z in (-.57, .57):
            for y in (.26, 1.98):
                R("Captive side screw", (side*.831, y, z), (side*.846, y, z), .018, m["dark"], 6)
    B("Pump mounting deck", (0, 2.24, 0), (1.64, .045, 1.64), m["dark"], .005)
    for z in (-.26, .43):
        B("Motor foot", (0, 2.33, z), (.58, .17, .13), m["steel"], .008)
    R("Motor end bell", (0, 2.54, .12), (0, 2.54, .60), .225, m["blue"], 64)
    for z in (.18, .25, .32, .39, .46, .53):
        R("Motor cooling flange", (0, 2.54, z), (0, 2.54, z+.022), .25, m["blue"], 64)
    R("Motor fan cover", (0, 2.54, .60), (0, 2.54, .67), .23, m["dark"], 64)
    B("Motor junction box", (.22, 2.66, .40), (.18, .20, .24), m["paint"], .008)
    R("Coupling guard", (0, 2.54, -.22), (0, 2.54, .12), .135, m["ochre"], 48)
    for z in (-.16, -.08, 0, .08):
        R("Coupling guard rib", (0, 2.54, z), (0, 2.54, z+.018), .15, m["dark"], 48)
    R("Cast pump volute", (0, 2.54, -.49), (0, 2.54, -.23), .29, m["blue"], 64)
    R("Pump cover ring", (0, 2.54, -.53), (0, 2.54, -.49), .31, m["steel"], 64)
    R("Pump inlet neck", (0, 2.54, -.73), (0, 2.54, -.52), .085, m["blue"], 48)
    flange("Suction flange", 0, 2.54, -.73, m["steel"])
    for i in range(8):
        x, y = .265*cos(i*pi/4), 2.54+.265*sin(i*pi/4)
        R("Pump cover bolt", (x, y, -.55), (x, y, -.52), .023, m["dark"], 6)
    R("Discharge neck", (.18, 2.62, -.33), (.18, 2.98, -.33), .075, m["blue"], 48)
    flange("Discharge flange", .18, 2.92, -.33, m["steel"], "y", .12)
    R("Gauge takeoff", (.18, 2.84, -.33), (.48, 2.84, -.33), .018, m["steel"], 24)
    R("Gauge rim", (.48, 2.84, -.42), (.48, 2.84, -.30), .10, m["dark"], 48)
    R("Gauge ivory dial", (.48, 2.84, -.426), (.48, 2.84, -.42), .086, m["ivory"], 48)
    R("Gauge needle", (.48, 2.84, -.431), (.51, 2.90, -.431), .005, m["dark"], 8)
    for i in range(9):
        angle = pi*.15+i*pi*.7/8
        a = (.48+.063*cos(angle), 2.84+.063*sin(angle), -.433)
        b = (.48+.075*cos(angle), 2.84+.075*sin(angle), -.433)
        R("Gauge scale tick", a, b, .003, m["dark"], 6)


def float_indicator(x, y, z, m):
    # The open frame lets the operator read the float from either side.
    for end in (-.27, .27):
        B("Float chamber end", (x, y+end, z), (.16, .07, .25), m["steel"], .006)
    for dz in (-.10, .10):
        R("Float chamber guide", (x, y-.27, z+dz), (x, y+.27, z+dz), .017, m["steel"], 16)
    R("Float spindle", (x, y-.25, z), (x, y+.25, z), .012, m["dark"], 16)
    B("Float scale backing", (x, y, z+.132), (.12, .56, .035), m["dark"])
    for side in (-1, 1):
        for mark in range(5):
            width = .065 if mark in (0, 4) else .038
            B("Float scale graduation", (x+side*.063, y-.20+.10*mark, z+.132),
              (.005, .013, width), m["ivory"])


def gallery_structure(m):
    steel, dark, blue = m["steel"], m["dark"], m["blue"]
    # A dry observation bay overlooks the aisle the operator will return through.
    for x in (-2.82, -1.88, -.94, .94, 1.88, 2.82):
        B("Window mullion", (x, 1.72, -.24), (.074, 1.42, .16), steel, .005)
    for y in (1.04, 2.4):
        B("Glazing channel", (0, y, -.24), (5.84, .063, .21), dark, .004)
    B("Splash apron", (0, .52, -.34), (5.8, .98, .04), blue)
    B("Window ledge", (0, 1.01, -.31), (5.82, .048, .27), steel)
    S("<  PUMP I   /   INLET", (1.52, 2.64, -.359), 2.04, m)
    S("P-02   /   KEY START", (-1.49, 2.64, -.359), 2.04, m)
    for z in (-1.34, -.83):
        B("Floor lane elbow", (1.85, .009, z), (2.08, .013, .072), m["ochre"], 0)
    for x in (3.22, 5.48):
        B("Bulkhead edge", (x, 1.46, 2.76), (.16, 2.94, .31), steel)
    B("Bulkhead coping", (4.32, 2.95, 2.76), (2.66, .08, .34), dark)
    S("I   /   INLET", (4.29, 1.95, 2.61), 1.59, m)
    S("P-02   /   SERVICE", (4.29, 1.95, 2.91), 1.93, m, "+z")
    for y in (.28, .43, .58):
        R("Drain run", (3.1, y, 2.55), (5.42, y, 2.55), .048, blue)
        flange("Drain union", 4.9, y, 2.55, steel, "x", .077)
    # Lift-out sections of the splash lining and replaceable rubber kick strip.
    B("Kick strip", (0, .105, -.37), (5.78, .16, .026), dark, .003)
    for x in (-2.81, -1.87, -.93, .93, 1.87, 2.81):
        B("Apron seam", (x, .57, -.37), (.029, .77, .022), steel, .003)
        for y in (.24, .91):
            R("Apron screw", (x, y, -.38), (x, y, -.39), .012, dark, 6)
    for z in (-3.99, 7.38):
        B("Landing line", (6.665, .005, z), (1.76, .01, .09), m["ochre"], 0)
    for z, direction in ((-.65, -1), (4.05, 1)):
        for x in (5.765, 7.565):
            for offset in (.12, .33):
                R("Stringer channel", (x, 2.20-offset, z), (x, .11-offset, z+direction*3.2),
                  .045, dark, 8)
            for step in range(10):
                y = 2.2 - .22*step
                at = z+direction*(step+.5)*.32
                B("Stair cheek", (x, y-.195, at), (.035, .38, .318), blue, .004)
                R("Tread pin", (x-.035, y-.15, at), (x+.035, y-.15, at), .037, steel, 6)
    for z in (-.61, 4.01):
        B("Deck fascia", (8.18, 2.09, z), (4.88, .21, .105), blue, .004)
        for y in (2.01, 2.17):
            B("Folded deck lip", (8.18, y, z), (4.88, .025, .125), steel, .003)
    for x in (8.16, 9.72):
        B("Underdeck tray", (x, 1.975, 1.7), (.16, .055, 4.6), dark, .004)
        for z in (.1, 1.7, 3.3):
            B("Tray clip", (x, 1.95, z), (.19, .02, .07), steel, .003)
    # Riveted roof bays carry the longitudinal lifting rail over the reserve.
    for z in (-3.98, -.62, 4.02, 7.88):
        for x in (3.22, 10.37):
            B("Wall pilaster", (x, 4.27, z), (.19, 2.46, .21), blue, .008)
            B("Truss seat", (x, 4.97, z), (.34, .16, .36), steel, .006)
        B("Cross girder web", (6.8, 5.24, z), (7.34, .35, .064), blue)
        for y in (5.06, 5.43):
            B("Girder flange", (6.8, y, z), (7.34, .036, .24), dark)
        for x in (3.58, 5.44, 8.98, 10.02):
            B("Web stiffener", (x, 5.24, z), (.04, .34, .21), steel)
    B("Monorail", (9.02, 4.93, 1.85), (.09, .23, 13.26), m["ochre"], .004)
    B("Running flange", (9.02, 4.81, 1.85), (.24, .04, 13.26), steel)
    for x in (5.78, 7.55):
        for z, direction in ((-.65, -1), (4.05, 1)):
            if x == 5.78:
                for i in range(10):
                    B("Tread grip", (6.665, 2.203-.22*i, z+direction*(.29+.32*i)),
                      (1.62, .006, .042), m["ochre"], 0)
            for t in (.06, .50, .94):
                y = 3.17-2.09*t
                R("Rail stanchion", (x, y-1.12, z+direction*3.2*t),
                  (x, y, z+direction*3.2*t), .027, steel, 12)
    # The pipe bridge above the descending flight continues into the wet wall.
    for x, radius, finish in ((4.16, .17, blue), (4.65, .105, steel)):
        R("Pressure main", (x, 4.11, -4.69), (x, 4.11, 8.49), radius, finish)
        for z in (-3.98, -.62, 4.02, 7.88):
            flange("Compression collar", x, 4.11, z, dark, radius=radius+.034)
            R("Drop rod", (x, 4.11+radius, z), (x, 5.06, z), .023, steel, 12)
            for dz in (-.12, .12):
                flange("Flow band", x, 4.11, z+dz, m["ochre"], radius=radius+.005)
    for z in (-4.65, 8.45):
        B("Lower gallery enamel", (6.8, .61, z), (7.32, 1.22, .07), m["paint"])
        B("Dado rail", (6.8, 1.24, z), (7.32, .05, .09), steel)
    for x in (5.42, 8.65):
        z = 1.55 if x < 6 else .72
        for y in (.12, .24):
            flange("Inlet floor socket", x, y, z, dark, "y", .22-y*.25)
    # Terminal and flexible motor feed on the existing load-bearing post.
    B("Starter seal", (10.105, 1.23, 3.35), (.25, .92, .52), dark, .012)
    B("Starter cover", (10.075, 1.23, 3.35), (.22, .88, .49), blue, .009)
    B("Starter legend backing", (10.08, 1.65, 3.35), (.22, .34, .53), blue)
    S("II / START", (9.95, 1.63, 3.64), 1.05, m, "+z")
    for z in (3.21, 3.49):
        R("Cable gland", (10.04, 1.66, z), (10.04, 1.76, z), .043, steel, 12)
        R("Motor lead", (10.04, 1.76, z), (10.04, 2.12, z), .024, dark, 12)
    for y in (.13, .86, 1.87):
        flange("Reserve riser joint", 8.65, y, .72, steel, "y", .14)
    for z in (.2, 3.35):
        B("Column foot", (10.12, .04, z), (.5, .08, .5), steel, .005)
        for dx in (-.19, .19):
            for dz in (-.19, .19):
                R("Foundation stud", (10.12+dx, .08, z+dz), (10.12+dx, .12, z+dz), .033, dark, 6)
    # Catch channels run across the wet faces of the two stations.
    for x, y, z in ((4.94, 0, 1.55), (8.21, 2.2, .82)):
        B("Drain recess", (x, y+.002, z), (.29, .004, 1.56), dark, 0)
        for i in range(24):
            B("Drain bar", (x, y+.006, z-.736+i*.064), (.28, .008, .025), steel, 0)
        for dx in (-.15, .15):
            B("Drain rebate", (x+dx, y+.005, z), (.022, .01, 1.58), m["rust"], 0)


def instrument_plate(text, pos, width, m, facing):
    x, y, z = pos
    sign = 1 if facing == "+x" else -1
    B("Enamel legend", pos, (.026, .203, width), m["ivory"], .006)
    B("Backing channel", (x-.027*sign, y, z), (.03, .115, width*.88), m["dark"], .004)
    h.bay_label(text, (x+.017*sign, y-.04, z), .081, m["dark"], facing)
    for dz in (-width*.45, width*.45):
        R("Legend screw", (x, y, z+dz), (x+.019*sign, y, z+dz), .011, m["steel"], 8)


def service_hall(m):
    p.portal(3, -1.665, 2.67, m, "x", "PUMP GALLERY")
    p.portal(3, 4.525, 1.95, m, "x", "P-02 / SERVICE AISLE")
    instrument_plate("I / SUCTION", (5.20, 1.86, 1.55), .86, m, "-x")
    instrument_plate("I / AIR VENT", (5.52, 3.87, 1.55), .90, m, "+x")
    instrument_plate("I / FLOAT", (5.18, 2.37, 2.10), .74, m, "-x")
    instrument_plate("I / FLOAT", (5.52, 2.37, 2.10), .74, m, "+x")
    instrument_plate("I / START", (6.09, 3.59, 2.88), .54, m, "+x")
    S("II / RESERVE PUMP", (10.44, 4.67, 2.15), 1.72, m, "-x")
    instrument_plate("II / SUCTION", (8.42, 3.48, .96), .92, m, "-x")
    instrument_plate("II / AIR VENT", (8.55, 4.30, .76), 1.02, m, "-x")
    instrument_plate("II / FLOAT", (8.53, 4.07, 1.96), .76, m, "-x")
    instrument_plate("START BELOW", (8.59, 3.59, 2.88), .82, m, "-x")
    instrument_plate("FLOW >", (5.23, .87, 1.55), .59, m, "-x")
    instrument_plate("< FLOW", (8.52, 2.64, .72), .59, m, "-x")

    for x, z, y0, y1 in ((5.42, 1.55, 3.48, 3.91), (8.65, .76, 3.28, 4.35),
                         (8.66, 1.96, 3.81, 4.10), (5.42, 2.10, 2.34, 2.7)):
        R("Legend upright", (x, y0, z), (x, y1, z), .022, m["steel"], 12)
    for x, y, z, end in ((5.42, 1.86, 1.55, 5.20), (5.42, 2.37, 2.1, 5.18),
                          (8.65, 3.48, .96, 8.42), (8.65, 4.30, .76, 8.55),
                          (8.65, 4.07, 1.96, 8.53), (8.65, 2.64, .72, 8.52)):
        R("Legend stand-off", (x, y, z), (end, y, z), .017, m["steel"], 12)

    # The inlet, raised vent and float belong to the pipe feeding the old drive.
    pipe("Stage I suction riser", [(5.42, 0, 1.55), (5.42, 3.60, 1.55)], .093, m["blue"])
    pipe("Stage I suction branch", [(1.6, 2.54, 1.87), (1.6, 2.54, 1.34),
                                   (1.83, 2.54, 1.11), (5.19, 2.54, 1.11),
                                   (5.42, 2.54, 1.34), (5.42, 2.54, 1.55)], .075, m["steel"])
    flange("Stage I takeoff union", 3.43, 2.54, 1.11, m["dark"], "x", .11)
    flange("Stage I air vent outlet", 5.42, 3.60, 1.55, m["dark"], "y", .12)
    float_indicator(5.33, 2.89, 2.10, m)
    for y in (2.62, 3.16):
        pipe("Stage I float takeoff", [(5.42, y, 1.55), (5.42, y, 2.10), (5.33, y, 2.10)], .028, m["steel"])

    B("Stage II drive housing", (9.34, 2.58, 2.34), (1.70, .762, 1.92), m["blue"], .012)
    B("Stage II skid deck", (9.34, 2.96, 2.34), (1.72, .07, 1.94), m["dark"], .006)
    R("Stage II motor", (9.34, 3.25, 2.52), (9.34, 3.25, 3.17), .26, m["blue"], 48)
    for z in (2.58, 2.68, 2.78, 2.88, 2.98, 3.08):
        R("Stage II motor cooling fin", (9.34, 3.25, z), (9.34, 3.25, z+.022), .28, m["blue"], 48)
    R("Stage II coupling cover", (9.34, 3.25, 2.29), (9.34, 3.25, 2.53), .14, m["ochre"], 32)
    R("Stage II pump casting", (9.34, 3.25, 1.58), (9.34, 3.25, 2.31), .31, m["blue"], 48)
    flange("Stage II inlet flange", 9.34, 3.25, 1.58, m["steel"])
    pipe("Stage II independent inlet", [(9.34, 3.25, 1.58), (9.34, 3.25, .94),
                                       (9.12, 3.25, .72), (8.65, 3.25, .72), (8.65, 0, .72)],
         .084, m["blue"])
    pipe("Stage II upper vent", [(8.65, 3.25, .72), (8.65, 4.20, .72), (8.65, 4.20, .52)], .047, m["steel"])
    float_indicator(8.56, 3.58, 1.93, m)
    for y in (3.31, 3.85):
        pipe("Stage II float takeoff", [(8.56, y, 1.93), (8.83, y, 1.93),
                                       (8.83, y, .72), (8.65, y, .72)], .028, m["steel"])
    pipe("Stage II discharge", [(9.49, 3.42, 1.97), (9.49, 4.58, 1.97),
                                (10.47, 4.58, 1.97)], .075, m["steel"])
    flange("Stage II discharge wall sleeve", 10.43, 4.58, 1.97, m["dark"], "x", .13)

    for edge, direction in ((-.65, -1), (4.05, 1)):
        for x in (5.78, 7.55):
            pipe("Stair handrail", [(x, 3.17, edge), (x, 1.08, edge+direction*3.2)], .035, m["ochre"])


def training_bench(m):
    B("Training bench folded body", (-2.66, .69, -2.38), (.42, 1.40, 1.24), m["blue"], .009)
    B("Float upright", (-2.54, 1.59, -2.38), (.16, .53, .26), m["steel"], .008)
    float_indicator(-2.38, 1.44, -2.38, m)
    S("PRIMING TEST", (-2.49, 1.90, -2.38), 1.22, m, "+x")
    S("FILL", (-2.435, .91, -2.10), .33, m, "+x")
    S("START", (-2.435, .91, -2.64), .33, m, "+x")


def room(m):
    level = tomllib.loads((ROOT / "assets/levels/foundation_pump.toml").read_text(encoding="utf-8"))
    for group in level["solid_group"]:
        for solid in group["boxes"]:
            x, y, z = solid["origin"]
            w, height, d = solid["size"]
            if height != 3.4 or not -4 <= z <= 10 or (z == -4 and abs(x) > 3) or solid["material"] == "Post":
                continue
            B("Pump sealed plaster", (x, y, z), (w+.024, height, d+.024), m["wall"], .002)
            B("Pump protective enamel", (x, .55, z), (w+.036, 1.1, d+.036), m["paint"], .002)
            B("Folded dado cap", (x, 1.12, z), (w+.048, .035, d+.048), m["steel"], .003)
            B("Pump skirting", (x, .065, z), (w+.052, .13, d+.052), m["dark"], .003)
    B("Portal upper infill", (0, 3.15, 6), (2.04, .5, .278), m["wall"], .002)
    for x in (-1.04, 1.04):
        B("Exit folded jamb", (x, 1.45, 6), (.08, 2.9, .29), m["steel"], .004)
        for z in (5.835, 6.165):
            B("Exit impact shoe", (x, .24, z), (.08, .48, .04), m["dark"], .003)
    B("Exit lintel", (0, 2.96, 6), (2.16, .12, .29), m["steel"], .004)
    S("02 / SERVICE EXIT", (0, 3.16, 5.852), 2.3, m)
    S("02 / PUMP SECTOR", (0, 3.16, 6.148), 2.3, m, "+z")
    h.sector_portal(0, 10, "SETTLING WELL", m)
    B("Ceiling field", (0, 3.365, 3), (5.74, .018, 13.74), m["ivory"], .001)
    for z in (-2, 1, 4, 6, 9):
        B("Ceiling cross tee", (0, 3.344, z), (5.74, .024, .035), m["steel"], .002)
    for x in (-1.8, 1.8):
        B("Ceiling runner", (x, 3.344, 3), (.035, .024, 13.74), m["steel"], .002)
    for z in (1, 7):
        B("Fluorescent back tray", (0, 3.02, z), (1.35, .07, .43), m["steel"], .004)
        B("Fluorescent opal diffuser", (0, 2.94, z), (1.11, .025, .28), m["ivory"], .003)
        for x in (-.63, .63):
            R("Fixture ceiling stem", (x, 3.055, z), (x, 3.375, z), .015, m["steel"], 16)
            B("Fixture end cap", (x, 2.97, z), (.09, .10, .39), m["paint"], .004)
        for dz in (-.19, .19):
            B("Fixture folded reflector", (0, 2.975, z+dz), (1.19, .09, .035), m["steel"], .003)
    # The starter now sits across the service recess, opposite the exposed pump.
    B("Startup cabinet folded shell", (-5.20, 1.0, 1.5), (.174, 2.024, 1.324), m["blue"], .004)
    B("Startup cabinet face", (-5.102, 1.0, 1.5), (.025, 1.86, 1.17), m["paint"], .003)
    S("P-02 / KEY START", (-5.079, 1.84, 1.5), 1.13, m, "+x")
    for z in (1.0, 2.0):
        R("Control door hinge", (-5.09, .55, z), (-5.09, .76, z), .023, m["steel"], 16)
    for y in (.30, .38, .46):
        B("Control ventilation slot", (-5.082, y, 1.5), (.012, .025, .83), m["dark"], .002)
    R("Startup conduit riser", (-5.12, 2.0, 1.5), (-5.12, 3.12, 1.5), .02, m["steel"], 24)
    pipe("Motor feed", [(-5.12, 3.12, 1.5), (-5.12, 3.12, 2.81),
                        (1.86, 3.12, 2.81), (1.86, 2.73, 3.0)], .02, m["dark"])
    S("P-02 / STARTER", (-4.11, 2.08, 2.974), 1.65, m)
    # Speaking tube to the distant post, clamped to the starter recess wall.
    S("POST C-19", (-4.76, 1.86, .042), 1.05, m, "+z")
    pipe("Voice line", [(-4.58, 3.37, .12), (-4.58, 2.26, .12),
                        (-4.06, 2.08, .12), (-4.06, 1.44, .12), (-4.06, 1.44, .29)], .041, m["steel"])
    for i in range(6):
        R("Bell mouth", (-4.06, 1.44, .28+i*.018), (-4.06, 1.44, .30+i*.018),
          .05+.0025*i*i, m["ochre"], 32)
    R("Voice grille", (-4.06, 1.44, .39), (-4.06, 1.44, .397), .099, m["dark"])
    for y in (2.44, 3.12):
        B("Tube saddle", (-4.58, y, .086), (.2, .04, .17), m["dark"])
    # The mount embeds the turret's existing rear plate, leaving its front clear.
    B("Security support shell", (1.6, 1.2, 5.7644), (.824, 2.424, .424), m["blue"], .005)
    for x in (1.23, 1.97):
        B("Security support edge", (x, 1.2, 5.54), (.05, 2.35, .035), m["steel"], .003)
    S("SECURITY / 02", (1.6, 2.15, 5.536), .85, m)
    S("EXIT RELEASE", (-1.66, 2.10, 5.852), 1.48, m)
    R("Exit reader conduit", (-1.4, 1.54, 5.85), (-1.4, 2.66, 5.85), .018, m["steel"], 24)
    R("Reader feed to jamb", (-1.4, 2.66, 5.85), (-1.04, 2.66, 5.85), .018, m["steel"], 24)
    gallery_structure(m)
    service_hall(m)
    training_bench(m)
    points = [(1.78, 2.98, 2.27)]
    points += [(1.78-.15*(1-cos(i*pi/16)), 2.98+.15*sin(i*pi/16), 2.27) for i in range(1, 9)]
    points += [(1.63, 3.13, 4.45), (1.63, 3.13, 5.90)]
    pipe("P-02 discharge header", points, .075, m["steel"])
    for z in (2.27, 4.45):
        R("Header ceiling hanger", (1.63, 3.13, z), (1.63, 3.37, z), .018, m["steel"], 16)
    flange("Partition pipe sleeve", 1.63, 3.13, 5.86, m["dark"], "z", .13)


if __name__ == "__main__":
    for name, build in (("foundation_pump_machine", machine), ("foundation_pump_room", room)):
        if SELECTED and name not in SELECTED:
            continue
        m = p.materials()
        build(m)
        h.export(name)
