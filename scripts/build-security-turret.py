"""Build the wall sentry's OBJ and four-swatch diffuse BMP; metres, Y up, front +Z."""

from pathlib import Path
import math
from random import Random
import struct
from security_obj import write_mesh


root = Path(__file__).resolve().parents[1] / "assets/models"
vertices = []


def face(points, swatch):
    a, b, c, d = points
    u = (swatch % 2) * 0.5
    v = (swatch // 2) * 0.5
    uv = [(u + 0.04, v + 0.04), (u + 0.46, v + 0.04),
          (u + 0.46, v + 0.46), (u + 0.04, v + 0.46)]
    for indices in ((0, 1, 2), (0, 2, 3)):
        p, q, r = (points[i] for i in indices)
        ab = [q[i] - p[i] for i in range(3)]
        ac = [r[i] - p[i] for i in range(3)]
        normal = (ab[1] * ac[2] - ab[2] * ac[1],
                  ab[2] * ac[0] - ab[0] * ac[2],
                  ab[0] * ac[1] - ab[1] * ac[0])
        length = math.sqrt(sum(value * value for value in normal))
        for i in indices:
            vertices.append((points[i], uv[i], tuple(value / length for value in normal)))


def box(low, high, swatch):
    x0, y0, z0 = low
    x1, y1, z1 = high
    for corners in (
        [(x0,y0,z1),(x1,y0,z1),(x1,y1,z1),(x0,y1,z1)],
        [(x1,y0,z0),(x0,y0,z0),(x0,y1,z0),(x1,y1,z0)],
        [(x1,y0,z1),(x1,y0,z0),(x1,y1,z0),(x1,y1,z1)],
        [(x0,y0,z0),(x0,y0,z1),(x0,y1,z1),(x0,y1,z0)],
        [(x0,y1,z1),(x1,y1,z1),(x1,y1,z0),(x0,y1,z0)],
        [(x0,y0,z0),(x1,y0,z0),(x1,y0,z1),(x0,y0,z1)],
    ):
        face(corners, swatch)


def cylinder_z(cx, cy, back, front, radius, swatch, sides=12):
    rings = []
    for z in (back, front):
        rings.append([(cx + math.cos(i * math.tau / sides) * radius,
                       cy + math.sin(i * math.tau / sides) * radius, z)
                      for i in range(sides)])
    for i in range(sides):
        j = (i + 1) % sides
        face((rings[0][i], rings[0][j], rings[1][j], rings[1][i]), swatch)


def disk_z(cx, cy, z, radius, swatch, sides=12):
    u = (swatch % 2) * 0.5 + 0.25
    v = (swatch // 2) * 0.5 + 0.25
    for i in range(sides):
        a = i * math.tau / sides
        b = (i + 1) * math.tau / sides
        vertices.extend((
            ((cx, cy, z), (u, v), (0, 0, 1)),
            ((cx + math.cos(a) * radius, cy + math.sin(a) * radius, z),
             (u + math.cos(a) * 0.17, v + math.sin(a) * 0.17), (0, 0, 1)),
            ((cx + math.cos(b) * radius, cy + math.sin(b) * radius, z),
             (u + math.cos(b) * 0.17, v + math.sin(b) * 0.17), (0, 0, 1)),
        ))


def rounded_housing(rings, swatch):
    outline = [(1,.58),(.68,1),(-.68,1),(-1,.58),(-1,-.58),(-.68,-1),(.68,-1),(1,-.58)]
    sections = [[(x * rx, y, z * rz) for x, z in outline] for y, rx, rz in rings]
    for lower, upper in zip(sections, sections[1:]):
        for i in range(len(outline)):
            j = (i + 1) % len(outline)
            face((lower[i], upper[i], upper[j], lower[j]), swatch)


def bearing_x(start, end, cy, cz, radius):
    first = len(vertices)
    cylinder_z(0, 0, start, end, radius, 2, 16)
    disk_z(0, 0, end, radius, 1, 16)
    if end < start:
        for i in range(first,len(vertices),3):
            vertices[i],vertices[i+2] = vertices[i+2],vertices[i]
        for i in range(first,len(vertices)):
            p,uv,n = vertices[i]
            vertices[i] = (p,uv,tuple(-v for v in n))
    for i in range(first,len(vertices)):
        (x,y,z),uv,(nx,ny,nz) = vertices[i]
        vertices[i] = ((z,cy+y,cz-x),uv,(nz,ny,-nx))


# The wall casting remains fixed when the head drops.
box((-.37,-.46,-.50), (.37,.35,-.424), 1)
box((-.348,-.436,-.425), (.348,.328,-.40), 0)
for x in (-.29,.29):
    for y in (-.37,.26):
        cylinder_z(x,y,-.405,-.390,.028,2,8)
        disk_z(x,y,-.390,.028,2,8)
        disk_z(x,y,-.389,.015,1,8)
box((-.237,-.272,-.40), (.237,-.08,-.25), 1)
for side in (-1,1):
    x = side*.29
    box((x-.055,-.29,-.41), (x+.055,-.144,.083), 2)
    box((x-.046,-.301,-.23), (x+.046,-.29,.025), 1)
    x = side*.383
    box((x-.055,-.276,-.125), (x+.055,.124,.132), 1)
    box((x-.041,-.222,.131), (x+.041,.048,.147), 0)
    bearing_x(side*.287,side*.462,.052,.011,.107)
    bearing_x(side*.46,side*.48,.052,.011,.056)
mount_vertex_count = len(vertices)
rounded_housing([(-.133,.239,.175),(-.073,.313,.211),(.194,.313,.211),
                 (.267,.283,.189),(.352,.213,.155)], 0)
box((-.24,-.141,-.176), (.24,-.088,.176), 1)
box((-.214,.346,-.156), (.214,.374,.156), 2)
rounded_housing([(.153,.317,.214),(.177,.317,.214)], 1)
for x in (-.139, .139):
    box((x-.031,.372,-.133),(x+.031,.392,.134),1)
for y in (.207,.243,.279):
    box((.018,y,.21),(.192,y+.016,.229),1)
box((-.196,.184,.168),(.196,.302,.212),0)

# The bore matches the runtime muzzle at (0, .01, .49). Leave a recessed black throat.
for back, front, radius, swatch in ((.202,.253,.149,1),(.249,.283,.136,2),
                                    (.278,.452,.091,1),(.435,.49,.116,2)):
    cylinder_z(0,.01,back,front,radius,swatch,20)
    if front < .49:
        disk_z(0,.01,front,radius,swatch,20)
for z in (.31,.347,.384):
    cylinder_z(0,.01,z,z+.016,.105,0,16)
    disk_z(0,.01,z+.016,.105,0,16)
def rim(t, r, z):
    return (r*math.cos(t),.01 + r*math.sin(t),z)


for i in range(20):
    a, b = i*math.tau/20, (i+1)*math.tau/20
    face((rim(a,.116,.49),rim(b,.116,.49),rim(b,.07,.49),rim(a,.07,.49)),2)
    face((rim(a,.07,.49),rim(b,.07,.49),rim(b,.07,.454),rim(a,.07,.454)),1)
disk_z(0,.01,.454,.07,1,20)

# Armoured rangefinder, aligned with the warning light in WorldSceneRenderer.
box((-.327,.174,-.117),(-.166,.308,.255),1)
box((-.34,.305,-.127),(-.152,.331,.37),0)
for z, end, r, swatch in ((.249,.347,.08,0),(.345,.373,.083,1),(.371,.39,.078,2)):
    cylinder_z(-.25,.24,z,end,r,swatch,16)
    disk_z(-.25,.24,end,r,swatch,16)
disk_z(-.25,.24,.392,.056,3,16)
assert all(max(map(abs,p)) <= .5 for p,_,_ in vertices)

def write_obj(path, damaged):
    angle = math.radians(53 if damaged else 0)
    cosine, sine = math.cos(angle), math.sin(angle)
    def bend(position, normal):
        x, y, z = position
        nx, ny, nz = normal
        y, z = y - .052, z - .011
        return ((x, y * cosine - z * sine + .052,
                 y * sine + z * cosine + .011),
                (nx, ny * cosine - nz * sine, ny * sine + nz * cosine))
    mesh = list(vertices)
    if damaged:
        for i in range(mount_vertex_count, len(mesh)):
            position, uv, normal = mesh[i]
            position, normal = bend(position, normal)
            mesh[i] = (position, uv, normal)
    write_mesh(path, mesh, "wall sentry, origin at collision centre")


write_obj(root / "security_turret.obj", False)
write_obj(root / "security_turret_destroyed.obj", True)

size = 256
row_bytes = (size * 3 + 3) & ~3


def write_bmp(path, signal_color):
    swatches = ((89, 106, 96), (33, 37, 36), (164, 150, 121), signal_color)
    rng = Random(104)
    pixels = bytearray()
    for y in range(size):
        for x in range(size):
            red, green, blue = swatches[(x // 128) + 2 * (y // 128)]
            grain = rng.randint(-5, 5)
            pixels.extend((blue + grain, green + grain, red + grain))
        pixels.extend(b"\0" * (row_bytes - size * 3))
    with path.open("wb") as output:
        output.write(struct.pack("<2sIHHI", b"BM", 54 + len(pixels), 0, 0, 54))
        output.write(struct.pack("<IiiHHIIiiII", 40, size, size, 1, 24, 0, len(pixels), 2835, 2835, 0, 0))
        output.write(pixels)


write_bmp(root / "security_turret.bmp", (167, 79, 44))
write_bmp(root / "security_turret_destroyed.bmp", (33, 31, 27))
print(f"security_turret models: {len(vertices) // 3} triangles; diffuse textures: {size}x{size}")
