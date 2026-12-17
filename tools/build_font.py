#!/usr/bin/env python3
"""Rebuild the antialiased monochrome font atlas and matching advances on macOS."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

root = Path(__file__).resolve().parents[1]
font = ImageFont.truetype(str(root / 'assets/fonts/OpenSans.ttf'), 58)
codes = list(range(32, 127)) + list(range(0x410, 0x450)) + [
    0x401, 0x451, 0x00AE, 0x2122, 0x00A9,
    0x2014, 0x2013, 0x2018, 0x2019, 0x201C, 0x201D, 0x2026, 0x00AB, 0x00BB, 0x00B7,
]
cell_w, cell_h, columns = 64, 80, 16
image = Image.new('RGB', (1024, 2000), (0, 0, 0))
draw = ImageDraw.Draw(image)
for i, code in enumerate(codes):
    x, y = (i % columns) * cell_w, (i // columns) * cell_h
    tile = Image.new('RGB', (256,320)); td=ImageDraw.Draw(tile)
    large=ImageFont.truetype(str(root / 'assets/fonts/OpenSans.ttf'),232)
    td.text((12,-32),chr(code),font=large,fill='white')
    image.paste(tile.resize((64,80),Image.Resampling.LANCZOS),(x,y))
# Bold digits for the battery percentage are kept in the same atlas.
bold = ImageFont.truetype(str(root / 'assets/fonts/OpenSans.ttf'), 58)
bold.set_variation_by_axes([700,100])
bold_chars = '0123456789%-'
for i,code in enumerate(codes):
    tile=Image.new('RGB',(256,320)); td=ImageDraw.Draw(tile)
    bf=ImageFont.truetype(str(root / 'assets/fonts/OpenSans.ttf'),232);bf.set_variation_by_axes([700,100])
    td.text((12,-32),chr(code),font=bf,fill='white')
    image.paste(tile.resize((64,80),Image.Resampling.LANCZOS),((i%16)*64,1120+(i//16)*80))
for i, char in enumerate(bold_chars):
    tile=Image.new('RGB',(256,320)); td=ImageDraw.Draw(tile)
    large_bold=ImageFont.truetype(str(root / 'assets/fonts/OpenSans.ttf'),232);large_bold.set_variation_by_axes([700,100])
    td.text((12,-40),char,font=large_bold,fill='white')
    image.paste(tile.resize((64,80),Image.Resampling.LANCZOS),(i*64,1040))
# PlayStation-style white button prompts. Draw at 4x and downsample to
# preserve coverage when the launcher renders them at Vita UI sizes.
S = 4
small_font = ImageFont.truetype(str(root / 'assets/fonts/OpenSans.ttf'), 28*S)
for index, name in enumerate(('cross', 'triangle', 'left', 'right', 'circle', 'square', 'dpad', 'select')):
    canvas = Image.new('L', (64*S, 64*S), 0)
    d = ImageDraw.Draw(canvas)
    if name in ('left', 'right'):
        d.rounded_rectangle((3*S, 13*S, 61*S, 51*S), radius=11*S, fill=255)
        label = 'L' if name == 'left' else 'R'
        box = d.textbbox((0, 0), label, font=small_font)
        d.text(((64*S-(box[2]-box[0]))//2, (64*S-(box[3]-box[1]))//2-box[1]), label, font=small_font, fill=0)
    elif name == 'select':
        d.rounded_rectangle((2*S, 15*S, 62*S, 49*S), radius=12*S, fill=255)
        select_font = ImageFont.truetype(str(root / 'assets/fonts/OpenSans.ttf'), 13*S)
        label = 'SELECT'
        box = d.textbbox((0, 0), label, font=select_font)
        d.text(((64*S-(box[2]-box[0]))//2-box[0], (64*S-(box[3]-box[1]))//2-box[1]),
               label, font=select_font, fill=0)
    elif name == 'dpad':
        d.rounded_rectangle((22*S, 5*S, 42*S, 59*S), radius=4*S, fill=255)
        d.rounded_rectangle((5*S, 22*S, 59*S, 42*S), radius=4*S, fill=255)
        d.ellipse((27*S, 27*S, 37*S, 37*S), fill=0)
    else:
        d.ellipse((3*S, 3*S, 61*S, 61*S), fill=255)
        if name == 'cross':
            d.line((21*S, 21*S, 43*S, 43*S), fill=0, width=5*S)
            d.line((43*S, 21*S, 21*S, 43*S), fill=0, width=5*S)
        elif name == 'triangle':
            d.line([(32*S, 18*S), (47*S, 44*S), (17*S, 44*S), (32*S, 18*S)], fill=0, width=4*S, joint='curve')
        elif name == 'circle':
            d.ellipse((20*S, 20*S, 44*S, 44*S), outline=0, width=4*S)
        else:
            d.rectangle((20*S, 20*S, 44*S, 44*S), outline=0, width=4*S)
    glyph = canvas.resize((64, 64), Image.Resampling.LANCZOS)
    image.paste(Image.merge('RGB', (glyph, glyph, glyph)), (index*64, 900))
    # Keep a true 16px coverage mask: linear GPU filtering alone undersamples
    # 64px symbols and loses the thin strokes at the launcher size.
    small = canvas.resize((16, 16), Image.Resampling.LANCZOS)
    image.paste(Image.merge('RGB', (small, small, small)), (index*16, 972))
    small18 = canvas.resize((18, 18), Image.Resampling.LANCZOS)
    image.paste(Image.merge('RGB', (small18, small18, small18)), (index*18, 1000))
# Supersample the battery outline; its interior stays fully transparent.
scale = 8
battery = Image.new('L', (47*scale, 21*scale), 0)
d = ImageDraw.Draw(battery)
d.rounded_rectangle((0, 0, 44*scale-1, 21*scale-1), radius=4*scale, fill=255)
d.rounded_rectangle((2*scale, 2*scale, 42*scale-1, 19*scale-1), radius=2*scale, fill=0)
d.rounded_rectangle((44*scale, 7*scale, 47*scale-1, 14*scale-1), radius=scale, fill=255)
battery = battery.resize((47, 21), Image.Resampling.LANCZOS)
image.paste(Image.merge('RGB', (battery, battery, battery)), (800, 1040))
# Inbound FTP transfer indicator, at its actual UI size with smooth coverage.
arrow=Image.new('L',(18*8,18*8),0);d=ImageDraw.Draw(arrow)
d.line((9*8,2*8,9*8,11*8),fill=255,width=2*8)
d.line([(5*8,8*8),(9*8,12*8),(13*8,8*8)],fill=255,width=2*8,joint='curve')
d.line([(3*8,13*8),(3*8,16*8),(15*8,16*8),(15*8,13*8)],fill=255,width=2*8,joint='curve')
arrow=arrow.resize((18,18),Image.Resampling.LANCZOS)
image.paste(Image.merge('RGB',(arrow,arrow,arrow)),(864,1040))
image.save(root / 'assets/font.bmp')
coverage = image.getchannel('R')
font_png = Image.new('RGBA', image.size, (255, 255, 255, 0))
font_png.putalpha(coverage)
font_png.save(root / 'assets/font.png', optimize=True)
advances = [round(font.getlength(chr(code)), 3) for code in codes]
(root / 'src/font_metrics.h').write_text(
    '// Generated by tools/build_font.py for assets/font.png.\n'
    'static const float FONT_ADV[] = {\n' +
    ', '.join(str(x) + 'f' for x in advances) + '\n};\n' +
    'static const float FONT_BOLD_ADV[] = {\n' +
    ', '.join(str(round(bold.getlength(c), 3)) + 'f' for c in bold_chars) + '\n};\n')
