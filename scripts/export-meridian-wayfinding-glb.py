"""Generate room-fitted Meridian Works signage from JSON + generated PNG.

Blender 4.3+; no edits to existing .blend files. The authored editable input is
this script, the layout JSON and the artwork generator. GLB is the game source.
Run blender -b --factory-startup --python scripts/export-meridian-wayfinding-glb.py -- power
"""
from pathlib import Path
import json, sys
import bpy
import math
from mathutils import Vector

ROOT=Path(__file__).resolve().parents[1]
ART=ROOT/'content/graphics/wayfinding'
FACING={'+z':((0,0,1),(1,0,0)),'-z':((0,0,-1),(-1,0,0)),
        '+x':((1,0,0),(0,0,-1)),'-x':((-1,0,0),(0,0,1))}
CELL_W,CELL_H,COLS=1024,424,2

def local(item,u,v,d):
    n,t=FACING[item['facing']]
    x,y,z=[item['center'][i]+u*t[i]+d*n[i]+(v if i==1 else 0) for i in range(3)]
    return Vector((x,-z,y))

def material(name,rgb,rough,metal=0,image=None):
    m=bpy.data.materials.new(name)
    m.use_nodes=True
    m.use_backface_culling=True
    s=m.node_tree.nodes.get('Principled BSDF')
    s.inputs['Base Color'].default_value=(*rgb,1)
    s.inputs['Roughness'].default_value=rough
    s.inputs['Metallic'].default_value=metal
    if image:
        t=m.node_tree.nodes.new('ShaderNodeTexImage');t.image=image
        m.node_tree.links.new(t.outputs['Color'],s.inputs['Base Color'])
    return m

def mesh(item,name,verts,faces,mat,uv=None):
    objname=item['id']+' / '+name
    me=bpy.data.meshes.new(objname);me.from_pydata([local(item,*p) for p in verts],[],faces);me.update()
    o=bpy.data.objects.new(objname,me);bpy.context.collection.objects.link(o);me.materials.append(mat)
    layer=me.uv_layers.new(name='UVMap')
    for p in me.polygons:
        for li in p.loop_indices:
            i=me.loops[li].vertex_index
            layer.data[li].uv=uv[i] if uv else (.5+verts[i][0],.5+verts[i][1])
    return o

def carcase(item,name,cx,cy,w,h,back,front,corner,mat):
    # Chamfered octagonal corners; capped folded edges and back face.
    outline=[(-w/2+corner,-h/2),(w/2-corner,-h/2),(w/2,-h/2+corner),
             (w/2,h/2-corner),(w/2-corner,h/2),(-w/2+corner,h/2),(-w/2,h/2-corner),(-w/2,-h/2+corner)]
    verts=[(cx+x,cy+y,z) for z in (back,front) for x,y in outline]
    faces=[tuple(reversed(range(8))),tuple(range(8,16))]+[(i,(i+1)%8,(i+1)%8+8,i+8) for i in range(8)]
    # Runtime local t x up = n; conversion to Blender keeps handedness.
    return mesh(item,name,verts,faces,mat)

def screw(item,u,v,mat,slot):
    r=.012
    n=12
    verts=[(u+r*math.cos(2*math.pi*i/n),v+r*math.sin(2*math.pi*i/n),d) for d in (-.007,.004) for i in range(n)]
    faces=[tuple(range(n,2*n))]+[(i,(i+1)%n,(i+1)%n+n,i+n) for i in range(n)]
    mesh(item,'Captive screw',verts,faces,mat)
    carcase(item,'Screw slot',u,v,.014,.003,.0041,.005,.0005,slot)

