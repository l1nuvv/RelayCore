"""Sector 02 pump hall. Blender --background --factory-startup --python scripts/export-pump-hall.py."""
from math import cos, sin, pi, tau
from pathlib import Path
import importlib.util
import tomllib

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("pump", ROOT / "scripts/export-foundation-pump-glb.py")
kit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(kit)
h, B = kit.h, kit.B
m = kit.p.materials()
steel, paint, blue, dark, yellow, rust, plaster = (m[k] for k in
    ("steel", "paint", "blue", "dark", "ochre", "rust", "wall"))
# Match the receiving shop's granolithic finish and worn tread stock.
green = h.material("intake_machine_enamel", (.235, .34, .31), .48, .12,
                   sheet="content/graphics/prop_materials_source.png", cell=0, variation=.58)
tread = h.material("intake_rolled_plate", (.36, .382, .386), .54, .64,
                   sheet="content/graphics/prop_materials_source.png", cell=2, variation=.71)
floor = h.material("intake_granolithic", (.36, .365, .346), .84,
                   texture="content/third_party/polyhaven/pressure_transfer/concrete_wall_001_diff_1k.jpg")
for surface, metres, strength in ((green,.75,.082),(tread,.48,.19),(floor,2.4,.25)):
    h.surface_normal(surface,metres,strength)
brass = h.material("Bushed brass", (.47,.283,.087), .39,.78)
level = tomllib.loads((ROOT / "assets/levels/foundation_pump.toml").read_text(encoding="utf8"))


def tube(name, points, r, material=steel, sides=20):
    return h.sweep(name, [(x, -z, y) for x, y, z in points], r, material, sides)


def rod(a, b, r, material=steel, sides=16):
    tube("Turned stock", [a, b], r, material, sides)


def ring(x, z, y, radius, thick, material, studs=0):
    rod((x, y-thick/2, z), (x, y+thick/2, z), radius, material, 48)
    for i in range(studs):
        a = tau*i/studs
        u, v = x+.91*radius*cos(a), z+.91*radius*sin(a)
        rod((u, y-thick*.6, v), (u, y+thick*.5+.035, v), min(.04, radius*.08), dark, 6)


