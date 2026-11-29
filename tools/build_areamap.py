#!/usr/bin/env python3
"""Mapas de la historia (WorldScene / LandScene / AreaScene) -> maps/area/.

Original (libgame.so):
  * mundo (`WorldScene::drawLand` 0x22bb83c): fondo = WorldMst 7DTnc2Lt (world_map.jpg…, en
    native/common_lang/sd/world/VerN_world1_common.cpk); por cada tierra (F_LAND_MST) la placa
    `conti_plate1.png` (image/ui/quest/quest_ext2.plist) con su nombre en **LabelPos bgo1wq3u** (y hacia abajo,
    en px del fondo) y la marca de «siguiente» en NextLabelPos zZSYR47r;
  * tierra (`LandScene::setLayout` 0x227fc2c): fondo = LandMst 7DTnc2Lt (region_map_*.jpg, en
    native/common_lang/sd/land/VerN_land1_common.cpk) y por cada región (F_AREA_MST) la misma placa en su LabelPos;
  * región (`AreaMapManager::setLayoutAreaMap`, el original en 0x225d4c4: el símbolo exportado es un gancho de
    exvius-offline): fondo = AreaMst 7DTnc2Lt («map3_1.jpg,map3_2.jpg…», en filas y columnas según ImageLine
    89LXCa5K «columnas:filas»); por cada mazmorra (F_DUNGEON_MST) y pueblo (F_TOWN_MST) su camino
    (`setRoute`: los puntos «x:y,…» de F_MAP_ROUTE_MST 5BD2EqeT de RouteId DutE7B3F, cada uno un
    `quest_dotroad_red.png`), su icono (`setIcon`: F_ICON_MST qtkvrS60 de IconId 0HUPxDf1, centrado en
    MxLFKZ13) y su placa (`dungeon_plate1.png` / `town_plate1.png` en (x, y + alto del icono / 2) con el nombre);
    la marca del estado de la mazmorra (`getDungeonClearStateWithDungeonId`: ninguna superada → quest_new,
    algunas → nada, todas → quest_clear, y con todos los desafíos → quest_complete) en
    (x − ancho de la placa / 2, y + alto del icono / 2 − 16).
  Las imágenes están ya extraídas en static/cpk_extract/*/area/<paquete>/ del repo.

Salidas (todo a la mitad: el lienzo de 640 = el panel de 320 de la PSP):
  maps/area/w<mundo>.fmp   el fondo del mundo en piezas de 256 × 256 (por filas)
  maps/area/l_<imagen>.fmp el fondo de cada tierra (los que se repiten van una sola vez)
  maps/area/a<región>.fmp  el fondo de la región en piezas de 256 × 256 y detrás los iconos de sus mazmorras y pueblos
  maps/area/areamap.dat    FAM1: u32 n mundos, tierras, regiones, nodos, puntos, misiones; luego
                           mundo  <IHHH2x24s  (id, ancho, alto, orden, archivo)
                           tierra <IIHhhhhHH2x24s32s (id, mundo, orden, placa x/y, siguiente x/y, ancho, alto,
                                  archivo, nombre)
                           región igual con la tierra en vez del mundo
                           nodo   <IIBBHhhHH (id, región, 0 mazmorra / 1 pueblo, 0, icono = hoja del .fmp de la
                                  región o 0xffff, x, y, primer punto, n.º de puntos)
                           punto  <hh
                           misión <IB3x (por id; placa: 1 exploración quest_plate_field, 2 quest_plate_summon)

Uso: build_areamap.py CARPETA_MST CARPETA_IMAGENES(area + world_map*.jpg + region_map*.jpg) SALIDA
"""
import json
import struct
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_mapfx  # noqa: E402

TILE = 256


def ndjson(p):
    with open(p, encoding='utf-8') as f:
        return [json.loads(line) for line in f if line.strip()]


def texts(p, prefix):
    out = {}
    if not Path(p).exists():
        return out
    for r in ndjson(p):
        if r['key'].startswith(prefix):
            v = r['v'][0] if isinstance(r['v'], list) else r['v']
            out[r['key'][len(prefix):]] = v
    return out


