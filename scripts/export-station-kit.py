"""Blender --background --factory-startup --python scripts/export-station-kit.py [-- --model=station_crt].

Z up, operator on -Y. Floors and ceiling hang from their structural plane.
"""
import importlib.util
from math import cos, pi, sin
from pathlib import Path

import blf
import bpy
import imbuf
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("workshop", ROOT / "scripts/export-pressure-transfer-glb.py")
shop = importlib.util.module_from_spec(spec)
spec.loader.exec_module(shop)
box, rod = shop.box, shop.rod


def sweep(name, points, radius, mat):
    curve = bpy.data.curves.new(name, "CURVE")
    curve.dimensions = "3D"
    curve.twist_mode = "MINIMUM"
    curve.bevel_depth = radius
    curve.bevel_resolution = 1
    spline = curve.splines.new("POLY")
    spline.points.add(len(points) - 1)
    for point, position in zip(spline.points, points):
        point.co = (*position, 1)
    obj = bpy.data.objects.new(name, curve)
    bpy.context.collection.objects.link(obj)
    curve.materials.append(mat)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.convert(target="MESH")


def texture_node(mat, image):
    image.pack()
    tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
    tex.image = image
    return tex


def image_node(mat, image, normal=False):
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    tex = texture_node(mat, image)
    shader = nodes.get("Principled BSDF")
    if normal:
        mapped = nodes.new("ShaderNodeNormalMap")
        links.new(tex.outputs["Color"], mapped.inputs["Color"])
        links.new(mapped.outputs["Normal"], shader.inputs["Normal"])
    else:
        links.new(tex.outputs["Color"], shader.inputs["Base Color"])
    return tex


def printed(name, paper, captions):
    """Rasterize shop legends in the game's font. Coordinates are measured from the lower left."""
    height, width = paper.shape[:2]
    font_path = str(ROOT / "assets/fonts/RobotoMono-Regular.ttf")
    font = blf.load(font_path)
    layer = imbuf.new((width, height))
    try:
        with blf.bind_imbuf(font, layer):
            blf.color(font, 1, 1, 1, 1)
            for x, y, size, text in captions:
                blf.size(font, size)
                w, h = blf.dimensions(font, text)
                blf.position(font, round(x-w/2), round(y-h/2), 0)
                blf.draw_buffer(font, text)
        with layer.with_buffer() as buf:
            coverage = np.array(buf)[:, :, 3:4] / 255
    finally:
        blf.unload(font_path)
        layer.free()
    pigment = np.where(paper[:, :, 0:1] < 110, (222, 215, 186), (32, 39, 38))
    rgba = np.ones((height, width, 4), dtype='f')
    rgba[:, :, :3] = (paper * (1 - coverage) + pigment * coverage) / 255
    image = bpy.data.images.new(name, width, height, alpha=False)
    image.pixels.foreach_set(rgba.ravel())
    mat = shop.material(name, (1, 1, 1), .62)
    image_node(mat, image)
    mat["authored_uv"] = True
    return mat


def cards(captions, width, height):
    size = 256 if width > .25 else 128
    rows = round(size * height / width)
    paper = np.full((rows * len(captions), size, 3), (200, 191, 162), dtype='f')
    labels, vertices, faces = [], [], []
    for i, (text, x, y, z) in enumerate(captions):
        labels.append((size/2, (i+.5)*rows, min(rows*.66, size*1.38/len(text)), text))
        vertices.extend((x+u*width/2, y, z+v*height/2) for u, v in ((-1,-1),(1,-1),(1,1),(-1,1)))
        faces.append(tuple(range(i*4, i*4+4)))
    mat = printed("Equipment legends", paper, labels)
    mesh = shop.mesh_object("Etched legends", vertices, faces, mat).data
    uv = mesh.uv_layers.new()
    for i, face in enumerate(mesh.polygons):
        for loop, (u, v) in zip(face.loop_indices, ((0,0),(1,0),(1,1),(0,1))):
            uv.data[loop].uv = (u, (i+v)/len(captions))


