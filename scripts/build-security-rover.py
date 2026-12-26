"""Build the security rover's triangulated OBJ; metres, Y up, front +Z."""
from pathlib import Path
import math
from security_obj import write_mesh as write_obj

vertices = []
AXLE_HEIGHT = .20

def project_atlas(mesh):
    # Keep a common texel scale across the lens fan, shell and animated parts.
    result = []
    for point, tile, normal in mesh:
        axis = max(range(3), key=lambda a: abs(normal[a]))
        u, v = ((1, 2), (0, 2), (0, 1))[axis]
        local = (point[0], point[1] - .475, point[2])
        uv = ((tile % 2)*.5 + .25 + local[u]*.38, (1-tile//2)*.5 + .25 + local[v]*.38)
        assert all(.04 < value % .5 < .46 for value in uv)
        result.append((point, uv, normal))
    return result

def triangle(a, b, c, tile):
    ab = [b[i] - a[i] for i in range(3)]
    ac = [c[i] - a[i] for i in range(3)]
    n = [ab[1]*ac[2]-ab[2]*ac[1], ab[2]*ac[0]-ab[0]*ac[2], ab[0]*ac[1]-ab[1]*ac[0]]
    length = math.sqrt(sum(x*x for x in n))
    n = [x/length for x in n]
    for p in (a, b, c):
        vertices.append((p, tile, n))

def quad(a,b,c,d,tile):
    triangle(a,b,c,tile)
    triangle(a,c,d,tile)

def shell(rings, tile, cap_top=True):
    # Octagonal cross sections create a bevelled, sloping shell.
    pattern = [(-1,-.65),(-.65,-1),(.65,-1),(1,-.65),(1,.65),(.65,1),(-.65,1),(-1,.65)]
    points = [[(x*w,y,z*l+offset) for x,z in pattern] for y,w,l,offset in rings]
    for lower, upper in zip(points,points[1:]):
        for i in range(8):
            j=(i+1)%8
            quad(lower[i],upper[i],upper[j],lower[j],tile)
    for i in range(1,7):
        triangle(points[0][0],points[0][i],points[0][i+1],tile)
        if cap_top:
            triangle(points[-1][0],points[-1][i+1],points[-1][i],tile)

def wheel(x,z):
    rings=[]
    sides = 16
    for dx,r in [(-.085,.15),(-.06,.191),(.06,.191),(.085,.15)]:
        rings.append([(x+dx,AXLE_HEIGHT+math.sin(i*math.tau/sides)*r,z+math.cos(i*math.tau/sides)*r) for i in range(sides)])
    for a,b in zip(rings,rings[1:]):
        for i in range(sides):
            j=(i+1)%sides
            quad(a[i],b[i],b[j],a[j],1)
    for k in [0,-1]:
        center=(rings[k][0][0],AXLE_HEIGHT,z)
        for i in range(sides):
            a,b=rings[k][i],rings[k][(i+1)%sides]
            triangle(center,a,b,1) if k==0 else triangle(center,b,a,1)
    for i in range(sides):
        angle=i*math.tau/sides
        # The inner tread face is buried in the tyre. Its outer corners roll at 0.20 m.
        hardware_box((x,AXLE_HEIGHT+.191*math.cos(angle),z+.191*math.sin(angle)),
                     (.119,.016,.040),1,angle,open_base=True)

def hardware_box(center,size,tile,angle=0,*,open_base=False):
    points=[]
    for x,y,z in [(-1,-1,-1),(1,-1,-1),(1,1,-1),(-1,1,-1),
                  (-1,-1,1),(1,-1,1),(1,1,1),(-1,1,1)]:
        x,y,z=x*size[0]/2,y*size[1]/2,z*size[2]/2
        points.append((center[0]+x,center[1]+y*math.cos(angle)-z*math.sin(angle),
                       center[2]+y*math.sin(angle)+z*math.cos(angle)))
    if not open_base:
        quad(points[0],points[1],points[5],points[4],tile)
    for face in [(0,3,2,1),(4,5,6,7),(3,7,6,2),(0,4,7,3),(1,2,6,5)]:
        quad(*(points[i] for i in face),tile)

def hardware_cylinder(a,b,radius,tile,sides=12):
    direction=[b[i]-a[i] for i in range(3)]
    length=math.sqrt(sum(x*x for x in direction));direction=[x/length for x in direction]
    reference=(0,1,0) if abs(direction[1])<.9 else (1,0,0)
    tangent=[direction[1]*reference[2]-direction[2]*reference[1],
             direction[2]*reference[0]-direction[0]*reference[2],
             direction[0]*reference[1]-direction[1]*reference[0]]
    length=math.sqrt(sum(x*x for x in tangent));tangent=[x/length for x in tangent]
    bitangent=[direction[1]*tangent[2]-direction[2]*tangent[1],
               direction[2]*tangent[0]-direction[0]*tangent[2],
               direction[0]*tangent[1]-direction[1]*tangent[0]]
    rings=[[(p[axis]+radius*(math.cos(i*math.tau/sides)*tangent[axis]
                          +math.sin(i*math.tau/sides)*bitangent[axis]))
            for axis in range(3)] for p in (a,b) for i in range(sides)]
    for i in range(sides):
        j=(i+1)%sides
        quad(rings[i],rings[j],rings[sides+j],rings[sides+i],tile)
        # The first end is seated in the adjoining housing.
        triangle(b,rings[sides+i],rings[sides+j],tile)


shell([(.16,.19,.27,0),(.22,.224,.366,0),(.41,.224,.39,0)],1)
shell([(.4,.315,.38,0),(.436,.371,.414,0),(.49,.371,.414,0),(.59,.271,.309,-.035)],0)
shell([(.48,.373,.416,0),(.501,.366,.409,0)],1)
shell([(.583,.176,.175,-.035),(.618,.165,.158,-.035)],2)
hardware_cylinder((0,.615,-.035),(0,.708,-.035),.123,1,16)
for y in (.636,.67):
    hardware_cylinder((0,y,-.035),(0,y+.012,-.035),.131,0,16)
head_start = len(vertices)
shell([(.69,.145,.14,-.017),(.73,.223,.166,-.012),(.881,.223,.166,-.012),
       (.927,.198,.14,-.019)],3)
hardware_box((0,.83,.154),(.323,.152,.023),1)
# The warning discs in WorldSceneRenderer sit 3 mm past the lens faces.
for cx in (-.092,.092):
    hardware_cylinder((cx,.83,.16),(cx,.83,.196),.071,0,16)
    hardware_cylinder((cx,.83,.194),(cx,.83,.208),.064,2,16)
    hardware_cylinder((cx,.83,.207),(cx,.83,.212),.048,1,16)
shell([(.903,.226,.213,.013),(.928,.226,.213,.013),(.95,.187,.169,-.008)],0)
for side in (-1,1):
    hardware_cylinder((side*.22,.81,-.022),(side*.24,.81,-.022),.064,1,12)
    hardware_cylinder((side*.24,.81,-.022),(side*.25,.81,-.022),.039,2,8)
for y in (.763,.792,.821,.85):
    hardware_box((0,y,-.178),(.219,.012,.006),1)
head_end = len(vertices)
# An impact shoe, sprung mounts and a grille between the wheels.
for x in (-.141,.141):
    hardware_box((x,.31,.36),(.059,.101,.063),2)
shell([(.235,.188,.025,.381),(.257,.21,.034,.383),(.342,.21,.034,.383),(.36,.18,.024,.383)],1)
for dx in (-.084, 0, .084):
    hardware_box((dx,.309,.418),(.074,.037,.004),2)
for x in (-.092,-.046,0,.046,.092):
    hardware_box((x,.4,.397),(.022,.062,.021),1)
for z in (-.22,.22):
    hardware_cylinder((-.32,AXLE_HEIGHT,z),(.32,AXLE_HEIGHT,z),.028,2)
for side in (-1,1):
    hardware_box((side*.254,.602,-.024),(.051,.041,.351),1)
    for z in (-.158,.11):
        hardware_cylinder((side*.254,.619,z),(side*.254,.631,z),.013,2,6)
    for i in range(3):
        hardware_box((side*.371,.458,-.064+i*.044),(.005,.033,.022),3)
for z in (-.299,-.257,-.215):
    hardware_box((0,.593,z),(.272,.014,.021),1)
wheel_starts = []
wheel_ends = []
for x in [-.32,.32]:
    for z in [-.22,.22]:
        wheel_starts.append(len(vertices))
        wheel(x,z)
        side=-1 if x<0 else 1
        outer=x+side*.085
        hardware_cylinder((x+side*.084,AXLE_HEIGHT,z),(outer+side*.007,AXLE_HEIGHT,z),.115,0,16)
        hardware_cylinder((outer+side*.006,AXLE_HEIGHT,z),(outer+side*.012,AXLE_HEIGHT,z),.055,2,12)
        hardware_cylinder((outer+side*.011,AXLE_HEIGHT,z),(outer+side*.014,AXLE_HEIGHT,z),.029,1,6)
        hardware_box((outer+side*.009,AXLE_HEIGHT+.083,z),(.004,.042,.014),3)
        wheel_ends.append(len(vertices))

assert all(abs(x) <= .42 and 0 <= y <= .95 and abs(z) <= .42 for (x,y,z),_,_ in vertices)

root = Path(__file__).resolve().parents[1]/'assets/models'
render_mesh = project_atlas(vertices)
write_obj(root/'security_rover.obj', render_mesh, 'security rover: own mesh')
write_obj(root/'security_rover_body.obj', render_mesh[:wheel_starts[0]], 'articulated rover body')
for index, (begin, end) in enumerate(zip(wheel_starts, wheel_ends)):
    x = -.32 if index < 2 else .32
    z = -.22 if index % 2 == 0 else .22
    mesh = [((p[0]-x, p[1]-AXLE_HEIGHT, p[2]-z), uv, n) for p, uv, n in render_mesh[begin:end]]
    write_obj(root/f'security_rover_wheel_{index}.obj', mesh, 'rover wheel, axle at origin')


live = vertices
vertices = []
# The broken upper shell exposes the drive tray instead of compressing an intact rover.
shell([(.10,.22,.27,0),(.18,.27,.32,0),(.28,.27,.32,0)],0,cap_top=False)
shell([(.17,.235,.285,0),(.19,.235,.285,0)],1)
for x in (-.14,.14):
    begin=len(vertices)
    shell([(.19,.035,.12,-.08),(.24,.035,.12,-.08)],2)
    for i in range(begin,len(vertices)):
        p,tile,n=vertices[i];vertices[i]=((p[0]+x,p[1],p[2]),tile,n)
# A peeled service cover remains attached along the rear edge.
quad((-.25,.28,-.29),(.24,.28,-.29),(.18,.37,-.08),(-.20,.32,-.03),0)
quad((-.25,.278,-.29),(-.20,.318,-.03),(.18,.368,-.08),(.24,.278,-.29),1)
for x,z in [(-.12,.02),(-.04,.05),(.05,.04),(.13,.02)]:
    for i in range(8):
        a,b=i*math.tau/8,(i+1)*math.tau/8
        quad((x+math.cos(a)*.016,.19,z+math.sin(a)*.016),
             (x+math.cos(a)*.016,.235,z+math.sin(a)*.016),
             (x+math.cos(b)*.016,.235,z+math.sin(b)*.016),
             (x+math.cos(b)*.016,.19,z+math.sin(b)*.016),2)
wreck = vertices

def broken_head(p):
    x, y, z = p
    y,z=(y-.82)*.8,(z-.02)*.8
    pitch,roll=math.radians(-25),math.radians(86)
    y,z=y*math.cos(pitch)-z*math.sin(pitch),y*math.sin(pitch)+z*math.cos(pitch)
    return (x*.75*math.cos(roll)-y*math.sin(roll)+.36,
            x*.75*math.sin(roll)+y*math.cos(roll)+.197,z-.021)

def append_part(begin, end, transform):
    for i in range(begin, end, 3):
        points = [transform(live[j][0]) for j in range(i, i+3)]
        ab = [points[1][k]-points[0][k] for k in range(3)]
        ac = [points[2][k]-points[0][k] for k in range(3)]
        normal = (ab[1]*ac[2]-ab[2]*ac[1],
                  ab[2]*ac[0]-ab[0]*ac[2],
                  ab[0]*ac[1]-ab[1]*ac[0])
        length = math.sqrt(sum(value*value for value in normal))
        for j, point in zip(range(i, i+3), points):
            wreck.append((point, live[j][1], tuple(value/length for value in normal)))

append_part(head_start, head_end, broken_head)
for index, begin in enumerate(wheel_starts):
    end = wheel_ends[index]
    if index == 3:
        append_part(begin, end, lambda p: (p[0]*.8+.09, p[1]*.85, p[2]*.8+.104))
    else:
        append_part(begin, end, lambda p: (p[0]*.8, p[1]*.90, p[2]*.8+(-.024 if index%2==0 else .024)))

for z in (-.2,.2):
    hardware_cylinder((-.26,AXLE_HEIGHT*.9,z),(.26,AXLE_HEIGHT*.9,z),.022,2)
    hardware_box((0,.225,z),(.18,.07,.085),1)
for x in (-.245,.245):
    for z in (-.26,0,.26):
        hardware_cylinder((x,.276,z),(x,.284,z),.009,2,8)
for a,b in zip([(.12,.25,.10),(.20,.29,.08),(.26,.19,.06)],
               [(.20,.29,.08),(.26,.19,.06),(.31,.11,.02)]):
    hardware_cylinder(a,b,.008,1,8)

floor_offset = .001-min(p[1] for p,_,_ in wreck)
wreck = [((p[0], p[1]+floor_offset, p[2]), tile, n) for p,tile,n in wreck]
write_obj(root/'security_rover_destroyed.obj', project_atlas(wreck), 'destroyed security rover')
