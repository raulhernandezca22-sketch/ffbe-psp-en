#!/usr/bin/env python3
"""Crea una unidad falsa (id 999999) con el mismo formato que FFBE, para probar sin los datos reales."""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

out = Path(sys.argv[1] if len(sys.argv) > 1 else 'synthetic')
out.mkdir(parents=True, exist_ok=True)
uid = 999999

sheet = Image.new('RGBA', (256, 256), (0, 0, 0, 0))
d = ImageDraw.Draw(sheet)
d.ellipse((0, 0, 47, 47), fill=(250, 210, 170, 255), outline=(60, 30, 20, 255), width=3)    # cabeza 48x48 @0,0
d.rectangle((64, 0, 64 + 39, 63), fill=(40, 90, 200, 255), outline=(10, 20, 60, 255), width=3)  # cuerpo 40x64 @64,0
d.rectangle((128, 0, 128 + 11, 95), fill=(200, 200, 220, 255), outline=(80, 80, 90, 255), width=2)  # espada 12x96
d.ellipse((160, 0, 223, 63), fill=(255, 220, 80, 160))                                       # destello 64x64
d.rectangle((0, 80, 15, 111), fill=(30, 30, 30, 255))                                        # pierna 16x32
sheet.save(out / f'unit_anime_{uid}.png')

HEAD = (0, 0, 48, 48)
BODY = (64, 0, 40, 64)
SWORD = (128, 0, 12, 96)
FLASH = (160, 0, 64, 64)
LEG = (0, 80, 16, 32)


def part(x, y, rect, flip=0, blend=0, opacity=100, rotate=0):
    return [x, y, flip, blend, opacity, rotate, *rect, 0]


groups = [
    # 0: reposo A (primera pieza = encima)
    [part(-24, -112, HEAD), part(40, -110, SWORD, rotate=20), part(-20, -70, BODY),
     part(-18, -8, LEG), part(2, -8, LEG, flip=1)],
    # 1: reposo B (respira)
    [part(-24, -110, HEAD), part(40, -108, SWORD, rotate=25), part(-20, -68, BODY),
     part(-18, -8, LEG), part(2, -8, LEG, flip=1)],
    # 2: ataque (espada girada + destello aditivo semitransparente)
    [part(10, -90, FLASH, blend=1, opacity=70), part(-24, -110, HEAD, flip=1),
     part(30, -60, SWORD, rotate=100), part(-20, -68, BODY), part(-18, -8, LEG), part(2, -8, LEG, flip=1)],
]
with open(out / f'unit_cgg_{uid}.csv', 'w') as f:
    for i, parts in enumerate(groups):
        fields = [i, len(parts)] + [v for p in parts for v in p]
        f.write(','.join(str(v) for v in fields) + ',\n')   # el original termina con coma

with open(out / f'unit_idle_cgs_{uid}.csv', 'w') as f:
    f.write('0,0,0,20,\n1,0,0,20,\n')
with open(out / f'unit_atk_cgs_{uid}.csv', 'w') as f:
    f.write('0,0,0,6,\n0,20,0,6,\n2,40,0,12,\n0,0,0,6,\n')
print(f'unidad de prueba en {out}')