def plate(item,i,atlas,mats):
    w,h=item['size']; mode=item['type']
    s=item.get('stand_off',.08)
    c=min(.026,h*.06)
    # Mounting brackets are actual folded feet; stand-offs match the map wall.
    for u in (-w/2+.09,w/2-.09):
        carcase(item,'Wall shoe',u,0,.105,h*.66,-s,-s+.013,.009,mats['steel'])
        if s > .054:
            carcase(item,'Stand-off web',u,0,.055,h*.54,-s+.012,-.039,.006,mats['steel'])
    if 'post_base' in item:
        bottom=item['post_base']-item['center'][1]
        top=-h*.22
        for u in (-.14,.14):
            carcase(item,'Selector mounting upright',u,(bottom+top)/2,.045,top-bottom,-s,-.026,.004,mats['steel'])
        carcase(item,'Selector mounting cross rail',0,top,w-.13,.055,-s,-.027,.006,mats['steel'])
    carcase(item,'Folded carrier',0,0,w,h,-.041,-.019,c,mats['steel'])
    carcase(item,'Retaining lip',0,0,w-.024,h-.024,-.022,-.007,c*.72,mats['warning_edge'] if mode=='hazard' else mats['edge'])
    # Graphics are a single distinct inset opaque enamel face. A 9 mm
    # retaining lip keeps screws and the plate edge out of the artwork.
    fw,fh=w-.046,h-.046
    if mode=='equipment':
        carcase(item,'Pressed identification rim',0,0,w-.015,h-.015,-.013,-.006,c*.7,mats['steel'])
    aw=min(1008,round(408*w/h)); ah=408
    x=(i%COLS)*CELL_W+8;y=(i//COLS)*CELL_H+8
    tw,th=atlas.size
    uv=[((x+.5)/tw,1-(y+ah-.5)/th),((x+aw-.5)/tw,1-(y+ah-.5)/th),
        ((x+aw-.5)/tw,1-(y+.5)/th),((x+.5)/tw,1-(y+.5)/th)]
    mesh(item,'Printed enamel', [(-fw/2,-fh/2,-.005),(fw/2,-fh/2,-.005),
          (fw/2,fh/2,-.005),(-fw/2,fh/2,-.005)],[(0,1,2,3)],mats['art'],uv)
    for u in (-w/2+.037,w/2-.037):
        for v in (-h/2+.036,h/2-.036):
            screw(item,u,v,mats['steel'],mats['edge'])

def build(sector):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    atlas=bpy.data.images.load(str(ART/f'{sector}.png'))
    mats={'steel':material('Dulled galvanized steel',(.28,.30,.29),.63,.6),
          'edge':material('Oxidized enamel edge',(.055,.068,.056),.76,.2),
          'warning_edge':material('Weathered ochre safety edge',(.37,.22,.055),.76,.15),
          'art':material('Screen printed vitreous enamel',(1,1,1),.68,0,atlas)}
    items=json.loads((ART/f'{sector}.json').read_text())
    for i,item in enumerate(items): plate(item,i,atlas,mats)
    # Coalesce each material into one batch while retaining explicit UVs.
    for mat in mats.values():
        obs=[o for o in bpy.context.scene.objects if o.type=='MESH' and o.data.materials[0]==mat]
        if not obs: continue
        bpy.ops.object.select_all(action='DESELECT')
        for o in obs:o.select_set(True)
        bpy.context.view_layer.objects.active=obs[0]
        bpy.ops.object.join()
        obs[0].name=sector+' / '+mat.name
    name='power_route_signage' if sector=='power' else 'meridian_'+sector+'_signage'
    target=ROOT/'content/models'/f'{name}.glb'
    pending=target.with_suffix('.export.glb')
    result=bpy.ops.export_scene.gltf(filepath=str(pending),export_format='GLB',export_yup=True,
        export_normals=True,export_texcoords=True,export_animations=False,export_skins=False,
        export_cameras=False,export_lights=False,export_extras=False)
    if 'FINISHED' not in result:
        raise RuntimeError(f'GLB export failed: {target}')
    pending.replace(target)

if __name__=='__main__':
    for sector in sys.argv[sys.argv.index('--')+1:]:
        build(sector)
