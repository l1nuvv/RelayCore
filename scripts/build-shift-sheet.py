"""Print the shift sheet for the intake desk using the shipped typeface."""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

assets = Path(__file__).resolve().parents[1] / "assets"
paper = Image.new("RGB", (480, 460), "#eedfb9")
draw = ImageDraw.Draw(paper)
ink = "#142938"
rule = "#957d59"
draw.rectangle((12, 12, 467, 447), outline=rule, width=3)
draw.line((36, 16, 36, 444), fill="#a34a34", width=5)
for y in (209, 272, 335, 421):
    draw.line((16, y, 464, y), fill=rule, width=2)
for text, x, y, size in (
    ("MERIDIAN WORKS", 51, 55, 30),
    ("SHIFT REGISTER", 51, 96, 25),
    ("LOWER GALLERIES", 51, 218, 37),
    ("CLEAR", 51, 281, 48),
    ("CLAIRE MORGAN", 136, 368, 36),
):
    font = ImageFont.truetype(str(assets / "fonts/RobotoMono-Regular.ttf"), size)
    bounds = draw.textbbox((x, y), text, font=font, anchor="lt", stroke_width=2)
    assert bounds[0] >= 37 and bounds[2] <= 463, (text, bounds)
    assert bounds[1] >= 16 and bounds[3] <= 443, (text, bounds)
    draw.text((x, y), text, font=font, anchor="lt", fill=ink, stroke_width=2)
paper.save(assets / "models/shift_sheet.bmp")
