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
        # Section through an open service pit: continuous upper edge, two
        # vertical walls and bottom, with a heavy downward arrow into the gap.
        points=[(-.53,.03),(-.28,.03),(-.28,.48),(.28,.48),(.28,.03),(.53,.03)]
        draw.line([(x+r*u,y+r*v) for u,v in points],fill=ink,
                  width=max(3,int(r*.095)),joint='curve')
        draw.polygon([(x-r*.065,y-r*.49),(x+r*.065,y-r*.49),
                      (x+r*.065,y+r*.12),(x+r*.18,y+r*.12),
                      (x,y+r*.34),(x-r*.18,y+r*.12),(x-r*.065,y+r*.12)],fill=ink)
    else:
        # Drowning hazard: a submerged body, a head only just above the
        # surface, and two raised bent arms reaching out of the water.
        def limb(points,width=.10):
            draw.line([(x+r*u,y+r*v) for u,v in points],fill=ink,
                      width=max(3,int(r*width)),joint='curve')
        draw.ellipse((x-r*.13,y-r*.36,x+r*.13,y-r*.10),fill=ink)
        draw.polygon([(x-r*.12,y-r*.065),(x+r*.12,y-r*.065),
                      (x+r*.20,y+r*.17),(x-r*.20,y+r*.17)],fill=ink)
        limb([(-.14,-.015),(-.30,-.10),(-.22,-.38)])
        limb([(.14,-.015),(.31,-.12),(.26,-.32)])
        # Wave crests cover the rest of the figure so there are no exposed
        # legs or a standing-in-shallow-water reading.
        for yoff in (.16,.43):
            limb([(-.59,yoff),(-.40,yoff-.09),(-.20,yoff),(0,yoff-.09),
                  (.20,yoff),(.40,yoff-.09),(.59,yoff)],.075)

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
    d.line((20,73,w-20,73),fill=fg,width=2)
    label(d,header,23,26,w-46,30,fg,True)
    if kind=='route':
        d.rectangle((22,h-78,w-22,h-23),fill='#42594a')
    elif kind=='hazard':
        d.rectangle((22,h-78,w-22,h-23),fill=WARM)
    else:
        d.rectangle((22,h-78,w-22,h-23),fill=BLUE if kind=='room' else '#d9d1b6')
    footer_fg = IVORY if kind in ('room','route') else INK
    if kind=='equipment' and not item.get('number'):
        d.rectangle((22,85,w-22,144),fill=INK)
        label(d,item.get('tag',item['sector']),34,99,w-68,34,IVORY,True)
        label(d,item['title'],29,177,w-58,92,INK,True)
        label(d,item['detail'],30,286,w-60,36,INK)
        label(d,item.get('footer','ISOLATE BEFORE SERVICE'),30,352,w-60,25,INK)
    elif item.get('compact'):
        d.rounded_rectangle((26,95,w-26,265),radius=8,fill=SAGE,outline=INK,width=3)
        arrow(d,(w//2,180),min(205,w-90),item['arrow'],IVORY)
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
        number=item.get('number')
        glyph=bool(number or item.get('arrow') or kind=='hazard')
        left = round(w*.31) if glyph else 30
        if glyph:
            # A physical printed graphic, not a separately overlaid game glyph.
            d.rounded_rectangle((24,90,left-18,326),radius=6,fill=SAGE if number else bg,outline=fg,width=3)
            if number:
                label(d,number,(left+6)//2,131,left-62,178,IVORY,True,'center')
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
