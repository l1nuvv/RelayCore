"""G-024 transfer hall. Runtime metres, +Y up, intake looks toward -Z.

Blender --background --factory-startup --disable-autoexec --threads 2
--python-exit-code 1 --python scripts/export-countercurrent-glb.py
The map owns collision, including the landing, all treads and the return lanes.
"""
import importlib.util
from math import cos, pi, sin
from pathlib import Path
import tomllib

import bpy

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("power", ROOT / "scripts/export-power-restoration-glb.py")
p = importlib.util.module_from_spec(spec)
spec.loader.exec_module(p)
h = p.h
B, R, T = h.bay_box, p.rod, h.bay_label
LEVEL = tomllib.loads((ROOT / "assets/levels/countercurrent.toml").read_text(encoding="utf-8"))


def materials():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.unit_settings.system = "METRIC"
    textures = ROOT / "content/graphics/containment"

    def surface(name, colour, roughness, metallic=0, grain=None, metres=2, normal=None, emission=None):
        mat = h.material(name, colour, roughness, metallic)
        nodes, links = mat.node_tree.nodes, mat.node_tree.links
        shader = nodes.get("Principled BSDF")

        def image(file):
            node = nodes.new("ShaderNodeTexImage")
            node.image = bpy.data.images.load(str(textures / (file + ".png")), check_existing=True)
            if node.image.size[0] > 1024:
                node.image.scale(1024, 1024)
            if not node.image.packed_file:
                node.image.pack()
            return node.image, node.outputs["Color"]

        if grain:
            mat["uv_metres"] = metres
            links.new(image(grain)[1], shader.inputs["Base Color"])
        if normal:
            data, colour_out = image(normal)
            data.colorspace_settings.name = "Non-Color"
            bump = nodes.new("ShaderNodeNormalMap")
            bump.inputs["Strength"].default_value = .45
            links.new(colour_out, bump.inputs["Color"])
            links.new(bump.outputs["Normal"], shader.inputs["Normal"])
        if emission:
            shader.inputs["Emission Color"].default_value = (*emission, 1)
            shader.inputs["Emission Strength"].default_value = 1
        return mat

    return dict(
        plaster=surface("Formwork", (.4, .4, .4), .91, grain="containment_plaster", metres=2.8),
        blue=surface("Slate enamel", (.1, .16, .19), .64, .14, "containment_bluegray_enamel", 2.6,
                     "blue_metal_plate_normal"),
        sage=surface("Switchgear", (.15, .19, .14), .68, .09, "containment_sage_enamel", 1.65,
                     "green_metal_rust_normal"),
        steel=surface("Brushed steel", (.23, .25, .24), .54, .68, "containment_worn_steel", 2.6,
                      "blue_metal_plate_normal"),
        dark=surface("Mill scale", (.036, .05, .054), .68, .34),
        black=surface("Insulating rubber", (.013, .018, .021), .94),
        ivory=surface("Ivory porcelain", (.65, .60, .45), .31),
        chalk=surface("White vitreous enamel", (.77, .8, .74), .63, emission=(.13, .14, .12)),
        amber=surface("Ochre safety paint", (.73, .36, .048), .61, .06),
        copper=surface("Bus copper", (.43, .185, .072), .48, .63),
        warm=surface("Opal lamp", (.64, .5, .29), .46, emission=(1, .69, .29)),
        cool=surface("Frosted lamp", (.49, .62, .65), .48, emission=(.6, .94, 1)),
    )


def conductor(name, points, radius, material):
    h.sweep(name, [(x, -z, y) for x, y, z in points], radius, material, 12)


def stripe(x, y, z, w, height, m, count):
    B("Guard band", (x, y, z), (w, height, .014), m["amber"], .002)
    for i in range(count):
        u = x-w/2+(i+.5)*w/count
        half = w/count*.24
        offset = min(height*.36, w/count*.22)
        points = [(u+dx+dy*offset, -z-.008, y+dy*height*.5)
                  for dx, dy in ((-half, -1), (half, -1), (half, 1), (-half, 1))]
        h.mesh_object("Stoved diagonal", points, [(0, 1, 2, 3)], m["black"])


