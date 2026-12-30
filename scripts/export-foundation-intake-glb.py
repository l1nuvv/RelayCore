"""VIS-11 fitted intake finish and pickup key; runtime coordinates in metres.

Blender --background --factory-startup --disable-autoexec --threads 2 --python
scripts/export-foundation-intake-glb.py [-- --model=foundation_intake]
Use --model=intake_workshop for Chapter 02. The simpler foundation_intake remains the vista in adjacent maps.
The key uses normalized pickup bounds, as the existing pickup mesh does.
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
h.GRAPHICS = ROOT / "content/graphics/foundation_intake"
h.GRAPHICS.mkdir(parents=True, exist_ok=True)
B, R, S = h.bay_box, p.rod, p.sign
SELECTED = {a.split("=", 1)[1] for a in sys.argv if a.startswith("--model=")}


def lead(name, points, radius, mat):
    h.sweep(name, [(x, -z, y) for x, y, z in points], radius, mat, 12)


def cabinet(m, x, z, width, height, side, count):
    """Folded fronts against the collision shell, clear of moving drawers."""
    B("Recessed kick", (x, height/2, z), (width, height, .024), m["dark"])
    pitch = (height-.13)/count
    for i in range(count):
        y = .1 + (i+.5)*pitch
        B("Pressed drawer", (x, y, z+side*.022), (width-.032, pitch-.015, .031), m["green"])
        B("Finger recess", (x, y+.025, z+side*.04), (.24, .049, .012), m["dark"])
        B("Folded pull", (x, y+.046, z+side*.054), (.255, .014, .042), m["steel"], .002)
        B("Card holder", (x+width*.33, y, z+side*.041), (.104, .047, .012), m["steel"])
        B("Paper slip", (x+width*.33, y, z+side*.048), (.091, .032, .004), m["ivory"], 0)


def comparator(m):
    for x in (-5.96, -5.14):
        cabinet(m, x, -12.245, .811, .92, 1, 3)
    B("Surface plate", (-5.55, .98, -12.8), (1.79, .128, 1.25), m["dark"], .012)
    B("Ground bed", (-5.55, 1.045, -12.8), (1.77, .012, 1.23), m["steel"])
    for x in (-6.64, -4.46):
        B("Cast standard", (x, 1.61, -13.34), (.14, 1.49, .22), m["green"], .022)
        B("Standard foot", (x, .88, -13.34), (.206, .12, .26), m["dark"])
        B("Screen clamp", (x, 1.82, -13.218), (.065, .96, .035), m["steel"])
        for y in (1.42, 2.22):
            R("Clamp screw", (x, y, -13.21), (x, y, -13.18), .02, m["dark"], 6)
    for y in (1.332, 2.31):
        B("Blackened screen rebate", (-5.55, y, -13.237), (2.41, .072, .094), m["dark"])
        B("Rolled edge", (-5.55, y+.024, -13.187), (2.41, .012, .014), m["steel"])
    B("Light shield", (-5.55, 2.362, -13.166), (2.45, .036, .414), m["green"])
    for i in range(-20, 21):
        B("Reticle division", (-5.55+i*.05, 1.341, -13.188), (.004, .034 if i%5 == 0 else .016, .004), m["ivory"], 0)
    for x in (-6.31, -4.79):
        B("Index datum", (x, 1.82, -13.274), (.15, .009, .006), m["dark"], 0)
    # Tangent feed and graduated micrometer on the existing front boss.
    B("Feed casting", (-5.55, 1.106, -12.33), (.496, .39, .335), m["green"], .032)
    B("Feed cover", (-5.55, 1.11, -12.154), (.43, .32, .03), m["dark"])
    for r, z, depth, finish in ((.14, -12.14, .022, "steel"), (.119, -12.118, .015, "ivory"),
                                (.083, -12.103, .062, "dark"), (.071, -12.041, .01, "steel")):
        R("Micrometer", (-5.55, 1.123, z), (-5.55, 1.123, z+depth), r, m[finish], 48)
    for i in range(32):
        a = i*pi/16
        x, y = -5.55+.082*cos(a), 1.123+.082*sin(a)
        R("Grip flute", (x, y, -12.1), (x, y, -12.047), .004, m["steel"], 8)
        R("Drum graduation", (-5.55+.11*cos(a), 1.123+.11*sin(a), -12.101),
          (-5.55+.093*cos(a), 1.123+.093*sin(a), -12.101), .0025, m["red" if i == 8 else "dark"], 6)
    R("Crank", (-5.59, 1.1, -12.034), (-5.59, 1.1, -11.957), .016, m["brass"])
    for r, y, thickness, finish in ((.136, 1.105, .048, "green"), (.111, 1.153, .014, "brass"),
                                     (.082, 1.167, .115, "dark"), (.072, 1.282, .136, "steel")):
        R("Spindle bearing", (-5.75, y, -12.87), (-5.75, y+thickness, -12.87), r, m[finish])
    R("Trunnion", (-5.84, 1.405, -12.87), (-5.66, 1.405, -12.87), .051, m["green"])
    for x in (-5.837, -5.663):
        R("Pivot nut", (x-.011, 1.405, -12.87), (x+.011, 1.405, -12.87), .034, m["brass"], 6)
    B("Lamp transformer", (-6.25, 1.149, -12.38), (.326, .235, .448), m["green"], .021)
    for i in range(7):
        B("Cooling fin", (-6.25, 1.075+.022*i, -12.152), (.243, .01, .024), m["dark"], .001)
    lead("Lamp flex", [(-6.32, 1.17, -12.23), (-6.42, 1.12, -12.18), (-6.48, .94, -12.23),
                       (-6.5, .82, -12.44), (-6.46, .78, -12.65), (-6.36, .79, -12.69)], .016, m["dark"])
    # Plate store faces back towards the comparator.
    for x in (-6.065, -5.25, -4.435):
        cabinet(m, x, -6.159, .808, .895, -1, 4)
    B("Cassette header", (-5.25, 2.224, -5.68), (2.53, .153, 1.015), m["green"])
    B("Gauge rack inset", (-5.69, 1.765, -6.187), (1.43, .68, .024), m["green"])
    for i in range(5):
        x = -6.18+i*.244
        r = .061+.009*i
        R("Ring seat", (x, 1.8, -6.19), (x, 1.8, -6.232), r, m["steel"])
        R("Recess", (x, 1.8, -6.23), (x, 1.8, -6.236), r*.63, m["dark"])
        R("Gauge peg", (x, 1.8, -6.235), (x, 1.8, -6.26), .023, m["brass"])
        h.bay_label(str(40+10*i), (x, 1.603, -6.204), .055, m["ivory"], "-z")
    B("Drawer stop cover", (-4.48, 1.9, -6.231), (.735, .62, .026), m["blue"])
    for i in range(6):
        B("Louvre", (-4.48, 1.86+.042*i, -6.252), (.47, .018, .024), m["dark"])
    h.bay_label("PROFILE   /   MM", (-5.69, 2.186, -6.193), .092, m["ivory"], "-z")


def transfer(m):
    # Separate the fixed guide and services from the travelling load envelope.
    for x in (-7.24, -4.62):
        for z in (-15.11, -14.94):
            R("Runway hanger", (x, 3.88, z), (x, 5.35, z), .026, m["steel"])
        B("Runway shoe", (x, 3.943, -15.03), (.34, .056, .38), m["dark"])
        R("Knee brace", (x, 4.52, -15.03), (x, 3.95, -14.27), .038, m["green"])
    for y in (3.74, 3.924):
        B("Runway flange", (-5.95, y, -15.03), (2.95, .043, .33), m["steel"])
    B("Hoist station", (-5.55, 1.32, -14.225), (.57, .73, .125), m["green"], .026)
    B("Rain lip", (-5.55, 1.696, -14.32), (.625, .04, .28), m["steel"])
    h.bay_label("TRAVEL", (-5.55, 1.513, -14.296), .071, m["ivory"], "-z")
    for x in (-5.65, -5.45):
        R("Control riser", (x, 1.68, -14.235), (x, 2.43, -14.235), .021, m["steel"])
    B("Cable trunk", (-6.48, 2.44, -14.244), (2.19, .13, .105), m["green"])
    for x in (-7.55, -6.98, -6.41, -5.84, -5.42):
        B("Trunk strap", (x, 2.44, -14.25), (.044, .17, .128), m["steel"])
    for x in (-7.13, -6.54, -5.06, -4.47):
        B("Window bead", (x, 3.348, -14), (.043, 1.42, .155), m["green"])
    for y in (2.656, 4.045):
        B("Window sill", (-5.8, y, -14), (2.88, .06, .46), m["steel"])
    for x in (1.99, 4.29):
        B("Office jamb", (x, 1.24, -18.101), (.143, 2.48, .04), m["green"])
    B("Track hood", (2.06, 2.56, -18.215), (4.57, .19, .44), m["green"])
    B("Wear strip", (2.06, 2.478, -18.441), (4.57, .032, .023), m["steel"])
    for i in range(13):
        B("Rail sleeper", (.015+i*.34, .008, -18.21), (.079, .016, .44), m["dark"], .002)
    cabinet(m, 4.53, -18.455, .596, .955, -1, 2)
    B("Starter bezel", (4.53, 1.85, -18.343), (.71, .444, .068), m["green"])
    for i, z in enumerate((-11.52, -10.88)):
        for j in range(3):
            R("Tag hook", (4.72, 1.61, z+.15*(j-1)), (4.613, 1.61, z+.15*(j-1)), .014, m["brass"])
        h.bay_label(("CLEARED", "ON DUTY")[i], (4.666, 1.766, z), .062, m["dark"], "-x")
    for z in (-11.91, -10.49):
        B("Time board edge", (4.755, 1.526, z), (.167, .932, .055), m["green"])
    for y in (1.075, 1.97):
        B("Time board rail", (4.755, y, -11.2), (.167, .057, 1.442), m["green"])
    B("Key desk", (3.9, .45, -11.2), (1.416, .913, 1.566), m["green"])
    B("Desk top", (3.9, .917, -11.2), (1.46, .021, 1.59), m["paint"])
    B("Felt pad", (3.9, .932, -11.2), (.58, .008, .47), m["green"], .001)
    for z in (-11.71, -10.69):
        for y in (.24, .48, .72):
            B("Record drawer", (3.18, y, z), (.03, .22, .5), m["blue"])
            B("Handle", (3.15, y, z), (.032, .037, .2), m["steel"])
    for i in range(3):
        B("Shift sheets", (4.055+.015*i, .932+i*.004, -11.72), (.36, .003, .25), m["ivory"], 0)
    for i in range(7):
        B("Register row", (4.08+i*.019, .942, -11.72), (.003, .001, .206), m["blue"], 0)
    R("Pencil", (3.91, .95, -11.825), (3.99, .95, -11.628), .007, m["ochre"], 6)
    for x in (1.107, 1.29):
        for y in (.08, 1.018, 2.365):
            B("Grille rail", (x, y, -11.2), (.061, .071, 3.31), m["green"])
        for z in (-12.81, -11.21, -9.59):
            B("Mesh angle", (x, 1.19, z), (.068, 2.38, .065), m["steel"])
    for x, y, z, w in ((1.3, 1.3, 2.825, .44), (4.52, 1.3, -8.498, .45), (-5.69, 1.35, -6.198, .39)):
        B("Switch gasket", (x, y, z), (w, .58 if x==1.3 else .436, .043), m["dark"])
        for dx in (-1, 1):
            for dy in (-1, 1):
                R("Captive bolt", (x+dx*(w/2-.029), y+.18*dy, z-.018),
                  (x+dx*(w/2-.029), y+.18*dy, z-.036), .012, m["steel"], 6)


def hall(m, level):
    green, dark, steel = m["green"], m["dark"], m["steel"]
    for group in level["solid_group"]:
        for solid in group["boxes"]:
            x, y, z = solid["origin"]
            w, height, d = solid["size"]
            if w == .066 and height == .57:
                B("Stringer guard", (x, y, z), (.074, .58, d-.004), green)
                B("Folded cap", (x, y+.282, z), (.084, .028, d-.002), steel)
            if w == 3 and d == .3 and solid["material"] == "Metal":
                top = y+height/2
                side = 1 if (z > -14) == (x == -2.5) else -1
                B("Riser", (x, top-.095, z+side*.15), (2.982, .189, .012), green, .002)
                B("Tread", (x, top+.003, z), (2.982, .007, .297), m["tread"], .001)
                B("Grip edge", (x, top+.005, z+side*.124), (2.98, .019, .052), steel, .003)
                for dx in (-1.244, 1.244):
                    B("Step marker", (x+dx, top-.026, z+side*.159), (.32, .049, .008), m["ochre"], .001)
                if x == -2.5:
                    for dx in (-1.502, 1.502):
                        B("Stair cheek", (x+dx, y, z), (.023, height, .3), green, .002)
            if (height in (5.4, 7.8) or (z == -14 and height == 2.69)) and z <= -4:
                # Inset termination at the existing openings and stair edges.
                for cy, ch, extra, mat in ((.084, .168, .044, dark), (.692, 1.05, .032, green),
                                         (1.24, .051, .052, steel), (1.314, .068, .032, m["ivory"]),
                                         (2.32, .075, .039, green)):
                    B("Glazed lower course", (x, cy, z), (w+extra, ch, d+extra), mat, .005)
    for x, z0, z1, y0, y1 in ((-2.5, -8.45, -11.6, .2, 2.3), (-2.5, -19.55, -16.4, .2, 2.3),
                           (-8.5, -8.15, -11.3, -.2, -2.3), (-8.5, -19.85, -16.7, -.2, -2.3)):
        for edge in (-1.41, 1.41):
            xx = x+edge if x == -2.5 else x+edge*.83
            for t in (0, .38, .762, .953):
                y = y0+(y1-y0)*t
                z = z0+(z1-z0)*t
                R("Stair stanchion", (xx, y-.12, z), (xx, y+.96, z), .024, green, 16)
                R("Rail socket", (xx, y-.111, z), (xx, y+.118, z), .042, steel, 16)
            for rise in (.48, .953):
                R("Raked rail", (xx, y0+rise, z0), (xx, y1+rise, z1), .032,
                  m["ochre"] if rise>.5 else green, 20)
    for x, y, span in ((-7, 1.18, 11.62), (-4, 3.48, 4.78), (-1, 3.48, 4.78)):
        B("Guard panel", (x, y-.53, -14), (.131, 1.053, span), green)
        R("Guard cap", (x, y+.016, -14-span/2), (x, y+.016, -14+span/2), .058, m["ochre"])
        for i in range(round(span/1.16)+1):
            z = -14+span*(i/round(span/1.16)-.5)
            B("Bolted guard angle", (x, y-.555, z), (.18, 1.15, .072), steel)
    for z in (-6.76, -11.5, -16.5, -21.8):
        for y, d, depth in ((5.355, .28, .051), (5.158, .066, .37), (4.97, .28, .051)):
            B("Roof girder", (-2.5, y, z), (14.78, depth, d), green)
        for x in (-9.756, 4.756):
            if x > 0 and z == -11.5:  # The register occupies this bay.
                continue
            B("Pilaster", (x, 2.46, z), (.254, 4.96, .292), m["wall"])
            B("Capital", (x, 4.884, z), (.424, .169, .43), steel)
            B("Impact shoe", (x, .472, z), (.294, .944, .337), green)
    for x in (-8.07, -5.9, -3.55, -.76, 2.2, 4.1):
        B("Roof purlin", (x, 5.304, -14), (.083, .163, 19.78), steel)
    # Paired flanged service mains, below the girders and above both landings.
    for x, y, r, mat in ((-9.29, 4.28, .19, green), (-8.88, 4.28, .122, m["blue"]),
                       (.56, 4.42, .114, green), (.88, 4.42, .078, m["ochre"])):
        R("Header", (x, y, -23.88), (x, y, -4.12), r, mat)
        for z in (-21.8, -16.5, -11.5, -6.76):
            R("Collar", (x, y, z-.054), (x, y, z+.054), r+.041, steel)
            R("Band", (x, y, z+.06), (x, y, z+.137), r+.008, m["ochre"])
            R("Threaded rod", (x, y+r, z), (x, 5, z), .018, dark, 12)
    for y, r, mat in ((-.42, .123, green), (-.88, .089, m["blue"]), (-1.17, .036, steel)):
        R("Sump line", (-9.67, y, -19.36), (-9.67, y, -8.64), r, mat)
        for z in (-19.36, -8.64):
            R("Wall return", (-9.9, y, z), (-9.67, y, z), r, mat)
            R("Elbow cap", (-9.67, y, z-.07), (-9.67, y, z+.07), r+.011, steel)
        for z in (-10, -12.4, -15.6, -18):
            h.flange("Sump flange", (-9.67, -z, y), steel, r+.038)
            B("Pipe saddle", (-9.785, y, z+.136), (.24, .086, .06), dark)
    for z in (-8.3, -19.7):
        B("Pit threshold", (-8.5, .012, z+(.36 if z>-14 else -.36)), (2.77, .018, .108), m["ochre"])
    for x, z, length in ((-6.64, -10.2, 4.03), (-4.32, -10.2, 4.03), (-6.64, -17.74, 6.9),
                       (-.66, -10.5, 5.6), (-.66, -17.6, 6.29), (3.98, -21.78, 3.5)):
        B("Aisle stripe", (x, .004, z), (.065, .006, length), m["ochre"], 0)
    for x, z, w, d in ((-1, -14, 11.82, 11.96), (-2.5, -6, 14.78, 4), (-2.5, -22, 14.78, 4)):
        B("Aggregate floor", (x, -.008, z), (w, .019, d), m["floor"], 0)
    for z in (-6.5, -9.4, -12.35, -15.45, -17.78, -20.28, -22.88):
        B("Floor joint", (-1, .002, z), (11.76, .001, .014), dark, 0)
    for x in (-6.92, -4.1, -.88, 1.94, 4.76):
        B("Floor joint", (x, .002, -14), (.014, .001, 19.72), dark, 0)
    for z in (-6.52, -20.44):
        B("Drain channel", (-3.44, .004, z), (5.86, .005, .132), dark, 0)
        for i in range(72):
            B("Drain bar", (-6.316+i*.081, .009, z), (.034, .009, .133), steel, 0)
    # Rubber transfer concentrates at the track and on the bench approach.
    for x, z in ((-5.72, -11.47), (3.16, -18.97), (-2.59, -7.61), (-2.47, -20.17)):
        for i in range(14):
            mark = B("Rubber scuff", (x+.55*sin(i*8), .0035, z+.32*cos(i*7)),
                     (.012+.004*(i%4), .001, .05+.026*(i%6)), m["scuff"], 0)
            mark.rotation_euler.z = .52*sin(i*13)
    for x, y, z, width in ((-5, 4.8, -9.2, 1.68), (-4, 4.8, -19.4, 1.68), (-2.5, 4.72, -14, 1.38),
                        (3.35, 2.25, -11.2, 1.05), (2.95, 3.2, -19.12, 1.35), (-5.78, 3.84, -16.6, 1.25),
                        (-2.6, 2.34, -5.4, 1.15), (-5.36, 2.67, -6.62, 1.29)):
        B("Luminaire tray", (x, y+.295, z), (width+.155, .083, .36), green)
        for sign in (-1, 1):
            xx = x+sign*width*.41
            R("Pendant", (xx, y+.32, z), (xx, 5.386, z), .012, steel, 10)
            B("Reflector lip", (x, y+.254, z+.161*sign), (width+.12, .082, .026), steel)
    B("Pit lamp bracket", (-8.5, .18, -13.4), (1.46, .078, .31), green)
    for xx in (-9.08, -7.92):
        R("Pit lamp anchor", (xx, .19, -13.4), (xx, .19, -13.84), .023, steel)


def service_details(m):
    # Oil feed from the hoist drive, with a drip tray below the two unions.
    for x in (-6.45, -6.28):
        R("Drive line", (x, .38, -14.264), (x, 2.411, -14.264), .036, m["steel"])
        for y in (.52, 1.32, 2.22):
            R("Tube union", (x, y-.046, -14.264), (x, y+.046, -14.264), .056, m["brass"], 8)
    for y in (.4, 1.88):
        B("Line clip", (-6.36, y, -14.264), (.37, .048, .147), m["green"])
    B("Pump enclosure", (-6.36, .39, -14.313), (.604, .566, .256), m["green"], .034)
    for i in range(6):
        B("Motor vent", (-6.36, .23+.052*i, -14.45), (.41, .028, .018), m["dark"])
    for i in range(9):
        x = -6.464+.027*i
        length = .08+.39*abs(sin(5*i))
        B("Oil trace", (x, 1.244-length/2, -14.209), (.015, length, .009), m["primer"], 0)
    B("Drip pan", (-6.36, .08, -14.37), (.68, .057, .389), m["steel"])
    # Flanged supply and graduated test dial beside the transfer door.
    for x in (-1.81, -1.54):
        R("Stand supply", (x, .08, 2.763), (x, 2.44, 2.763), .049, m["green"])
        for y in (.18, .92, 1.69, 2.28):
            R("Unions", (x, y-.042, 2.763), (x, y+.042, 2.763), .08, m["steel"], 8)
    for y in (.32, 2.14):
        B("Double clamp", (-1.675, y, 2.779), (.46, .071, .185), m["steel"])
    for r, z, depth, kind in ((.19, 2.767, .14, "dark"), (.171, 2.627, .018, "brass"), (.153, 2.609, .01, "ivory")):
        R("Test gauge", (-1.677, 1.593, z), (-1.677, 1.593, z-depth), r, m[kind], 48)
    for i in range(17):
        a=(i-8)*pi/11
        R("Division", (-1.677+.115*sin(a), 1.593+.115*cos(a), 2.595),
          (-1.677+.14*sin(a), 1.593+.14*cos(a), 2.595), .004, m["dark"], 6)
    R("Needle", (-1.677, 1.593, 2.586), (-1.77, 1.504, 2.586), .006, m["red"])
    R("Spindle", (-1.677, 1.593, 2.59), (-1.677, 1.593, 2.57), .015, m["brass"])
    for x in (-1.81, -1.54):
        R("Stopcock", (x, 1.092, 2.767), (x, 1.092, 2.614), .028, m["brass"])
        B("Butterfly handle", (x, 1.092, 2.598), (.184, .041, .038), m["red"])
    # Clamp screws and spare collets sit outside the projected profile.
    for x in (-6.55, -4.55):
        for y in (1.39, 2.25):
            R("Screen lock", (x, y, -13.247), (x, y, -13.16), .019, m["brass"], 8)
    for i in range(4):
        x = -5.14+.124*i
        R("Socket", (x, 1.052, -12.43), (x, 1.09, -12.43), .047, m["dark"])
        R("Collet", (x, 1.087, -12.43), (x, 1.164-i*.016, -12.43), .034, m["steel"])
        R("Bore", (x, 1.164-i*.016, -12.43), (x, 1.166-i*.016, -12.43), .018, m["dark"])
    B("Socket holder", (-4.95, 1.064, -12.43), (.52, .028, .16), m["green"])
    # A cable loop hangs clear of the loading track.
    for i in range(2):
        lead("Flexible supply", [(4.55+i*.075, 2.53, -18.364), (4.55+i*.075, 2.36, -18.4),
             (4.52+i*.075, 2.29, -18.42), (4.43+i*.075, 2.21, -18.42),
             (4.43+i*.075, 2.06, -18.37)], .019, m["dark"])
    B("Starter conduit", (4.5, 2.525, -18.27), (.47, .142, .32), m["steel"])
    for i in range(9):
        x = .148+.477*i
        R("Rail anchor", (x, 2.578, -18.423), (x, 2.578, -18.46), .026, m["steel"], 6)
    for z in (-11.71, -11.55, -11.39, -10.87):
        R("Tag eye", (4.665, 1.535, z), (4.642, 1.535, z), .021, m["brass"])
        R("Tag hole", (4.642, 1.535, z), (4.639, 1.535, z), .011, m["dark"])
    h.bay_label("THOMAS REED", (4.643, 1.392, -10.87), .021, m["dark"], "-x")
    B("Desk lamp brow", (4.628, 2.03, -11.2), (.47, .072, 1.49), m["green"])
    for z in (-11.87, -10.53):
        B("Lamp bracket", (4.71, 1.975, z), (.28, .078, .044), m["steel"])


def arrival_bay(m):
    # The same tiled transfer lane and low sage dado seen through the power lock.
    green, steel, dark = m["green"], m["steel"], m["dark"]
    for x in (-3.65, -1.55):
        B("Cast portal leg", (x, 1.23, -3.83), (.181, 2.46, .34), green, .018)
        B("Wearing shoe", (x, .276, -3.81), (.196, .552, .398), steel, .01)
        for y in (.12, .423, 2.28):
            R("Portal anchor", (x, y, -3.674), (x, y, -3.592), .026, dark, 6)
        B("Door stop", (x, 1.34, -3.65), (.082, 1.47, .031), dark)
        for y in (.84, 1.02, 1.2, 1.38):
            B("Impact tape", (x, y, -3.631), (.081, .074, .008), m["ochre"], .001)
    for y, width, depth, mat in ((2.51, 2.32, .38, steel), (2.635, 2.52, .33, green),
                                  (3.197, 2.62, .35, dark)):
        B("Stepped head", (-2.6, y, -3.832), (width, .117, depth), mat)
    B("Enamel frieze", (-2.6, 2.91, -3.794), (2.38, .496, .313), green)
    for z in (-3.58, -4.21):
        B("Expansion sill", (-2.6, .009, z), (1.94, .017, .155), steel, .002)
        for dz in (-.037, .037):
            B("Sill groove", (-2.6, .019, z+dz), (1.86, .004, .014), dark, 0)
    for x in (-3.37, -1.83):
        B("Painted threshold line", (x, .004, -4.986), (.08, .006, 1.38), m["ochre"], 0)
    # A boxed-in test circuit beside the entrance, with porcelain fuse holders.
    B("Test panel backing", (.066, 1.33, -3.792), (2.18, 2.53, .064), green)
    for x in (-.866, .041, .949):
        B("Panel reveal", (x, 1.419, -3.745), (.035, 2.24, .034), dark)
    for x in (-.406, .501):
        B("Lower access hatch", (x, .73, -3.735), (.842, .871, .047), m["blue"])
        for i in range(6):
            B("Stamped slot", (x, .443+.052*i, -3.701), (.593, .023, .038), dark)
        B("Indicator fascia", (x, 1.843, -3.718), (.845, 1.22, .094), m["paint"])
        h.gauge("Delivery pressure", x, 3.558, 2.106, m)
        for dx in (-.193, 0, .193):
            R("Ceramic holder", (x+dx, 1.56, -3.69), (x+dx, 1.56, -3.608), .055, m["ivory"])
            R("Bakelite cap", (x+dx, 1.56, -3.611), (x+dx, 1.56, -3.56), .041, dark)
    for z in (-2.482, -2.744):
        R("Test line", (-3.868, 2.703, z), (1.31, 2.703, z), .048, green)
        for x in (-3.51, -1.61, .776):
            R("Union", (x-.033, 2.703, z), (x+.033, 2.703, z), .078, steel, 10)
            R("Hanger", (x, 2.76, z), (x, 3.346, z), .012, steel, 10)
        R("Wall feed", (1.31, 2.703, z), (1.31, 2.703, -3.875), .048, green)
        B("Elbow", (1.31, 2.703, z), (.148, .148, .148), steel, .027)
    for x in (-3.752, 1.352, 3.61):
        B("Transfer wall rib", (x, 1.668, -3.79), (.16, 3.336, .149), green)
    for x in (-3.682, -1.52):
        R("Transfer conduit", (x, 2.84, -3.45), (x, 2.84, -1.16), .029, steel)
    B("Recessed strip housing", (-2.57, 2.937, -3.03), (1.68, .126, .32), dark)
    for x in (-3.25, -1.89):
        R("Luminaire stem", (x, 2.951, -3.03), (x, 3.36, -3.03), .021, steel)


def repair_gallery(m):
    # The underpass is the low point of the service mains. Branches terminate
    # at a strainer and the removable pump access cover above a grated drain.
    green, steel, dark = m["green"], m["steel"], m["dark"]
    for side, x in ((1, -9.868), (-1, -7.096)):
        for i in range(6):
            z = -11.75-i*.9
            B("Lower wall lining", (x, -1.81, z), (.026, 1.13, .89), green, .003)
            B("Salt line", (x+side*.016, -1.213, z), (.025, .052, .895), m["deposit"])
            B("Coved toe", (x+side*.023, -2.272, z), (.061, .215, .9), dark)
        for z in (-11.31, -13.58, -14.43, -16.69):
            B("Formwork joint", (x+side*.019, -1.179, z), (.038, 2.35, .036), steel)
            for y in (-.28, -1.12, -2.19):
                R("Tie cap", (x, y, z), (x+side*.048, y, z), .037, dark, 8)
    for z in (-13.767, -14.233):
        B("Bridge soffit nosing", (-8.5, -.068, z), (2.76, .076, .146), green)
        for x in (-9.68, -7.252):
            B("Bridge shoe", (x, -.149, z), (.361, .126, .184), steel)
            R("Corbel", (x, -.14, z), (x+(.18 if x < -8.5 else -.18), -.43, z), .046, green)
    for z in (-12.35, -15.74):
        for y in (-.415, -.89):
            R("Service valve body", (-9.692, y, z), (-9.408, y, z), .116, green)
            R("Gland", (-9.444, y, z), (-9.379, y, z), .09, m["brass"], 8)
        R("Bleed stem", (-9.387, -.89, z), (-9.308, -.89, z), .022, steel)
        lead("Handwheel", [(-9.308, -.89+.156*sin(i*pi/16), z+.156*cos(i*pi/16))
                           for i in range(33)], .018, m["red"])
        for a in (0, 2*pi/3, 4*pi/3):
            R("Spoke", (-9.308, -.89, z), (-9.308, -.89+.152*sin(a), z+.152*cos(a)), .012, m["red"], 10)
        R("Drain leg", (-9.61, -1.16, z), (-9.61, -2.38, z), .045, steel)
        R("Drain collar", (-9.61, -2.4, z), (-9.61, -2.31, z), .093, dark)
    for z in (-12.89, -15.12):
        B("Drain bed", (-9.192, -2.397, z), (.38, .01, 2.209), dark)
        for j in range(28):
            B("Grating", (-9.192, -2.388, z-1.077+j*.0795), (.377, .016, .029), steel, .001)
    for x in (-9.399, -8.988):
        B("Drain edge", (x, -2.387, -14), (.036, .023, 4.46), steel)
    for i in range(6):
        B("Inspection slab", (-8.072, -2.396, -11.75-i*.9), (1.776, .012, .889), m["floor"], .002)
    B("Strainer housing", (-7.226, -1.32, -14.82), (.292, 1.573, 1.361), green, .037)
    B("Access frame", (-7.388, -1.32, -14.82), (.057, 1.421, 1.218), dark, .01)
    for r, x, length, finish in ((.534, -7.414, .061, steel), (.441, -7.475, .027, green),
                                  (.333, -7.502, .012, dark)):
        R("Cleanout", (x, -1.307, -14.82), (x-length, -1.307, -14.82), r, finish, 48)
    for i in range(12):
        a = i*pi/6
        y, z = -1.307+.491*sin(a), -14.82+.491*cos(a)
        R("Cleanout stud", (-7.474, y, z), (-7.511, y, z), .032, m["brass"], 6)
    for i in range(-4, 5):
        span = (.326**2-(i*.069)**2)**.5
        B("Strainer rib", (-7.523, -1.307+i*.069, -14.82), (.024, .031, span*2), steel)
    B("Inspection box", (-7.198, -1.37, -12.3), (.22, 1.11, 1.195), m["blue"], .025)
    B("Inspection flange", (-7.314, -1.37, -12.3), (.042, .99, 1.07), green)
    for z in (-12.73, -11.88):
        for y in (-1.783, -.957):
            R("Hatch screw", (-7.334, y, z), (-7.36, y, z), .025, steel, 6)
    for y in (-.31, -.458):
        R("Impulse line", (-7.189, y, -16.794), (-7.189, y, -11.206), .026, steel, 16)
        for z in (-16.7, -15.41, -14.1, -12.95, -11.3):
            B("Standoff", (-7.135, y, z), (.149, .087, .047), dark)
    for z in (-15.217, -12.639):
        R("Takeoff", (-7.184, -.463, z), (-7.184, -1, z), .029, steel)
    for z in (-9.39, -18.61):
        B("Landing lamp", (-8.51, 1.382, z), (1.22, .095, .298), green)
        for x in (-8.981, -8.039):
            R("Suspension", (x, 1.427, z), (x, 5.356, z), .014, steel, 12)
    for y in (-.61, -.94):
        R("Cage rim", (-7.088, y, -15.84), (-7.445, y, -15.84), .097, dark)
    R("Wall bulkhead", (-7.38, -.94, -15.84), (-7.38, -.61, -15.84), .078, m["ivory"])
    for dz in (-.066, 0, .066):
        R("Cage", (-7.464, -.934, -15.84+dz), (-7.464, -.61, -15.84+dz), .007, steel, 10)


def office_hardware(m):
    green, dark, steel = m["green"], m["dark"], m["steel"]
    # The office has a stationary issue grille. Two bays share a wear-resistant
    # counter. The opening at eye height keeps the register visible on approach.
    for x, sign in ((1.096, -1), (1.304, 1)):
        for z in (-12, -10.4):
            B("Counter skirt", (x, .504, z), (.043, .847, 1.526), green, .009)
            B("Pressed inset", (x+sign*.023, .51, z), (.024, .627, 1.312), m["blue"])
            for dz in (-.608, .608):
                for y in (.244, .766):
                    R("Inset bolt", (x+sign*.031, y, z+dz), (x+sign*.042, y, z+dz), .016, steel, 6)
        for z in (-12.81, -11.21, -9.59):
            for y in (1.091, 2.296):
                B("Strap cleat", (x, y, z), (.119, .129, .158), steel)
                R("Coach bolt", (x, y, z), (x+sign*.072, y, z), .028, dark, 6)
    B("Register sill", (1.2, 1.002, -11.2), (.383, .081, 3.33), steel, .013)
    for i in range(15):
        z = -12.7+.21*i
        R("Guard wire", (1.196, 1.664, z), (1.196, 2.367, z), .01, green, 10)
    for y in (1.864, 2.021, 2.221):
        R("Guard crosswire", (1.18, y, -12.82), (1.18, y, -9.58), .009, green, 10)
    # A separate vertical return shutter travels in a double-skinned hood.
    for side in (-1, 1):
        for x in (2.01, 4.19):
            B("Lift channel", (x, 1.188, -8.4+side*.182), (.144, 2.376, .095), green)
            B("Guide lip", (x, 1.218, -8.4+side*.237), (.073, 2.428, .022), steel)
            B("Foot", (x, .158, -8.4+side*.224), (.164, .316, .116), dark)
            for y in (.19, .982, 1.956):
                R("Rail fixing", (x, y, -8.4+side*.236), (x, y, -8.4+side*.289), .024, steel, 6)
        B("Cassette", (3.1, 3.484, -8.4+side*.227), (2.296, 2.416, .053), green)
        for y in (2.359, 2.925, 3.495, 4.065, 4.635):
            B("Fold", (3.1, y, -8.4+side*.26), (2.261, .036, .051), steel)
        for x in (2.021, 4.179):
            B("Slide cover", (x, 3.478, -8.4+side*.266), (.105, 2.373, .092), dark)
        for y in (2.507, 2.579, 2.651, 2.723):
            B("Cooling louvre", (3.848, y, -8.4+side*.279), (.36, .039, .066), dark)
        B("Clearance bar", (3.1, 2.308, -8.4+side*.319), (2.103, .077, .087), m["ochre"])
    for x in (2.38, 3.82):
        R("Hood spindle", (x, 4.769, -8.535), (x, 4.769, -8.265), .139, steel)
    R("Lift shaft", (2.127, 4.776, -8.4), (4.034, 4.776, -8.4), .071, dark)
    for z, y in ((-9.45, 2.703), (-7.45, 2.973)):
        B("Luminaire tray", (2.98 if z < -8 else 3.15, y, z), (1.344, .087, .318), green)
        for x in (2.61, 3.53):
            R("Lamp stem", (x, y, z), (x, 5.359, z), .012, steel, 10)
    R("Release conduit", (4.535, 1.498, -8.559), (4.535, 2.619, -8.559), .024, steel)
    R("Release conduit", (4.535, 2.619, -8.559), (4.19, 2.619, -8.559), .024, steel)
    # The transport carriage parks parallel to the office, on the exposed
    # continuation of the two rails. Nothing crosses its swept envelope.
    B("End column", (-.268, 1.23, -18.215), (.151, 2.483, .453), green)
    B("End base", (-.268, .153, -18.215), (.193, .307, .525), steel)
    for y in (.46, 1.911):
        R("Bump stop", (-.204, y, -18.215), (-.174, y, -18.215), .073, dark)
    for z in (-18.367, -18.068):
        B("Trolley runner", (1.978, 2.449, z), (4.457, .05, .068), steel)
        for x in (-.317, 4.308):
            B("Bearing plate", (x, 2.597, z), (.22, .37, .138), dark)
    R("Travel gearbox", (-.304, 2.685, -18.482), (-.304, 2.685, -18.054), .185, green)
    R("Drive cover", (-.304, 2.685, -18.49), (-.304, 2.685, -18.561), .126, steel)
    R("Travel motor", (-.271, 2.738, -18.239), (.426, 2.738, -18.239), .141, m["blue"])
    for i in range(8):
        x = -.007+.05*i
        R("Motor fin", (x, 2.738, -18.239), (x+.018, 2.738, -18.239), .163, green)
    for x in (.354, 1.519):
        R("Track hanger", (x, 2.643, -18.314), (x, 5.384, -18.314), .033, steel)
    for i in range(8):
        B("Keep clear dash", (.019+i*.273, .011, -18.665), (.164, .012, .067), m["ochre"], .001)
    for x in (1.92, 4.368):
        B("Portal armor", (x, 1.206, -17.879), (.218, 2.411, .074), green)
    for z in (-16.934, -15.268, -13.602):
        B("Office lining", (4.845, 2.398, z), (.045, 2.019, 1.643), m["wall"])
        B("Lining seam", (4.806, 2.416, z-.819), (.039, 2.044, .046), steel)
    for y in (2.559, 2.716):
        R("Lighting bus", (4.689, y, -17.892), (4.689, y, -8.5), .035, green)
        for z in (-17.31, -14.73, -12.14, -9.16):
            B("Bus clip", (4.773, y, z), (.255, .095, .047), steel)


def wall_bays(m):
    # Cold joints, pilaster shoulders and wall ties are aligned to the trusses.
    for x, side in ((-9.844, 1), (4.844, -1)):
        for z in (-5.463, -9.13, -13.977, -19.177, -22.918):
            if x > 0 and -18 < z < -8.4:
                continue
            B("Pour stop", (x, 3.302, z), (.049, 3.913, .052), m["dark"])
            for y in (1.672, 2.966, 4.455):
                B("Tie plate", (x+side*.019, y, z), (.049, .206, .132), m["steel"])
                R("Anchor", (x, y, z), (x+side*.062, y, z), .032, m["dark"], 8)
        for z in (-6.76, -11.5, -16.5, -21.8):
            if x > 0 and z == -11.5:
                continue
            for y in (.966, 3.714, 4.522):
                B("Pilaster band", (x+side*.12, y, z), (.231, .081, .355), m["green"])
    for x in (-8.276, -5.253, -2.25, .753, 3.756):
        B("End wall slab", (x, 3.355, -23.841), (2.972, 3.841, .049), m["wall"])
        B("Recessed joint", (x-1.481, 3.349, -23.816), (.028, 3.876, .025), m["dark"])
        for y in (1.49, 3.056, 4.917):
            B("Tie bar", (x, y, -23.797), (2.981, .038, .055), m["green"])
    for x in (-8.647, -5.681, .338, 3.463):
        B("Base access cover", (x, .695, -23.831), (1.301, .767, .059), m["blue"])
        for dx in (-.563, .563):
            B("Latch", (x+dx, .695, -23.787), (.034, .171, .043), m["steel"])


def shift_bureau(m):
    # A returned key travels from the grille to the register, then to a hook.
    # Keep the centre aisle and the line of sight to the loose service key clear.
    steel, green, dark = m["steel"], m["green"], m["dark"]
    paper, brass = m["ivory"], m["brass"]
    wood = h.material("intake_phenolic", (.31, .185, .096), .49,
                      sheet="content/graphics/prop_materials_source.png", cell=3, variation=.55)
    h.surface_normal(wood, .55, .048)

    def plate(text, x, y, z, width, height):
        B("Legend carrier", (x, y, z), (.014, height, width), dark, .003)
        h.bay_label(text, (x-.009, y-height*.215, z), min(height*.56, width/(len(text)*.76)), paper, "-x")

    # Suspended acoustic ceiling below the travelling gear, inset service panels.
    for row in range(8):
        z = -9.19-row*1.16
        for x in (1.904, 3.08, 4.256):
            B("Acoustic panel", (x, 3.17, z), (1.162, .064, 1.145), m["wall"])
        B("Cross tee", (3.08, 3.143, z-.58), (3.55, .051, .032), steel)
    for x in (1.328, 2.492, 3.668, 4.832):
        B("Ceiling runner", (x, 3.135, -13.25), (.043, .064, 9.28), green)
    for z in (-16.21, -13.17):
        B("Exhaust plenum", (1.908, 3.116, z), (.67, .065, .755), dark)
        for i in range(12):
            B("Angled louvre", (1.908, 3.076, z-.32+i*.058), (.603, .033, .028), steel)
    B("Pendant hood", (3.03, 2.868, -15.35), (1.55, .106, .361), green)
    for x in (2.441, 3.619):
        R("Drop tube", (x, 2.887, -15.35), (x, 3.17, -15.35), .018, steel)
    for i in range(9):
        z = -9.15-i*1.027
        B("Linoleum sheet", (3.08, .002, z), (3.536, .011, 1.022), m["paint"], .001)
    for x in (1.55, 4.61):
        B("Inlaid border", (x, .009, -13.25), (.064, .003, 9.18), dark, 0)
    B("Clerk foot mat", (3.487, .016, -13.55), (.913, .023, 2.32), dark)
    for i in range(16):
        B("Ribbed rubber", (3.09+i*.053, .031, -13.55), (.028, .009, 2.261), m["scuff"], .002)

    # Closed card archive opposite the desk, with a low pass-through counter.
    B("Archive shell", (1.597, 1.088, -15.484), (.56, 2.156, 2.89), green, .026)
    for bay in range(4):
        z = -16.54+bay*.704
        B("Archive reveal", (1.877, 1.117, z), (.028, 1.942, .676), dark)
        for i in range(6):
            y = .316+i*.319
            B("File drawer", (1.898, y, z), (.037, .302, .65), m["blue"] if bay == 1 else green)
            B("Card frame", (1.925, y+.048, z), (.016, .088, .234), steel)
            B("File card", (1.935, y+.048, z), (.006, .068, .203), paper)
            B("Pull", (1.953, y-.062, z), (.078, .03, .27), dark)
        h.bay_label(str(bay+1).zfill(2), (1.883, 2.091, z), .064, paper, "+x")
    B("Issue shelf", (1.529, 1.021, -11.224), (.475, .057, 2.937), wood)
    for z in (-12.476, -11.209, -9.971):
        R("Shelf brace", (1.32, .59, z), (1.717, .995, z), .024, steel)
    for z in (-11.98, -10.46):
        B("Handover tray", (1.523, 1.058, z), (.4, .027, .498), steel)
        for side in (-1, 1):
            B("Tray lip", (1.523, 1.086, z+side*.244), (.4, .057, .015), dark)

    # The worktop turns along the wall to a writing bay with knee clearance.
    B("Writing slab", (4.37, .853, -13.47), (.963, .085, 2.928), wood, .016)
    B("Nosing", (3.884, .853, -13.47), (.03, .069, 2.93), brass)
    for z in (-12.334, -14.61):
        B("Desk pedestal", (4.386, .414, z), (.805, .818, .571), green)
        for y in (.21, .457, .704):
            B("Drawer front", (3.972, y, z), (.039, .226, .543), m["blue"])
            B("Handle", (3.935, y, z), (.065, .031, .21), steel)
    for z in (-12.045, -14.929):
        B("Shelf end", (4.649, 1.697, z), (.404, 1.676, .062), green)
    for y in (1.62, 2.078, 2.527):
        B("Register shelf", (4.646, y, -13.486), (.413, .04, 2.924), wood)
    for row, z0, count in ((0, -14.78, 10), (1, -14.77, 5), (1, -13.53, 6)):
        for i in range(count):
            z = z0+.119*i
            height = .344+.018*(i%3)
            y = 1.64+row*.458
            B("Cloth ledger", (4.641, y+height/2, z), (.331, height, .109),
              (green, m["blue"], wood, dark)[(i//3+row)%4])
            B("Ledger spine", (4.471, y+.225, z), (.012, .101, .081), paper)
            R("Binder ring", (4.469, y+.073, z), (4.454, y+.073, z), .019, steel, 16)
    for i in range(4):
        y = 1.667+i*.079
        B("In tray", (4.646, y, -12.625), (.396, .024, .891), dark)
        B("Unfiled returns", (4.606, y+.028, -12.625+.029*i), (.339, .034, .676), paper)
    # A swivel stool pulled back from an unfinished ruled spread.
    for y, top, r, finish in ((.03,.075,.281,dark),(.075,.105,.193,steel),(.105,.413,.055,green),
                               (.413,.493,.034,steel),(.493,.554,.251,wood),(.554,.588,.227,m["primer"])):
        R("Stool", (3.441,y,-13.651), (3.441,top,-13.651), r, finish, 36)
    lead("Foot ring", [(3.441+.212*cos(i*pi/20), .224, -13.651+.212*sin(i*pi/20))
                       for i in range(41)], .014, steel)
    for i in range(3):
        R("Ring spoke", (3.441,.223,-13.651), (3.441+.212*cos(i*2*pi/3),.223,-13.651+.212*sin(i*2*pi/3)), .012, steel)
    B("Open log cover", (4.204,.907,-13.529), (.435,.022,.644), dark)
    for z in (-13.683,-13.375):
        B("Bound pages", (4.206,.929,z), (.406,.026,.297), paper)
        for i in range(12):
            B("Ruled line", (4.039+i*.03,.943,z), (.002,.001,.269), m["blue"], 0)
        for i in range(5):
            B("Ink entry", (4.169+i*.03,.944,z+.041), (.005,.001,.072+.022*sin(i)), dark, 0)
    R("Fountain pen", (4.095,.954,-13.761), (4.23,.954,-13.652), .009, dark)
    R("Pen cap", (4.095,.954,-13.761), (4.139,.954,-13.725), .011, brass)
    # Articulated pool of light over the working copy.
    R("Lamp base", (4.52,.895,-14.128), (4.52,.944,-14.128), .122, green)
    for dx in (-.024,.024):
        R("Lower arm", (4.52+dx,.935,-14.128), (4.49+dx,1.385,-14.277), .014, steel)
        R("Upper arm", (4.49+dx,1.385,-14.277), (4.174+dx,1.542,-13.854), .014, steel)
    R("Pivot", (4.417,1.385,-14.277), (4.565,1.385,-14.277), .041, dark)
    for y,r in ((1.51,.069),(1.476,.105),(1.435,.141)):
        R("Lamp shade", (4.174,y,-13.854), (4.174,y+.042,-13.854), r, green)
    R("Opal glass", (4.174,1.411,-13.854), (4.174,1.435,-13.854), .112, paper)
    # Key control: the vacant pump hook repeats the number on the desk tray.
    B("Hook board", (4.731,1.536,-10.018), (.154,1.033,.823), green)
    plate("SERVICE KEYS",4.641,1.949,-10.018,.744,.117)
    for i in range(3):
        z = -10.276+.252*i
        plate(("01","02","03")[i],4.641,1.781,z,.172,.099)
        R("Brass hook", (4.661,1.683,z), (4.55,1.683,z), .013, brass)
        if i == 1:
            continue
        lead("Split ring", [(4.568,1.636+.055*sin(j*pi/12),z+.051*cos(j*pi/12)) for j in range(25)],.006,steel)
        B("Service tag", (4.576,1.53,z), (.014,.118,.087), wood)
        R("Hanging key", (4.552,1.589,z), (4.552,1.343,z), .012, brass)
        B("Key bit", (4.552,1.366,z+.016), (.029,.044,.04), brass)
    for z in (-11.444,-10.956):
        B("Key tray lip", (3.902,.947,z), (.598,.04,.017), brass)
    B("Key tray back", (4.19,.947,-11.2), (.027,.04,.502), brass)
    plate("02  /  PUMPS",3.189,.815,-11.2,.451,.089)
    B("Stamp foot", (3.96,.955,-10.701), (.146,.054,.12), dark)
    R("Stamp handle", (3.96,.967,-10.701), (3.96,1.071,-10.701), .023, wood)
    R("Grip", (3.96,1.061,-10.701), (3.96,1.103,-10.701), .043, wood)
    B("Ink pad", (4.18,.952,-10.701), (.183,.048,.133), m["red"])


def receiving_dock(m):
    """Fixed receiving line. Keep both live transfer envelopes free."""
    steel, iron, enamel, black, gold, white = (m[k] for k in
        ("steel", "tread", "green", "dark", "ochre", "ivory"))

    def plate(text, x, y, z, width, height, side=1):
        B("Enamel legend", (x, y, z), (width, height, .026), black)
        h.bay_label(text, (x, y-height*.2, z+side*.016),
                    min(height*.54, width/(.78*len(text))), white, "+z" if side == 1 else "-z")
        for dx in (-1, 1):
            u = x+dx*(width/2-.032)
            R("Drive screw", (u, y, z), (u, y, z+side*.019), .009, steel, 8)

    def turning(x, y, z, section, material):
        vertices, faces = [], []
        n = len(section)
        for i in range(40):
            a = i*pi/20
            for j, (r, depth) in enumerate(section):
                vertices.append((x+r*cos(a), -z-depth, y+r*sin(a)))
                k = (j+1) % n
                t = (i+1) % 40*n
                faces.append((i*n+j, t+j, t+k, i*n+k))
        h.mesh_object("Turned section", vertices, faces, material)

    def housing(x, base, z, r, finish):
        y = base+r+.067
        def profile(points, mat):
            turning(x, y, z, [(a*r, b*r) for a, b in points], mat)
        profile([(.46,-.68), (.94,-.68), (.98,-.64), (.98,-.51), (.73,-.5),
                 (.66,-.39), (.66,.35), (.76,.48), (.98,.49), (1,.52),
                 (1,.65), (.97,.68), (.46,.68)], finish)
        profile([(.435,-.69), (.46,-.69), (.46,.68), (.61,.68), (.59,.72),
                 (.455,.72), (.435,.7)], steel)
        for i in range(8):
            a = (i+.5)*pi/4
            u, v = x+.84*r*cos(a), y+.84*r*sin(a)
            R("Stud recess", (u,v,z+r*.675), (u,v,z+r*.69), r*.082, black, 16)
            if i not in (1, 2):
                R("Hex nut", (u,v,z+r*.69), (u,v,z+r*.76), r*.064, steel, 6)
        for sign in (-1, 1):
            B("Cradle runner", (x+sign*r*.51,base+.036,z), (.115,.072,1.85*r), iron)
            B("Chock", (x+sign*r*.63,base+.12,z), (.27*r,.18,r*1.53), gold)

    # Common pass height for the removable skids and surface plate.
    for x,w,title in [(-6.25,3.1,"03   /   HOLD"), (-2.55,3.6,"02   /   BORE"),
                      (1.9,4.4,"01   /   INFEED")]:
        for dx in (-1,1):
            u = x+dx*(w/2-.102)
            for z in (-23.51,-22.45):
                B("Anchor pad", (u,.035,z), (.225,.07,.217), steel)
                B("Bench standard", (u,.41,z), (.148,.76,.148), enamel)
            B("Transom", (u,.25,-22.98), (.113,.128,1.18), iron)
            B("Shear block", (u,.74,-22.315), (.177,.192,.039), gold)
        for z in (-23.57,-22.39):
            B("Channel", (x,.733,z), (w,.185,.105), enamel)
            B("Channel lip", (x,.812,z), (w,.025,.141), steel)
        B("Oil catcher", (x,.657,-22.98), (w-.05,.044,1.12), black)
        plate(title,x,.728,-22.309,1.23,.145)
        B("Travel limit stripe", (x,.005,-21.99), (w,.009,.055), gold, 0)
        for dx in (-1,1):
            B("Corner", (x+dx*(w/2-.027),.005,-22.39), (.054,.009,.76), gold, 0)
            u=x+dx*(w/2-.16)
            B("Service standard", (u,1.94,-23.689), (.106,3.88,.124), enamel)
            B("Outrigger", (u,2.96,-23.18), (.088,.113,1.13), iron)
            R("Gusset", (u,3.51,-23.67), (u,3,-22.7), .036, steel)
        B("Task rail", (x,2.957,-22.7), (w,.125,.123), enamel)
        B("Reflector", (x,2.859,-22.7), (1.72,.098,.39), iron)
        B("Diffuser", (x,2.801,-22.7), (1.61,.022,.31), white)
    for i in range(19):
        x = -.125+i*.225
        R("Bed roller", (x,.797,-23.53), (x,.797,-22.43), .098, steel if i%3 else iron)
        R("Journal", (x,.797,-22.44), (x,.797,-22.294), .04, black, 12)
    for x in (-.245,4.045):
        B("Skid arrestor", (x,.937,-22.98), (.1,.23,1.14), gold)
    for x in (1.19,2.61):
        B("Fork pocket", (x,.98,-22.98), (.32,.17,1.18), iron)
        B("Pocket throat", (x,.98,-22.387), (.255,.116,.01), black, 0)
    B("Transport skid", (1.9,1.108,-22.98), (2.13,.09,1.23), enamel)
    housing(1.9,1.153,-22.98,.63,m["primer"])
    plate("PUMP   /   04",2.57,1.135,-22.342,.66,.116)
    for x,w in ((-6.25,3.1),(-2.55,3.6)):
        B("Dressed bed", (x,.862,-22.98), (w,.083,1.32), iron)
    for y in (.905,1.765):
        if y>1:
            B("Shelf", (-6.25,y-.05,-22.98), (3.1,.1,1.32), enamel)
        for i in range(3 if y<1 else 2):
            housing(-7.21+i*.96,y,-22.97,.318,enamel if i%2 else iron)
    for x in (-7.73,-4.77):
        B("Rack upright", (x,1.725,-22.407), (.105,1.8,.112), enamel)
        B("Shelf bearer", (x,1.635,-22.98), (.114,.1,1.21), steel)
    for x in (-3.79,-1.31):
        B("Tool chest", (x,.387,-22.98), (.758,.562,1.09), black)
        for i in range(3):
            y=.207+i*.179
            B("Slide", (x,y,-22.41), (.734,.165,.065), enamel)
            B("Pull", (x,y+.03,-22.36), (.34,.038,.072), steel)
    B("Surface plate", (-2.55,.958,-22.97), (1.63,.11,1.06), black)
    housing(-2.65,1.013,-23.06,.409,enamel)
    B("Magnetic foot", (-2.018,1.081,-22.59), (.195,.136,.198), m["red"])
    R("Gauge post", (-2.018,1.13,-22.59), (-2.018,1.98,-22.59), .023, steel)
    R("Gauge arm", (-2.018,1.747,-22.59), (-2.65,1.747,-22.59), .022, steel)
    R("Feeler", (-2.65,1.328,-22.59), (-2.65,1.747,-22.59), .009, m["brass"])
    R("Contact", (-2.65,1.328,-22.59), (-2.65,1.328,-22.87), .009, steel)
    R("Indicator", (-2.65,1.747,-22.63), (-2.65,1.747,-22.53), .149, black)
    R("Scale", (-2.65,1.747,-22.531), (-2.65,1.747,-22.526), .13, white)
    for i in range(-10,11):
        a=i*pi/12
        R("Graduation", *[(-2.65+r*sin(a),1.747+r*cos(a),-22.524)
                          for r in (.088 if i%5==0 else .105,.122)], .003, black, 6)
    R("Needle", (-2.65,1.747,-22.52), (-2.69,1.84,-22.52), .006, m["red"])
    for i in range(5):
        x=-4.02+i*.111
        R("Plug gauge", (x,.95,-23.1), (x,.95,-22.7), .031+i*.005, steel)
        R("Knurled grip", (x,.95,-22.99), (x,.95,-22.82), .051, iron)
    B("Job board", (-1.303,.926,-22.73), (.482,.044,.607), enamel)
    B("Inspection slip", (-1.303,.952,-22.73), (.421,.009,.55), white, 0)
    for i in range(7):
        B("Reading", (-1.32,.958,-22.91+i*.056), (.318,.002,.006), black, 0)
    R("Pencil", (-1.16,.968,-22.82), (-1.24,.968,-22.52), .011, gold, 6)

    # Empty landing shoe below the parked blank, clear of the travel lever.
    for x in (-6.78,-6.22):
        B("Landing foot", (x,.059,-15.3), (.205,.118,.87), iron)
        B("Pedestal", (x,.446,-15.3), (.134,.774,.71), enamel)
        B("Rub strip", (x,.905,-15.3), (.152,.18,.779), gold)
    B("Landing saddle", (-6.5,.788,-15.3), (.741,.121,.82), steel)
    plate("PARK",-6.5,.712,-15.729,.62,.161,-1)
    for x in (-7.24,-4.62):
        B("Beam seat", (x,5.245,-15.03), (.49,.22,.54), iron)
        B("End buffer", (x,3.84,-15.232), (.185,.271,.106), gold)
        for y in (3.77,3.91):
            R("Stop bolt", (x,y,-15.28), (x,y,-15.309), .029, black, 6)
    R("Brake shaft", (-7.19,4.153,-15.03), (-6.38,4.153,-15.03), .125, iron)
    for i in range(9):
        x=-7.14+i*.053
        R("Cooling fin", (x,4.153,-15.03), (x+.026,4.153,-15.03), .175, enamel)
    B("Gear case", (-6.494,4.096,-15.03), (.258,.313,.385), enamel,.045)
    R("Pinion cover", (-6.49,4.096,-15.21), (-6.49,4.096,-15.27), .115, steel)
    lead("Motor supply", [(-7.12,4.18,-15),(-7.34,4.32,-14.95),(-7.41,4.32,-14.28),
                          (-7.41,2.44,-14.28)],.026,black)
    plate("TRAVEL   /   01",-5.53,4.039,-15.19,1.22,.174,-1)
    plate("CARRIAGE",4.53,1.85,-18.465,.66,.229,-1)
    for x in (.18,1.59,2.81,4.079):
        B("Guide bearing", (x,2.587,-18.48), (.261,.225,.087), iron)
        R("Bearing cap", (x,2.587,-18.52), (x,2.587,-18.56), .085, gold)
        R("Axle", (x,2.587,-18.56), (x,2.587,-18.582), .045, black, 6)
    for y in (2.51,2.645):
        R("Drive chain guard", (.18,y,-18.476), (4.079,y,-18.476), .018, steel)
    for i in range(10):
        x=.14+i*.432
        B("Keep clear", (x,.005,-18.657), (.261,.009,.072), gold,0)


def receiving_shop(m, level):
    m["green"] = h.material("intake_machine_enamel", (.235, .34, .31), .48, .12,
                            sheet="content/graphics/prop_materials_source.png", cell=0, variation=.58)
    m["floor"] = h.material("intake_granolithic", (.36, .365, .346), .84,
                            texture="content/third_party/polyhaven/pressure_transfer/concrete_wall_001_diff_1k.jpg")
    m["tread"] = h.material("intake_rolled_plate", (.36, .382, .386), .54, .64,
                            sheet="content/graphics/prop_materials_source.png", cell=2, variation=.71)
    m["brass"] = h.material("intake_bushed_brass", (.47, .283, .087), .39, .78)
    for key, metres, strength in (("green", .75, .082), ("floor", 2.4, .25), ("tread", .48, .19)):
        h.surface_normal(m[key], metres, strength)
    shift_bureau(m)
    receiving_dock(m)
    arrival_bay(m)
    repair_gallery(m)
    office_hardware(m)
    wall_bays(m)
    service_details(m)
    comparator(m)
    transfer(m)
    hall(m, level)
    for x in (-1.15, 1.15):
        B("Pump portal cheek", (x, 1.456, 2.833), (.148, 2.91, .105), m["green"])
        B("Kick plate", (x, .33, 2.769), (.156, .66, .036), m["steel"])
    for y in (2.46, 2.612):
        R("Reader raceway", (-3.875, y, 2.79), (-1.22, y, 2.79), .034, m["steel"])
    for x in (-3.58, -2.51, -1.43):
        B("Raceway strap", (x, 2.544, 2.813), (.051, .326, .14), m["green"])
    B("Instrument top", (-2, 2.124, .415), (1.47, .063, .31), m["green"])
    for x in (-2.66, -1.34):
        B("Toolboard end", (x, 1.67, .447), (.045, .867, .113), m["steel"])


def intake(m, workshop=False):
    level = tomllib.loads((ROOT / "assets/levels/foundation_intake.toml").read_text(encoding="utf-8"))
    if workshop:
        receiving_shop(m, level)
    for group in level["solid_group"]:
        for solid in group["boxes"]:
            x, y, z = solid["origin"]
            w, height, d = solid["size"]
            if height != 3.4 or z == -4 or z > 6 or solid["material"] == "Post":
                continue
            B("Intake sealed plaster", (x, y, z), (w+.024, height, d+.024), m["wall"], .002)
            B("Intake protective enamel", (x, .55, z), (w+.036, 1.1, d+.036), m["paint"], .002)
            B("Folded dado cap", (x, 1.12, z), (w+.048, .035, d+.048), m["steel"], .003)
            B("Intake skirting", (x, .065, z), (w+.052, .13, d+.052), m["dark"], .003)
    B("Portal upper infill", (0, 3.15, 3), (2.04, .5, .278), m["wall"], .002)
    for x in (-1.04, 1.04):
        B("Portal folded jamb", (x, 1.45, 3), (.08, 2.9, .29), m["steel"], .004)
        B("Portal impact shoe", (x, .24, 2.835), (.08, .48, .04), m["dark"], .003)
    B("Portal lintel", (0, 2.95, 3), (2.16, .1, .29), m["steel"], .004)
    if workshop:
        B("Sign backer", (0, 3.16, 2.83), (2.2,.36,.035), m["green"])
    else:
        S("02 / PUMP SECTOR", (0, 3.16, 2.83), 2.20, m)
    S("01 / INTAKE WORKSHOP", (0, 3.16, 3.17), 2.75, m, "+z")
    S("SERVICE KEY", (1.80, 1.88, 2.83), 1.22, m)
    h.sector_portal(0, 6, "02 / PUMP SECTOR", m)
    S("01 / WORKSHOP RETURN", (0, 2.76, 6.22), 2.48, m, "+z")
    # The trolley takes a motor from the receiving strip to the vise without crossing the key reader.
    for y, w, d in ((2.84, .045, .21), (2.69, .045, .21), (2.765, .124, .025)):
        B("Traversing I beam", (0, y, -.93), (7.75, w, d), m["ochre"], .004)
    for x in (-3.76, -1.2, 1.2, 3.76):
        B("Runway saddle", (x, 2.89, -.93), (.22, .06, .29), m["steel"])
        for dz in (-.09, .09):
            R("Runway stud", (x, 2.91, -.93+dz), (x, 3.37, -.93+dz), .017, m["dark"], 12)
    for x in (-3.33, -3.07):
        R("Trolley flange wheel", (x, 2.77, -1.07), (x, 2.77, -.79), .056, m["dark"])
    for dz in (-.15, .15):
        B("Carriage cheek", (-3.2, 2.665, -.93+dz), (.42, .28, .036), m["steel"])
    B("Chain block", (-3.2, 2.49, -.93), (.28, .25, .28), m["red"], .025)
    for x in (-3.23, -3.17):
        R("Lift line", (x, 2.39, -.93), (x, 2.16, -.93), .011, m["dark"], 12)
    h.sweep("Hoist hook", [(-3.2, .93, 2.17)] +
            [(-3.13-.07*cos(i*pi/16), .93, 2.14-.07*sin(i*pi/16)) for i in range(23)], .018, m["steel"])
    B("Ceiling field", (0, 3.365, 1), (7.74, .018, 9.74), m["ivory"], .001)
    for z in (-2, 1, 3, 5):
        B("Ceiling cross tee", (0, 3.344, z), (7.74, .024, .035), m["steel"], .002)
    for x in (-2, 2):
        B("Ceiling runner", (x, 3.344, 1), (.035, .024, 9.74), m["steel"], .002)
    for z, width in ((0, 1.8), (4.5, 1.35)):
        B("Ceiling fluorescent back tray", (0, 3.30, z), (width, .07, .43), m["steel"], .004)
        B("Fluorescent opal diffuser", (0, 3.22, z), (width-.24, .025, .28), m["ivory"], .003)
        for x in (-width/2+.045, width/2-.045):
            R("Fixture rigid ceiling stem", (x, 3.335, z), (x, 3.375, z), .015, m["steel"], 16)
            B("Fixture porcelain end cap", (x, 3.25, z), (.09, .10, .39), m["paint"], .004)
        for dz in (-.19, .19):
            B("Fixture folded reflector", (0, 3.255, z+dz), (width-.16, .09, .035), m["steel"], .003)
    # Existing closed solid remains authoritative; all handles stay near its face.
    B("Issue cabinet shell", (-2, .45, 0), (1.52, .90, 1.02), m["blue"], .007)
    B("Issue worktop edge", (-2, .918, 0), (1.56, .036, 1.06), m["dark"], .004)
    B("Issue worktop laminate", (-2, .938, 0), (1.54, .004, 1.04), m["ivory"], .0005)
    for y in (.24, .51, .75):
        B("Tool drawer", (-2, y, -.522), (1.34, .19, .024), m["paint"], .003)
        B("Drawer recessed pull", (-2, y+.025, -.540), (.28, .034, .014), m["dark"], .002)
    for x in (-2.64, -1.36):
        B("Cabinet plinth foot", (x, .06, -.42), (.10, .12, .14), m["dark"], .003)
    B("Key issue tray", (-2, .942, 0), (.49, .004, .38), m["ochre"], .0005)
    for x in (-2.58, -1.42):
        B("Bench rear upright", (x, 1.58, .53), (.035, 1.30, .035), m["steel"], .003)
    B("Tool board folded backing", (-2, 1.65, .53), (1.43, .85, .035), m["dark"], .004)
    B("Tool board face", (-2, 1.65, .505), (1.37, .79, .018), m["blue"], .002)
    if workshop:
        h.bay_label("TOOL ISSUE", (-2, 2.1, .253), .064, m["ivory"], "-z")
    else:
        S("KEY / SECTOR 02", (-2, 2.25, .49), 1.43, m)
    for x, length in ((-2.52, .38), (-2.29, .32), (-2.06, .26)):
        y, z = 1.84, .464
        points = [(x+.055*cos(i*2*pi/32), y+.055*sin(i*2*pi/32), z) for i in range(33)]
        h.sweep("Ring spanner head", [(px, -pz, py) for px, py, pz in points], .014, m["steel"], 8)
        B("Ring spanner shank", (x, y-length/2-.035, z), (.036, length, .025), m["steel"], .006)
        R("Spanner peg", (x, y+.045, .50), (x, y+.045, .438), .009, m["dark"], 12)
    for x in (-1.82, -1.63):
        R("Screwdriver blade", (x, 1.40, .463), (x, 1.72, .463), .012, m["steel"], 12)
        R("Screwdriver handle", (x, 1.70, .463), (x, 1.87, .463), .035, m["red"], 24)
        R("Driver support peg", (x, 1.70, .50), (x, 1.70, .425), .009, m["dark"], 12)
    vise(m)
    R("Reader conduit", (1.30, 1.58, 2.82), (1.30, 2.55, 2.82), .018, m["steel"], 16)
    R("Reader feed to portal", (1.30, 2.55, 2.82), (1.04, 2.55, 2.82), .018, m["steel"], 16)


def vise(m):
    x = -2.48
    R("Vise swivel foot", (x, .94, -.10), (x, .98, -.10), .18, m["dark"], 48)
    R("Vise cast swivel body", (x, .98, -.10), (x, 1.07, -.10), .145, m["blue"], 48)
    B("Vise fixed body", (x, 1.11, -.01), (.24, .18, .28), m["blue"], .022)
    B("Vise fixed jaw", (x, 1.23, -.105), (.29, .14, .09), m["blue"], .012)
    B("Vise sliding guide", (x, 1.095, -.23), (.11, .08, .35), m["dark"], .006)
    B("Vise moving cheek", (x, 1.15, -.285), (.18, .14, .09), m["blue"], .012)
    B("Vise moving jaw", (x, 1.23, -.285), (.29, .14, .09), m["blue"], .012)
    for z in (-.159, -.231):
        B("Vise replaceable jaw plate", (x, 1.265, z), (.28, .062, .018), m["steel"], .002)
        for dx in (-.095, .095):
            R("Jaw retaining screw", (x+dx, 1.265, z-.011), (x+dx, 1.265, z+.011), .009, m["dark"], 12)
    R("Vise lead screw", (x, 1.13, -.40), (x, 1.13, -.01), .024, m["steel"], 24)
    R("Vise screw collar", (x, 1.13, -.43), (x, 1.13, -.37), .043, m["blue"], 32)
    R("Vise sliding tommy bar", (x-.13, 1.13, -.415), (x+.13, 1.13, -.415), .012, m["steel"], 16)
    for dx in (-.13, .13):
        R("Vise handle stop", (x+dx, 1.13, -.435), (x+dx, 1.13, -.395), .022, m["dark"], 16)
    B("Vise rear anvil", (x, 1.21, .09), (.22, .035, .10), m["steel"], .004)
    for dx in (-.13, .13):
        R("Vise bench bolt", (x+dx, .97, -.03), (x+dx, .99, -.03), .018, m["steel"], 6)


def key(m):
    brass = h.material("service_key_nickel_brass", (.62, .46, .18), .38, .65)
    # Bow opening is real negative space. Normalized unit bounds preserve the
    # authored pickup/highlight volume; the thin key rests at its lower face.
    points = [(-.275+.17*cos(i*2*pi/48), -.30*sin(i*2*pi/48), -.43) for i in range(49)]
    h.sweep("Service key pierced bow", points, .055, brass, 12)
    B("Service key shoulder", (-.105, -.43, 0), (.13, .11, .17), brass, .015)
    B("Service key shaft", (.18, -.43, 0), (.58, .11, .075), brass, .012)
    for x, depth in ((.25, .21), (.38, .29)):
        B("Service key cut tooth", (x, -.43, depth/2), (.08, .11, depth), brass, .009)


if __name__ == "__main__":
    for name, build in (("foundation_intake", intake), ("intake_workshop", lambda m: intake(m, True)), ("service_key", key)):
        if SELECTED and name not in SELECTED:
            continue
        m = p.materials()
        build(m)
        h.export(name)
