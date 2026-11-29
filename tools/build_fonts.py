"""Fuentes de números de la batalla (BMFont de font/*.fnt + .png) → fonts/<nombre>.fnb + .fmp para la PSP.

Uso: python3 build_fonts.py <common.cpk> <carpeta de salida>
     common.cpk = static/client/game-assets (assets/common.cpk), carpeta font/.

BitmapLabelUtil::createBitmapLabelEx(fuente, capa, x, y, texto, ancla, …, escala) toma la fuente de la tabla
0x365d9c0 (puntero por id: 0 unit_num12 … 27 battle_damage, 28 battle_recover, 36 battle_chain, 50 physics,
51 magic, 52 complex, 53..56 chain_damage_mag_*, 34 battle_num34 y 35 battle_num48: las cifras de la
pantalla de avance entre oleadas).

.fnb (little endian): 'FNB1', u16 n.º de letras, u16 alto de línea, luego n × 16 B
  {u16 código, u16 x, u16 y, u16 ancho, u16 alto, s16 xoffset, s16 yoffset, s16 xadvance}
.fmp: la hoja tal cual (8 bits con paleta, como las de los mapas), una sola imagen.
"""
import re
import struct
import sys
from pathlib import Path

from PIL import Image

import cpk
from build_mapfx import write_pages

FONTS = ['battle_damage', 'battle_recover', 'battle_damage_physics', 'battle_damage_magic',
         'battle_damage_complex', 'battle_chain', 'battle_chain_damage_mag_white', 'battle_chain_damage_mag_blue',
         'battle_chain_damage_mag_yellow', 'battle_chain_damage_mag_red', 'battle_num34', 'battle_num48']


def parse_fnt(text: str):
    line_h = 0
    chars = []
    for line in text.splitlines():
        kv = dict(re.findall(r'(\w+)=("[^"]*"|\S+)', line))
        if line.startswith('common'):
            line_h = int(kv.get('lineHeight', 0))
        elif line.startswith('char '):
            chars.append(tuple(int(kv[k]) for k in ('id', 'x', 'y', 'width', 'height', 'xoffset', 'yoffset',
                                                    'xadvance')))
    if not line_h and chars:
        line_h = max(c[4] for c in chars)
    return line_h, chars


def main() -> int:
    c = cpk.Cpk(Path(sys.argv[1]))
    out = Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    files = {e.path: e for e in c.entries}
    for name in FONTS:
        fnt = c.read(files[f'font/{name}.fnt']).decode('utf-8')
        img = Image.open(__import__('io').BytesIO(c.read(files[f'font/{name}.png']))).convert('RGBA')
        line_h, chars = parse_fnt(fnt)
        blob = bytearray(b'FNB1' + struct.pack('<HH', len(chars), line_h))
        for ch in chars:
            blob += struct.pack('<HHHHHhhh', *ch)
        (out / f'{name}.fnb').write_bytes(blob)
        write_pages([img], out / f'{name}.fmp')
        print(name, img.size, len(chars), 'letras')
    return 0


if __name__ == '__main__':
    sys.exit(main())
