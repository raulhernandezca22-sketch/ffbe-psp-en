#!/usr/bin/env python3
"""Iconos de habilidades, magias, objetos, equipo, materia, LB y objetos clave (+ 0x70000000) (F_ICON_MST por el 0HUPxDf1 de cada tabla)
-> ui/icons/gNN.fmp + ui/icons.dat.

Las imágenes (112 × 112) están en native/common_lang/sd/item/VerN_item1_common.cpk (ability_N, item_N) y
VerN_item1_sg_common.cpk (global_*).  En la PSP van a 28 × 28 (la cuarta parte, para las filas de las listas),
cada uno en su hoja con su paleta, en grupos de 64 por archivo (se cargan cuando hacen falta).
icons.dat 'FIC1': u32 n ids, u32 n iconos; (u32 id, u16 icono, u16 0) ordenados por id.

Uso: build_icons.py CARPETA_MST CARPETA_CPK SALIDA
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

TABLES = [('F_ABILITY_MST', 'Ga5V42LZ'), ('F_MAGIC_MST', 'QV1HE7Wq'), ('F_ITEM_MST', 'tL6G9egd'),
          ('F_EQUIP_ITEM_MST', 'J1YX9kmM'), ('F_MATERIA_MST', 'H5jBL0Vf'), ('F_LIMITBURST_MST', 'PR2HIc71'),
          ('F_IMPORTANT_ITEM_MST', '2dfixko3')]
# los objetos clave (tickets…) tienen ids cortos que chocan con los de otras tablas: van con este bit
KEY_OFFSET = {'F_IMPORTANT_ITEM_MST': 0x70000000}   # Vision Cards: + 0x60000000 (abajo)
SIZE = 28
GROUP = 64


def main(mst, cpkdir, out):
    mst, out = Path(mst), Path(out)
    (out / 'icons').mkdir(parents=True, exist_ok=True)
    files = {}
    for f in sorted(Path(cpkdir).glob('*.cpk'), key=lambda p: (p.name.split('_', 1)[1], int(p.name[3:].split('_')[0]))):
        c = Cpk(f)
        for e in c.entries:
            files[e.path] = (c, e)
    icons = {}
    with open(mst / 'F_ICON_MST.ndjson', encoding='utf-8') as fh:
        for line in fh:
            r = json.loads(line)
            icons[r['0HUPxDf1']] = r['qtkvrS60']
    slot_of, order, ids = {}, [], {}
    for table, key in TABLES:
        with open(mst / f'{table}.ndjson', encoding='utf-8') as fh:
            for line in fh:
                r = json.loads(line)
                name = icons.get(r.get('0HUPxDf1', ''), '').rsplit('/', 1)[-1]
                if name not in files:
                    continue
                if name not in slot_of:
                    slot_of[name] = len(order)
                    order.append(name)
                i = int(r[key]) + KEY_OFFSET.get(table, 0)
                if i in ids and ids[i] != slot_of[name]:
                    continue   # el primero manda (habilidades antes que magias…)
                ids[i] = slot_of[name]
    # Vision Cards: vc_vignette_item_icon_<tarjeta>.png de los paquetes sd/visioncard (id + 0x60000000)
    for name in sorted(files):
        if name.startswith('vc_vignette_item_icon_') and name.endswith('.png'):
            cid = name[len('vc_vignette_item_icon_'):-4]
            if cid.isdigit():
                if name not in slot_of:
                    slot_of[name] = len(order)
                    order.append(name)
                ids[int(cid) + 0x60000000] = slot_of[name]
    for g in range(0, len(order), GROUP):
        pages = []
        for name in order[g:g + GROUP]:
            c, e = files[name]
            im = Image.open(io.BytesIO(c.read(e))).convert('RGBA').resize((SIZE, SIZE), Image.LANCZOS)
            pages.append(im)
        build_mapfx.write_pages(pages, out / 'icons' / f'g{g // GROUP:03d}.fmp')
    blob = struct.pack('<4sII', b'FIC1', len(ids), len(order))
    blob += b''.join(struct.pack('<IHH', i, s, 0) for i, s in sorted(ids.items()))
    (out / 'icons.dat').write_bytes(blob)
    print(len(ids), 'ids,', len(order), 'iconos,', (len(order) + GROUP - 1) // GROUP, 'archivos')


if __name__ == '__main__':
    main(*sys.argv[1:4])