def pack_finishes(architecture):
    """One draw for the fixed construction. Leave emitters and printed artwork independent."""
    # Tall panels need more texels along the height of the concrete pour.
    rows = 2 if architecture else 1
    color = np.ones((256 * rows, 256, 4), dtype='f')
    mr = np.ones((32, 32, 4), dtype='f')
    patches = {}

    def paint(surface, rect, rgb, roughness, metallic=0, grain=None):
        x, y, w, h = rect
        tile = color[y*rows:(y+h)*rows, x:x+w, :3]
        tile[:] = np.array(rgb) / 255
        if grain:
            source = bpy.data.images.load(str(ROOT / "content/third_party/polyhaven" / grain))
            source.scale(w, h * rows)
            value = np.array(source.pixels[:]).reshape(h * rows, w, 4)[:, :, :3].mean(axis=2)
            tone = np.clip((value - value.mean()) / max(value.std(), .001), -3, 3)
            tile *= 1 + tone[:, :, None] * .055
            bpy.data.images.remove(source)
        mr[y//8:(y+h)//8, x//8:(x+w)//8, 1:3] = roughness, metallic
        # Keep the projected UVs inside the patch at grazing angles and lower mips.
        patches[surface] = (x+w/2, y+h/2, w-24, h-24)

    paint(enamel, (0, 0, 192, 128), (74, 96, 89), .54, .09, "containment/blue_metal_plate_diff_2k.jpg")
    paint(ivory, (0, 128, 192, 128), (189, 182, 161), .79 if architecture else .5, 0,
          "pressure_transfer/concrete_wall_001_diff_1k.jpg" if architecture else None)
    paint(ink, (192, 0, 64, 80), (39, 45, 45), .64)
    paint(steel, (192, 80, 64, 96), (141, 147, 142), .41, .72)
    paint(brass, (192, 176, 64, 80), (183, 128, 64), .42, .58)
    mat = shop.material("Workshop finishes", (1, 1, 1), 1, 1)
    mat["authored_uv"] = True
    base = bpy.data.images.new("Enamel and fittings", 256, 256 * rows, alpha=False)
    base.pixels.foreach_set(color.ravel())
    image_node(mat, base)
    linear = bpy.data.images.new("Material response", 32, 32, alpha=False)
    linear.colorspace_settings.name = "Non-Color"
    linear.pixels.foreach_set(mr.ravel())
    split = mat.node_tree.nodes.new("ShaderNodeSeparateColor")
    mat.node_tree.links.new(texture_node(mat, linear).outputs["Color"], split.inputs["Color"])
    shader = mat.node_tree.nodes.get("Principled BSDF")
    mat.node_tree.links.new(split.outputs["Green"], shader.inputs["Roughness"])
    mat.node_tree.links.new(split.outputs["Blue"], shader.inputs["Metallic"])

    bpy.context.view_layer.update()
    items = [obj for obj in bpy.context.scene.objects if obj.data.materials[0] in patches]
    projection = {}
    for surface in patches:
        vertices = [tuple(obj.matrix_world @ v.co) for obj in items if obj.data.materials[0] == surface
                    for v in obj.data.vertices]
        if vertices:
            a, b = np.min(vertices, axis=0), np.max(vertices, axis=0)
            projection[surface] = ((a + b) / 2, np.maximum(b - a, .01))
    for obj in items:
        mesh = obj.data
        surface = mesh.materials[0]
        x, y, w, h = patches[surface]
        center, span = projection[surface]
        uv = mesh.uv_layers.active or mesh.uv_layers.new()
        uv.name = "UVMap"
        for face in mesh.polygons:
            normal = obj.matrix_world.to_3x3() @ face.normal
            axis = max(range(3), key=lambda a: abs(normal[a]))
            u, v = ((1, 2), (0, 2), (0, 1))[axis]
            for i in face.loop_indices:
                p = obj.matrix_world @ mesh.vertices[mesh.loops[i].vertex_index].co
                uv.data[i].uv = ((x+w*(p[u]-center[u])/span[u])/256, (y+h*(p[v]-center[v])/span[v])/256)
        mesh.materials[0] = mat


def trim(name, pos, size, mat):
    return box(name, pos, size, mat, 0)


def facing(x, y, width, height, mat, *, overhead=False):
    # The continuous backing closes the joints. Only the reveal and front chamfer show.
    depth = .048 if overhead else .044
    points, faces = [], []
    for offset, inset in ((.018, 0), (depth - .005, 0), (depth, .005)):
        for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            a = x + sx * (width / 2 - inset)
            b = y + sy * (height / 2 - inset)
            points.append((a, -b, -offset) if overhead else (a, -offset, b))
    for start in (0, 4):
        for j in range(4):
            a, b = start + j, start + (j+1) % 4
            faces.append((a, b, b+4, a+4))
    faces.append((8, 9, 10, 11))
    shop.mesh_object("Precast facing", points, faces, mat)


def fascia(name, x, z, rings, mat, cap=True):
    """Loft rounded rectangles from back to front. A returning lip can leave an open aperture."""
    points = []
    for y, w, h, r in rings:
        for i, (sx, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
            for j in range(4):
                theta = (i + j / 3) * pi / 2
                points.append((x + (w / 2 - r) * sx + r * cos(theta), y,
                               z + (h / 2 - r) * sz + r * sin(theta)))
    faces = []
    for i in range(0, len(points) - 16, 16):
        for j in range(16):
            a, b = i + j, i + (j + 1) % 16
            faces.append((a, b, b + 16, a + 16))
    if cap:
        faces.extend([tuple(reversed(range(16))), tuple(range(len(points) - 16, len(points)))])
    return shop.mesh_object(name, points, faces, mat)


def pull(x, y, z, width):
    trim("Recess", (x, y, z), (width + .018, .006, .046), ink)
    for side in (-1, 1):
        trim("Handle return", (x + side * (width / 2 - .008), y - .014, z), (.016, .025, .018), steel)
    box("Folded handle", (x, y - .029, z), (width, .014, .022), steel, .003)


def glass():
    mat = shop.material("C2 trace", (1, 1, 1), .23)
    image = bpy.data.images.load(str(ROOT / "content/graphics/instruments/waveform.png"))
    image.scale(512, 320)
    tex = image_node(mat, image)
    shader = mat.node_tree.nodes.get("Principled BSDF")
    mat.node_tree.links.new(tex.outputs["Color"], shader.inputs["Emission Color"])
    shader.inputs["Emission Strength"].default_value = .65
    mat["authored_uv"] = True
    points, coords, faces = [], [], []
    for row in range(9):
        for col in range(13):
            u, v = col / 12, row / 8
            points.append(((u - .5) * .37, -.162 + .016 * ((u - .5)**2 + (v - .5)**2), .358 + (v - .5) * .246))
            coords.append((u, v))
            if col and row:
                i = len(points) - 1
                faces.append((i - 14, i - 13, i, i - 1))
    mesh = shop.mesh_object("Convex tube", points, faces, mat).data
    uv = mesh.uv_layers.new()
    for face in mesh.polygons:
        face.use_smooth = True
        for loop in face.loop_indices:
            uv.data[loop].uv = coords[mesh.loops[loop].vertex_index]


def terminal():
    for x in (-.211, .211):
        for y in (-.122, .269):
            trim("Rubber isolator", (x, y, .007), (.059, .043, .014), ink)
    box("Desktop chassis", (0, .075, .073), (.54, .46, .118), ivory, .009)
    trim("Drive recess", (.132, -.156, .077), (.215, .009, .081), ink)
    for z in (.059, .096):
        trim("Drive door", (.132, -.162, z), (.205, .013, .033), enamel)
        trim("Media slot", (.121, -.169, z + .004), (.145, .002, .005), ink)
        trim("Eject", (.214, -.172, z - .005), (.022, .009, .009), ivory)
    for i in range(15):
        trim("Intake", (-.227 + i * .009, -.155, .074), (.004, .002, .052), ink)
    rod("Power collar", (-.05, -.155, .072), (-.05, -.16, .072), .022, ink, 16)
    rod("Switch", (-.05, -.16, .072), (-.05, -.169, .072), .015, brass, 16)
    rod("Turntable", (0, .07, .131), (0, .07, .151), .168, ink, 24)
    box("Tilt saddle", (0, .074, .173), (.228, .22, .058), enamel, .015)
    fascia("Tube bell", 0, .358, [(.303, .262, .19, .024), (.29, .295, .217, .025),
            (.165, .32, .237, .022), (.052, .444, .328, .032), (.031, .458, .345, .035),
            (-.082, .458, .345, .035)], ivory)
    fascia("Cabinet seam", 0, .358, [(-.081, .452, .339, .033), (-.09, .452, .339, .033)], ink)
    fascia("Moulded bezel", 0, .358, [(-.088, .464, .352, .035), (-.16, .464, .352, .035),
            (-.17, .454, .342, .032), (-.174, .44, .328, .029),
            (-.174, .389, .27, .021), (-.163, .373, .253, .019)], ivory, False)
    fascia("Screen gasket", 0, .358, [(-.164, .374, .255, .019), (-.165, .355, .238, .018),
            (-.145, .349, .229, .017)], ink, False)
    glass()
    for side in (-1, 1):
        for i in range(10):
            trim("Exhaust slot", (side * .229, -.066 + i * .011, .427), (.002, .005, .105), ink)
    for x in (.128, .166):
        rod("Trim dial", (x, -.169, .212), (x, -.181, .212), .012, ink, 12)
        trim("Dial index", (x, -.182, .217), (.002, .002, .006), ivory)
    trim("Badge", (-.136, -.175, .21), (.083, .003, .017), enamel)
    for i in range(3):
        trim("Stepped mark", (-.167 + i*.006, -.177, .21), (.003, .002, .006 + i*.003), brass)
    for x in (-.169, .169):
        sweep("Power and data", [(x, .304, .079), (x, .339, .08), (x, .35, .139),
              (x*.65, .362, .24), (x*.53, .349, .32), (x*.5, .30, .326)], .006, ink)
    trim("Rear socket", (0, .305, .33), (.213, .012, .041), ink)
    sweep("Keyboard lead", [(-.204, -.201, .023), (-.25, -.178, .012), (-.284, -.158, .012),
          (-.29, -.095, .012), (-.27, -.082, .062)], .004, ink)
    box("Keyboard tray", (0, -.287, .017), (.505, .185, .034), ivory, .007)
    trim("Key bed", (0, -.287, .035), (.48, .154, .004), ink)
    keyboard()


def keyboard():
    paper = np.full((180, 512, 3), (193, 185, 161), dtype='f')
    labels, vertices, faces = [], [], []
    def key(x, y, span, text):
        x += span * .0115
        px, py = round((x+.256)*1000), round((y+.377)*1000)
        if span != 1 and text:
            half = round(span*11.5)
            paper[py-14:py+14, px-half:px+half] = (72, 93, 85)
        if text:
            labels.append((px, py, min(15, 31*span/len(text)), text))
        start = len(vertices)
        for inset, z in ((.001, .036), (.0026, .049)):
            for u, v in ((-1,-1),(1,-1),(1,1),(-1,1)):
                vertices.append((x + u*(span*.0115-inset), y + v*(.013-inset), z))
        for j in range(4):
            a, b = start+j, start+(j+1)%4
            faces.append((a, b, b+4, a+4))
        faces.append(tuple(range(start+4, start+8)))

    for row, (spans, letters, keypad) in enumerate((
        ([2,2,7,2,2], ("УПР", "АЛТ", "", "АЛТ", "УПР"), "0.,="),
        ([2]+[1]*11+[2], ("СДВ", *"ЯЧСМИТЬБЮ./", "СДВ"), "123+"),
        ([1.75]+[1]*11+[2.25], ("РЕГ", *"ФЫВАПРОЛДЖЭ", "ВВОД"), "456-"),
        ([1.5]+[1]*12+[1.5], ("ТАБ", *"ЙЦУКЕНГШЩЗХЪ", "/"), "789*"),
        ([1]*13+[2], (*"Ё1234567890-=", "<-"), ("F1", "F2", "F3", "/")),
    )):
        x, y = -.233, -.346 + row*.029
        for span, text in zip(spans, letters, strict=True):
            key(x, y, span, text)
            x += span * .023
        for i, text in enumerate(keypad):
            key(.132 + i*.024, y, 1, text)
    mat = printed("Keycaps", paper, labels)
    mesh = shop.mesh_object("Sculpted keycaps", vertices, faces, mat).data
    uv = mesh.uv_layers.new()
    for corner in mesh.loops:
        x, y, _ = vertices[corner.vertex_index]
        uv.data[corner.index].uv = ((x+.256)/.512, (y+.377)/.18)


def desk():
    box("Rolled worktop", (0, 0, .733), (1.8, .85, .044), ink, .009)
    box("Laminate top", (0, 0, .757), (1.795, .844, .026), ivory, .008)
    trim("Front edging", (0, -.426, .732), (1.76, .004, .012), steel)
    box("Modesty panel", (0, .338, .505), (1.54, .038, .378), enamel, .006)
    trim("Cable trough", (0, .304, .346), (1.50, .106, .034), ink)
    for y in (-.338, .338):
        box("Folded end post", (.801, y, .372), (.063, .066, .68), enamel, .006)
        trim("Adjustable foot", (.801, y, .017), (.073, .076, .034), ink)
    box("End stretcher", (.801, 0, .099), (.061, .66, .047), enamel, .005)
    trim("Apron", (0, -.337, .665), (1.61, .041, .097), enamel)
    box("Plinth", (-.605, 0, .044), (.412, .674, .088), ink, .008)
    box("Pedestal", (-.605, .012, .394), (.472, .745, .635), enamel, .009)
    drawers = (("СХЕМЫ", .238, .28), ("ЗАПИСИ", .463, .155), ("БЛАНКИ", .624, .152))
    for _, z, height in drawers:
        box("Drawer", (-.605, -.374, z), (.447, .03, height), enamel, .005)
        pull(-.605, -.39, z + height * .24, .173)
        trim("Card frame", (-.772, -.39, z), (.074, .005, .033), steel)
    cards([(name, -.772, -.393, z) for name, z, _ in drawers], .063, .024)
    for x in (.737, -.726):
        rod("Cable port", (x, .327, .768), (x, .327, .773), .042, ink, 16)
        trim("Grommet flap", (x, .319, .774), (.055, .033, .002), enamel)


def bench():
    box("Folded lip", (0, 0, 1.059), (2.4, .9, .056), steel, .009)
    box("Chemical resistant top", (0, 0, 1.088), (2.39, .892, .024), ivory, .006)
    for y in (-.372, .372):
        trim("Apron channel", (0, y, 1.017), (2.24, .067, .034), ink)
    for x in (-1.06, 1.06):
        for y in (-.35, .35):
            box("Frame", (x, y, .536), (.085, .09, .99), enamel, .006)
            box("Levelling shoe", (x, y, .03), (.12, .124, .06), ink, .005)
            for z in (.143, .912):
                rod("Coach bolt", (x, y-.044, z), (x, y-.052, z), .013, steel, 6)
        for z in (.14, .912):
            trim("End rail", (x, 0, z), (.075, .674, .069), enamel)
        for y in (-.32, .32):
            rod("Gusset", (x, y, .706), (x, y*.28, .921), .024, steel, 8)
    box("Splashback", (0, .419, 1.202), (2.4, .058, .214), enamel, .008)
    trim("Return", (0, .409, 1.305), (2.4, .08, .014), steel)
    for x in (-.91, .91):
        box("Service strip", (x, .382, 1.194), (.39, .035, .119), ivory, .006)
        for i in (-1, 0, 1):
            a = x + i * .11
            rod("Outlet recess", (a, .366, 1.194), (a, .359, 1.194), .04, ink, 16)
            rod("Insulator", (a, .36, 1.194), (a, .358, 1.194), .031, steel, 16)
            for dx in (-.012, .012):
                rod("Pin", (a+dx, .359, 1.194), (a+dx, .356, 1.194), .005, ink, 8)


def rack():
    box("Recessed foot", (0, 0, .052), (.66, .59, .104), ink)
    box("Cabinet", (0, .023, 1.055), (.748, .61, 1.94), enamel, .018)
    box("Drip cap", (0, 0, 2.024), (.78, .69, .052), steel)
    trim("Rack well", (0, -.29, 1.054), (.68, .04, 1.91), ink)
    for side in (-1, 1):
        x = side * .348
        box("Stile", (x, -.309, 1.053), (.055, .084, 1.906), enamel, .009)
        trim("Edge bead", (x, -.352, 1.06), (.012, .005, 1.865), steel)
        trim("Rear hinge", (side*.321, .331, 1.04), (.016, .014, 1.776), ink)
        for i in range(9):
            trim("Chimney slot", (side*.374, .003, 1.74 + .021*i), (.002, .38, .009), ink)
    box("Back plate", (0, .332, 1.04), (.624, .015, 1.77), enamel, .006)
    for z, h in ((.413, .588), (.89, .346), (1.235, .312), (1.583, .351), (1.88, .209)):
        box("Service drawer", (0, -.316, z), (.626, .023, h), enamel, .004)
        for side in (-1, 1):
            x = side * .284
            for sign in (-1, 1):
                rod("Fastener", (x, -.327, z+sign*(h/2-.024)), (x, -.335, z+sign*(h/2-.024)), .009, steel, 6)
    pull(0, -.329, .607, .255)
    for i in range(10):
        trim("Filter louvre", (0, -.331, .219 + i*.031), (.481, .023, .012), ink).rotation_euler.x = -.32
    for x, angle, unit in ((-.14, .36, "V"), (.14, -.54, "A")):
        fascia("Meter frame", x, 1.602, [(-.327, .257, .211, .02), (-.356, .246, .20, .018)], ink)
        fascia("Scale", x, 1.614, [(-.355, .218, .147, .01), (-.359, .216, .146, .01)], ivory)
        for i in range(-8, 9):
            a = i * .096
            trim("Division", (x + .124*sin(a), -.361, 1.54+.124*cos(a)),
                 (.003, .002, .019 if i % 4 == 0 else .01), ink if i < 6 else brass).rotation_euler.y = a
        trim("Needle", (x + .06*sin(angle), -.363, 1.54+.06*cos(angle)),
             (.004, .002, .119), ink).rotation_euler.y = angle
        rod("Needle bearing", (x, -.357, 1.54), (x, -.365, 1.54), .018, ink, 16)
        shop.label(unit, (x, -.362, 1.594), .031, ink)
    for x, mark in ((-.186, "I"), (0, "II"), (.186, "III")):
        for r, y, mat in ((.071, -.337, steel), (.059, -.37, ink), (.043, -.374, enamel)):
            rod("Selector", (x, -.327, 1.222), (x, y, 1.222), r, mat, 16)
        trim("Index", (x, -.376, 1.256), (.007, .006, .035), ivory)
        trim("Legend", (x, -.329, 1.343), (.102, .006, .025), ivory)
        shop.label(mark, (x, -.333, 1.336), .021, ink)
    for row in range(2):
        z = .833 + row*.115
        for i in range(6):
            x = -.225 + i*.09
            rod("Jack ferrule", (x, -.327, z), (x, -.344, z), .029, brass, 12)
            rod("Socket", (x, -.343, z), (x, -.348, z), .018, ink, 10)
    for x, end, sag, mat in ((-.225, .045, .622, ink), (-.135, .225, .698, brass)):
        sweep("Patch cord", [(x, -.344, .948), (x, -.415, .948), (x, -.435, .923),
              (x+.023, -.451, sag+.045), (x+.066, -.475, sag), (end-.066, -.475, sag),
              (end-.016, -.445, sag+.042), (end, -.427, .821), (end, -.403, .833),
              (end, -.346, .833)], .009, mat)
    trim("Asset label", (0, -.332, 1.877), (.505, .015, .122), ivory)
    cards([("КОНТРОЛЬ  AC-12", 0, -.341, 1.877)], .488, .104)


def floor(tread):
    # One repeated 2.4 m sheet. Groove, tread, fasteners and wear share a periodic height field.
    edge = 512
    y, x = np.mgrid[:edge, :edge] + .5
    rng = np.random.default_rng(173)
    grain = rng.normal(0, 1, (edge, edge))
    def noise(count):
        def weights(a):
            a = a * count / edge
            return a.astype(int), a % 1
        i, u = weights(x)
        j, v = weights(y)
        values = rng.normal(size=(count, count))
        return sum(values[(j+b)%count, (i+a)%count] * s * t
                   for a, s in enumerate((1-u, u)) for b, t in enumerate((1-v, v)))
    wear = noise(8) * .046 + noise(38) * .027 + noise(128) * .019
    step = 256 if tread else 128
    dx, dy = abs((x + step/2) % step - step/2), abs((y + step/2) % step - step/2)
    joint = np.minimum(dx, dy)
    if tread:
        # Alternating pressed cleats leave a smooth rim around the countersunk screws.
        a, b = (x + y) % 32 - 16, (x - y) % 32 - 16
        pattern = np.maximum(1 - abs(a)/12 - abs(b)/3.5,
                             1 - (16-abs(b))/12 - (16-abs(a))/3.5)
        rib = np.clip(pattern * 2, 0, 1) * (joint > 18)
        radius = np.hypot(dx-11, dy-11)
        hole = (radius < 5) & ((radius > 3.7) | (abs(dx-dy) < 1))
        height = rib * 1.4 - hole * 1.1
        tone = 1 + rib * .23 - hole * .61 + wear * 1.65 + grain * .043
        base = (100, 107, 107)
        mat = shop.material("Checker plate", (1, 1, 1), .46, .62)
    else:
        height = wear * .18
        shade = rng.normal(0, .032, (4, 4))[y.astype(int)//128, x.astype(int)//128]
        tone = 1 + wear + shade + grain * .023 - .09 * np.exp(-joint / 6)
        base = (159, 160, 148)
        mat = shop.material("Vitrified tile", (1, 1, 1), .51)
    tone *= np.clip(.36 + (joint - .5) * .49, .32, 1)
    height -= 1.35 * np.clip(1 - joint / 2.7, 0, 1)
    slopes = [(np.roll(height, 1, axis) - np.roll(height, -1, axis)) / 2 for axis in (1, 0)]
    normal = np.stack([*slopes, np.ones_like(height)], axis=2)
    normal /= np.linalg.norm(normal, axis=2)[:, :, None]
    for is_normal, rgb in ((False, tone[:, :, None] * np.array(base) / 255), (True, normal * .5 + .5)):
        image = bpy.data.images.new("Pressing" if is_normal else "Finish", edge, edge, alpha=False)
        if is_normal:
            image.colorspace_settings.name = "Non-Color"
        pixels = np.ones((edge, edge, 4), dtype='f')
        pixels[:, :, :3] = rgb
        image.pixels.foreach_set(pixels.ravel())
        image_node(mat, image, is_normal)
    mat["uv_metres"] = 2.4
    shop.mesh_object("Wearing surface", [(-1.2, -1.2, .004), (1.2, -1.2, .004),
                     (1.2, 1.2, .004), (-1.2, 1.2, .004)], [(0, 1, 2, 3)], mat)


def wall(hatch):
    trim("Expansion backing", (0, -.009, 1.8), (2.4, .018, 3.6), ink)
    for x in (-.6, .6):
        for z, h, mat in ((.694, 1.378, enamel), (1.995, 1.18, ivory), (3.094, .996, ivory)):
            facing(x, z, 1.19, h, mat)
        for dx in (-.482, .482):
            for z in (1.512, 2.48, 2.71):
                shop.mesh_object("Tie hole", [(x+dx+.017*cos(i*pi/4), -.045, z+.017*sin(i*pi/4))
                                  for i in range(8)], [tuple(range(8))], ink)
    trim("Curb", (0, -.046, .101), (2.4, .049, .202), ink)
    trim("Curb flashing", (0, -.059, .204), (2.4, .032, .021), enamel)
    trim("Rub rail", (0, -.049, 1.376), (2.4, .047, .074), ink)
    trim("Enamel inlay", (0, -.073, 1.377), (2.4, .004, .023), enamel)
    trim("Beam seat", (0, -.062, 3.478), (2.4, .059, .239), enamel)
    trim("Lower flange", (0, -.076, 3.363), (2.4, .078, .031), ink)
    if not hatch:
        return
    box("Inspection surround", (0, -.086, 1.69), (1.41, .082, 2.376), ink, .014)
    box("Flanged rim", (0, -.129, 1.69), (1.361, .035, 2.325), steel, .006)
    trim("Seal", (0, -.148, 1.69), (1.286, .012, 2.255), ink)
    box("Access door", (0, -.161, 1.46), (1.238, .049, 1.733), enamel, .01)
    trim("Filter face", (0, -.159, 2.573), (1.227, .029, .411), ink)
    for i in range(8):
        trim("Vent blade", (0, -.195, 2.392 + i*.05), (1.213, .053, .022), steel).rotation_euler.x = .43
    for z in (.806, 1.472, 2.115):
        rod("Hinge", (-.614, -.19, z-.08), (-.614, -.19, z+.08), .031, steel, 10)
        trim("Leaf", (-.552, -.189, z), (.11, .017, .11), steel)
    for x in (-.355, -.305, .305, .355):
        trim("Pressed stiffener", (x, -.192, 1.418), (.025, .017, 1.36), enamel)
    for z in (1.12, 1.42):
        rod("Latch rose", (.495, -.182, z), (.495, -.212, z), .056, ink, 16)
    sweep("Latch", [(.495, -.208, 1.12), (.495, -.267, 1.12), (.495, -.292, 1.146),
          (.495, -.292, 1.394), (.495, -.267, 1.42), (.495, -.208, 1.42)], .019, steel)
    trim("Filter tag", (0, -.191, 2.065), (.41, .02, .154), ivory)
    cards([("ФИЛЬТР 06", 0, -.203, 2.065)], .389, .13)
    for i in range(3):
        trim("Safety stripe", (0, -.187, .745 + i*.041), (.536, .005, .023), brass)


def ceiling():
    trim("Shadow gap", (0, 0, -.009), (2.4, 2.4, .018), ink)
    for x in (-.6, .6):
        for y in (-.6, .6):
            facing(x, y, 1.185, 1.185, ivory, overhead=True)
    for x in (-.694, -.269):
        trim("Tray stringer", (x, 0, -.238), (.029, 2.4, .106), enamel)
        for y in (-.804, .804):
            trim("Ceiling lug", (x, y, -.064), (.139, .088, .033), steel)
            trim("Drop rod", (x, y, -.157), (.018, .021, .173), steel)
    for i in range(8):
        trim("Cross tie", (-.482, -1.05 + i*.3, -.272), (.424, .056, .025), steel)
    for i, r in enumerate((.041, .035, .025, .043)):
        x = -.625 + .094*i
        rod("Feeder", (x, -1.2, r-.259), (x, 1.2, r-.259), r, ink if i != 2 else enamel, 10)
    for y in (-.804, .804):
        trim("Tie bar", (-.481, y, -.299), (.489, .069, .026), enamel)
    trim("Beam", (.981, 0, -.104), (.09, 2.4, .119), enamel)
    trim("Beam flange", (.981, 0, -.169), (.184, 2.4, .027), steel)


def light():
    diffuser = shop.material("Opal tube", (.74, .8, .73), .32)
    shader = diffuser.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Emission Color"].default_value = (.78, .9, .79, 1)
    shader.inputs["Emission Strength"].default_value = .85
    for x in (-.506, .506):
        trim("Ceiling bracket", (x, 0, -.036), (.157, .13, .072), enamel)
        rod("Suspension", (x, 0, -.253), (x, 0, -.071), .012, steel, 10)
    box("Ballast housing", (0, 0, -.276), (1.385, .212, .081), enamel, .009)
    for side in (-1, 1):
        trim("Reflector", (0, side*.125, -.319), (1.352, .132, .014), ivory).rotation_euler.x = -side*.54
        trim("Rolled edge", (0, side*.18, -.356), (1.36, .025, .031), enamel)
        trim("End cap", (side*.66, 0, -.339), (.045, .35, .126), enamel)
        for y in (-.071, .071):
            trim("Socket", (side*.617, y, -.349), (.049, .072, .091), ink)
    for y in (-.071, .071):
        rod("Tube", (-.595, y, -.365), (.595, y, -.365), .026, diffuser, 12)
    for x in (-.483, .483):
        sweep("Guard", [(x,-.18,-.361), (x,-.15,-.406), (x,-.127,-.417),
                        (x,.127,-.417), (x,.15,-.406), (x,.18,-.361)], .006, steel)


models = {"crt": terminal, "desk": desk, "bench": bench, "rack": rack,
          "tile": lambda: floor(False), "tread": lambda: floor(True),
          "wall": lambda: wall(False), "hatch": lambda: wall(True),
          "ceiling": ceiling, "light": light}
for key, build in models.items():
    name = "station_" + key
    if shop.SELECTED and name not in shop.SELECTED:
        continue
    bpy.ops.wm.read_factory_settings(use_empty=True)
    enamel, ink, ivory, steel, brass = (bpy.data.materials.new(s) for s in
                                       ("Enamel", "Phenolic", "Ivory", "Steel", "Brass"))
    build()
    if key not in ("tile", "tread"):
        pack_finishes(key in ("wall", "hatch", "ceiling"))
    shop.export(name)
    triangles = sum(len(obj.data.polygons) for obj in bpy.context.scene.objects if obj.type == "MESH")
    assert 0 < triangles < 6000, (name, triangles)
    print(name, triangles, "triangles")
