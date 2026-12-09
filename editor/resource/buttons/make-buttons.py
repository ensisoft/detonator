#!/usr/bin/env python3
# Generates the large glyphs for the "create new resource" buttons in the main window.
# The label text is drawn by the button itself.
# Usage: python3 make-buttons.py   (writes the PNGs next to this script)
import math, os
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
G = 96                   # glyph size
SS = 4                   # supersampling

def S(v): return int(round(v * SS))

def glyph_canvas():
    im = Image.new('RGBA', (G * SS, G * SS), (0, 0, 0, 0))
    return im, ImageDraw.Draw(im)

def poly(d, pts, fill, outline=None, width=0):
    d.polygon([(S(x), S(y)) for x, y in pts], fill=fill, outline=outline, width=S(width) if width else 0)

def ell(d, box, fill=None, outline=None, width=0):
    d.ellipse([S(box[0]), S(box[1]), S(box[2]), S(box[3])], fill=fill, outline=outline, width=S(width) if width else 0)

def rect(d, box, fill=None, r=0, outline=None, width=0):
    d.rounded_rectangle([S(box[0]), S(box[1]), S(box[2]), S(box[3])], radius=S(r), fill=fill, outline=outline, width=S(width) if width else 0)

def line(d, pts, fill, width):
    d.line([(S(x), S(y)) for x, y in pts], fill=fill, width=S(width), joint='curve')

def material():
    im, d = glyph_canvas()
    ell(d, (6, 10, 90, 86), fill=(236, 196, 150, 255))
    # punch the thumb hole
    hole = Image.new('L', im.size, 0); hd = ImageDraw.Draw(hole)
    hd.ellipse([S(30), S(52), S(46), S(68)], fill=255)
    im.paste((0, 0, 0, 0), mask=hole)
    for (x, y, c) in [(20, 28, (226, 80, 70)), (38, 20, (250, 205, 60)), (58, 22, (110, 190, 90)),
                      (74, 38, (60, 160, 210)), (68, 62, (150, 90, 200)), (50, 74, (240, 140, 50))]:
        ell(d, (x - 7, y - 7, x + 7, y + 7), fill=c + (255,))
    return im

def particle():
    im, d = glyph_canvas()
    cx, cy = 48, 48
    cols = [(255, 190, 50), (255, 120, 40), (230, 60, 60), (255, 230, 120)]
    for i in range(14):
        a = i * 2 * math.pi / 14 + 0.2
        l = 26 + (i % 3) * 9
        c = cols[i % 4] + (255,)
        line(d, [(cx + math.cos(a) * 10, cy + math.sin(a) * 10), (cx + math.cos(a) * l, cy + math.sin(a) * l)], c, 4 if i % 2 else 3)
        ell(d, (cx + math.cos(a) * (l + 5) - 3.5, cy + math.sin(a) * (l + 5) - 3.5, cx + math.cos(a) * (l + 5) + 3.5, cy + math.sin(a) * (l + 5) + 3.5), fill=c)
    ell(d, (cx - 12, cy - 12, cx + 12, cy + 12), fill=(255, 240, 160, 255))
    ell(d, (cx - 6, cy - 6, cx + 6, cy + 6), fill=(255, 255, 255, 255))
    return im

def shape():
    im, d = glyph_canvas()
    pts = [(24, 22), (66, 18), (84, 48), (62, 80), (20, 70)]
    poly(d, pts, fill=(38, 125, 215, 255), outline=(10, 50, 110, 255), width=3)
    for x, y in pts:
        rect(d, (x - 6, y - 6, x + 6, y + 6), fill=(150, 200, 250, 255), r=2, outline=(10, 50, 110, 255), width=2)
    return im

def scene():
    im, d = glyph_canvas()
    rect(d, (4, 6, 92, 90), fill=(60, 110, 170, 255), r=6)
    ell(d, (60, 14, 82, 36), fill=(255, 215, 70, 255))
    poly(d, [(4, 70), (30, 44), (52, 64), (70, 50), (92, 68), (92, 84), (4, 84)], fill=(90, 170, 80, 255))
    rect(d, (4, 78, 92, 90), fill=(70, 140, 60, 255), r=4)
    rect(d, (21, 54, 27, 72), fill=(120, 80, 50, 255))
    ell(d, (10, 36, 38, 62), fill=(60, 140, 60, 255))
    return im