def frame():
    # Ribbed clear span across both wells. Runway beams sit on the corbels.
    for z in (-6, -2, 2, 7.5, 9.5):
        for x, side in ((-5.65, 1), (11.65, -1)):
            B("Cast pier", (x, 4.5, z), (.74, 8.99, .7), plaster, .028)
            for y, width, depth, height, mat in ((.54,.85,.85,1.08,paint),(1.1,.89,.9,.08,dark),
                                                (5.97,.97,.89,.16,steel),(6.18,1.18,.95,.26,paint)):
                B("Stepped pier cap", (x, y, z), (width,height,depth), mat)
            for dx in (-.21, .21):
                B("Fluting", (x+.38*side, 3.55, z+dx), (.045,4.67,.08), paint)
            rod((x+.31*side,5.06,z),(x+1.48*side,6.8,z),.15,blue,8)
        for dz in (-.19,.19):
            tube("Roof bow", [(3+8.52*cos(i*pi/32),6.3+2.31*sin(i*pi/32),z+dz)
                              for i in range(33)], .11, blue, 8)
        B("Tie chord", (3,6.58,z), (17.25,.13,.33), dark)
        for i in range(-7,8):
            height = 6.3+2.31*(1-(i/8.52)**2)**.5
            rod((3+i,6.61,z),(3+i,height,z),.038,steel,8)
            rod((3+i+.5,6.61,z),(3+i,height,z),.052,paint,8)
    for x in (-4.8,-1.8,1.2,4.2,7.2,10.2):
        B("Roof purlin",(x,8.84,0),(.14,.32,20),blue)
    for z in (-9.97,9.97):
        for x in (-3.59,0,3.59,7.18,10.2):
            B("Clerestory recess",(x,6.99,z),(2.78,2.46,.11),dark)
            for i in range(6):
                B("Wired glass",(x-1.11+.444*i,6.99,z*.992),(.412,2.27,.067),blue)
            for y in (5.8,6.58,7.36,8.16):
                B("Glazing bar",(x,y,z*.986),(2.9,.06,.082),steel)
    for x in (-4.95,10.95):
        B("Crane rail", (x,6.46,0), (.29,.32,19.99), blue)
        for y in (6.3,6.64):
            B("Rolled flange", (x,y,0), (.45,.055,19.99), steel)
    # Bridge parked over the lifting eye of the first vertical motor.
    for z in (2.19,3.01):
        B("Crane bridge", (3,6.01,z), (16.2,.52,.18), yellow)
        for y in (5.74,6.28):
            B("Bridge flange", (3,y,z), (16.23,.058,.31), dark)
        for x in range(-4,11):
            B("Stiffener", (x,6.01,z), (.047,.49,.28), yellow)
    B("Hoist crab", (1.6,5.7,2.6), (1.16,.28,1.29), blue, .04)
    rod((1.1,5.49,2.6),(2.1,5.49,2.6),.2,dark,32)
    for x in (1.47,1.73):
        rod((x,5.45,2.6),(x,4.92,2.6),.017,dark)
    rod((1.6,4.94,2.48),(1.6,4.94,2.72),.17,yellow)
    tube("Load hook", [(1.6,4.84,2.6),(1.6,4.62,2.6),(1.69,4.54,2.6),
                       (1.79,4.6,2.6),(1.8,4.68,2.6)],.035,steel)
    for x in (-5.978,11.978):
        B("Porcelain splash lining", (x,.79,0), (.05,1.58,20), paint)
        B("Dado", (x,1.61,0), (.105,.07,20), dark)
        for z in (-8,-4,0,4.75):
            B("Recessed ventilation bank", (x*.993,4.38,z), (.14,2.52,3.03), dark)
            for i in range(13):
                B("Louvre", (x*.986,3.3+i*.18,z), (.165,.08,2.83), blue)
            for dz in (-1.46,0,1.46):
                B("Louvre cheek", (x*.98,4.38,z+dz), (.18,2.47,.07), steel)
    for z, floor, direction in ((-10,2.2,1),(10,0,-1),(6,0,-1)):
        for x in (-1.12,1.12):
            B("Door jamb", (x,floor+1.42,z), (.19,2.84,.39), steel)
            B("Impact shoe", (x,floor+.23,z), (.22,.46,.44), dark)
            for y in (.6,.75,.9):
                B("Clearance paint", (x,y+floor,z+.21*direction), (.17,.065,.02), yellow, .002)
        B("Cast lintel", (0,floor+2.99,z), (2.63,.46,.46), blue)
    for x in (-3.65,6.4):
        B("Pressure lock wall", (x,1.8,6), (4.73 if x<0 else 10.7,3.63,.267), plaster)
    for x,w in ((-3.5,5),(6.5,11)):
        B("Lock lining", (x,.65,6), (w,1.3,.287), paint)
        B("Lock capping", (x,1.33,6), (w,.06,.312), steel)
    for x in (-4.7,-2.52,3.4,6.65,9.65):
        B("Wall buttress", (x,1.82,6), (.23,3.67,.47), blue)
    for x in (2.85,3.15):
        B("Gate guide", (x,1.57,3.53), (.08,3.14,.14), steel)
        B("Gate guide", (x,1.57,5.52), (.08,3.14,.14), steel)
    # The raised leaf occupies this overhead pocket.
    for x in (2.81,3.19):
        B("Lift pocket skin", (x,4.45,4.525), (.074,3.12,2.19), blue)
        for y in (3.06,4.45,5.97):
            B("Pocket flange", (x,y,4.525), (.11,.079,2.23), steel)
    for z in (3.45,5.6):
        B("Lift pocket upright", (3,4.45,z), (.47,3.12,.11), dark)
    B("Gate winch", (3,6.22,4.525), (.49,.43,2.28), blue)
    # The screen retracts into a cassette suspended over the gun lane.
    for z in (3.27,3.69):
        B("Screen cassette skin", (.1,4.06,z), (2.22,2.38,.09), blue)
    for x in (-.997,1.197):
        B("Screen cassette end", (x,4.06,3.48), (.075,2.38,.47), dark)
    for y in (2.92,5.19):
        for z in (3.25,3.71):
            B("Cassette lip", (.1,y,z), (2.24,.105,.15), steel)
    for x in (-.96,1.16):
        rod((x,5.1,3.48),(x,6.57,3.48),.034,dark)
    B("Screen hoist", (.1,5.3,3.48), (2.34,.23,.33), yellow)


