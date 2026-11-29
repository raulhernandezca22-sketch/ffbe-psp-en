#!/usr/bin/env python3
"""Arte de los estandartes de invocación (la imagen grande de la pantalla de detalle del original).

  python3 build_gacha_art.py REPO CARPETA_MST CARPETA_TEXTOS INDICE.json SALIDA/ [--cache DIR]

De dónde sale: cada estandarte de `ffbe_gacha.all_banners()` del repo (los mismos 1,119 que gacha.dat) trae en
`art` el nombre de su imagen: `detail_banner` (la de la pantalla de detalle; si no hay, `banner`). Las imágenes
están en los paquetes `native/en/sd/gacha/*.cpk` y `native/common_lang/sd/gacha/*.cpk` o sueltas en
`native/en/sd/static_banner/gacha/{main,sub}/` y `static/gacha_community/art/` del repo; se bajan con el índice
de `repo_fetch.py`.

Salida: SALIDA/gacha/art/<id del estandarte>.fmp: un .fmp sin submapas con una sola hoja (como
`build_maps.build_emote`), comprimido ('FZL1', ver fmp_link.py). Forzado por la PSP: la imagen se reduce para que
quepa en 296 × 136 px (el ancho del panel derecho de la pantalla de invocación).
"""
import io
import json
import os
import struct
import sys
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import build_maps as bm      # noqa: E402
import fmp_link             # noqa: E402
from cpk import Cpk          # noqa: E402

BOX_W, BOX_H = 296, 136


def one_image_fmp(im: Image.Image) -> bytes:
    im = im.convert('RGBA')
    s = min(BOX_W / im.width, BOX_H / im.height, 1.0)
    w, h = max(1, round(im.width * s)), max(1, round(im.height * s))
    im = im.convert('RGBa').resize((w, h), Image.Resampling.LANCZOS).convert('RGBA')
    tw, th, w, h, pal, pix = bm.page_block(im)
    blob = bytearray(64)
    table = len(blob)
    blob += b'\0' * bm.IMG_REC
    bm.align(blob)
    pal_off = len(blob)
    blob += pal
    bm.align(blob)
    pix_off = len(blob)
    blob += pix
    struct.pack_into('<HHHHIIHHI', blob, table, tw, th, w, h, pal_off, pix_off, 0, 0xffff, 0)
    bm.align(blob)
    end = len(blob)
    struct.pack_into('<4sIIIIIIIIII', blob, 0, bm.MAGIC, 0, 1, 0, table, end, end, 0, end, 0, 0)
    return fmp_link.zip(bytes(blob))


def main(repo, mst, txt, index, out, cache):
    srv = os.path.join(repo, 'source', 'server')
    os.environ.update(MST_DIR=mst, TEXT_DIR=txt, GACHA_CAMPAIGN='all', GACHA_ONLY='off', GACHA_STANDARD='1',
                      GACHA_CATALOGUE='1', GACHA_COMMUNITY='1', GACHA_NAMED='1')
    sys.path.insert(0, srv)
    cwd = os.getcwd()
    os.chdir(srv)
    import ffbe_gacha as g
    banners = g.all_banners()
    os.chdir(cwd)
    files = json.load(open(index))['files']
    by_name = {}
    for k in files:
        base = k.split('/')[-1]
        if '/gacha' in k or 'static_banner/gacha' in k or 'gacha_community/art' in k:
            by_name.setdefault(base, k)
    cache = Path(cache)
    cache.mkdir(parents=True, exist_ok=True)
    # 1) los paquetes .cpk de gacha (sus imágenes por nombre)
    cpk_files = {}
    import subprocess
    cpks = [k for k in files if k.endswith('.cpk') and ('/sd/gacha/' in k)]
    subprocess.run([sys.executable, str(HERE / 'repo_fetch.py'), 'get', index] + cpks + [str(cache), '--flat'],
                   check=True)
    for k in cpks:
        c = Cpk(cache / k.split('/')[-1])
        for e in c.entries:
            cpk_files[e.path.split('/')[-1]] = (c, e)
    # 2) las sueltas que hagan falta
    want = {}
    for b in banners:
        a = b.get('art') or {}
        name = a.get('detail_banner') or a.get('banner')
        if name:
            want[str(b['id'])] = name
    loose = sorted({n for n in want.values() if n not in cpk_files and n in by_name})
    if loose:
        listf = cache / 'sueltas.txt'
        listf.write_text('\n'.join(by_name[n] for n in loose))
        pats = [by_name[n] for n in loose]
        for i in range(0, len(pats), 200):
            subprocess.run([sys.executable, str(HERE / 'repo_fetch.py'), 'get', index] + pats[i:i + 200] +
                           [str(cache / 'loose'), '--flat'], check=True)
    dest = Path(out) / 'gacha' / 'art'
    dest.mkdir(parents=True, exist_ok=True)
    done = miss = 0
    for bid, name in want.items():
        if name in cpk_files:
            c, e = cpk_files[name]
            raw = c.read(e)
        elif (cache / 'loose' / name).exists():
            raw = (cache / 'loose' / name).read_bytes()
        else:
            miss += 1
            continue
        (dest / f'{bid}.fmp').write_bytes(one_image_fmp(Image.open(io.BytesIO(raw))))
        done += 1
    print(f'{done} estandartes con arte, {miss} sin imagen, de {len(banners)} -> {dest}')


if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) < 5:
        print(__doc__)
        sys.exit(1)
    cache = a[a.index('--cache') + 1] if '--cache' in a else '/tmp/gacha_art_cache'
    main(a[0], a[1], a[2], a[3], a[4], cache)
