#!/usr/bin/env python3
"""Texturas de los efectos BISHAMON horneados → fx/tex/<nombre>.fmp (una hoja de 8 bits con paleta cada una).

  python3 build_fx_textures.py CARPETA_PNG SALIDA _tex.json [_tex.json ...]

_tex.json lo escribe tools/bishamon/bake_batch.py (texturas que usa cada variante).  Los .fbe guardan las uv
normalizadas (0..1 = toda la imagen), así que cada imagen se estira a potencias de 2 (máximo MAX px por lado:
la PSP no pasa de 512 y la RAM es poca) y la uv no cambia.  El nombre del archivo es el del .fbe
(tools/bishamon/fbe.py short(): si pasa de 40 letras, recorte + crc32).
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'bishamon'))
from build_mapfx import write_pages  # noqa: E402
from fbe import short  # noqa: E402

MAX = 256


def pot_floor(n: int) -> int:
    p = 8
    while p * 2 <= n:
        p *= 2
    return p


def main() -> int:
    src, out = Path(sys.argv[1]), Path(sys.argv[2])
    names = set()
    for t in sys.argv[3:]:
        for used in json.loads(Path(t).read_text()).values():
            names.update(used)
    out.mkdir(parents=True, exist_ok=True)
    made = missing = 0
    total = 0
    for name in sorted(names):
        dst = out / (short(name) + '.fmp')
        if dst.exists():
            continue
        png = src / (name + '.png')
        if not png.exists():
            missing += 1
            continue
        im = Image.open(png).convert('RGBA')
        w = min(MAX, pot_floor(im.width) if im.width & (im.width - 1) == 0 else pot_floor(im.width * 2 - 1))
        h = min(MAX, pot_floor(im.height) if im.height & (im.height - 1) == 0 else pot_floor(im.height * 2 - 1))
        if (w, h) != im.size:
            im = im.resize((w, h), Image.LANCZOS)
        write_pages([im], dst)
        total += dst.stat().st_size
        made += 1
    print(f'texturas {made} nuevas ({total / 1e6:.1f} MB), faltan {missing}, de {len(names)}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