def vertical_unit(z, finish):
    x = 1.6
    B("Inertia block", (x,.21,z), (1.89,.42,1.89), plaster, .04)
    B("Grouted sole", (x,.48,z), (1.84,.12,1.84), dark)
    B("Pump chest", (x,1.35,z), (1.65,1.72,1.65), finish, .045)
    for dx in (-.75,.75):
        for dz in (-.75,.75):
            ring(x+dx,z+dz,1.38,.128,1.7,steel)
            ring(x+dx,z+dz,2.24,.114,.09,dark,6)
    for side in (-1,1):
        for r,d,mat in ((.62,.832,dark),(.57,.9,steel),(.48,.94,finish),(.19,1.01,brass)):
            rod((x,1.34,z+side*(d-.065)),(x,1.34,z+side*d),r,mat,48)
        for i in range(12):
            a = i*pi/6
            xx, yy = x+.525*cos(a), 1.34+.525*sin(a)
            rod((xx,yy,z+side*.895),(xx,yy,z+side*.93),.038,dark,6)
    for y,r,t,mat,n in ((2.21,.98,.14,dark,20),(2.43,.915,.33,steel,0),
                         (2.67,1,.16,finish,20),(3.28,.915,1.12,finish,0),
                         (3.91,1.01,.15,dark,20),(4.07,.925,.19,finish,0),
                         (4.21,.81,.12,steel,0),(4.3,.69,.06,dark,0)):
        ring(x,z,y,r,t,mat,n)
    for i in range(36):
        a=i*tau/36
        rod((x+.917*cos(a),2.8,z+.917*sin(a)),(x+.917*cos(a),3.76,z+.917*sin(a)),.047,steel,8)
    for i in range(-5,6):
        length = (.64**2-(i*.11)**2)**.5
        B("Fan grille", (x+i*.11,4.34,z), (.025,.034,2*length), steel, .003)
    tube("Lifting eye", [(x+.12*cos(i*pi/12),4.34+.14*sin(i*pi/12),z) for i in range(13)],.036,steel)
    # Service covers are removable, with captive dogs and lifting bars.
    for side in (-1,1):
        for y in (.68,1.98):
            B("Cover seam",(x,y,z+side*.833),(1.34,.026,.025),dark,.002)
        for dx in (-.665,.665):
            tube("Cover handle",[(x+dx,1.11,z+side*.83),(x+dx,1.15,z+side*.96),
                                  (x+dx,1.51,z+side*.96),(x+dx,1.55,z+side*.83)],.024,steel)
        for dx in (-.56,.56):
            rod((x+dx,.4,z+side*.87),(x+dx,.63,z+side*.87),.049,brass,6)
    # Rising main turns into the overhead common header.
    path=[(2.38,1.47,z),(2.48,1.47,z)]
    path += [(2.48+.28*sin(i*pi/16),1.75-.28*cos(i*pi/16),z) for i in range(1,9)]
    path += [(2.76,4.82,z),(2.63,5.02,z),(2.4,5.1,z)]
    tube("Rising main",path,.215,finish,32)
    for y in (2.17,3.96,4.32):
        ring(2.76,z,y,.299,.095,steel,8)
    for y in (2.42,2.57):
        ring(2.76,z,y,.22,.072,yellow)
    for i in range(6):
        B("Mineral run", (2.975,3.85-i*.048,z+.02*sin(i)), (.012,.053,.048-i*.006), rust, 0)