def structure(m):
    B("Steel floor", (0, .003, 0), (14, .008, 12), m["steel"], 0)
    B("Acoustic soffit", (0, 7.19, 0), (14, .026, 12), m["dark"], 0)
    for x in (-6.99, 6.99):
        sign = 1 if x > 0 else -1
        B("End wall", (x, 3.6, 0), (.03, 7.2, 12), m["plaster"], 0)
        B("Impact facing", (x-sign*.025, .69, 0), (.032, 1.38, 12), m["blue"], 0)
        B("Dado cap", (x-sign*.043, 1.4, 0), (.054, .055, 12), m["steel"])
        for z in (-5.77, -2.63, 1.89, 5.77):
            B("Column", (x-sign*.073, 3.64, z), (.17, 7.1, .24), m["dark"])
            B("Column flange", (x-sign*.155, 3.69, z), (.042, 7, .33), m["steel"], .004)
        for end in (-5.944, 5.944):
            B("Bus penetration", (x-sign*.36, 6.2, end), (.42, .94, .112), m["dark"])
        for i in range(3):
            y = 5.95+i*.25
            u = x-sign*.36
            R("Distribution bus", (u, y, -5.97), (u, y, 5.97), .074, m["copper"], 16)
            for end in (-5.888, 5.888):
                R("Bushing collar", (u, y, end-.048), (u, y, end+.048), .105, m["steel"], 16)
        for z in (-4.85, -.76, 3.7):
            B("Bus rack", (x-sign*.19, 6.2, z), (.38, .86, .085), m["dark"])
    for z in (-5.06, -1.63, 1.63, 5.06):
        B("Roof web", (0, 6.88, z), (13.9, .58, .12), m["blue"])
        B("Roof flange", (0, 6.59, z), (13.9, .065, .34), m["dark"])
        for x in (-6.13, -3.14, 0, 3.14, 6.13):
            B("Web stiffener", (x, 6.87, z), (.047, .54, .29), m["steel"], .003)
    for x in (-4.4, -2.2, 2.2, 4.4):
        B("Roof purlin", (x, 7.071, 0), (.12, .22, 12), m["steel"])

    B("Gallery wall", (-1.45, 5.1, -5.99), (11.1, 4.2, .025), m["plaster"], 0)
    B("Gallery wainscot", (-1.45, 3.58, -5.965), (11.1, 1.16, .03), m["blue"], 0)
    B("Gallery skirting", (-1.45, 3.078, -5.93), (11.1, .142, .05), m["dark"])
    B("Capping rail", (-1.45, 4.17, -5.938), (11.1, .046, .065), m["steel"])
    B("Switchboard wall", (0, 1.32, -5.985), (14, 2.64, .04), m["blue"], 0)
    B("Control gallery deck", (0, 3.005, -4.4), (14, .012, 3.2), m["steel"], 0)
    B("Underside", (0, 2.635, -4.4), (14, .015, 3.2), m["dark"], 0)
    B("Main girder", (0, 2.812, -2.792), (14, .37, .04), m["blue"])
    for y in (2.635, 2.984):
        B("Girder flange", (0, y, -2.78), (14, .05, .125), m["dark"], .005)
    for x in (-4.49, -2.88, -.14, 2.62, 4.94, 6.86):
        B("Fish plate", (x, 2.813, -2.758), (.21, .31, .038), m["steel"])
        for y in (2.72, 2.91):
            R("Girder stud", (x, y, -2.74), (x, y, -2.72), .029, m["dark"], 6)
    for x in (-2.88, 2.62):
        B("Bearing column", (x, 1.32, -3.24), (.646, 2.64, .746), m["blue"])
        B("Column shoe", (x, .17, -3.24), (.716, .34, .79), m["dark"])
        B("Cap plate", (x, 2.48, -3.24), (.75, .295, .8), m["steel"])
        stripe(x, 1.29, -2.853, .643, .18, m, 3)
        for dx in (-.27, .27):
            B("Bearing edge", (x+dx, 1.323, -2.861), (.04, 2.29, .035), m["dark"], .003)
    for x, w in ((-3.24, 2.2), (5.94, 2.12)):
        barrier(x, 3, -2.93, w, 1.12, .26, m)
    T("BUS  02", (-1.54, 2.74, -2.76), .18, m["ivory"], "+z")
    for x in (-4.95, -2.3, .35, 3, 5.65):
        B("Deck joint", (x, 3.013, -4.4), (.019, .003, 3.17), m["dark"], 0)
    for x, w in ((-.65, 2.7), (3.28, 2.3)):
        B("Live loading edge", (x, 3.015, -2.916), (w, .005, .083), m["amber"], 0)


