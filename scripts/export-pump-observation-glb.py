"""Meridian Works sector 02 observation post and attached facility wall services.

One closed staff room, not playable space. The native map owns all glass and
collision. Props/skins are generated in world metres with the existing pump kit.
"""
from pathlib import Path
from math import sin,cos,pi,tau
import importlib.util
import bpy
ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('services',ROOT/'scripts/export-pump-services-glb.py')
kit=importlib.util.module_from_spec(spec);spec.loader.exec_module(kit)
h,B,T=kit.h,kit.B,kit.T
rod,pipe,tag,screw,collar=kit.rod,kit.pipe,kit.tag,kit.screw,kit.collar
steel,green,blue,black,ochre,ivory,brass,brown,paper,concrete=(kit.steel,kit.green,kit.blue,kit.black,kit.ochre,kit.ivory,kit.brass,kit.brown,kit.paper,kit.concrete)
cream=kit.finish('Observation ceramic cream',(.58,.55,.44),.76)
vinyl=kit.finish('Observation oxblood vinyl',(.23,.067,.042),.58)
wood=kit.finish('Observation phenolic desk',(.26,.205,.135),.66)
crt=kit.finish('Observation CRT glass',(.024,.068,.052),.40)
trace=kit.finish('Observation recorder trace',(.09,.58,.23),.63)
tr=trace.node_tree.nodes.get('Principled BSDF');tr.inputs['Emission Color'].default_value=(.09,.58,.23,1);tr.inputs['Emission Strength'].default_value=.28
lightshade=kit.finish('Observation ivory enamel',(.77,.74,.57),.47,.18)

def shell():
    # Keep visible metal skins just outside the original collision planes.
    # Real steel cantilever ribs and load-bearing brackets tie to the wall piers.
    B('Operator balcony fascia',(10.64,3.035,-4),(2.65,.27,3.57),blue,.012)
    B('Observation roof fascia',(10.64,5.785,-4),(2.66,.23,3.57),blue,.012)
    for z in (-5.57,-4,-2.43):
        for x in (9.37,11.66):
            B('Beam seat',(x,2.90,z),(.34,.14,.27),steel,.008)
        B('Cantilever beam web',(10.58,2.88,z),(2.57,.28,.14),blue,.008)
        for y in (2.76,3.0):
            B('Beam flange',(10.58,y,z),(2.59,.05,.29),steel,.003)
        rod('Knee brace',(9.39,2.85,z),(11.77,2.07,z),.07,blue,8)
        B('Wall anchor plate',(11.86,2.08,z),(.13,.33,.32),steel,.006)
        for dz in (-.105,.105):screw('Cantilever anchor',(11.77,2.08,z+dz),'x',.039,black)
    # Front and wraparound exterior glazing channels. No glass is duplicated
    # here; the existing transparent SurfaceMaterial::Glass is the real pane.
    B('Front enamel apron',(9.23,3.36,-4),(.05,.36,3.54),green,.008)
    B('Front header skin',(9.23,5.445,-4),(.055,.43,3.56),blue,.009)
    for y in (3.55,5.23):
        B('Heavy continuous window rail',(9.23,y,-4),(.22,.10,3.58),steel,.006)
        B('Glazing rubber seat',(9.29,y,-4),(.10,.024,3.21),black,.002)
    for z in (-5.585,-4.48,-3.52,-2.415):
        width=.36 if z in (-5.585,-2.415) else .08
        B('Rolled observation mullion',(9.23,4.385,z),(.18,1.73,width+.035),blue,.005)
        B('Window stop',(9.17,4.385,z),(.028,1.67,.032),steel,.003)
        for y in (3.68,4.35,5.11):screw('Glazing fixing',(9.155,y,z),'x',.018,black)
    for z,side in ((-5.72,-1),(-2.28,1)):
        B('End enamel skin',(10.64,3.36,z+.107*side),(2.63,.36,.035),green,.008)
        B('End header skin',(10.64,5.445,z+.107*side),(2.63,.43,.045),blue,.008)
        for y in (3.55,5.23):
            B('End window rail',(10.64,y,z+.10*side),(2.66,.095,.21),steel,.006)
        for x,w in ((9.51,.36),(11.60,.71)):
            B('End jamb',(x,4.385,z+.10*side),(w+.047,1.72,.17),blue,.005)
            for yy in (4.11,4.95):screw('Frame bolt',(x,yy,z+.20*side),'z',.025,black)
        # Clear large end pane, without opaque overlay.
    # Interior skin; the full-width window can look through its own real space.
    B('Floor linoleum',(10.64,3.181,-4),(2.44,.018,3.37),wood,0)
    B('Acoustic ceiling',(10.63,5.659,-4),(2.44,.024,3.37),cream,0)
    B('Rear control-room wall',(11.688,4.42,-4.72),(.035,2.49,1.99),cream,.002)
    B('Rear short return liner',(11.688,4.42,-2.54),(.035,2.49,.47),cream,.002)
    for z in (-5.61,-2.39):
        B('Internal knee wall',(10.64,3.36,z),(2.40,.36,.045),cream,.008)
    B('Window sill inside',(9.49,3.54,-4),(.26,.085,3.32),steel,.005)
    for z in (-5.57,-2.43):B('End sill inside',(10.50,3.54,z),(2.18,.08,.23),steel,.005)
    # Staff access is a fixed locked leaf in a framed real opening. Closed
    # rear door has an interior cross bar and staff corridor beyond it.
    for z in (-3.73,-2.77):B('Personnel door jamb',(11.69,4.20,z),(.15,2.08,.085),steel,.005)
    B('Door head frame',(11.69,5.24,-3.25),(.15,.1,1.05),steel,.004)
    B('Closed personnel door slab',(11.711,4.195,-3.25),(.055,2.02,.92),blue,.01)
    B('Pressed door inset',(11.670,4.18,-3.25),(.03,1.70,.74),green,.009)
    for y in (3.42,4.91):B('Hinge barrel',(11.64,y,-3.65),(.08,.14,.07),steel,.008)
    B('Inside panic latch',(11.627,4.12,-3.25),(.069,.09,.63),black,.005)
    for z in (-3.50,-3.0):B('Latch mounting shoe',(11.661,4.12,z),(.10,.16,.12),steel,.006)
    tag('STAFF ACCESS',(11.632,4.89,-3.25),.68,'-x',black,.064)
    tag('SECURED',(11.632,4.66,-3.25),.49,'-x',brown,.064)
    # Outside identifying plaque mounted to the actual apron.
    tag('PUMP CONTROL / OBSERVATION',(9.188,3.34,-4),2.40,'-x',black,.13)
    for z in (-5.72,-2.28):tag('CONTROL ROOM',(10.55,3.34,z+(.134 if z>-4 else -.134)),1.54,'+z' if z>-4 else '-z',black,.105)
    # A thin upper conduit visibly routes instrumentation to the hall.
    pipe('Observation instrument conduit',[(11.78,5.50,-5.32),(11.44,5.50,-5.32),(10.61,5.50,-5.32),(10.15,5.40,-5.32)],.035,steel,12)