def access():
    # Fascia and stanchions follow the authored stair pitch, including the landings.
    for x,z,across in ((1.5,-8,True),(6.65,-.65,False),(7.55,4.98,True)):
        def at(u,y,v):
            return (x+u,y,z+v) if across else (x+v,y,z-u)
        for i in range(11):
            u, y = (i+.5)*.32, 2.2-i*.2
            B("Tread",at(u,y+.005,0),(.317,.01,1.79) if across else (1.79,.01,.317),tread,.002)
            B("Nosing",at(u+.127,y+.014,0),(.056,.011,1.76) if across else (1.76,.011,.056),yellow,.002)
            for v in (-.92,.92):
                B("Stringer web",at(u,y-.21,v),(.32,.4,.06) if across else (.06,.4,.32),blue,.004)
                B("Baluster",at(u,y+.48,v),(.093,.985,.093),blue)
                rod(at(u,y-.13,v-.053),at(u,y-.13,v+.053),.037,steel,6)
        for v in (-.92,.92):
            for y,r,mat in ((3.29,.054,yellow),(2.84,.03,steel),(2.11,.064,dark)):
                rod(at(0,y,v),at(3.52,y-2.2,v),r,mat)
    for x,z,w,d in ((-2.25,-6.05,7.5,.09),(1.455,-9.55,.09,.9),(1.455,-6.45,.09,.9),
                    (5.77,2.615,.09,6.53),(9.09,-.6,3.1,.09),(10.59,1.7,.09,4.7),
                    (9.09,4,3.1,.09),(6.635,5.83,1.83,.09)):
        count = max(1,round(max(w,d)/1.25))
        for i in range(count+1):
            t = i/count-.5
            u,v=x+t*(w-.09),z+t*(d-.09)
            B("Socket",(u,2.28,v),(.134,.16,.134),dark)
            B("Post",(u,2.74,v),(.083,.98,.083),blue)
        B("Handrail cap",(x,3.234,z),(w+.01,.052,d+.01),yellow)
        B("Toe guard",(x,2.27,z),(w,.13,d),blue)
    for x,z,w,d in ((8.18,1.7,4.92,4.7),(6.635,4.965,1.83,1.83),(-2.25,-8,7.5,4)):
        B("Deck plate",(x,2.204,z),(w,.008,d),tread,0)
        for i in range(1,round(w)):
            B("Expansion strip",(x-w/2+i,2.21,z),(.024,.005,d),dark,0)
        for side in (-1,1):
            B("Deck chord",(x,2.09,z+side*d/2),(w,.22,.056),blue)
    for x,z in ((5.85,3.87),(10.12,.2),(10.12,3.35),(5.85,-.5),(5.85,5.75)):
        B("Base plate",(x,.06,z),(.46,.12,.46),dark)
        B("Support",(x,1,z),(.28,2,.28),blue)
        B("Bearing",(x,1.92,z),(.41,.15,.41),steel)
        for dx in (-.18,.18):
            for dz in (-.18,.18):
                rod((x+dx,.11,z+dz),(x+dx,.155,z+dz),.033,steel,6)
    for x,z,length in ((4.89,1.55,1.8),(-.7,1.1,6.9),(8.93,3.3,1.45)):
        B("Drain bed",(x,.004,z),(.32,.008,length),dark,0)
        for i in range(int(length/.075)):
            B("Grate",(x,.012,z-length/2+.044+i*.075),(.29,.012,.032),steel,0)
        for dx in (-.16,.16):
            B("Rebate",(x+dx,.01,z),(.027,.02,length),rust,0)


