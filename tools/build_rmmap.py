#!/usr/bin/env python3
"""Mapa de World of Visions (RmDungeonMapManager) -> maps/rm/.

Original (libgame.so):
  * fondo (`setBgLayout` 0x24647b4) = DungeonMst +0xa8 = F_DUNGEON_MST **7DTnc2Lt** (`map94308_1.png`,
    `dungeon_98101_1.png`…; si está vacío, «setugen.jpg»), en una capa que se desplaza en vertical (640 de ancho);
  * cada misión (`setMissionLayout` 0x2465780…): F_MISSION_MST **MxLFKZ13** = «icono,x1:y1,x2:y2,x3:y3,personaje»
    (`getPosFromMissionMst` parte por «,» y luego por «:»; y hacia abajo desde arriba del fondo): el icono
    (`IconMstList::getFileName`, F_ICON_MST qtkvrS60: 1000001 = runningevent_icon_battle.png) en (x1, y1); las que
    van más allá de la siguiente salen oscurecidas (`setMask`) y con el nombre «RM_UNKNOWN_MISSION_NAME»; el nombre
    va en (x1, y1 + alto/2 + 50);
  * el camino (`setRouteLayout` 0x2464ba8): de (x2, y2) a (x3, y3), n = máx(3, máx(|dx|, |dy|) / 28) puntos
    runningevent_road.png en el origen + (i + 1) · d / n;
  * el personaje (`RmMapCharacter::create`): el NPC de F_NPC_MST con el 5.º campo (100003300 = npc100003300.png,
    Amelia) en (x1, y1) de la misión actual (`getNowUserMissionMst`);
  * runningevent_magiccircle.png / runningevent_road.png: image/ui/quest/quest_ext3.plist
    (native/en/sd/resources/Ver162_resources_tutorial.cpk).

Salidas (todo a la mitad, como los mapas de campo):
  maps/rm/<mazmorra>.fmp  el fondo en hojas de 320 × 256
  maps/rm/common.fmp      0 icono, 1 círculo mágico, 2 punto del camino, 3..6 personaje andando hacia abajo
  maps/rm/rmmap.dat       FRM1: u32 n mazmorras, u32 n misiones; mazmorra (u32 id, u16 alto del fondo a la
                          mitad, u16 hojas); misión (u32 id, u32 mazmorra, 6 × s16 posiciones del lienzo)

Uso: build_rmmap.py CARPETA_MST CARPETA_IMAGENES(fondos, runningevent_icon_battle.png, quest_ext3.png/.plist,
     npc100003300.png) SALIDA
"""
import json
import re
import struct
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_mapfx  # noqa: E402

PAGE_H = 256


def ndjson(p):
    with open(p, encoding='utf-8') as f:
        return [json.loads(line) for line in f if line.strip()]


def plist_frames(text):
    out = {}
    for m in re.finditer(r'<key>([^<]+\.png)</key>\s*<dict>\s*<key>frame</key>\s*<string>\{\{(\d+),(\d+)\},\{(\d+),(\d+)\}\}',
                         text):
        out[m.group(1)] = tuple(int(v) for v in m.group(2, 3, 4, 5))
    return out


def half(im):
    return im.resize((max(1, im.width // 2), max(1, im.height // 2)), Image.LANCZOS)


def main(mst, src, out):
    mst, src, out = Path(mst), Path(src), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    area_name = {}
    for r in ndjson(mst / 'F_TEXT_AREA_NAME.ndjson'):
        if r['key'].startswith('MST_AREA_NAME_') and r.get('v'):
            area_name[r['key'][14:]] = r['v'][0]
    missions = [r for r in ndjson(mst / 'F_MISSION_MST.ndjson')
                if r.get('gQR24kST') == '12' and not area_name.get(r['uv60hgDW'], '').startswith('Dark Visions')
                and r.get('MxLFKZ13', '').count(',') >= 4]
    dungeons = {r['U9iHsau3']: r for r in ndjson(mst / 'F_DUNGEON_MST.ndjson')}
    dung_rows, mis_rows = [], []
    for did in sorted({m['U9iHsau3'] for m in missions}, key=int):
        bg = dungeons.get(did, {}).get('7DTnc2Lt') or 'setugen.jpg'
        path = src / bg
        if not path.exists():
            print('sin fondo', did, bg)
            continue
        im = half(Image.open(path).convert('RGBA'))
        pages = [im.crop((0, y, im.width, min(im.height, y + PAGE_H))) for y in range(0, im.height, PAGE_H)]
        build_mapfx.write_pages(pages, out / f'{did}.fmp')
        dung_rows.append(struct.pack('<IHH', int(did), im.height, len(pages)))
        for m in missions:
            if m['U9iHsau3'] != did:
                continue
            p = m['MxLFKZ13'].split(',')
            xy = [int(v) for k in (1, 2, 3) for v in p[k].split(':')]
            mis_rows.append(struct.pack('<II6h', int(m['qo3PECw6']), int(did), *xy))
    icons = {r['0HUPxDf1']: r['qtkvrS60'] for r in ndjson(mst / 'F_ICON_MST.ndjson')}
    npcs = {r['Qvb5N1WT']: r for r in ndjson(mst / 'F_NPC_MST.ndjson')}
    first = missions[0]['MxLFKZ13'].split(',')
    assert {m['MxLFKZ13'].split(',')[0] for m in missions} == {first[0]}, 'más de un icono'
    assert {m['MxLFKZ13'].split(',')[4] for m in missions} == {first[4]}, 'más de un personaje'
    atlas = Image.open(src / 'quest_ext3.png').convert('RGBA')
    fr = plist_frames((src / 'quest_ext3.plist').read_text())
    pages = [half(Image.open(src / icons[first[0]]).convert('RGBA'))]
    for name in ('runningevent_magiccircle.png', 'runningevent_road.png'):
        x, y, w, h = fr[name]
        pages.append(half(atlas.crop((x, y, x + w, y + h))))
    npc = npcs[first[4]]
    sheet = Image.open(src / npc['pJ56sAEo']).convert('RGBA')
    fw, fh = (int(v) for v in npc['7DTnc2Lt'].split(',')[0].split(':'))
    for c in range(4):   # fila 0 = mirando abajo (MapObject::update)
        pages.append(half(sheet.crop((c * fw, 0, c * fw + fw, fh))))
    build_mapfx.write_pages(pages, out / 'common.fmp')
    blob = struct.pack('<4sII', b'FRM1', len(dung_rows), len(mis_rows)) + b''.join(dung_rows) + b''.join(mis_rows)
    (out / 'rmmap.dat').write_bytes(blob)
    print(f'{len(dung_rows)} mazmorras, {len(mis_rows)} misiones')


if __name__ == '__main__':
    main(*sys.argv[1:4])
