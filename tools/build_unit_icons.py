#!/usr/bin/env python3
"""Iconos de las unidades (unit_icon_<id>.png, 56 × 38, dentro de los paquetes de unidades
native/*/sd/unit/VerN_unitNN*.cpk del repo; el de la versión más nueva manda) -> ui/units/gNNN.fmp + ui/units.dat.

Van a su tamaño (el lienzo de 640 los dibuja al doble: a la mitad quedan como están), cada uno en su hoja, en
grupos de 64 por archivo; units.dat 'FIC1' como icons.dat (id = la unidad de UnitMst, por rareza).

Uso: build_unit_icons.py CARPETA_CPK SALIDA
"""
import io
import re
import struct
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_mapfx  # noqa: E402
from cpk import Cpk  # noqa: E402

GROUP = 64


def version(p):
    m = re.search(r'Ver(\d+)_', p.name)
    return int(m.group(1)) if m else 0


def main(cpkdir, out):
    out = Path(out)
    (out / 'units').mkdir(parents=True, exist_ok=True)
    found = {}
    for f in sorted(Path(cpkdir).glob('*unit*.cpk'), key=version):
        c = Cpk(f)
        for e in c.entries:
            m = re.fullmatch(r'unit_icon_(\d+)\.png', e.path)
            if m:
                found.setdefault(int(m.group(1)), []).append((c, e))   # de la versión más vieja a la más nueva
    ids = sorted(found)
    for g in range(0, len(ids), GROUP):
        pages = []
        for i in ids[g:g + GROUP]:
            im = None
            for c, e in reversed(found[i]):   # la más nueva que se pueda leer
                try:
                    im = Image.open(io.BytesIO(c.read(e))).convert('RGBA')
                    break
                except Exception:   # noqa: BLE001 (algún archivo comprimido que cpk.py no lee)
                    continue
            pages.append(im or Image.new('RGBA', (56, 38), (0, 0, 0, 0)))
        build_mapfx.write_pages(pages, out / 'units' / f'g{g // GROUP:03d}.fmp')
    blob = struct.pack('<4sII', b'FIC1', len(ids), len(ids))
    blob += b''.join(struct.pack('<IHH', i, k, 0) for k, i in enumerate(ids))
    (out / 'units.dat').write_bytes(blob)
    print(len(ids), 'iconos,', (len(ids) + GROUP - 1) // GROUP, 'archivos')


if __name__ == '__main__':
    main(*sys.argv[1:3])