def equipment():
    # High vent at the end of the suction branch. Keep the live wheel and glass visible.
    for z in (-2.6,2.6):
        vertical_unit(z,blue if z>0 else green)
    rod((2.4,5.1,-10),(2.4,5.1,10),.25,blue,32)
    for z in (-8,-4.7,-1,1,4.5,8):
        rod((2.4,5.1,z-.068),(2.4,5.1,z+.068),.328,steel,32)
        rod((2.4,5.37,z),(2.4,8.97,z),.026,dark)
    for x,z in ((-4.65,-2.5),(-4.65,4.1)):
        B("Accumulator foundation",(x,.22,z),(1.94,.44,2.41),plaster)
        B("Welded cradle",(x,1.3,z),(1.78,1.88,2.28),blue)
        for y,r,t,mat in ((2.27,.98,.14,dark),(3.3,.82,1.94,paint),(4.31,.9,.13,steel),
                          (4.47,.75,.21,paint),(4.62,.52,.12,paint),(4.74,.26,.14,dark)):
            ring(x,z,y,r,t,mat)
        for y in (2.48,3.92):
            ring(x,z,y,.84,.083,yellow)
        tube("Balance branch",[(x,4.7,z),(x,5.1,z),(x+.3,5.4,z),(x+.8,5.4,z)],.129,steel)
    rod((-3.85,5.4,-10),(-3.85,5.4,10),.2,paint,32)
    for z in (-6,-2,2,7.5):
        rod((-3.85,5.4,z-.09),(-3.85,5.4,z+.09),.27,dark,32)
        rod((-3.85,5.55,z),(-3.85,6.62,z),.027,steel)
    B("Suction casing",(5.42,1.68,1.55),(.36,3.37,.39),blue)
    rod((5.42,.04,1.55),(5.42,3.62,1.55),.247,blue,32)
    for y in (.18,.99,1.59,2.29,3.24):
        ring(5.42,1.55,y,.306,.082,steel,8)
    tube("Feed",[(5.42,2.54,1.55),(5.42,2.54,1.2),(5.13,2.54,.91),
                 (1.92,2.54,.91),(1.6,2.54,1.21),(1.6,2.54,1.92)],.162,blue,32)
    for x in (2.58,4.35):
        rod((x-.067,2.54,.91),(x+.067,2.54,.91),.216,steel,32)
    for y in (.18,1.88):
        ring(8.65,.72,y,.21,.11,steel,8)
    rod((5.55,3.49,1.55),(5.75,3.49,1.55),.085,steel,8)
    rod((5.7,3.49,1.55),(5.81,3.49,1.55),.053,brass)
    kit.float_indicator(5.33,2.89,2.10,m)
    for y in (2.62,3.16):
        tube("Takeoff",[(5.42,y,1.55),(5.42,y,2.10),(5.33,y,2.10)],.028)
    # Reserve motor, return pipe and viewing glass use the same coordinate frame as the valves.
    booster()
    for x,z,y,w,d in ((5.93,2.88,3.4,.30,.54),(8.75,2.88,3.4,.30,.54),(5.82,3.55,3.34,.22,.42)):
        B("Control pedestal",(x,(y+2.2)/2,z),(w+.012,y-2.2,d+.012),blue,.015)
        B("Weather hood",(x,y+.025,z),(w+.073,.06,d+.07),steel)
        B("Collar",(x,2.4,z),(w+.04,.17,d+.04),dark)
    for x,y,z,w,hgt,d in ((-2.66,2.89,-8,.4,1.38,1.22),(-5.2,1,1.5,.15,2,1.3),
                           (10.12,1.21,3.35,.26,.97,.24),(1.6,1.2,5.7644,.8,2.4,.4)):
        B("Enamel enclosure",(x,y,z),(w+.025,hgt+.022,d+.022),paint,.009)
        B("Overhang",(x,y+hgt/2+.04,z),(w+.092,.072,d+.09),dark)
        for dz in (-.4,.4):
            B("Folded edge",(x,y,z+dz*d),(w+.04,hgt,.038),steel,.004)
    kit.float_indicator(-2.38,3.64,-8,m)
    for z in (-7.72,-8.26):
        rod((-2.57,3.52,z),(-2.57,3.83,z),.024,steel)
    for z in (.96,1.21,1.79,2.04):
        rod((-5.19,2,z),(-5.19,4.5,z),.037,steel)
    tube("Post voice line",[(-5.18,5.3,2.59),(-5.18,1.61,2.59),(-5.04,1.45,2.59),(-4.85,1.45,2.59)],.05)
    for i in range(6):
        rod((-4.85+i*.02,1.45,2.59),(-4.829+i*.02,1.45,2.59),.05+.003*i*i,yellow,24)
    rod((-4.73,1.45,2.59),(-4.726,1.45,2.59),.107,dark,24)
    for z in (-7.45,-7.2,-6.95):
        rod((-5.7,3.7,z),(-5.7,5.15,z),.063,steel)