def barrier(x, base, z, width, height, depth, m):
    B("Crash panel", (x, base+height/2, z), (width+.02, height+.015, depth+.024), m["blue"])
    for sign in (-1, 1):
        face = z+sign*(depth/2+.022)
        B("Armour insert", (x, base+height*.49, face), (width-.24, height-.33, .038), m["steel"])
        for dx in (-width*.44, width*.44):
            B("Retaining strap", (x+dx, base+height*.5, face), (.09, height-.14, .058), m["dark"])
        B("Toe plate", (x, base+.066, face), (width, .124, .045), m["dark"])
    stripe(x, base+height*.54, z+depth/2+.052, width-.45, .14, m, 7)
    B("Safety cap", (x, base+height, z), (width+.04, .068, depth+.09), m["amber"])


def stairs(m):
    for box in LEVEL["solid_group"][1]["boxes"]:
        x, y, z = box["origin"]
        w, height, d = box["size"]
        if box["material"] == "concrete":
            B("Precast shield", (x, y, z), (w+.032, height+.014, d+.012), m["plaster"])
            B("Screen cap", (x, height, z), (w+.073, .087, d+.03), m["dark"])
            B("Warning band", (x, height-.135, z), (w+.045, .11, d+.018), m["amber"], .004)
            B("Impact bumper", (x+.179, height*.45, z), (.042, height*.85, d-.08), m["blue"])
            continue
        if y > height*.5+.01:
            barrier(x, y-height/2, z, w, height, d, m)
            continue
        B("Stair stringer", (x, y, z), (w+.008, height+.002, d+.008), m["dark"], .002)
        B("Anti-slip tread", (x, height+.004, z), (w, .018, d), m["steel"], .003)
        if w < 1:
            B("Lower nosing", (x+w/2-.038, height+.011, z), (.083, .021, d), m["amber"], .003)
            B("Lower riser", (x+w/2+.008, height-.09, z), (.018, .124, d-.08), m["blue"], .003)
        elif d < 1:
            B("Upper nosing", (x, height+.011, z+d/2-.033), (w, .021, .071), m["amber"], .003)
            B("Riser", (x, height-.09, z+d/2+.008), (w-.08, .127, .018), m["blue"], .003)
    # Wall-mounted handrail, returned into both end brackets.
    conductor("Stair rail", [(-6.97, 1.73, 1.71), (-6.824, 1.73, 1.71), (-6.824, 1.73, 1.06),
                             (-6.824, 3.98, -2.69), (-6.824, 3.98, -3.57), (-6.97, 3.98, -3.57)],
              .039, m["amber"])
    for y, z in ((1.73, 1.22), (2.66, -.49), (3.98, -3.26)):
        R("Bend saddle", (-6.98, y, z), (-6.824, y, z), .048, m["dark"])
    T("02", (-4.44, 1.87, .974), .255, m["dark"], "+z")
    T("GALLERY", (-6.02, 4.75, -5.956), .238, m["dark"], "+z")
    for x in (-6.66, -5.57):
        B("Step marker", (x, 3.72, -5.916), (.15, .49, .038), m["amber"])