def latin(s, n):
    return s.encode('latin-1', 'replace')[:n - 1]


def pos(s):
    try:
        x, y = s.split(':')[:2]
        return int(x), int(y)
    except (ValueError, AttributeError):
        return 0, 0


def tiles(im):
    """La imagen (ya a la mitad) en piezas de 256 × 256, por filas."""
    out = []
    for y in range(0, im.height, TILE):
        for x in range(0, im.width, TILE):
            out.append(im.crop((x, y, min(im.width, x + TILE), min(im.height, y + TILE))))
    return out


def half(im):
    return im.resize((max(1, round(im.width / 2)), max(1, round(im.height / 2))), Image.LANCZOS)


def compose(src, names, line):
    """ImageLine «columnas:filas»: las imágenes por filas; el ancho de cada columna lo da la primera fila y el alto
    de cada fila su primera imagen."""
    cols, rows = (int(v) for v in line.split(':')) if line and ':' in line else (len(names), 1)
    ims = [Image.open(src / n).convert('RGB') for n in names]
    widths = [ims[c].width for c in range(cols)]
    heights = [ims[r * cols].height for r in range(rows)]
    out = Image.new('RGB', (sum(widths), sum(heights)))
    for r in range(rows):
        for c in range(cols):
            k = r * cols + c
            if k < len(ims):
                out.paste(ims[k], (sum(widths[:c]), sum(heights[:r])))
    return out