def monitor(x,y,z):
    # A real deep CRT shell, recessed face toward +Z (visible from the bridge).
    B('CRT rear housing',(x,y,z),(.49,.43,.51),blue,.048)
    B('CRT thick bezel',(x,y,z+.265),(.515,.435,.075),black,.021)
    B('Recessed recorder glass',(x,y+.025,z+.305),(.399,.296,.009),crt,.019)
    for i in range(6):
        B('CRT cooling slot',(x+.248,y-.13+i*.042,z-.13),(.023,.018,.24),black,.002)
    for k in range(4):
        B('Recorder grid',(x-.15+k*.10,y+.024,z+.313),(.003,.25,.003),green,0)
    for k in range(3):B('Recorder grid',(x,y-.068+k*.093,z+.313),(.36,.003,.003),green,0)
    pts=[(x-.178+i*.026,y+.014+.062*sin(i*.91)+.024*sin(i*1.7),z+.317) for i in range(15)]
    pipe('Last recorded pressure trace',pts,.0045,trace,6)
    T('LAST CYCLE',(x,y-.15,z+.308),.038,ivory,'+z')
    for dx in (.15,.19):rod('CRT control',(x+dx,y-.163,z+.315),(x+dx,y-.163,z+.337),.016,steel,16)
    B('CRT tilt base',(x,y-.264,z),(.37,.08,.31),black,.009)
    pipe('Recorder power cord',[(x,y-.09,z-.27),(x,y-.30,z-.30),(x,y-.42,z-.16)],.016,black,10)

def chair(x,z):
    base=3.18;seat=3.65
    rod('Chair gas column',(x,base+.075,z),(x,seat-.10,z),.042,steel,20)
    for i in range(5):
        a=tau*i/5;at=(x+.28*cos(a),base+.06,z+.28*sin(a))
        rod('Chair spider',(x,base+.085,z),at,.027,black,12)
        rod('Chair caster',(at[0]-.035,base+.047,at[2]),(at[0]+.035,base+.047,at[2]),.046,black,16)
    B('Operator chair seat',(x,seat,z),(.47,.115,.48),vinyl,.037)
    for dx in (-.17,.17):
        rod('Seat back support',(x+dx,seat,z+.17),(x+dx,seat+.43,z+.235),.025,steel,16)
        rod('Arm rest support',(x+dx*1.37,seat,z-.05),(x+dx*1.37,seat+.23,z-.05),.021,steel,12)
        B('Vinyl arm rest',(x+dx*1.37,seat+.25,z-.02),(.065,.055,.29),vinyl,.019)
    B('Seat back cushion',(x,seat+.42,z+.23),(.46,.43,.105),vinyl,.043)
    rod('Seat height lever',(x+.11,seat-.095,z),(x+.34,seat-.095,z+.07),.016,black,10)

