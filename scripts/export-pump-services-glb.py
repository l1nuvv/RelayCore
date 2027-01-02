"""Chapter 03: additive service equipment, with the original pump hall unchanged.

Coordinates are world metres in foundation_pump.toml. The three closed perimeter
banks match its authored solid boxes; the open vent drains, instrument plates and
overhead services are small details on the existing structures.
"""
from pathlib import Path
from math import sin, cos, pi, tau
import importlib.util
import bpy
import tomllib

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("transfer", ROOT / "scripts/export-pressure-transfer-glb.py")
h = importlib.util.module_from_spec(spec)
spec.loader.exec_module(h)
B, T = h.bay_box, h.bay_label

def rod(name,a,b,r,mat,sides=20):
    return h.rod(name,(a[0],-a[2],a[1]),(b[0],-b[2],b[1]),r,mat,sides)

def pipe(name,points,r,mat,sides=20):
    return h.sweep(name,[(x,-z,y) for x,y,z in points],r,mat,sides)

def finish(name, rgb, rough, metallic=0, texture=None, metres=.75):
    mat=h.material(name,rgb,rough,metallic)
    if texture:
        root=ROOT/'content/graphics/foundation_intake'
        bsdf=mat.node_tree.nodes.get('Principled BSDF')
        for suffix, target in (('', 'Base Color'),('_normal','Normal')):
            img=bpy.data.images.load(str(root/(texture+suffix+'.png')),check_existing=True)
            img.pack()
            tex=mat.node_tree.nodes.new('ShaderNodeTexImage');tex.image=img
            if suffix:
                img.colorspace_settings.name='Non-Color'
                n=mat.node_tree.nodes.new('ShaderNodeNormalMap')
                mat.node_tree.links.new(tex.outputs['Color'],n.inputs['Color'])
                mat.node_tree.links.new(n.outputs['Normal'],bsdf.inputs[target])
            else: mat.node_tree.links.new(tex.outputs['Color'],bsdf.inputs[target])
        mat['uv_metres']=metres
    return mat

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.scene.unit_settings.system='METRIC'
steel=finish('PS rolled plate',(.37,.40,.39),.52,.62,'intake_rolled_plate',.48)
green=finish('PS sage enamel',(.24,.34,.31),.48,.24,'intake_machine_enamel',.75)
blue=finish('PS blue grey enamel',(.20,.29,.34),.55,.18)
black=finish('PS blackened stock',(.055,.067,.064),.75,.28)
ochre=finish('PS safety ochre',(.58,.38,.12),.64,.15)
ivory=finish('PS warm ivory',(.76,.73,.60),.77)
brass=finish('PS aged brass',(.43,.29,.105),.4,.74)
brown=finish('PS oxide',(.28,.155,.09),.83)
darkgreen=finish('PS inlet identification',(.10,.27,.15),.53,.1)
paper=finish('PS log paper',(.61,.58,.47),.9)
concrete=finish('PS granolithic foundation',(.37,.37,.35),.86,0,'intake_granolithic',2.4)

def tag(text,centre,w,face,mat=black,fs=.078):
    x,y,z=centre
    dims=(.028,.20,w) if face in ('+x','-x') else (w,.20,.028)
    B('Enamel ID plate',centre,dims,mat,.004)
    q={'-z':(x,y-.024,z-.018),'+z':(x,y-.024,z+.018),'+x':(x+.018,y-.024,z),'-x':(x-.018,y-.024,z)}[face]
    T(text,q,fs,ivory,face)

def screw(name,p,axis='z',r=.024,mat=steel):
    x,y,z=p;d={'x':(.013,0,0),'z':(0,0,.013),'y':(0,.013,0)}[axis]
    rod(name,(x-d[0],y-d[1],z-d[2]),(x+d[0],y+d[1],z+d[2]),r,mat,6)

def collar(name,p,axis,r,depth=.085,mat=steel,bolts=8):
    x,y,z=p
    d={'x':(depth/2,0,0),'y':(0,depth/2,0),'z':(0,0,depth/2)}[axis]
    rod(name,(x-d[0],y-d[1],z-d[2]),(x+d[0],y+d[1],z+d[2]),r,mat,36)
    for i in range(bolts):
        a=tau*i/bolts;u,v=.82*r*cos(a),.82*r*sin(a)
        pp=(x,y+u,z+v) if axis=='x' else (x+u,y,z+v) if axis=='y' else (x+u,y+v,z)
        screw('Flange bolt',pp,axis,min(.026,r*.11),black)