def doors(m):
    # Clear the health bar from below and keep the arrowhead in view at the gunner's feet.
    centre = 5.94
    B("Wayfinding fascia", (-1.78, centre, -5.942), (3.14, 1.24, .09), m["dark"])
    B("Recessed enamel", (-1.78, centre, -5.888), (3.01, 1.108, .027), m["blue"])
    outline = [(-2.67, -.12), (-1.34, -.12), (-1.62, -.42), (-1.11, -.42),
               (-.61, 0), (-1.11, .42), (-1.62, .42), (-1.34, .12), (-2.67, .12)]
    h.mesh_object("Right to high side", [(x, 5.862, centre+dy) for x, dy in outline],
                  [tuple(range(len(outline)))], m["chalk"])
    for x in (-3.02, -2.84):
        B("Direction tail", (x, centre, -5.862), (.09, .24, .018), m["chalk"], 0)
    for x in (-3.18, -.38):
        for y in (centre-.44, centre+.44):
            R("Enamel fixing", (x, y, -5.889), (x, y, -5.854), .026, m["steel"], 6)

    B("Exit header", (5.1, 5.858, -5.895), (2.68, .615, .3), m["dark"])
    B("Exit light box", (5.1, 5.874, -5.727), (2.28, .42, .052), m["cool"])
    T("02   /   EXIT", (5.1, 5.756, -5.692), .354, m["black"], "+z")
    B("Threshold", (5.1, 3.006, -6.46), (2.02, .02, 1.5), m["blue"], .002)
    B("Trailing door", (5.1, 4.257, -7.677), (2, 2.5, .059), m["steel"])
    B("Exit seal", (5.1, 4.257, -7.632), (.08, 2.5, .062), m["black"])
    for side in (-1, 1):
        x = 5.1+side*1.136
        B("Lift jamb", (x, 4.278, -5.923), (.272, 2.556, .363), m["blue"])
        B("Luminous jamb", (x, 4.45, -5.729), (.067, 1.98, .039), m["cool"])
        B("Jamb heel", (x, 3.223, -5.876), (.32, .436, .406), m["dark"])
        B("Door rib", (5.1+side*.84, 4.278, -7.62), (.12, 2.5, .061), m["dark"])
    for x in (2.57, 2.74, 2.91):
        R("Header conduit", (x, 3, -5.865), (x, 7.18, -5.865), .044, m["copper"], 16)
    for y in (3.5, 4.82, 6.09):
        B("Header saddle", (2.74, y, -5.89), (.66, .084, .174), m["steel"])

    # The closed intake shutter has a different silhouette and hue from the open exit.
    B("Receiving wall", (0, 3.6, 5.991), (14, 7.2, .03), m["plaster"], 0)
    B("Intake dado", (0, .676, 5.963), (14, 1.36, .034), m["blue"], 0)
    B("Dado edging", (0, 1.378, 5.944), (14, .06, .067), m["steel"])
    B("Recess", (-.8, 1.457, 5.903), (2.364, 2.916, .116), m["black"])
    for i in range(10):
        B("Shutter slat", (-.8, .154+i*.276, 5.835), (2.11, .265, .065), m["blue"])
    for x in (-1.92, .32):
        B("Shutter track", (x, 1.46, 5.803), (.11, 2.92, .139), m["amber"])
    B("Roller", (-.8, 2.94, 5.819), (2.622, .401, .333), m["dark"])
    T("01   /   INTAKE", (-.8, 2.86, 5.642), .235, m["ivory"], "-z")
    T("01", (-.8, 1.158, 5.794), .942, m["amber"], "-z")
    T("TRANSFER", (3.51, 3.62, 5.961), .524, m["dark"], "-z")
    B("Shutter drive", (.588, 2.732, 5.875), (.418, .82, .231), m["dark"])
    B("Motor cover", (.588, 2.72, 5.737), (.325, .664, .058), m["sage"])
    for y in (2.5, 2.815):
        R("Return feeder", (.62, y, 5.874), (7, y, 5.874), .081, m["copper"], 20)
        for x in (.84, 3.5, 6.3):
            R("Expansion joint", (x-.054, y, 5.874), (x+.054, y, 5.874), .116, m["dark"], 20)