def interior():
    # Shift record / recorder desk along the side window, operator faces the
    # hall and can also read the rear drive-status instruments.
    B('Observation desk top',(10.59,3.96,-5.22),(1.98,.09,.69),wood,.015)
    B('Desk rear apron',(10.59,3.78,-5.48),(1.88,.24,.055),green,.008)
    for x in (9.70,11.48):
        for z in (-5.45,-4.98):
            rod('Desk leg',(x,3.21,z),(x,3.92,z),.032,steel,12)
            B('Desk foot',(x,3.20,z),(.12,.05,.12),black,.004)
    B('Drawer pedestal',(11.34,3.54,-5.22),(.40,.66,.59),green,.009)
    for y in (3.36,3.55,3.74):
        B('Drawer front',(11.34,y,-4.911),(.36,.16,.025),blue,.005)
        B('Drawer handle',(11.34,y,-4.884),(.18,.034,.045),steel,.006)
    monitor(10.03,4.27,-5.24);monitor(10.65,4.27,-5.24)
    B('Operator log folder',(11.17,4.022,-5.05),(.39,.022,.28),brown,.004)
    B('Shift handover sheet',(11.17,4.038,-5.056),(.36,.005,.25),paper,0)
    for i in range(7):B('Log ruling',(11.17,4.042,-5.15+i*.029),(.29,.002,.003),black,0)
    rod('Log pencil',(11.29,4.045,-5.17),(11.29,4.045,-4.99),.006,ochre,8)
    B('Cable terminal under console',(10.65,3.74,-5.31),(.26,.16,.18),black,.007)
    for x in (10.03,10.65):
        pipe('Recorder cable run',[(x,3.96,-5.50),(x,3.83,-5.50),(10.65,3.75,-5.50)],.017,black,10)
    chair(10.55,-4.53)
    # Secondary narrow observation ledge and an open duty register, in front of glazing.
    B('Review ledge',(9.66,3.90,-3.96),(.42,.055,2.47),wood,.01)
    for z in (-4.95,-3.0):B('Ledge cleat',(9.50,3.81,z),(.18,.16,.08),steel,.005)
    B('Open shift ledger',(9.66,3.946,-3.58),(.32,.021,.43),paper,.003)
    B('Register spine',(9.66,3.963,-3.58),(.32,.008,.018),brown,.002)
    for i in range(7):
        B('Left register ruled line',(9.66,3.961,-3.77+i*.024),(.25,.003,.003),black,0)
        B('Right register ruled line',(9.66,3.961,-3.56+i*.024),(.25,.003,.003),black,0)
    # Wall instrument bank faces the observation glazing; individual runtime
    # gauges are actually fed by the priming flags and common P-02 start.
    B('Operator instrument backing',(11.59,4.65,-4.51),(.155,.79,1.86),blue,.013)
    B('Operator instrument bezel',(11.505,4.65,-4.51),(.035,.72,1.78),steel,.007)
    tag('PUMP STATUS',(11.478,5.02,-4.51),1.68,'-x',black,.092)
    for z,n,c in ((-5.10,'I / PRIME',kit.darkgreen),(-4.51,'II / PRIME',blue),(-3.92,'P-02 / RUN',black)):
        B('Meter seat',(11.478,4.65,z),(.025,.43,.48),black,.004)
        tag(n,(11.455,4.34,z),.54,'-x',c,.067)
        pipe('Sensor tube',[(11.62,4.32,z),(11.61,4.13,z),(11.61,3.30,z)],.019,brass,12)
    # Actual leaf of a duty shelf built into the short side of the cabin.
    B('Log and sample locker',(11.37,3.65,-2.78),(.48,.90,.66),green,.011)
    for y in (3.41,3.68,3.96):
        B('Locker drawer',(11.105,y,-2.78),(.025,.21,.56),blue,.005)
        B('Locker latch',(11.08,y,-2.78),(.035,.045,.24),steel,.006)
    tag('SHIFT LOGS',(11.075,4.095,-2.78),.54,'-x',black,.055)
    # Genuine task light, with unobstructed emissive engine fixture beneath.
    for dx in (-.38,.38):rod('Luminaire mount',(10.7+dx,5.57,-4.10),(10.7+dx,5.656,-4.10),.018,steel,12)
    for side in (-1,1):B('Task light end cap',(10.70+side*.65,5.48,-4.10),(.10,.14,.29),blue,.007)
    B('Luminaire upper housing',(10.70,5.547,-4.10),(1.31,.10,.289),blue,.009)
    rod('Desk lamp stand',(11.00,4.00,-5.35),(11.00,4.34,-5.35),.026,brass,16)
    pipe('Desk lamp neck',[(11.00,4.33,-5.35),(10.85,4.44,-5.35),(10.65,4.44,-5.25)],.025,brass)
    B('Desk lamp enamel shade',(10.65,4.44,-5.25),(.31,.10,.21),lightshade,.021)