def main(mst, src, out):
    mst, src, out = Path(mst), Path(src), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    worlds = {r['9Pb24aSy']: r for r in ndjson(mst / 'F_WORLD_MST.ndjson')}
    story = {w for w, r in worlds.items() if r.get('dw2nvP3r') == '1' and r.get('7DTnc2Lt')}
    lands = [r for r in ndjson(mst / 'F_LAND_MST.ndjson') if r['9Pb24aSy'] in story]
    areas = [r for r in ndjson(mst / 'F_AREA_MST.ndjson') if r['9Pb24aSy'] in story]
    icons = {r['0HUPxDf1']: r['qtkvrS60'] for r in ndjson(mst / 'F_ICON_MST.ndjson')}
    routes = {r['AVE2m0TD']: r['5BD2EqeT'] for r in ndjson(mst / 'F_MAP_ROUTE_MST.ndjson')}
    land_name = texts(mst / 'F_TEXT_LAND_NAME.ndjson', 'MST_LAND_NAME_')
    area_name = texts(mst / 'F_TEXT_AREA_NAME.ndjson', 'MST_AREA_NAME_')
    area_ids = {a['uv60hgDW'] for a in areas}
    nodes_src = [(0, r) for r in ndjson(mst / 'F_DUNGEON_MST.ndjson') if r['uv60hgDW'] in area_ids] + \
                [(1, r) for r in ndjson(mst / 'F_TOWN_MST.ndjson') if r['uv60hgDW'] in area_ids]

    wrec = []
    for wid in sorted(story, key=int):
        w = worlds[wid]
        im = half(Image.open(src / w['7DTnc2Lt']).convert('RGB'))
        build_mapfx.write_pages(tiles(im), out / f'w{wid}.fmp')
        wrec.append(struct.pack('<IHHH2x24s', int(wid), im.width, im.height, int(w['Z0EN6jSh']), latin(f'w{wid}', 24)))
        print('mundo', wid, im.size)

    land_img = {}
    lrec = []
    for l in sorted(lands, key=lambda r: (int(r['9Pb24aSy']), int(r['Z0EN6jSh']))):
        name = l['7DTnc2Lt'].split(',')[0]
        if name not in land_img:
            im = half(Image.open(src / name).convert('RGB'))
            stem = 'l_' + name.rsplit('.', 1)[0]
            build_mapfx.write_pages(tiles(im), out / f'{stem}.fmp')
            land_img[name] = (stem, im.width, im.height)
        stem, iw, ih = land_img[name]
        lx, ly = pos(l['bgo1wq3u'])
        nx, ny = pos(l['zZSYR47r'])
        lrec.append(struct.pack('<IIHhhhhHH2x24s32s', int(l['Esxe71j3']), int(l['9Pb24aSy']), int(l['Z0EN6jSh']),
                                lx // 2, ly // 2, nx // 2, ny // 2, iw, ih, latin(stem, 24),
                                latin(land_name.get(l['Esxe71j3'], l['Esxe71j3']), 32)))

    arec, nrec, prec = [], [], []
    for a in sorted(areas, key=lambda r: (int(r['Esxe71j3']), int(r['Z0EN6jSh']))):
        aid = a['uv60hgDW']
        full = compose(src, a['7DTnc2Lt'].split(','), a.get('89LXCa5K', '1:1'))
        im = half(full)
        pages = tiles(im)
        mine = [(k, r) for k, r in nodes_src if r['uv60hgDW'] == aid]
        mine.sort(key=lambda kr: (kr[0], int(kr[1].get('Z0EN6jSh') or 0), int(kr[1]['U9iHsau3' if kr[0] == 0 else 'Gh92V3Tx'])))
        icon_page = {}
        for k, r in mine:
            f = icons.get(r.get('0HUPxDf1'))
            if f and (src / f).exists() and f not in icon_page:
                icon_page[f] = len(pages)
                pages.append(half(Image.open(src / f).convert('RGBA')))
        build_mapfx.write_pages(pages, out / f'a{aid}.fmp')
        lx, ly = pos(a['bgo1wq3u'])
        nx, ny = pos(a['zZSYR47r'])
        arec.append(struct.pack('<IIHhhhhHH2x24s32s', int(aid), int(a['Esxe71j3']), int(a['Z0EN6jSh']),
                                lx // 2, ly // 2, nx // 2, ny // 2, im.width, im.height, latin(f'a{aid}', 24),
                                latin(area_name.get(aid, aid), 32)))
        for k, r in mine:
            first = len(prec)
            for rid in (r.get('DutE7B3F') or '').split(','):
                for p in (routes.get(rid) or '').split(','):
                    if ':' in p:
                        x, y = pos(p)
                        prec.append(struct.pack('<hh', x // 2, y // 2))
            x, y = pos(r.get('MxLFKZ13', '0:0'))
            f = icons.get(r.get('0HUPxDf1'))
            nrec.append(struct.pack('<IIBBHhhHH', int(r['U9iHsau3' if k == 0 else 'Gh92V3Tx']), int(aid), k, 0,
                                    icon_page.get(f, 0xffff), x // 2, y // 2, first, len(prec) - first))
        print('región', aid, full.size, len(mine), 'nodos', len(pages), 'hojas')

    mrec = []   # por id, para buscar por mitades
    for r in sorted(ndjson(mst / 'F_MISSION_MST.ndjson'), key=lambda r: int(r['qo3PECw6'])):
        # MissionUtil::getMissionPlateFileName (0x1a787d4): MissionSubType (+0x40 = gQR24kST) 1 → summon; MissionType
        # (+0x3c = Y4VoF8yu) 2 → field; si no quest_plate1 (las de «free» y «memory» no salen en la PSP)
        plate = 2 if r.get('gQR24kST') == '1' else 1 if r.get('Y4VoF8yu') == '2' else 0
        if plate:
            mrec.append(struct.pack('<IB3x', int(r['qo3PECw6']), plate))
    blob = struct.pack('<4s6I', b'FAM1', len(wrec), len(lrec), len(arec), len(nrec), len(prec), len(mrec))
    blob += b''.join(wrec) + b''.join(lrec) + b''.join(arec) + b''.join(nrec) + b''.join(prec) + b''.join(mrec)
    (out / 'areamap.dat').write_bytes(blob)
    print(len(wrec), 'mundos,', len(lrec), 'tierras,', len(arec), 'regiones,', len(nrec), 'nodos,', len(prec),
          'puntos,', len(mrec), 'misiones con placa propia')


if __name__ == '__main__':
    main(*sys.argv[1:4])