def switchbox(box, m):
    x, y, z = box["origin"]
    w, height, d = box["size"]
    base = y-height/2
    B("Enamel housing", (x, y, z), (w+.019, height+.019, d+.019), m["sage"], .016)
    B("Skid", (x, base+.083, z), (w+.05, .165, d+.048), m["dark"])
    B("Folded lid", (x, base+height, z), (w+.056, .065, d+.058), m["steel"])
    count = 2 if w > 1.7 else 1
    for side in (-1, 1):
        face = z+side*d*.5
        for i in range(count):
            u = x+w*((i+.5)/count-.5)
            B("Gasket", (u, y+.064, face+side*.019), (w/count-.1, height-.34, .025), m["dark"], .004)
            B("Panel door", (u, y+.064, face+side*.034), (w/count-.135, height-.383, .022), m["sage"])
            B("Latch", (u+w/count*.322, y+.052, face+side*.061), (.06, .212, .045), m["dark"])
            for row in range(3):
                B("Punched vent", (u, base+.337+row*.054, face+side*.049), (w/count*.45, .02, .021),
                  m["black"], .003)
            if height > 1.4:
                B("Meter surround", (u, y+.46, face+side*.053), (.353, .27, .044), m["dark"])
                B("Moving coil dial", (u, y+.46, face+side*.078), (.278, .192, .018), m["ivory"], .002)
                R("Needle", (u, y+.373, face+side*.095), (u+.051, y+.52, face+side*.095), .009, m["black"], 6)
    for dx in (-w*.35, w*.35):
        B("Lifting lug", (x+dx, base+height+.051, z), (.085, .06, d*.7), m["dark"])
    if base > 0:
        # Both approaches to the gallery cabinet see the short ends first.
        for side in (-1, 1):
            end = x+side*(w/2+.014)
            B("End guard", (end, y, z), (.035, .734, d-.09), m["dark"])
            B("Safety band", (end+side*.02, y+.226, z), (.01, .058, d-.09), m["amber"], .002)
            T("S2", (end+side*.026, y-.083, z), .194, m["ivory"], "+x" if side > 0 else "-x")


