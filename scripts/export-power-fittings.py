"""Build the fixed hardware of the reserve circuit in Power Restoration (metres, Y up)."""
import importlib.util
from math import cos, sin, tau
from pathlib import Path

import bpy
from mathutils import Vector

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("kit", root / "scripts/export-pressure-transfer-glb.py")
kit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(kit)
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.preferences.filepaths.use_file_compression = True
box = kit.bay_box
zinc = kit.material("Zinc plating", (.40, .46, .46), .39, .63)
enamel = kit.material("Pump enamel", (.047, .16, .16), .43, .31)
iron = kit.material("Cast iron", (.086, .124, .127), .62, .47)
rubber = kit.material("Vulcanised insulation", (.021, .03, .031), .72)
ceramic = kit.material("Porcelain", (.65, .63, .52), .32)
ink = kit.material("Stencil paint", (.78, .77, .63), .76)


def xyz(point):
    x, y, z = point
    return x, -z, y


def rod(name, a, b, radius, mat, sides=12):
    kit.rod(name, xyz(a), xyz(b), radius, mat, sides)


def bend(name, points, radius, mat):
    # Parallel transport around the elbows keeps the cross section continuous.
    path = [Vector(xyz(p)) for p in points]
    samples = [path[0]]
    for a, b, c in zip(path, path[1:], path[2:]):
        cut = min(radius * 3, (a-b).length * .42, (c-b).length * .42)
        left, right = b + (a-b).normalized()*cut, b + (c-b).normalized()*cut
        for i in range(9):
            t = i / 8
            samples.append(left*(1-t)**2 + b*(2*t*(1-t)) + right*t*t)
    samples.append(path[-1])
    verts, faces = [], []
    sides = 16
    normal = (samples[1]-samples[0]).orthogonal().normalized()
    for i, p in enumerate(samples):
        tangent = (samples[min(i+1, len(samples)-1)] - samples[max(i-1, 0)]).normalized()
        binormal = tangent.cross(normal).normalized()
        normal = binormal.cross(tangent)
        for j in range(sides):
            angle = j*tau/sides
            verts.append(p + (normal*cos(angle) + binormal*sin(angle))*radius)
            if i:
                a, b = (i-1)*sides+j, (i-1)*sides+(j+1)%sides
                faces.append((a, b, b+sides, a+sides))
    faces.extend([tuple(reversed(range(sides))), tuple(range(len(verts)-sides, len(verts)))])
    obj = kit.mesh_object(name, verts, faces, mat)
    for face in obj.data.polygons[:-2]:
        face.use_smooth = True


def flight(x, z, along_z):
    # Twelve half-metre treads. Socket centres lie on the flats, clear of the nosings.
    def at(d, y):
        return (x, y, z+d) if along_z else (x+d, y, z)

    for height, radius in ((1.04, .036), (.52, .021)):
        bend("Returned tube", [at(.25, height-.17), at(.25, height),
                               at(5.75, height-3.3), at(5.75, height-3.47)], radius, zinc)
    for step in (0, 3, 6, 9, 11):
        d, y = .25+.5*step, -.3*step
        box("Shoe", at(d, y+.014), (.173, .028, .173), iron, .006)
        rod("Stanchion", at(d, y), at(d, y+1.035), .031, iron)
        for h in (.028, .46, .94):
            rod("Socket", at(d, y+h), at(d, y+h+.088), .048, zinc)
        for dx in (-.059, .059):
            for dz in (-.059, .059):
                a, _, b = at(d, y)
                rod("Anchor", (a+dx, y+.028, b+dz), (a+dx, y+.043, b+dz), .012, zinc, 6)


for edge in (34.31, 36.49):
    flight(-6, edge, False)
for edge in (5.43, 7.47):
    flight(edge, 24.2, True)
for edge in (11.76, 14.24):
    flight(edge, 23.2, True)


# Glazing sits in a steel channel with the same handhold profile as the flights.
for x, z1, z2 in ((-6.06, 23.27, 29.91), (-6.06, 32.68, 34.14),
                  (-6.06, 36.67, 37.41), (5.76, 32.67, 37.4),
                  (5.76, 29.08, 29.94), (7.66, 24.24, 28.98), (5.36, 23.18, 24.17)):
    n = 1 + int((z2-z1)/1.55)
    for i in range(n+1):
        z = z1 + (z2-z1)*i/n
        box("Channel shoe", (x, .065, z), (.151, .13, .152), iron)
        box("Mullion", (x, .52, z), (.139, 1.04, .057), iron)
        box("Saddle", (x, 1, z), (.146, .074, .091), zinc)
    rod("Gallery rail", (x, 1.04, z1-.04), (x, 1.04, z2+.04), .042, zinc)
    box("Sill", (x, .046, (z1+z2)/2), (.134, .092, z2-z1), iron)

# Bleed steam exits from the bore of the reducer next to the damper.
bend("Bleed line", [(-8.81, 3.24, 33.52), (-8.67, 3.24, 33.52),
                    (-8.67, 1.05, 33.52), (-8.34, 1.05, 33.52)], .073, enamel)
for y in (1.42, 2.83):
    box("Stand off", (-8.8, y, 33.52), (.31, .072, .23), iron)
    rod("Pipe clip", (-8.67, y-.043, 33.52), (-8.67, y+.043, 33.52), .085, zinc)