def arrival():
    # Tool control/shift handoff. No new task or interactable locks the route.
    B('Shift inspection locker block',(-5.27,3.25,-8.12),(1.034,2.113,2.657),green,.018)
    B('Locker toe plinth',(-5.27,2.28,-8.12),(1.047,.17,2.673),black,.009)
    B('Locker canopy',(-5.27,4.31,-8.12),(1.10,.10,2.72),steel,.01)
    for i,z in enumerate((-8.96,-8.12,-7.28),1):
        B('Folded locker door',(-4.737,3.28,z),(.040,1.78,.79),blue,.009)
        for side in (-1,1):
            B('Pressed door seam',(-4.709,3.28,z+side*.37),(.012,1.70,.022),black,.002)
        for yy in (2.65,3.96):
            for dz in (-.32,.32):
                screw('Cabinet corner screw',(-4.707,yy,z+dz),'x',.019)
        for k in range(7):
            B('Vent stamp',(-4.708,2.68+k*.044,z),(.018,.018,.50),black,.002)
        B('Recessed latch',(-4.704,3.24,z+.26),(.021,.22,.07),black,.002)
        rod('Pull handle',(-4.68,3.18,z+.26),(-4.68,3.32,z+.26),.018,steel)
        tag(('GAUGES','GASKETS','TOOLS')[i-1],(-4.70,3.91,z),.61,'+x',black,.070)
    # A visible, dry demonstration loop links the tiny pump to the existing
    # float assembly and the two real buttons; it is not a new game gate.
    rod('Demonstration motor',(-2.81,3.81,-7.72),(-2.55,3.81,-7.72),.135,blue,32)
    for x in (-2.77,-2.72,-2.67,-2.62,-2.57):
        rod('Motor fin',(x,3.81,-7.72),(x+.018,3.81,-7.72),.144,steel,28)
    rod('Demonstration volute',(-2.56,3.81,-7.72),(-2.47,3.81,-7.72),.18,green,32)
    collar('Volute cover',(-2.465,3.81,-7.72),'x',.179,.035,steel)
    pipe('Demonstration suction',[(-2.62,3.67,-7.72),(-2.62,3.62,-7.72),(-2.62,3.60,-8.20),
                                (-2.62,3.70,-8.25),(-2.62,3.83,-8.25)],.042,green)
    pipe('Demonstration casing vent',[(-2.62,3.96,-7.72),(-2.62,4.0,-7.93),
                                    (-2.48,4.0,-8),(-2.38,3.91,-8)],.025,brass)
    B('Demonstration base',(-2.66,3.621,-7.72),(.39,.075,.41),steel,.005)
    for z in (-8.26,-7.72):
        rod('Panel conduit',(-2.77,3.02,z),(-2.77,2.36,z),.026,black)
    # Work light is carried by a bracket on the locker rather than floating.
    pipe('Locker light arm',[(-4.76,4.25,-8.12),(-4.76,4.68,-8.12),
                            (-4.65,4.76,-8.12),(-4.25,4.76,-8.12)],.036,steel)
    B('Wired worklight tray',(-4.25,4.74,-8.12),(.98,.15,.29),blue,.008)

def suction_bank():
    B('Strainer enclosure', (10.96,1.05,-7.40),(1.696,2.115,3.177),green,.024)
    B('Strainer concrete base',(10.96,.14,-7.40),(1.71,.28,3.19),concrete,.009)
    B('Strainer cap',(10.96,2.13,-7.40),(1.72,.10,3.20),steel,.012)
    for j,z in enumerate((-8.44,-7.40,-6.36),1):
        B('Strainer service panel',(10.096,1.19,z),(.049,1.68,.98),blue,.012)
        for y in (.60,1.78):
            for dz in (-.42,.42):
                screw('Access plate bolt',(10.064,y,z+dz),'x',.032,black)
        rod('Cast strainer cleanout',(10.03,1.13,z),(10.07,1.13,z),.355,black,44)
        rod('Bolted blind cover',(9.972,1.13,z),(10.031,1.13,z),.309,steel,44)
        collar('Strainer cover flange',(9.950,1.13,z),'x',.317,.036,blue,10)
        rod('Threaded centre boss',(9.90,1.13,z),(9.938,1.13,z),.089,brass,24)
        for yy in (.37,.42,.47):
            B('Drain slots',(10.062,yy,z),(.015,.018,.57),black,.002)
        tag(('COARSE 01','COARSE 02','FLUSH')[j-1],(10.055,1.94,z),.76,'-x',black,.064)
        if j<3:
            # Feed comes from the underfloor well and passes through this
            # maintenance bank; pipes route down the wall, not across the stair.
            rod('Outlet neck',(10.96,2.10,z),(10.96,2.66,z),.15,green,32)
            collar('Outlet flange',(10.96,2.36,z),'y',.22,.09,steel)
            pipe('Strainer return to well',[(10.96,2.62,z),(10.96,2.79,z),
                                             (11.18,2.98,z),(11.64,2.98,z),
                                             (11.80,2.78,z),(11.80,.18,z)],.13,green if j==1 else blue,28)
            collar('Return floor socket',(11.80,.18,z),'y',.20,.12,steel)
    B('Strainer bank legend',(10.06,2.10,-7.4),(.035,.18,2.98),black)
    T('SUCTION STRAINERS',(10.033,2.075,-7.40),.108,ivory,'-x')
    for z in (-8.87,-7.4,-5.93):
        B('Mount wall bracket',(11.67,1.55,z),(.36,.14,.12),steel)
    pipe('Strainer light bracket',[(11.90,3.15,-7.4),(10.90,3.15,-7.4),
                                      (10.20,3.15,-7.4)],.036,steel)
    B('Strainer task luminaire',(10.2,3.14,-7.4),(1.11,.15,.29),blue,.008)