def west_services():
    # Power and instrument conductors mount against the opposite blank wall
    # and are visibly connected to the existing main west-side P-02 feed.
    x=-5.87
    for yy,mat in ((4.10,steel),(4.34,blue)):
        pipe('Remote status cable tray',[(x,yy,-9.6),(x,yy,-7.2),(x,yy,-3.7),
                                          (x,yy,1.5),(-5.40,yy,1.5),(-5.19,4.50,1.5)],.043,mat,12)
        for z in (-9.3,-7.1,-4.4,-1.7,1.5):
            B('Wall saddle',(x-.07,yy,z),(.19,.035,.15),steel,.003)
            screw('Conduit cleat',(x+.03,yy,z),'x',.014,black)
    # A wall mounted distribution block is electrical, not another fake gate.
    B('Telemetry junction box',(-5.86,2.95,0.28),(.24,.62,.75),green,.016)
    B('Telemetry box lid',(-5.724,2.95,.28),(.034,.57,.70),blue,.006)
    for y in (2.70,3.20):
        for dz in (-.29,.29):screw('Telemetry lid captive screw',(-5.700,y,.28+dz),'x',.024,black)
    tag('P-02 TELEMETRY',(-5.697,3.14,.28),.66,'+x',black,.061)
    for z in (.12,.28,.44):
        pipe('Telemetry conduit',[(-5.84,3.25,z),(-5.84,4.10,z)],.027,steel,12)
    # At the arrival lobby, the original point of supervision is explained in
    # physical shift records: flow path and warning, not new puzzle prompts.
    B('Operations board frame',(-3.57,3.77,-9.84),(2.06,1.24,.105),blue,.012)
    B('Operations drawing field',(-3.57,3.77,-9.773),(1.94,1.12,.025),cream,.003)
    tag('MERIDIAN WORKS / PUMP OPERATIONS',(-3.57,4.20,-9.748),1.90,'+z',black,.081)
    for x,z,label,col in ((-4.15,-9.74,'I',kit.darkgreen),(-2.99,-9.74,'II',blue)):
        B('Flow schematic unit',(x,3.80,z),(.34,.30,.015),col,.005)
        T(label,(x,3.76,z+.012),.10,ivory,'+z')
        rod('Flow schematic line',(x,3.64,z),(x,3.40,z),.009,col,8)
        rod('Flow schematic join',(x,3.40,z),(-3.57,3.40,z),.009,col,8)
    B('Flow schematic discharge',(-3.57,3.39,-9.74),(.43,.17,.018),blue,.004)
    T('P-02',(-3.57,3.36,-9.726),.081,ivory,'+z')
    T('OBSERVATION POST / SHIFT DUTY',(-3.57,3.99,-9.727),.074,black,'+z')
    T('INTAKE     VENT     PRIMING     DELIVERY',(-3.57,3.17,-9.727),.052,black,'+z')
    # Far wall, along the actual discharge release. The board and the two
    # sensing pipes explain the real shutdown/opening sequence.
    B('Discharge procedure board',(-3.73,2.44,5.838),(2.04,.89,.06),blue,.009)
    B('Procedure enamel field',(-3.73,2.44,5.795),(1.94,.80,.018),cream,.002)
    T('DISCHARGE LOCK',(-3.73,2.70,5.783),.116,black,'-z')
    T('PRIME I + II',(-3.73,2.46,5.782),.13,kit.darkgreen,'-z')
    T('KEY START P-02 / RELEASE AT ZERO',(-3.73,2.24,5.782),.064,black,'-z')
    pipe('Lock pressure capillary',[(-4.78,1.94,5.79),(-4.78,1.72,5.79),(-1.85,1.72,5.79),(-1.85,2.39,5.79),(-1.52,2.39,5.72)],.024,brass,16)
    for x in (-4.78,-3.45,-2.25):B('Pressure line clip',(x,1.72,5.86),(.085,.075,.16),steel,.003)

if __name__=='__main__':
    shell();interior();west_services()
    h.export('pump_observation')
