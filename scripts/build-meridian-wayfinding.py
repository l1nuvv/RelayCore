"""Raster artwork for the Meridian Works enamel signage kit (opaque sRGB atlas).

Run with Python + Pillow before export-meridian-wayfinding-glb.py. Physical
dimensions and world positions belong to the per-map JSON, not the graphics.
"""
import argparse
from pathlib import Path
from random import Random
import json
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / 'content/graphics/wayfinding'
FONT = ROOT / 'assets/fonts/RobotoMono-Regular.ttf'
CELL_W, CELL_H = 1024, 424
COLS = 2
IVORY = '#eee5cd'
INK = '#202e2b'
SAGE = '#253a32'
WARM = '#cfa45b'
BLUE = '#39575b'
RED = '#813d2c'

def label(draw, phrase, x, y, width, height, color, bold=False, align='left'):
    if not phrase:
        return
    size = height
    while size > 10:
        font = ImageFont.truetype(str(FONT), size)
        if draw.textlength(phrase, font=font) <= width:
            break
        size -= 1
    draw.text((x,y), phrase, fill=color, font=font, anchor={'left':'lt','center':'mt','right':'rt'}[align],
              stroke_width=max(1, size//42) if bold else 0, stroke_fill=color)

def arrow(draw, center, height, direction, color):
    x,y = center
    s = height / 2
    pts = [(-s,-s*.21),(.05*s,-s*.21),(.05*s,-s*.66),(s,0),(.05*s,s*.66),(.05*s,s*.21),(-s,s*.21)]
    rotate = {'right':(1,0),'left':(-1,0),'up':(0,-1),'down':(0,1)}
    a,b=rotate[direction]
    draw.polygon([(x+a*u-b*v,y+b*u+a*v) for u,v in pts],fill=color)

def hazard(draw,x,y,r,kind,ink):
    # Actual pictograms: lightning, suspended load, or person/water.
    draw.polygon([(x,y-r),(x-r*.95,y+r*.73),(x+r*.95,y+r*.73)],fill=WARM,outline=ink,width=max(2,int(r*.08)))
    if kind=='voltage':
        draw.polygon([(x+r*.10,y-r*.55),(x-r*.30,y+r*.05),(x-r*.03,y+r*.05),
                      (x-r*.12,y+r*.51),(x+r*.29,y-r*.10),(x+r*.05,y-r*.10)],fill=ink)
    elif kind=='load':
        draw.line([(x,y-r*.48),(x,y-r*.20)],fill=ink,width=int(r*.10))
        draw.arc((x-r*.20,y-r*.26,x+r*.20,y+r*.14),10,300,fill=ink,width=int(r*.09))
        # Two taut slings make the hook and load read as one assembly.
        draw.line([(x,y+r*.10),(x-r*.30,y+r*.30)],fill=ink,width=int(r*.06))
        draw.line([(x,y+r*.10),(x+r*.30,y+r*.30)],fill=ink,width=int(r*.06))
        draw.rectangle((x-r*.37,y+r*.28,x+r*.37,y+r*.49),fill=ink)
    elif kind=='fall':
        draw.ellipse((x-r*.23,y-r*.45,x-r*.02,y-r*.24),fill=ink)
        def limb(points):
            draw.line([(x+r*u,y+r*v) for u,v in points],fill=ink,width=max(3,int(r*.10)),joint='curve')
        limb([(-.10,-.20),(.05,.05)])
        limb([(-.10,-.18),(-.34,.00),(-.46,-.10)])
        limb([(-.07,-.14),(.16,-.13),(.28,-.31)])
        limb([(.05,.05),(.26,.18),(.40,.04)])
        limb([(.05,.05),(-.14,.19),(-.24,.08)])
        draw.line([(x-r*.44,y+r*.46),(x-r*.05,y+r*.46),(x-r*.05,y+r*.23),(x+r*.42,y+r*.23)],fill=ink,width=int(r*.09))
    else:
        # Front-facing, flailing figure: separate head, torso, two bent arms
        # and two splayed legs. The water surface breaks beside the waist,
        # leaving the limb silhouette unbroken, with a second wave below.
        draw.ellipse((x-r*.115,y-r*.55,x+r*.115,y-r*.32),fill=ink)
        def limb(points,width=.105):
            draw.line([(x+r*u,y+r*v) for u,v in points],fill=ink,width=max(3,int(r*width)),joint='curve')
        draw.polygon([(x-r*.105,y-r*.29),(x+r*.105,y-r*.29),(x+r*.085,y+r*.10),
                      (x-r*.085,y+r*.10)],fill=ink)
        limb([(-.085,-.25),(-.25,-.06),(-.32,-.28)])
        limb([(.085,-.25),(.25,-.06),(.32,-.28)])
        limb([(-.05,.06),(-.17,.31),(-.35,.46)])
        limb([(.05,.06),(.17,.31),(.35,.46)])
        # Water line at the thighs, split around the legs to keep them legible.
        limb([(-.57,.19),(-.44,.10),(-.31,.19),(-.24,.14)],.065)
        limb([(.24,.14),(.31,.19),(.44,.10),(.57,.19)],.065)
        limb([(-.58,.51),(-.39,.44),(-.20,.51),(0,.44),(.20,.51),(.39,.44),(.58,.51)],.055)

def artwork(item):
    # Work in image pixels with a consistently scaled 420px face height.
    h = 408
    w = round(h*item['size'][0]/item['size'][1])
    kind = item['type']
    light = kind in ('room','procedure','equipment','hazard')
    bg = IVORY if light else SAGE
    fg = INK if light else IVORY
    im=Image.new('RGB',(w,h),bg)
    d=ImageDraw.Draw(im)
    d.rounded_rectangle((7,7,w-8,h-8),radius=12,outline=fg,width=3)
    # Two narrow stamped rules, a header registration rail, and a restrained
    # stripe distinguish the institution without fictional company emblems.
    header = 'MERIDIAN WORKS'
    if item.get('legacy')=='upper':
        # The accepted upper arrow has a 0.65 m-scaled near-full height.
        # Keep registration above its precise extent rather than behind it.
        label(d,header,23,12,w-46,23,fg,True)
        d.line((20,38,w-20,38),fill=fg,width=2)
    else:
        d.line((20,73,w-20,73),fill=fg,width=2)
        label(d,header,23,26,w-46,30,fg,True)
    if kind=='route':
        d.rectangle((22,h-78,w-22,h-23),fill='#42594a')
    elif kind=='hazard':
        d.rectangle((22,h-78,w-22,h-23),fill=WARM)
    else:
        d.rectangle((22,h-78,w-22,h-23),fill=BLUE if kind=='room' else '#d9d1b6')
    footer_fg = IVORY if kind in ('room','route') else INK
    if kind=='equipment' and not item.get('legacy'):
        d.rectangle((22,85,w-22,144),fill=INK)
        label(d,item.get('tag',item['sector']),34,99,w-68,34,IVORY,True)
        label(d,item['title'],29,177,w-58,92,INK,True)
        label(d,item['detail'],30,286,w-60,36,INK)
        label(d,item.get('footer','ISOLATE BEFORE SERVICE'),30,352,w-60,25,INK)
    elif item.get('legacy')=='upper':
        # The accepted VIS-26 glyph is still an engine decal in this field.
        d.rounded_rectangle((26,42,w-26,265),radius=8,fill=SAGE,outline=INK,width=3)
        label(d,item['title'],w//2,276,w-40,55,fg,True,'center')
        label(d,item['detail'],w//2,357,w-48,21,footer_fg,False,'center')
    elif kind=='procedure':
        label(d,item['title'],28,94,w-56,59,fg,True)
        rows=item['steps']
        gap=155//len(rows)
        for i,row in enumerate(rows):
            y=164+i*gap
            index='AB'[i] if item.get('alternatives') else str(i+1)
            # Painted ordinary numerals/letters and a slash: no UI/keycap tile.
            label(d,index+' /',30,y+3,86,gap-14,fg,True)
            label(d,row,123,y+3,w-155,gap-13,fg,True)
        label(d,item['detail'],30,352,w-60,26,footer_fg)
    else:
        glyph=item.get('legacy')=='left' or item.get('arrow') or kind=='hazard'
        legacy=item.get('legacy')=='left'
        left = round(w*(.36 if legacy else .31)) if glyph else 30
        if glyph:
            # Recessed/matted field for either the old world glyph or a printed arrow.
            d.rounded_rectangle((24,80 if legacy else 90,left-18,329 if legacy else 326),radius=6,fill=('#37463c' if legacy else bg),outline=fg,width=3)
            if item.get('arrow'):
                arrow(d,((left+6)//2,208),min(left-66,155),item['arrow'],fg)
            if kind=='hazard':
                hazard(d,(left+6)//2,212,min(85,left*.39),item['hazard'],INK)
        label(d,item.get('tag',item['sector']),left+8,98,w-left-36,32,RED if light else WARM,True)
        label(d,item['title'],left+8,166,w-left-37,90,fg,True)
        label(d,item['detail'],left+8,272,w-left-39,37,fg)
        label(d,item.get('footer',{'route':'SERVICE ACCESS','room':'KEEP ACCESS CLEAR','equipment':'ISOLATE BEFORE SERVICE','hazard':'KEEP CLEAR'}[kind]),34,352,w-68,28,footer_fg)
    # Wear only along the mechanically vulnerable perimeter/fastener margins;
    # avoid impairing lettering. Damp rooms get a few gravity-aligned streaks.
    rng=Random(item['id'])
    for i in range(15):
        x=rng.randint(10,w-11); y=rng.choice([rng.randint(8,13),rng.randint(h-14,h-9)])
        d.line((x,y,min(w-9,x+rng.randint(2,10)),y),fill='#a49a80' if light else '#738077',width=1)
    if item.get('wet'):
        for x in (16,w-20):
            for k in range(3):
                d.line((x+k*2,h-29,x+k*2,h-55-rng.randrange(8,22)),fill='#a79c83' if light else '#687360',width=1)
    return im.resize((min(1008,w),h),Image.Resampling.LANCZOS)

def build(sector):
    items=json.loads((ART/f'{sector}.json').read_text())
    rows=(len(items)+COLS-1)//COLS
    atlas=Image.new('RGB',(CELL_W*COLS,CELL_H*rows),'#262d28')
    for i,item in enumerate(items):
        im=artwork(item)
        x=(i%COLS)*CELL_W+8
        y=(i//COLS)*CELL_H+8
        atlas.paste(im,(x,y))
        # Extend edge texels into unused padding for safe filtering.
        atlas.paste(im.crop((0,0,1,im.height)).resize((8,im.height)),(x-8,y))
        atlas.paste(im.crop((im.width-1,0,im.width,im.height)).resize((8,im.height)),(x+im.width,y))
        atlas.paste(im.crop((0,0,im.width,1)).resize((im.width,8)),(x,y-8))
        atlas.paste(im.crop((0,im.height-1,im.width,im.height)).resize((im.width,8)),(x,y+im.height))
    atlas.save(ART/f'{sector}.png',optimize=True)

if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('sectors',nargs='+')
    for sector in p.parse_args().sectors:
        build(sector)