def rear_header():
    # The previously vacant wall at the stair head is the intake manifold's
    # service side. Large pipes stay above head clearance; the shallow access
    # covers sit against the masonry and do not consume the return flight.
    for y,col,text in ((2.76,darkgreen,"SUCTION I"),(3.43,blue,"SUCTION II")):
        pipe("Wall feed "+text,[(3.90,y,-9.78),(9.82,y,-9.78),(10.16,y,-9.62),
                              (10.16,y,-8.60),(10.55,y,-8.44 if y<3 else -7.40),
                              (10.96,2.77 if y<3 else 2.98,-8.44 if y<3 else -7.40)],.105,col,24)
        for x in (4.38,6.45,8.52,9.78):
            collar("Service coupling",(x,y,-9.78),"x",.154,.07,steel,8)
            B("Wall pipe saddle",(x,y,-9.90),(.32,.08,.23),steel,.004)
        tag(text,(6.80,y+.25,-9.75),1.24,"+z",col,.091)
    for x,number in ((4.7,"01"),(6.7,"02"),(8.7,"03")):
        B("Flush inspection lid",(x,1.27,-9.968),(1.60,1.72,.065),green,.012)
        for dx in (-.72,.72):
            for y in (.49,2.05):
                screw("Lid retaining bolt",(x+dx,y,-9.92),"z",.034,steel)
        for k in range(5):
            B("Lid recessed grille",(x,.57+k*.055,-9.924),(1.25,.025,.018),black,.002)
        B("Access lid handle",(x+.54,1.27,-9.918),(.07,.22,.07),steel,.004)
        tag("PIPE ACCESS "+number,(x,1.91,-9.90),1.26,"+z",black,.084)

def lathe_cup(name,pos,mat):
    # A genuinely open receiver, not a solid cylinder under the water jet.
    x,y,z=pos
    profile=[(.137,0),(.148,0),(.148,-.045),(.073,-.16),(.049,-.21),
             (.030,-.21),(.046,-.158),(.118,-.035),(.118,0),(.137,0)]
    vertices=[];faces=[]
    n=32
    for r,dy in profile:
        for i in range(n):
            a=tau*i/n
            vertices.append((x+r*cos(a),-(z+r*sin(a)),y+dy))
    for j in range(len(profile)-1):
        for i in range(n):
            k=(i+1)%n;faces.append((j*n+i,j*n+k,(j+1)*n+k,(j+1)*n+i))
    me=bpy.data.meshes.new(name);me.from_pydata(vertices,[],faces);me.update()
    ob=bpy.data.objects.new(name,me);bpy.context.collection.objects.link(ob);me.materials.append(mat)
    return ob

def position_indicator(x,y,z,branch_x,branch_z):
    # Existing animated collar rides a dedicated mechanical guide. Top means
    # inlet open, bottom means shut; these indicators are not water floats.
    # The guide is visible from the same -X side as the inlet handwheel.
    B("Valve travel indicator plate",(x+.071,y+.102,z),(.032,.39,.33),blue,.005)
    rod("Visible rising stem",(x,y-.055,z),(x,y+.27,z),.015,steel,16)
    for yy in (y-.059,y+.272):
        B("Stem bearing",(x+.02,yy,z),(.13,.043,.15),steel,.003)
    for yy,caption,col in ((y+.214,"OPEN",darkgreen),(y,"SHUT",brown)):
        B("Travel index marker",(x-.001,yy,z+.11),(.02,.014,.12),col,.002)
        T(caption,(x-.016,yy-.021,z+.19),.052,ivory,"-x")
    pipe("Valve indicator stay",[(branch_x,y+.11,branch_z),(x+.11,y+.11,branch_z),
                               (x+.11,y+.11,z),(x+.07,y+.11,z)],.023,steel,12)

