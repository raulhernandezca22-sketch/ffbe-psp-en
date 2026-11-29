#!/usr/bin/env python3
"""Miniaturas de los espers para la lista (BeastTopScene, layout_beastTop_common.csv: beast_icon summon_frame
de 192 × 192 con la miniatura y las estrellas) -> espers/thumbs.fmp + espers/thumbs.dat.

La miniatura de cada esper y rango es «beast_thum» + lo mismo que su ilustración (F_BEAST_STATUS_MST cyzug01G
beastNR.png → beast_thumNR.png; p. ej. Leviathan = esper 12 → beast_thum171): en
native/common_lang/sd/beast/Ver30_beast1_common.cpk y la de Siren 1★ en Ver5_beast1_common_tutorial.cpk.
A la mitad (96 × 96), una hoja cada una; thumbs.dat 'FET1': u32 n; n × (u32 esper, u16 rango, u16 hoja).

Uso: build_esper_thumbs.py CARPETA_MST SALIDA beast1_common.cpk [más .cpk…]
"""
import io
import json
import struct
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_mapfx  # noqa: E402
from cpk import Cpk  # noqa: E402


def main(mst, out, *cpks):
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    files = {}
    for p in cpks:
        c = Cpk(p)
        for e in c.entries:
            files[e.path] = (c, e)
    rows, pages = [], []
    with open(Path(mst) / 'F_BEAST_STATUS_MST.ndjson', encoding='utf-8') as fh:
        status = [json.loads(line) for line in fh if line.strip()]
    for r in sorted(status, key=lambda r: (int(r['Iwfx42Wo']), int(r['9fW0TePj']))):
        name = 'beast_thum' + (r.get('cyzug01G') or '').replace('beast', '', 1)
        if name not in files:
            print('falta', r['Iwfx42Wo'], r['9fW0TePj'], name)
            continue
        c, e = files[name]
        im = Image.open(io.BytesIO(c.read(e))).convert('RGBA')
        pages.append(im.resize((im.width // 2, im.height // 2), Image.LANCZOS))
        rows.append(struct.pack('<IHH', int(r['Iwfx42Wo']), int(r['9fW0TePj']), len(pages) - 1))
    build_mapfx.write_pages(pages, out / 'thumbs.fmp')
    (out / 'thumbs.dat').write_bytes(struct.pack('<4sI', b'FET1', len(rows)) + b''.join(rows))
    print(len(rows), 'miniaturas')


if __name__ == '__main__':
    main(*sys.argv[1:])
