"""Generate the three-metre shaft ladder. Run in Blender, from this checkout."""
import importlib.util
from math import cos, pi, sin, tau
from pathlib import Path

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("workshop", ROOT / "scripts/export-pressure-transfer-glb.py")
workshop = importlib.util.module_from_spec(spec)
spec.loader.exec_module(workshop)


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    m = workshop.material
    frame = m("Blue graphite enamel", (.071, .123, .132), .52, .45)
    steel = m("Worn galvanised tread", (.32, .355, .355), .39, .68)
    amber = m("Landing handholds in safety ochre", (.78, .438, .035), .49, .24)
    black = m("Dark fasteners and markings", (.033, .042, .040), .57, .41)
    white = m("Ivory height marks", (.77, .716, .549), .68)
    box = workshop.bay_box
    bpy.context.preferences.filepaths.save_version = 0

    # Bake fine mottling into repeatable opaque albedo. Reuse UV0 on every part.
    np = workshop.np
    rng = np.random.default_rng(3)
    for mat, grain in ((frame, .045), (steel, .085), (amber, .035)):
        bsdf = mat.node_tree.nodes["Principled BSDF"]
        color = np.array(bsdf.inputs["Base Color"].default_value[:3])
        pixels = np.ones((128, 128, 4), dtype=np.float32)
        noise = rng.normal(size=(128, 128))
        if mat == steel:
            noise += rng.normal(size=(128, 1)) * .6
        pixels[:, :, :3] = color * (1 + grain * noise[:, :, None])
        image = bpy.data.images.new(mat.name, width=128, height=128, alpha=False)
        # Blender's byte image buffer takes sRGB values; BSDF defaults are linear.
        pixels[:, :, :3] = 1.055 * pixels[:, :, :3] ** (1 / 2.4) - .055
        image.pixels.foreach_set(pixels.ravel())
        image.pack()
        tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
        tex.image = image
        mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])


    # Runtime local +Y is up, +Z faces the climber; the mounting plane is Z=0.
    # Return sockets are the only parts that sit over the upper deck (Y=3.00).
    def xyz(p):
        return (p[0], -p[2], p[1])

    def rod(name, a, b, r, mat, sides=10):
        return workshop.rod(name, xyz(a), xyz(b), r, mat, sides)

    def extrusion(name, section, offset0, offset1, locate, mat):
        # section CCW when viewed from positive extrusion axis.
        n = len(section)
        vertices = [xyz(locate(a,b,offset)) for offset in (offset0,offset1) for a,b in section]
        faces = [tuple(reversed(range(n))),tuple(range(n,2*n))]
        faces.extend((i,(i+1)%n,(i+1)%n+n,i+n) for i in range(n))
        return workshop.mesh_object(name,vertices,faces,mat)

    # Roll-formed channels have a genuinely open outer groove rather than solid rectangular stiles.
    section = [(-.030,-.035),(.030,-.035),(.030,-.026),(-.019,-.026),
               (-.019,.026),(.030,.026),(.030,.035),(-.030,.035)]
    wall_pad = [(-.042,-.075),(.042,-.075),(.052,-.064),(.052,.064),
                (.042,.075),(-.042,.075),(-.052,.064),(-.052,-.064)]
    # The extruded (Y,Z) tread has three rounded-over, real anti-slip lands along its length.
    tread = [(-.019,-.035),(.009,-.038),(.018,-.033),(.018,-.027),
             (.012,-.024),(.012,-.007),(.019,-.004),(.019,.003),
             (.012,.006),(.012,.022),(.018,.025),(.018,.032),
             (.009,.039),(-.012,.037),(-.021,.025),(-.021,-.024)]
    for i in range(10):
        center = .30*(i+1)-.019
        extrusion("Ribbed rung %02d" % (i+1),tread,-.303,.303,
                  lambda y,z,x:(x,center+y,.174+z),amber if i==9 else steel)

        # Tread seats are welded to the inner webs of the channels.
        for side in (-1, 1):
            box("Welded tread seat",(side*.289,center-.026,.174),(.028,.010,.073),frame,0)
            extrusion("Seat fillet",[(0,0),(0,.012),(.012,.012)],.139,.209,
                      lambda x,y,z:(side*(.303-x),center-.043+y,z),steel)
        box("Abrasive insert",(0,center+.0145,.158),(.49,.005,.014),black,0)

    def hoop(name,path,mat):
        # Parallel frames keep the round bend continuous at its crown without a twisting seam.
        n = 12
        points = [Vector(p) for p in path]
        vs=[]
        for i,p in enumerate(points):
            tangent=(points[min(i+1,len(points)-1)]-points[max(i-1,0)]).normalized()
            u=(Vector((1,0,0))-tangent*tangent.x).normalized()
            v=tangent.cross(u)
            vs.extend(xyz(p+.024*(u*cos(tau*j/n)+v*sin(tau*j/n))) for j in range(n))
        faces=[(i*n+j,i*n+(j+1)%n,(i+1)*n+(j+1)%n,(i+1)*n+j)
               for i in range(len(points)-1) for j in range(n)]
        faces.extend((tuple(reversed(range(n))),tuple(range(len(vs)-n,len(vs)))))
        obj=workshop.mesh_object(name,vs,faces,mat)
        for f in obj.data.polygons[:-2]:
            f.use_smooth=True

    for side in (-1,1):
        rail = .333*side
        profile = [(side*x,z) for x,z in section]
        # With +Y as the extrusion axis, map the 2-D outline to (Z,X).
        profile = [(z,x) for x,z in (profile if side==-1 else reversed(profile))]
        extrusion("Channel stringer",profile,.018,3.012,
                  lambda z,x,y:(rail+x,y,.174+z),frame)
        box("Floor shoe",(rail,.010,.143),(.108,.020,.165),black,0)
        rod("Floor shoe bolt",(rail,.02,.088),(rail,.030,.088),.014,steel,6)
        for y in (.39,1.56,2.73):
            extrusion("Clipped backing plate",wall_pad,0,.012,
                      lambda x,dy,z:(rail+x,y+dy,z),frame)
            box("Wall stand-off",(rail,y,.0755),(.042,.046,.127),frame,0)
            extrusion("Pressed triangular gusset",[(-.062,.012),(-.023,.139),(-.023,.012)][::-1],
                      rail-.008,rail+.008,lambda dy,z,x:(x,y+dy,z),steel)
            for dy in (-.052,.052):
                rod("Hex wall bolt",(rail,y+dy,.012),(rail,y+dy,.022),.013,black,6)

        # The handholds flare outboard, leaving the exit between them entirely open.
        out = side*.383
        arc = [(out,3.533+.194*sin(pi*j/12),-.020+.194*cos(pi*j/12)) for j in range(13)]
        path=[(rail,3.061,.174),(rail,3.078,.174),
              (side*.373,3.181,.174),(out,3.229,.174)] + arc + [(out,3.066,-.214)]
        box("Stringer cap",(rail,3.019,.174),(.068,.014,.078),frame,0)
        rod("Flared grip socket",(rail,3.026,.174),(rail,3.061,.174),.031,steel,12)
        hoop("Rolled walk-through return",path,amber)
        for y in (3.276,3.329):
            rod("Grip recognition band",(out,y,.174),(out,y+.022,.174),.0255,black,12)
        rod("Deck collar",(out,3.022,-.214),(out,3.066,-.214),.034,frame,12)
        box("Deck sole plate",(out,3.011,-.214),(.110,.022,.132),steel,0)
        for dz in (-.044,.044):
            rod("Deck anchoring head",(out,3.022,-.214+dz),(out,3.029,-.214+dz),.010,black,6)

    # Visible as equipment lettering, not an instruction to press a key.
    box("Register backing",(-.337,1.66,.213),(.194,.101,.008),frame,0)
    box("Asset register plaque",(-.337,1.66,.2215),(.182,.089,.009),amber,.002)
    curve=bpy.data.curves.new("Asset register", "FONT")
    curve.font=bpy.data.fonts.load(str(ROOT / "assets/fonts/RobotoMono-Regular.ttf"))
    curve.body="Л-03"
    curve.align_x="CENTER"
    curve.size=.082
    curve.resolution_u=4
    obj=bpy.data.objects.new("Ladder register number",curve)
    bpy.context.collection.objects.link(obj)
    curve.materials.append(black)
    obj.rotation_euler.x=pi/2
    obj.location=xyz((-.337,1.636,.2265))
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active=obj
    bpy.ops.object.convert(target="MESH")
    for x in (-.417,-.257):
        rod("Register rivet",(x,1.66,.226),(x,1.66,.230),.004,steel,8)
    # Light index marks identify the last two rungs in dim conditions.
    for y in (2.38,2.68):
        for x in (-.333,.333):
            box("Height band",(x,y,.210),(.055,.014,.002),white,0)
    # A single sealed pilot strip sits behind the highest rung, on the face of the deck.
    # This material lights the three lenses; the level owns one gentle local light for the spill.
    pilot = m("Steady red landing LEDs", (.29,.011,.006), .32)
    pilot.node_tree.nodes["Principled BSDF"].inputs["Emission Color"].default_value = (.70,.010,.005,1)
    pilot.node_tree.nodes["Principled BSDF"].inputs["Emission Strength"].default_value = 1.0
    box("Upper landing indicator housing",(0,2.86,.0215),(.213,.048,.043),frame,.004)
    box("Recessed lamp face",(0,2.86,.046),(.200,.036,.006),black,0)
    for x in (-.064,0,.064):
        rod("Lamp bezel",(x,2.86,.049),(x,2.86,.051),.0105,steel,12)
        n=10
        profile=[(.00725,.051),(.0064,.055),(.0038,.058)]
        vertices=[xyz((x+r*cos(tau*j/n),2.86+r*sin(tau*j/n),z))
                  for r,z in profile for j in range(n)]
        faces=[(i*n+j,i*n+(j+1)%n,(i+1)*n+(j+1)%n,(i+1)*n+j)
               for i in range(len(profile)-1) for j in range(n)]
        faces.append(tuple(range(len(vertices)-n,len(vertices))))
        lens=workshop.mesh_object("Red sealed indicator lens",vertices,faces,pilot)
        for f in lens.data.polygons[:-1]:
            f.use_smooth=True
    bpy.context.preferences.filepaths.use_file_compression=True
    workshop.OUT.mkdir(parents=True,exist_ok=True)
    workshop.export("service_shaft_ladder")


if __name__ == "__main__":
    build()