def vents_and_controls():
    # The discharge from each vent terminates in an open drain tundish. The
    # game jet starts at the end of the actual spout and reaches the lip.
    for num,x,z,y,source,finish in [
        ('I',5.42,1.98,3.66,(5.42,3.62,1.55),darkgreen),
        ('II',8.65,.36,4.14,(8.65,4.20,.52),blue)]:
        pipe('Vent cock '+num,[source,(x,y+.09,z),(x,y+.035,z),(x,y,z)],.036,brass,24)
        rod('Nozzle lip',(x,y+.025,z),(x,y,z),.049,steel,32)
        lip=y-(.387 if num=='I' else .3655)
        lathe_cup('Vent drain tundish '+num,(x,lip,z),steel)
        pipe('Drain outlet '+num,[(x,lip-.21,z),(x,lip-.31,z),(x,2.31,z)],.031,finish,16)
        B('Drain attachment',(x,2.33,z),(.16,.055,.16),steel,.004)
        for dy in (-.16,.22):
            collar('Line identification collar',(x,(1.59 if num=='I' else 3.25)+dy,1.55 if num=='I' else .72),
                   'y',.283 if num=='I' else .119,.049,finish,0)
    position_indicator(5.10,1.25,2.15,5.42,1.55)
    position_indicator(8.40,2.94,1.18,8.65,.72)
    # Positive-Z pump chest is the branch fed by the first playable inlet.
    tag('PUMP I / DELIVERY',(1.6,1.98,3.443),1.31,'+z',darkgreen,.093)
    tag('PUMP I / DELIVERY',(1.6,1.98,1.757),1.31,'-z',darkgreen,.093)
    # Side-mounted P-02 indication panel: two live drive readiness dials and
    # a real pressure indicator at the release. Existing key slot stays clear.
    B('P-02 indication enclosure',(-5.15,2.25,1.50),(.221,.70,1.38),blue,.012)
    B('P-02 frame',(-5.025,2.25,1.50),(.03,.65,1.30),steel,.006)
    tag('P-02 / LOCAL DRIVE STATUS',(-5.00,2.55,1.50),1.28,'+x',black,.060)
    for z,num,col in [(1.12,'I',darkgreen),(1.88,'II',blue)]:
        B('Meter panel',(-5.01,2.28,z),(.025,.39,.45),black,.005)
        tag('PUMP '+num,(-4.985,2.00,z),.46,'+x',col,.063)
        pipe('Meter capillary',[(-5.20,2.25,z),(-5.35,2.25,z),
                                (-5.35,1.86,z),(-5.20,1.86,z)],.018,brass,12)
    B('Lock pressure case',(-1.52,2.38,5.81),(.53,.67,.15),blue,.012)
    tag('LOCK PRESSURE',(-1.52,2.72,5.704),.71,'-z',black,.062)
    pipe('Pressure sensing tube',[(-1.52,2.30,5.71),(-1.52,2.13,5.71),
                                  (-1.09,2.13,5.71),(-1.09,2.13,5.96)],.022,brass,16)
    # Attach the task lamps to existing ironwork. The render_light at each
    # tray supplies the actual game illumination.
    for x,y,z,w in ((5.90,4.55,1.74,.56),(8.08,4.66,.65,.56)):
        B('Vent task light tray',(x,y+.09,z),(w+.11,.15,.25),blue,.008)
        for dx in (-w*.38,w*.38):
            rod('Vent light hanger',(x+dx,y+.15,z),(x+dx,8.98,z),.016,steel,8)
            B("Ceiling anchor",(x+dx,8.965,z),(.125,.07,.125),steel,.005)
    pipe('P-02 bracket',[(-5.95,3.11,1.50),(-5.45,3.11,1.50),(-4.65,3.11,1.50)],.035,steel)
    B('P-02 task lamp',(-4.65,3.07,1.50),(.82,.15,.27),blue,.008)