def substation(m):
    # Oil-breaker bank beneath the deck. Side racks are separately placed native props.
    B("Low side enclosure", (0, 1.14, -5.62), (3.596, 2.3, .79), m["dark"])
    for i, x in enumerate((-1.156, 0, 1.156)):
        B("Breaker", (x, 1.174, -5.208), (1.09, 2.05, .071), m["blue"])
        B("Enamel plate", (x, 1.727, -5.161), (.829, .413, .039), m["sage"])
        T("L - " + str(i+1), (x, 1.639, -5.132), .234, m["ivory"], "+z")
        for dx in (-.263, 0, .263):
            R("Bushing", (x+dx, .59, -5.13), (x+dx, 1.374, -5.13), .048, m["copper"], 16)
            for k in range(5):
                low = .784+k*.083
                R("Fuse fin", (x+dx, low, -5.13), (x+dx, low+.047, -5.13), .088, m["ivory"], 16)
        for y in (.56, 1.379):
            B("Contact rail", (x, y, -5.139), (.941, .11, .118), m["steel"])
    stripe(0, 2.126, -5.153, 3.3, .083, m, 22)
    # Exposed high-side porcelain stacks feed the busway on the opposite wall.
    B("High side casing", (6.57, 2.23, -.35), (.895, 4.48, 3.873), m["blue"])
    for i, z in enumerate((-1.56, -.35, .86)):
        B("Radiator backing", (6.105, 1.785, z), (.07, 3.181, 1.061), m["dark"])
        for j in range(9):
            B("Radiator fin", (6.054, 1.8, z+(j-4)*.103), (.108, 3.05, .034), m["steel"], .004)
        for y in (.3, 3.22):
            B("Oil manifold", (6.052, y, z), (.136, .146, 1.098), m["dark"])
        T("HV  /  0" + str(i+1), (6.105, 3.85, z), .204, m["ivory"], "-x")
        R("Copper tap", (6.544, 4.44, z), (6.544, 6.2, z), .082, m["copper"])
        for k in range(7):
            low = 4.65+k*.145
            R("Porcelain", (6.544, low, z), (6.544, low+.086, z), .237, m["ivory"], 24)
            R("Porcelain neck", (6.544, low+.086, z), (6.544, low+.145, z), .139, m["ivory"], 24)
        for y in (4.536, 5.69):
            R("Bus flange", (6.544, y-.065, z), (6.544, y+.065, z), .25, m["dark"])
    B("Tank lid", (6.54, 4.45, -.35), (.942, .13, 3.91), m["dark"])
    B("High side band", (6.098, 3.651, -.35), (.062, .059, 3.84), m["amber"])
    for box in LEVEL["solid_group"][2]["boxes"]:
        switchbox(box, m)


def floor(m):
    # Inlaid segmented maintenance plate, flush with the open arena floor.
    for radius, width, surface in ((1.64, .059, "dark"), (1.53, .04, "amber"), (1.33, .015, "dark")):
        for i in range(8):
            vertices, faces = [], []
            for j in range(13):
                a = i*pi/4+.049+j*(pi/4-.098)/12
                for r in (radius, radius+width):
                    vertices.append((r*cos(a), -.24+r*sin(a), .011))
                if j:
                    faces.append((2*j-2, 2*j-1, 2*j+1, 2*j))
            h.mesh_object("Maintenance joint", vertices, faces, m[surface])
    for x in (-2.08, 2.08):
        B("Cable trench", (x, .009, -.91), (.19, .006, 5.91), m["dark"], 0)
        for i in range(12):
            B("Trench plate", (x, .013, -3.61+i*.492), (.152, .006, .46), m["blue"], 0)
    for i in range(8):
        a = i*pi/4
        R("Plate socket", (1.42*cos(a), .008, .24+1.42*sin(a)),
          (1.42*cos(a), .014, .24+1.42*sin(a)), .061, m["dark"], 8)


def lighting(m):
    for light in next(g for g in LEVEL["entity_group"] if g["classname"] == "render_light")["entries"]:
        x, y, z = light["origin"]
        roof = 5.54 if z < -6 else 2.63 if y < 2.6 else 7.18
        lamp = m["warm" if light["color"][0] > light["color"][2] else "cool"]
        B("Fluorescent hood", (x, y+.226, z), (1.624, .136, .433), m["dark"])
        B("Reflector", (x, y+.146, z), (1.546, .041, .356), m["steel"])
        for dz in (-.101, .101):
            R("Tube", (x-.704, y+.086, z+dz), (x+.704, y+.086, z+dz), .043, lamp, 16)
        for dx in (-.71, .71):
            R("Suspension", (x+dx, y+.281, z), (x+dx, roof, z), .019, m["steel"], 10)
            B("Socket", (x+dx, y+.109, z), (.081, .146, .396), m["sage"])


if __name__ == "__main__":
    palette = materials()
    for build in (structure, stairs, doors, substation, floor, lighting):
        build(palette)
    h.export("countercurrent_hall")
