"""Original station-key and legend UV layout, rendered with the shipped font."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GRAPHICS = ROOT / "content/graphics/station_kit"
FONT = ROOT / "assets/fonts/RobotoMono-Regular.ttf"
KEYBOARD_ROWS = (
    ([2, 2, 7, 2, 2], ("CTRL", "ALT", "", "ALT", "CTRL"), "0.,="),
    ([2]+[1]*11+[2], ("SHIFT", *"ZXCVBNM,./\\", "SHIFT"), "123+"),
    ([1.75]+[1]*11+[2.25], ("CAPS", *"ASDFGHJKL;'", "ENTER"), "456-"),
    ([1.5]+[1]*12+[1.5], ("TAB", *"QWERTYUIOP[]", "\\"), "789*"),
    ([1]*13+[2], (*"`1234567890-=", "<-"), ("F1", "F2", "F3", "/")),
)
DESK_LABELS = ("DRAWINGS", "LOGS", "FORMS")
RACK_LABEL = "CONTROL AC-12"
HATCH_LABEL = "FILTER 06"


def printed(draw, text, x, y, size, color, bounds):
    from PIL import ImageFont
    size = max(5, round(size))
    while True:
        font = ImageFont.truetype(str(FONT), size)
        rect = draw.textbbox((x, y), text, font=font, anchor="mm")
        if (rect[0] >= bounds[0] and rect[1] >= bounds[1]
                and rect[2] <= bounds[2] and rect[3] <= bounds[3]):
            break
        size -= 1
        if size < 5:
            raise ValueError(f"Legend does not fit: {text}")
    draw.text((x, y), text, font=font, anchor="mm", fill=color)


def keyboard():
    from PIL import Image, ImageDraw
    width, height = 512, 180
    image = Image.new("RGB", (width, height), (193,185,161))
    draw = ImageDraw.Draw(image)
    labels = []
    def key(x, y, span, text):
        x += span*.0115
        px, py = round((x+.256)*1000), round((y+.377)*1000)
        sy, half = height-1-py, round(span*11.5)
        if span != 1 and text:
            draw.rectangle((px-half,height-(py+14),px+half-1,height-(py-14)-1), fill=(72,93,85))
        if text:
            labels.append((text,px,sy,min(15,31*span/len(text)),
                           (222,215,186) if span!=1 else (32,39,38),
                           (px-half+1,sy-12,px+half-1,sy+12)))
    for row,(spans,letters,keypad) in enumerate(KEYBOARD_ROWS):
        x,y=-.233,-.346+row*.029
        for span,text in zip(spans,letters,strict=True):
            key(x,y,span,text)
            x+=span*.023
        for i,text in enumerate(keypad):
            key(.132+i*.024,y,1,text)
    for args in labels:
        printed(draw,*args)
    return image


def cards(captions,width,height):
    from PIL import Image, ImageDraw
    size=256 if width>.25 else 128
    rows=round(size*height/width)
    image=Image.new("RGB",(size,rows*len(captions)),(200,191,162))
    draw=ImageDraw.Draw(image)
    for i,text in enumerate(captions):
        y=image.height-(i+.5)*rows
        printed(draw,text,size/2,y,min(rows*.66,size*1.38/len(text)),(32,39,38),
                (2,y-rows/2+1,size-2,y+rows/2-1))
    return image


def build():
    GRAPHICS.mkdir(parents=True,exist_ok=True)
    for name,img in (
        ("keycaps",keyboard()),("desk_legends",cards(DESK_LABELS,.063,.024)),
        ("rack_legend",cards((RACK_LABEL,),.488,.104)),
        ("hatch_legend",cards((HATCH_LABEL,),.389,.13)),
    ):
        img.save(GRAPHICS/(name+".png"))
        print(name,img.size)


if __name__=="__main__":
    build()
