"""Generate Sluice Gallery's opaque mechanical pressure indicator in Blender."""
import importlib.util
from math import cos, radians, sin, tau
from pathlib import Path

import bpy

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("workshop", ROOT / "scripts/export-pressure-transfer-glb.py")
workshop = importlib.util.module_from_spec(spec)
spec.loader.exec_module(workshop)


def gauge():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    m = workshop.material
    petrol = m("Hammered petrol enamel", (.052, .141, .153), .40, .32)
    iron = m("Graphite cast iron", (.042, .054, .052), .48, .55)
    brass = m("Warm machined brass", (.51, .326, .125), .33, .72)
    ivory = m("Aged ceramic dial", (.78, .716, .549), .69)
    black = m("Carbon dial print", (.019, .026, .024), .69)
    oxide = m("Vermilion reference index", (.49, .067, .031), .55)
    aqua = m("Blue-green instrument paint", (.058, .295, .272), .52)
    # Runtime local +Z faces the room. No glass, emissive lights, live states or interaction cues.
    def xyz(p):
        return (p[0], -p[2], p[1])

    def rod(name, a, b, r, mat, n=16):
        return workshop.rod(name, xyz(a), xyz(b), r, mat, n)

    def disc(name, x, y, z0, z1, r, mat, n=36):
        return rod(name, (x, y, z0), (x, y, z1), r, mat, n)

    def front(name, points, z, mat):
        return workshop.mesh_object(name, [xyz((x, y, z)) for x, y in points],
                                    [tuple(range(len(points)))], mat)

    def line(name, pts, z, width, mat):
        return workshop.surface_crack(name, [(x, y, z) for x, y in pts], (0, 0, 1), width, mat)

    def cast_plate(name, outline, rear, face, mat):
        # Counter-clockwise outline, extruded in the native outward direction.
        n = len(outline)
        vertices = [xyz((x, y, z)) for z in (rear, face) for x, y in outline]
        faces = [tuple(reversed(range(n))), tuple(range(n, 2*n))]
        faces += [(i, (i+1)%n, (i+1)%n+n, i+n) for i in range(n)]
        return workshop.mesh_object(name, vertices, faces, mat)

    case = [(-.400,-.136),(-.302,-.239),(.353,-.239),(.415,-.177),
            (.415,.235),(.372,.278),(-.302,.278),(-.400,.178)]
    cast_plate("Gasketed rear flange", [(1.025*x,1.025*y) for x,y in case], -.085,-.055, iron)
    cast_plate("Cast receiver enclosure", case, -.057,.008, petrol)

    cx, cy = -.116, .025
    def polar(angle, r):
        a = radians(angle)
        return (cx + r*cos(a), cy + r*sin(a))

    def collar(name, profile, mat):
        n = 48
        vs = [xyz((cx+r*cos(tau*i/n), cy+r*sin(tau*i/n), z)) for i in range(n) for r,z in profile]
        faces = [(i*len(profile)+j, (i+1)%n*len(profile)+j, (i+1)%n*len(profile)+j+1, i*len(profile)+j+1)
                 for i in range(n) for j in range(len(profile)-1)]
        return workshop.mesh_object(name, vs, faces, mat)

    collar("Drawn steel bezel", [(.226,.004),(.236,.023),(.236,.052),(.229,.071),(.220,.076),(.216,.062)], iron)
    collar("Brass retaining ring", [(.228,.072),(.223,.079),(.214,.079),(.211,.061)], brass)
    disc("Ivory dial face", cx, cy,.051,.062,.214,ivory,48)
    for start, end, mat in ((215, 72, aqua), (13, -35, oxide)):
        line("Printed operating band", [polar(start+(end-start)*i/28,.178) for i in range(29)],.0631,.009,mat)
    for i in range(51):
        a = 215 - 5*i
        line("Major division" if i%5==0 else "Minor division",
             [polar(a,.195),polar(a,.171 if i%5==0 else .184)], .064, .0034 if i%5==0 else .0018, black)
    label = lambda t,x,y,z,h,mat: workshop.bay_label(t,(x,y,z),h,mat,"+z")
    for i, t in enumerate(("0","1","2","3","4","5")):
        x, y = polar(215-i*50,.148)
        label(t, x, y-.014, .065,.040,black)
    label("bar",cx,cy-.112,.065,.037,black)

    def needle(name,a,length,width,tail,z,mat):
        dx,dy = cos(radians(a)),sin(radians(a))
        def p(along,side):
            return cx+along*dx-side*dy,cy+along*dy+side*dx
        front(name,[p(-tail,-width),p(length*.76,-width*.30),p(length,0),
                    p(length*.76,width*.30),p(-tail,width)],z,mat)
    needle("Red adjustable reference hand", 39,.173,.006,.026,.067,oxide)
    needle("Measured pressure hand", 104,.173,.010,.044,.069,black)
    disc("Needle spindle washer",cx,cy,.069,.075,.020,iron,20)
    disc("Capped spindle",cx,cy,.074,.081,.013,brass,16)
    box = workshop.bay_box
    box("Metering certificate",(.255,.170,.016),(.222,.091,.014),brass,.004)

    # Typeset the legend in RelayCore's bundled Cyrillic face. Fit the actual ink
    # bounds, not the font line box, so the four stamped letters sit on the plate centre.
    caption = bpy.data.curves.new("ШЛЮЗ", "FONT")
    caption.font = bpy.data.fonts.load(str(ROOT / "assets/fonts/RobotoMono-Regular.ttf"))
    caption.body = "ШЛЮЗ"
    caption.resolution_u = 6
    caption.materials.append(black)
    stamp = bpy.data.objects.new("Engraved sluice legend", caption)
    bpy.context.collection.objects.link(stamp)
    bpy.ops.object.select_all(action="DESELECT")
    stamp.select_set(True)
    bpy.context.view_layer.objects.active = stamp
    bpy.ops.object.convert(target="MESH")
    corners = [v.co for v in stamp.data.vertices]
    xmin, xmax = min(v.x for v in corners), max(v.x for v in corners)
    ymin, ymax = min(v.y for v in corners), max(v.y for v in corners)
    scale = min(.172 / (xmax-xmin), .047 / (ymax-ymin))
    for v in corners:
        v.x = (v.x - (xmin+xmax)/2) * scale
        v.y = (v.y - (ymin+ymax)/2) * scale
    stamp.rotation_euler.x = radians(90)
    stamp.location = xyz((.255,.170,.024))
    box("Recessed takeoff diagram",(.258,-.036,.016),(.210,.251,.014),iron,.009)
    # Two clearly traced sample lines feed a differential element. These are inspection markings,
    # not pushbuttons or a second set of mission lamps.
    for sign,mat in ((-1,aqua),(1,oxide)):
        x = .255+sign*.057
        line("Impulse leg",[(x,-.103),(x,-.048),(.255+sign*.016,-.023),(.255+sign*.016,.007)],.025,.007,mat)
        label("+" if sign==1 else "-",x,-.136,.025,.042,ivory)
    line("Diaphragm capsule",[(.221,.011),(.255,.040),(.289,.011),(.255,-.018),(.221,.011)],.025,.005,ivory)
    line("Membrane",[(.228,.011),(.282,.011)],.025,.003,ivory)
    label("DP / 02",.256,.058,.025,.027,ivory)
    for x,y in ((-.348,.173),(-.347,-.135),(.366,.234),(.366,-.169)):
        disc("Flange screw",x,y,.008,.015,.013,brass,12)
        line("Screw slot",[(x-.007,y-.003),(x+.007,y+.003)],.0155,.0029,black)

    # Real connection bosses break the lower silhouette, short threaded tails face the service chase.
    for x,mat in ((-.19,aqua),(-.050,oxide)):
        rod("Impulse tube",(x,-.318,-.032),(x,-.220,-.032),.018,brass,16)
        rod("Union hex",(x,-.277,-.032),(x,-.229,-.032),.031,brass,6)
        rod("Takeoff identification ring",(x,-.300,-.032),(x,-.284,-.032),.021,mat,12)
    bpy.context.preferences.filepaths.use_file_compression = True
    workshop.OUT.mkdir(parents=True,exist_ok=True)
    workshop.export("sluice_delta_gauge")


if __name__ == "__main__":
    gauge()