def transfer():
    # Capped transfer volumes. Keep every reveal outside the crossing plane.
    for direction,base in ((-1,2.2),(1,0)):
        for side in (-1,1):
            B("Transfer leaf",(.545*side,base+1.335,11.238*direction),(1.075,2.66,.103),green,.017)
            for y,ht in ((.65,.89),(1.65,.73),(2.32,.32)):
                B("Pressed rib",(.545*side,base+y,11.168*direction),(.846,ht,.045),blue,.011)
            for dx in (.12,.96):
                B("Runner",(dx*side,base+1.34,11.14*direction),(.042,2.6,.05),steel)
            for y in (1.33,1.41,1.49):
                B("Transfer band",(.55*side,base+y,11.13*direction),(.88,.044,.022),yellow,.002)
        for i in range(11):
            B("Threshold",((i-5)*.188,base+.008,10.06*direction),(.122,.015,.19),yellow,0)
    # The outlet landing is the dry inspection point for the discharge main.
    for x in (-1.46,1.48):
        B("Lock lamp bracket",(x,3.08,8.42),(.21,.22,.32),dark)
    for z in (6.7,7.65,8.6,9.5):
        B("Lock ceiling joist",(0,3.22,z),(4.5,.23,.15),blue)
    B("Lock canopy",(0,3.43,8.1),(4.5,.18,3.96),dark)
    tube("Inspection main",[(-1.92,2.55,6.1),(-1.92,2.55,9.45),
                            (-1.92,2.33,9.72),(-1.92,.19,9.72)],.19,blue,32)
    for z in (6.54,7.9,9.34):
        rod((-1.92,2.55,z-.063),(-1.92,2.55,z+.063),.259,steel,24)
        rod((-1.92,2.76,z),(-1.92,3.18,z),.025,dark)
    for i in range(11):
        B("Inspection walkway", (0,.008,6.35+i*.305),(1.36,.016,.27),tread,.003)
    # Seal bench in the downstream lock, with a stripped coupling and replacement studs.
    B("Tool chest",(-4.8,.46,8.6),(1.53,.93,1.78),green,.014)
    B("Bench top",(-4.8,.945,8.6),(1.61,.05,1.88),tread)
    for y in (.24,.47,.7):
        B("Drawer",(-4.02,y,8.6),(.045,.2,1.58),blue)
        B("Pull",(-3.98,y,8.6),(.047,.04,.36),steel)
    ring(-4.84,8.2,1.04,.39,.145,steel,10)
    ring(-4.84,8.2,1.15,.19,.22,brass)
    for i in range(5):
        rod((-4.97,.997,8.82+i*.1),(-4.73,.997,8.82+i*.1),.026,steel)
        rod((-4.97,.997,8.82+i*.1),(-4.91,.997,8.82+i*.1),.045,dark,6)
    B("Maintenance sheet",(-4.35,.975,8.96),(.34,.006,.47),m["ivory"],0)
    for i in range(7):
        B("Log ruling",(-4.455+.035*i,.979,8.96),(.002,.002,.41),dark,0)
    rod((-4.12,.981,8.92),(-4.12,.981,9.1),.007,yellow,6)
    # Work light lead, service drops and the starter's actual contactor line.
    tube("Starter feed",[(-5.19,4.5,.96),(-5.19,4.8,.96),(-4.97,5,.96),
                         (1.4,5,.96),(1.6,4.81,.96),(1.6,4.81,1.84),(1.6,4.09,1.84)],.043,dark)
    for z in (1.21,1.79,2.04):
        tube("Conduit elbow",[(-5.19,4.5,z),(-5.19,4.6,z),(-5.41,4.84,z),(-5.99,4.84,z)],.037,steel)
    for y in (2.36,3.73):
        B("Conduit clip",(-5.14,y,1.5),(.036,.075,1.28),steel)
    for x,z in ((1.6,-2.6),(1.6,2.6),(-4.65,4.1),(-4.65,-2.5)):
        for side in (-1,1):
            for i in range(6):
                B("Keep clear",(x+side*1.13,.009,z-.9+i*.35),(.064,.006,.24),yellow,0)
    for z in (-9.3,-5.1,-.3,3.7,7.2):
        B("Slab joint",(3,.004,z),(17.95,.005,.026),dark,0)
    for i in range(12):
        B("Stone riser",(-3.5+i*.38,1.08,-5.989),(.368,2.15,.018),plaster,.002)
    for x in (-4.95,-.85,.88,3.51,7.32,10.66):
        B("Ceiling service run",(x,8.59,0),(.078,.075,20),steel)
    B("Plant floor",(3,-.014,0),(17.995,.034,19.995),floor,0)