rod("Union", (-8.46, 1.05, 33.52), (-8.35, 1.05, 33.52), .108, zinc, 8)
rod("Outlet", (-8.35, 1.05, 33.52), (-8.317, 1.05, 33.52), .086, iron)
rod("Bore", (-8.317, 1.05, 33.52), (-8.313, 1.05, 33.52), .065, rubber)


def header(x1, x2, y, z, r):
    rod("Water main", (x1, y, z), (x2, y, z), r, enamel, 24)
    for x in (x1+.32, x2-.32):
        for dx, mat in ((-.044, iron), (0, rubber), (.044, iron)):
            rod("Flange", (x+dx-.022, y, z), (x+dx+.022, y, z), r*1.38, mat, 24)
        for i in range(8):
            dy, dz = r*1.18*cos(tau*i/8), r*1.18*sin(tau*i/8)
            rod("Stud", (x-.084, y+dy, z+dz), (x+.084, y+dy, z+dz), .016, zinc, 6)


header(-4.25, 3.73, -2.81, 28.61, .213)
bend("Suction elbow", [(-4.25, -2.81, 28.61), (-4.25, -2.81, 25.5),
                       (-4.25, -.75, 25.5), (-4.25, -.75, 23)], .213, enamel)
header(4.25, 8, -1.12, 30.5, .134)
bend("Discharge", [(3.9, -1.54, 28.75), (3.9, -1.12, 28.75),
                   (3.9, -1.12, 30.5), (4.25, -1.12, 30.5)], .134, enamel)
bend("Return leg", [(8, -1.12, 30.5), (8.56, -1.12, 30.5),
                    (8.56, -1.12, 32.7), (8.56, -2.16, 32.7)], .134, enamel)
header(-8.48, 5.04, 2.04, 23.66, .116)
header(-8.6, 8.6, 2.41, 39.43, .146)
for x in (-8.6, 8.6):
    bend("Riser", [(x, 2.41, 39.43), (x, 2.41, 39.67), (x, 0, 39.67)], .146, enamel)
for x in (-5, -1, 3):
    box("Pipe shoe", (x, 2.42, 39.68), (.26, .4, .43), iron, .023)
    rod("Pipe band", (x-.046, 2.41, 39.43), (x+.046, 2.41, 39.43), .165, zinc)

# Three feeders, clamped to a common tray, loop over the return shutter.
for offset in (-.087, 0, .087):
    bend("Feeder", [(15.5+offset, -1.36, 38.58), (15.5+offset, -.47, 38.58),
                    (15.5+offset, -.47, 36.12+offset), (24.6+offset, -.47, 36.12+offset),
                    (24.6+offset, -.47, 34), (24.6+offset, -1.32, 34)], .039, rubber)
    bend("Reserve link", [(10, -.47, 38.12+offset), (15.5, -.47, 38.12+offset),
                          (15.5, -.47, 38.58+offset)], .038, iron)
for x in (10.15, 11.65, 13.15):
    for dx in (-.4, 0, .4):
        for i in range(4):
            y = -.82+i*.083
            rod("Insulator skirt", (x+dx, y, 38.12), (x+dx, y+.045, 38.12), .134, ceramic)
    for dx in (-.43, .43):
        for y in (-1.25, -2.9):
            rod("Lock screw", (x+dx, y, 37.29), (x+dx, y, 37.32), .028, iron, 6)
    for dx in (-.21, 0, .21):
        rod("Fuse collar", (x+dx, -1.62, 37.18), (x+dx, -1.62, 37.24), .079, zinc)
        rod("Fuse cap", (x+dx, -1.62, 37.15), (x+dx, -1.62, 37.2), .055, rubber)
    bend("Door pull", [(x+.43, -2, 37.34), (x+.43, -2, 37.18),
                       (x+.43, -2.37, 37.18), (x+.43, -2.37, 37.34)], .022, iron)
    kit.bay_label("TR - 0%d" % (1 + round((x-10.15)/1.5)), (x, -2.24, 37.306), .158, iron, "-z")

for x in (10, 11.4, 14.3):
    for dx in (-.23, 0, .23):
        bend("Cabinet feed", [(x+dx, 2.8, 22), (x+dx, 3.07, 22),
                               (x+dx, 3.07, 22.21)], .042, rubber)
        rod("Gland", (x+dx, 2.8, 22), (x+dx, 2.89, 22), .072, zinc, 8)

bend("Bridge armour", [(11.4, 3.28, 22), (8.72, 3.28, 22), (8.72, 3.28, 31.52),
                       (6.28, 3.28, 31.52), (6.28, 3.28, 33.73), (6.28, 2.1, 33.73)], .058, rubber)
for z in (23.3, 26.1, 29, 31.2):
    box("Cable clamp", (8.82, 3.28, z), (.34, .17, .075), zinc, .012)
for z in (31.18, 33.92):
    for y in (-3.4, -2.84, -1.38, -.95):
        rod("Jamb stud", (4.97, y, z), (5.02, y, z), .047, zinc, 6)
    rod("Gate piston", (4.95, -3.5, z), (4.95, -.75, z), .046, zinc)
    for y in (-3.36, -2, -.86):
        box("Piston bracket", (5, y, z), (.24, .11, .18), iron)
kit.bay_label("P - 03", (3.9, -2.71, 29.414), .105, ink, "+z")
kit.bay_label("R - 02", (7.1, -1.63, 36.978), .31, ink, "-z")
kit.export("power_fittings")