def discharge():
    B('Inspection manifold casing',(7.95,1.10,9.40),(6.818,2.216,1.198),green,.019)
    B('Inspection plinth',(7.95,.13,9.40),(6.84,.26,1.21),concrete,.008)
    B('Inspection bank cap',(7.95,2.24,9.40),(6.86,.11,1.23),steel,.008)
    for i,x in enumerate((5.15,6.30,7.45,8.60,9.75,10.80),1):
        B('Inspection folded door',(x,1.06,8.785),(1.04,1.76,.045),blue,.012)
        for y in (.31,1.78):
            for dx in (-.44,.44):
                screw('Door bolt',(x+dx,y,8.75),'z',.022,steel)
        B('Inspection door pull',(x+.40,.96,8.735),(.06,.27,.05),black,.005)
        for y in (.34,.39,.44,.49,.54):
            B('Inspection ventilation',(x,y,8.75),(.72,.023,.02),black,.002)
        tag(('I DRIVE','II DRIVE','COMMON','SAMPLE','RETURN','FLUSH')[i-1],
            (x,1.93,8.75),.99,'-z',black,.074)
    # The two inlets meet visibly into the common discharge line. Each large
    # overhead pipe travels along an actual wall or connects to an existing main.
    pipe('I outlet from common rising main',[(2.4,5.10,7.60),(2.4,4.84,7.60),
                     (2.67,4.55,7.60),(5.15,4.55,7.60),(5.15,4.55,8.90),
                     (5.15,4.30,9.16),(5.15,2.21,9.16)],.16,darkgreen,28)
    pipe('II outlet from booster',[(11.94,4.58,1.97),(11.74,4.58,2.15),
                     (11.74,4.58,8.70),(11.55,4.40,9.10),(10.82,4.40,9.10),
                     (10.82,2.21,9.10)],.13,blue,28)
    for x,z,y,col in ((5.15,9.16,3.75,darkgreen),(10.82,9.10,3.75,blue)):
        collar('Dismantling flange',(x,y,z),'y',.22,.09,steel)
        collar('Line code',(x,y-.16,z),'y',.173,.08,col,0)
        B('Pressure pipe wall bracket',(x,y,9.68),(.34,.065,.66),steel,.004)
    for z in (3.15,5.8,7.65):
        collar('Booster discharge coupling',(11.74,4.58,z),'z',.185,.08,steel)
        B('Booster pipe support',(11.95,4.36,z),(.43,.12,.15),steel,.004)
    # Under the upper caps, removable elbows and the sampling station form a
    # discernible downstream circuit. No false interactable valves are added.
    for x in (5.15,10.82):
        pipe('Inlet inspection elbow',[(x,2.21,9.14),(x,2.66,9.14),(x,2.74,8.95),(x,2.74,8.62)],.105,steel)
        collar('Inspection flange',(x,2.75,8.72),'z',.16,.07,steel,8)
    rod('Sump manifold gallery',(5.15,2.70,8.60),(10.82,2.70,8.60),.115,blue,32)
    for x in (6.2,8.50,9.75):
        collar('Gallery coupler',(x,2.70,8.60),'x',.17,.085,steel)
    pipe('Common outlet',[(8.6,2.70,8.60),(8.6,2.96,8.60),(8.6,3.20,8.85),
                          (8.6,3.20,9.97)],.14,blue,28)
    collar('Discharge wall seal',(8.6,3.20,9.91),'z',.23,.09,steel)
    for x in (5.10,5.82,6.90):
        B('Gauge panel seat',(x,1.56,8.755),(.44,.49,.044),black,.006)
    B('Gauge rail',(6.0,1.23,8.725),(2.3,.037,.075),steel,.003)
    # Gauge at common pressure is read after the key start; source of light is
    # the supported standby/operating worklight, not a glowing decal.
    tag('DISCHARGE',(6.9,1.14,8.72),.72,'-z',black,.066)
    for x in (7.52,8.48):
        rod('Inspection stand upright',(x,2.25,8.72),(x,3.18,8.72),.036,steel)
        pipe('Lamp stanchion',[(x,3.18,8.72),(x,3.21,8.40)],.034,steel)
    B('Inspection worklight tray',(8.0,3.19,8.40),(1.24,.15,.33),blue,.012)
    # Floor stripe guides the free path beside the equipment, keeping the
    # central transfer aisle and attack routes unchanged.
    for x in (4.65,5.24,5.83,6.42,7.01,7.60,8.19,8.78,9.37,9.96,10.55,11.14):
        B('Maintenance clearance stripe',(x,.014,8.17),(.35,.008,.075),ochre,0)

if __name__=='__main__':
    arrival()
    suction_bank()
    rear_header()
    vents_and_controls()
    discharge()
    h.export('pump_services')