def entity():
    im, d = glyph_canvas()
    rect(d, (14, 24, 82, 78), fill=(190, 150, 100, 255), r=8, outline=(110, 80, 50, 255), width=3)
    rect(d, (14, 44, 82, 54), fill=(230, 235, 245, 255))
    # nodes
    for (x, y) in [(30, 34), (66, 66)]:
        ell(d, (x - 7, y - 7, x + 7, y + 7), fill=(70, 120, 200, 255), outline=(20, 50, 110, 255), width=2)
    line(d, [(30, 34), (48, 49), (66, 66)], (20, 50, 110, 255), 2)
    rect(d, (30, 8, 66, 22), fill=(120, 190, 240, 255), r=4)
    return im

def tilemap():
    im, d = glyph_canvas()
    n = 4; t = 22
    grass = [(110, 175, 70), (98, 162, 62)]
    water = [(80, 130, 190), (70, 118, 178)]
    path = {(0, 1), (1, 1), (1, 2), (2, 2), (3, 2), (3, 3)}
    for ty in range(n):
        for tx in range(n):
            c = (water if (tx, ty) in path else grass)[(tx + ty) % 2]
            rect(d, (4 + tx * t, 4 + ty * t, 4 + (tx + 1) * t - 1, 4 + (ty + 1) * t - 1), fill=c + (255,))
    rect(d, (4, 4, 4 + n * t - 1, 4 + n * t - 1), outline=(40, 70, 30, 255), width=2)
    return im

def ui():
    im, d = glyph_canvas()
    rect(d, (6, 10, 90, 86), fill=(235, 238, 245, 255), r=6, outline=(120, 130, 150, 255), width=2)
    rect(d, (6, 10, 90, 26), fill=(80, 120, 190, 255), r=6)
    rect(d, (6, 20, 90, 26), fill=(80, 120, 190, 255))
    rect(d, (14, 34, 52, 42), fill=(150, 160, 180, 255), r=3)
    rect(d, (14, 48, 82, 60), fill=(255, 255, 255, 255), r=3, outline=(120, 130, 150, 255), width=2)
    rect(d, (14, 68, 44, 80), fill=(90, 160, 100, 255), r=4)
    rect(d, (50, 68, 80, 80), fill=(200, 100, 90, 255), r=4)
    return im

def audio():
    im, d = glyph_canvas()
    red = (235, 70, 60, 255); dark = (150, 30, 30, 255)
    poly(d, [(36, 14), (80, 6), (80, 24), (36, 32)], fill=red)
    rect(d, (32, 14, 40, 70), fill=red)
    rect(d, (76, 8, 84, 62), fill=red)
    ell(d, (14, 58, 42, 80), fill=red, outline=dark, width=2)
    ell(d, (58, 52, 86, 74), fill=red, outline=dark, width=2)
    return im

def script():
    im, d = glyph_canvas()
    poly(d, [(18, 6), (60, 6), (80, 26), (80, 90), (18, 90)], fill=(245, 245, 250, 255), outline=(110, 110, 140, 255), width=2)
    poly(d, [(60, 6), (60, 26), (80, 26)], fill=(200, 205, 225, 255))
    rect(d, (10, 44, 88, 74), fill=(60, 70, 140, 255), r=4)
    # "LUA"-like code glyph: three little bars
    for i, c in enumerate([(240, 220, 120), (150, 220, 160), (150, 200, 250)]):
        rect(d, (18 + i * 24, 53, 32 + i * 24, 65), fill=c + (255,), r=2)
    for y in (34, ):
        rect(d, (26, y, 66, y + 4), fill=(170, 175, 200, 255), r=2)
    return im

ICONS = [('material', 'Material', material), ('particle', 'Particle System', particle), ('shape', 'Shape', shape),
         ('scene', 'Scene', scene), ('entity', 'Entity', entity), ('tilemap', 'Tilemap', tilemap),
         ('ui', 'User Interface', ui), ('audio', 'Audio', audio), ('script', 'Script', script)]

def make(name, label, fn):
    # Crop the glyph to its visible content and fit it into a square canvas so
    # that all the buttons have icons of the same size and visual extent, which
    # lets the buttons align them on the same spot.
    im = fn()
    im = im.crop(im.getbbox())
    box = G - 8
    scale = box / max(im.size)
    im = im.resize((max(1, round(im.width * scale)), max(1, round(im.height * scale))), Image.LANCZOS)
    out = Image.new('RGBA', (G, G), (0, 0, 0, 0))
    out.alpha_composite(im, ((G - im.width) // 2, (G - im.height) // 2))
    out.save(os.path.join(HERE, f'btn_{name}.png'))

if __name__ == '__main__':
    for n, l, f in ICONS:
        make(n, l, f)
