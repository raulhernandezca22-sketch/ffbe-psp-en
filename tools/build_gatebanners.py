#!/usr/bin/env python3
"""Estandartes de las regiones del Vórtice (GateScene::setListLayout, layout_gate_banner.csv) -> maps/gate/.

Original: cada región del Vórtice (F_AREA_MST del mundo 2) sale en la lista como su estandarte (gate_banner,
640 × 240) = el archivo de F_ICON_MST qtkvrS60 de su IconId 0HUPxDf1 (global_spd_bn_list_NNNNN.png,
spd_bn_list_*.png…, ya extraídos en static/cpk_extract/*/area/VerN_spdungeon*/ del repo). Los que no están en el
repo (75 regiones) o no tienen icono (105) se quedan con su nombre en una placa.

Salidas (a la mitad: 320 × 120):
  maps/gate/<estandarte>.fmp  una hoja
  maps/gate/gate.dat          FGB1: u32 n; n × (u32 región, char estandarte[40]) por región

Uso: build_gatebanners.py CARPETA_MST CARPETA_IMAGENES SALIDA
"""
import json
import struct
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_mapfx  # noqa: E402


def ndjson(p):
    with open(p, encoding='utf-8') as f:
        return [json.loads(line) for line in f if line.strip()]


def main(mst, src, out):
    mst, src, out = Path(mst), Path(src), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    icons = {r['0HUPxDf1']: r['qtkvrS60'] for r in ndjson(mst / 'F_ICON_MST.ndjson')}
    done, rows = set(), []
    for a in sorted(ndjson(mst / 'F_AREA_MST.ndjson'), key=lambda r: int(r['uv60hgDW'])):
        if a['9Pb24aSy'] != '2':
            continue
        f = icons.get(a.get('0HUPxDf1'))
        if not f or not (src / f).exists():
            continue
        stem = f.rsplit('.', 1)[0][:39]
        if stem not in done:
            im = Image.open(src / f).convert('RGBA')
            im = im.resize((im.width // 2, im.height // 2), Image.LANCZOS)
            build_mapfx.write_pages([im], out / f'{stem}.fmp')
            done.add(stem)
        rows.append(struct.pack('<I40s', int(a['uv60hgDW']), stem.encode('ascii')))
    (out / 'gate.dat').write_bytes(struct.pack('<4sI', b'FGB1', len(rows)) + b''.join(rows))
    print(len(rows), 'regiones,', len(done), 'estandartes')


if __name__ == '__main__':
    main(*sys.argv[1:4])