def lights():
    lamps = [e for e in level["entity"] if e["classname"]=="render_light"]
    for group in level["entity_group"]:
        if group["classname"]=="render_light":
            lamps.extend(group["entries"])
    for lamp in lamps:
        width = lamp.get("fixture_width",0)
        if not width:
            continue
        x,y,z = lamp["origin"]
        B("Pendant tray",(x,y+.088,z),(width+.145,.108,.382),blue)
        for dx in (-width*.4,width*.4):
            rod((x+dx,y+.15,z),(x+dx,2 if y<2 else 3.24 if 6<z<10 else 9,z),.014,dark,8)
        for dz in (-.177,.177):
            B("Reflector lip",(x,y+.046,z+dz),(width+.12,.094,.03),steel,.003)


def booster():
    R, pipe, flange, float_indicator = kit.R, kit.pipe, kit.flange, kit.float_indicator
    B("Stage II drive housing", (9.34, 2.58, 2.34), (1.70, .762, 1.92), m["blue"], .012)
    B("Stage II skid deck", (9.34, 2.96, 2.34), (1.72, .07, 1.94), m["dark"], .006)
    R("Stage II motor", (9.34, 3.25, 2.52), (9.34, 3.25, 3.17), .26, m["blue"], 48)
    for z in (2.58, 2.68, 2.78, 2.88, 2.98, 3.08):
        R("Stage II motor cooling fin", (9.34, 3.25, z), (9.34, 3.25, z+.022), .28, m["blue"], 48)
    R("Stage II coupling cover", (9.34, 3.25, 2.29), (9.34, 3.25, 2.53), .14, m["ochre"], 32)
    R("Stage II pump casting", (9.34, 3.25, 1.58), (9.34, 3.25, 2.31), .31, m["blue"], 48)
    flange("Stage II inlet flange", 9.34, 3.25, 1.58, m["steel"])
    pipe("Stage II independent inlet", [(9.34, 3.25, 1.58), (9.34, 3.25, .94),
                                       (9.12, 3.25, .72), (8.65, 3.25, .72), (8.65, 0, .72)],
         .084, m["blue"])
    pipe("Stage II upper vent", [(8.65, 3.25, .72), (8.65, 4.20, .72), (8.65, 4.20, .52)], .047, m["steel"])
    float_indicator(8.56, 3.58, 1.93, m)
    for y in (3.31, 3.85):
        pipe("Stage II float takeoff", [(8.56, y, 1.93), (8.83, y, 1.93),
                                       (8.83, y, .72), (8.65, y, .72)], .028, m["steel"])
    pipe("Stage II discharge", [(9.49, 3.42, 1.97), (9.49, 4.58, 1.97),
                                (12.01, 4.58, 1.97)], .075, m["steel"])
    flange("Stage II discharge wall sleeve", 11.97, 4.58, 1.97, m["dark"], "x", .13)


if __name__ == "__main__":
    frame()
    access()
    equipment()
    transfer()
    lights()
    h.export("pump_hall")
