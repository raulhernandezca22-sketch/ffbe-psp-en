#!/usr/bin/env python3
"""Tutoriales con imágenes (F_PICTURE_STORY_MST) -> tutorials.dat + tuto/t<id>.fmp.

Original (libgame.so): `MenuTutorial` (MENU → Help) lista las filas de PictureStoryMstList con UV40fcZK = 1 cuya
condición se cumple, y al elegir una enseña sus imágenes (r3s2vGfq, «tuto1000_1.png,tuto1000_2.png…»; 640 × 755,
de native/en/sd/tuto/*.cpk) una tras otra.  Además cada fila sale sola una vez en su pantalla (Hb8v3xnI: battle,
home, area, script, unit…) cuando el interruptor juA0Z4m7 ya está encendido (0 = siempre); al verla se enciende
SjF52z7N.  Los nombres son F_TEXT_PICTURE_STORY_NAME (MST_PICTURE_STORY_NAME_<id>).

Forzado por la PSP: cada imagen va a la MITAD (320 × 378, en piezas de 256) y se desplaza arriba / abajo en la
pantalla de 272.

Salidas:
  tutorials.dat  'FTU1', u32 n; por fila <IHHBBBxII44s> (64 B): id, orden (Z0EN6jSh), suborden (w7VR6ypY),
                 pantalla (TRIGGERS), en la lista (UV40fcZK), n.º de páginas, interruptor que hace falta,
                 interruptor que pone, nombre (latin-1)
  tuto/t<id>.fmp las páginas, 4 piezas por página (arriba izq., arriba der., abajo izq., abajo der.), FZL1

Uso: build_tutorials.py CARPETA_MST CARPETA_IMAGENES SALIDA
     (CARPETA_MST con F_PICTURE_STORY_MST.ndjson y F_TEXT_PICTURE_STORY_NAME.ndjson; las imágenes, sueltas o
     dentro de los .cpk de sd/tuto, se buscan en todas las subcarpetas; de un .cpk con «VerN» vale el N mayor)
"""
import io
import json
import re
import struct
import sys
import zlib
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_mapfx  # noqa: E402

# Hb8v3xnI → código de pantalla (tutorials.h); las que la PSP no tiene quedan en 0 (solo en la lista)
TRIGGERS = {'battle': 1, 'home': 2, 'area': 3, 'script': 4, 'unit': 5, 'unit_list': 6, 'unit_mix': 7,
            'unit_classup': 8, 'gate': 9, 'expedition': 10, 'expedition_achievement': 11, 'shop': 12,
            'visioncard': 13, 'tfa_party': 14, 'tfa_difficulty': 15, 'option': 16, 'dungeon': 17,
            'nv_unit': 18, 'ability_sublimation': 19}
NEVER = ('90000000', '999999999')   # interruptores que nunca se encienden (avisos de eventos, banners)
# Forzado por la PSP: sin cuentas en línea (vincular con Facebook / Google / Apple)
SKIP = {'90008'}
SCALE = 0.5
TILE = 256
# nombres que faltan en F_TEXT_PICTURE_STORY_NAME (el que lleva escrito la propia imagen)
NAME_FIX = {'26000': 'SEARCH CHOCOBOS'}


def ndjson(p):
    with open(p, encoding='utf-8') as f:
        return [json.loads(line) for line in f if line.strip()]


def latin(s, n):
    s = (s or '').replace('①', '1').replace('②', '2').replace('③', '3').replace('⓸', '4').replace('④', '4')
    s = s.replace('⑤', '5').replace('⑥', '6').replace('⑦', '7').replace('⑧', '8').replace('⑨', '9')
    s = s.replace('★', '*').replace('’', "'")
    return s.encode('latin-1', 'replace')[:n - 1]


def page_tiles(im):
    im = im.convert('RGBA')
    im = im.resize((round(im.width * SCALE), round(im.height * SCALE)), Image.LANCZOS)
    out = []
    for y in (0, TILE):
        for x in (0, TILE):
            out.append(im.crop((x, y, min(im.width, x + TILE), min(im.height, y + TILE))))
    return out


def main(mst, src, out):
    mst, src, out = Path(mst), Path(src), Path(out)
    (out / 'tuto').mkdir(parents=True, exist_ok=True)
    names = {}
    for j in ndjson(mst / 'F_TEXT_PICTURE_STORY_NAME.ndjson'):
        v = (j.get('v') or [''])[0]
        names[j['key'].rsplit('_', 1)[-1]] = v if v and v not in ('<na>', '?') else ''
    files = {p.name: p for p in src.rglob('*.png')}
    from cpk import Cpk
    ver = lambda p: int(m[1]) if (m := re.match(r'Ver(\d+)_', p.name)) else 0   # noqa: E731
    for pack in sorted(src.rglob('*.cpk'), key=ver):
        c = Cpk(pack)
        for e in c.entries:
            if e.path.endswith('.png'):
                files[e.path.rsplit('/', 1)[-1]] = (c, e)
    rows = []
    for j in ndjson(mst / 'F_PICTURE_STORY_MST.ndjson'):
        sid = j['2Gszu9xN']
        if j['juA0Z4m7'] in NEVER or j['SjF52z7N'] in NEVER or sid in SKIP:
            continue
        pages = [p for p in j['r3s2vGfq'].split(',') if p]
        if not pages or any(p not in files for p in pages):
            print('sin imágenes:', sid, pages)
            continue
        tiles = []
        for p in pages:
            f = files[p]
            tiles += page_tiles(Image.open(io.BytesIO(f[0].read(f[1])) if isinstance(f, tuple) else f))
        tmp = out / 'tuto' / f't{sid}.raw'
        build_mapfx.write_pages(tiles, tmp)
        raw = tmp.read_bytes()
        tmp.unlink()
        (out / 'tuto' / f't{sid}.fmp').write_bytes(b'FZL1' + struct.pack('<I', len(raw)) + zlib.compress(raw, 9))
        name = NAME_FIX.get(sid) or names.get(sid) or ''
        listed = int(j['UV40fcZK'] == '1' and bool(name))
        rows.append(struct.pack('<IHHBBBxII44s', int(sid), int(j['Z0EN6jSh']), int(j['w7VR6ypY']),
                                TRIGGERS.get(j['Hb8v3xnI'], 0), listed, len(pages), int(j['juA0Z4m7'] or 0),
                                int(j['SjF52z7N'] or 0), latin(name, 44)))
    # orden de la lista (MenuTutorial): Z0EN6jSh y luego el id
    rows.sort(key=lambda r: (struct.unpack_from('<H', r, 4)[0], struct.unpack_from('<I', r, 0)[0]))
    (out / 'tutorials.dat').write_bytes(b'FTU1' + struct.pack('<I', len(rows)) + b''.join(rows))
    size = sum(f.stat().st_size for f in (out / 'tuto').glob('*.fmp'))
    print(f'tutorials.dat: {len(rows)} tutoriales; tuto/: {size / 1e6:.1f} MB')


if __name__ == '__main__':
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(1)
    main(*sys.argv[1:])
