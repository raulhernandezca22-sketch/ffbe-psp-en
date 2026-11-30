#!/usr/bin/env python3
"""Arma items.dat: equipo, qué puede equipar cada unidad, pueblos con sus tiendas y botín de monstruos.

  python build_items.py CARPETA_MST CARPETA_BATALLA_REPO items.dat

CARPETA_MST: F_EQUIP_ITEM_MST, F_ITEM_MST, F_TEXT_ITEM_NAME, F_TEXT_ITEM_EXPLAIN_SHORT, F_UNIT_MST, F_TOWN_MST, F_TOWN_STORE_MST, F_STORE_ITEM_MST, F_MISSION_MST,
             F_TEXT_ITEM_EQUIP_NAME, F_TEXT_ITEM_EQUIP_SHORT, F_TEXT_TOWN_NAME
CARPETA_BATALLA_REPO: F_MONSTER_PARTS_MST.tsv (botín)

Campos del juego:
  equipo:  id J1YX9kmM, hueco znGsI4f8 (1 arma, 2 escudo, 3 cabeza, 4 cuerpo, 5 accesorio), tipo 8DZGF4Nn,
           dos manos fUnkv59o == 1, rareza 52KBR9qV, HP fh31sk7B, MP PC97pWQj, ATK 9NBV1XCS, DEF Pn5w9dfh,
           MAG 84FJM3PD, SPR T8xMDAZ4, elemento al atacar Jn6BbR2P, estados al atacar SxREt1M0,
           resistencias hn42BL3Q, resistencia a estados D9Nb7jgd, variación u2I6pR9T, precio E61qF5Lp,
           venta bz6RS3pI, habilidad activa que otorga GiBvPK84
  unidad:  tipos de equipo permitidos yY7U9TsP
  pueblo:  id Gh92V3Tx, mundo 9Pb24aSy, se abre con la bandera juA0Z4m7, que pone la misión cuyo
           dIPkNn61 es esa bandera (F_MISSION_MST) o cuya fase de jefe la lleva en 1C7GDEv4; si no aparece,
           al superar la primera misión de su región uv60hgDW
  tienda:  F_TOWN_STORE_MST Z20mNDvL -> pueblo Gh92V3Tx; F_STORE_ITEM_MST tipo YWF08vZS (21 = equipo),
           id 6uIYE15X
  botín:   F_MONSTER_PARTS_MST, canales 9BetM2Ds / MZn8LC6H / g4voc2Aw / Vf5DGw07 "tipo:id:cantidad:%"
           (tipo 21 = equipo)

  consumible: F_ITEM_MST id tL6G9egd, efecto 2kq0BpnD == 71 -> habilidad Ha9G5sCS p0, precio E61qF5Lp,
           venta bz6RS3pI; en tiendas con tipo 20

Formato (little endian): "FIT2", u32 equipos, unidades, pueblos, artículos de tienda, botines, consumibles, 4 B;
  equipo 176 B (ordenado por id), unidad 16 B (id, 0, máscara u64 de tipos < 64), pueblo 48 B (id, nombre[36],
  misión que lo abre o 0, mundo), artículo 8 B (índice de pueblo u16, 0, id de equipo), botín 12 B
  (monstruo, equipo, % u16, 0) ordenado por monstruo, consumible 96 B (id, nombre[32], descripción[48],
  habilidad, precio, venta) ordenado por id.
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

EQUIP = struct.Struct('<I40s48sBBBB6iBB2x8s8b8sHHIII12x')   # + BreakAtk (74dTs6k1) tras el elemento
UNITMASK = struct.Struct('<IIQ')
TOWN = struct.Struct('<I36sIB3x')
STOCK = struct.Struct('<HHI')
DROP = struct.Struct('<IIHH')
CONSUMABLE = struct.Struct('<I32s48sIII')
assert EQUIP.size == 176 and TOWN.size == 48


def ndjson(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.read_text(encoding='utf8').splitlines() if line.strip()]


def tsv(path: Path) -> list[dict]:
    lines = path.read_text(encoding='utf8').replace('\r\n', '\n').split('\n')
    fields = json.loads(lines[0].lstrip('#').strip())['fields']
    return [dict(zip(fields, line.split('\t'))) for line in lines[1:] if line]


def num(text, default: int = 0) -> int:
    try:
        return int(float(text))
    except (TypeError, ValueError):
        return default


def nums(text: str, n: int) -> list[int]:
    return ([num(x) for x in (text or '').split(',') if x.strip()] + [0] * n)[:n]


def texts(path: Path, prefix: str) -> dict[int, str]:
    out = {}
    for row in ndjson(path):
        key = row.get('key', '')
        if key.startswith(prefix) and key[len(prefix):].isdigit():
            out[int(key[len(prefix):])] = (row.get('v') or [''])[0]
    return out


def latin(text: str, size: int) -> bytes:
    return (text or '').replace('<br>', ' ').encode('latin-1', 'replace')[:size - 1]


def clamp8(v: int) -> int:
    return max(-128, min(127, v))


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    mst, repo, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    name = texts(mst / 'F_TEXT_ITEM_EQUIP_NAME.ndjson', 'MST_EQUIP_ITEM_NAME_')
    desc = texts(mst / 'F_TEXT_ITEM_EQUIP_SHORT.ndjson', 'MST_EQUIP_ITEM_SHORTDESCRIPTION_')

    equips = {}
    for row in ndjson(mst / 'F_EQUIP_ITEM_MST.ndjson'):
        eid = num(row['J1YX9kmM'])
        english = name.get(eid, '')
        if not english or not english.isascii():
            continue
        elements = sum(1 << i for i, v in enumerate(nums(row.get('Jn6BbR2P'), 8)) if v)
        variance = nums(row.get('u2I6pR9T'), 2)
        stats = [num(row.get(k)) for k in ('fh31sk7B', 'PC97pWQj', '9NBV1XCS', 'Pn5w9dfh', '84FJM3PD', 'T8xMDAZ4')]
        equips[eid] = EQUIP.pack(
            eid, latin(english, 40), latin(desc.get(eid, ''), 48), num(row.get('znGsI4f8')),
            num(row.get('8DZGF4Nn')), 1 if row.get('fUnkv59o') == '1' else 0, num(row.get('52KBR9qV')),
            *stats, elements, max(0, min(255, num(row.get('74dTs6k1')))),   # puntos de ruptura del arma
            bytes(max(0, min(100, v)) for v in nums(row.get('SxREt1M0'), 8)),
            *[clamp8(v) for v in nums(row.get('hn42BL3Q'), 8)],
            bytes(max(0, min(100, v)) for v in nums(row.get('D9Nb7jgd'), 8)),
            variance[0] or 100, variance[1] or variance[0] or 100,
            num(row.get('E61qF5Lp')), num(row.get('bz6RS3pI')), num(row.get('GiBvPK84')))

    masks = []
    for row in ndjson(mst / 'F_UNIT_MST.ndjson'):
        uid = num(row.get('3HriTp6B'))
        mask = 0
        for t in nums(row.get('yY7U9TsP'), 32):
            if 0 < t < 64:
                mask |= 1 << t
        if uid:
            masks.append((uid, UNITMASK.pack(uid, 0, mask)))
    masks.sort()

    # pueblos: se abren al superar la misión que pone su bandera
    flag_mission, area_first = {}, {}
    for row in ndjson(mst / 'F_MISSION_MST.ndjson'):
        flag = num(row.get('dIPkNn61'))
        if flag:
            flag_mission.setdefault(flag, num(row['qo3PECw6']))
        key = (num(row.get('Z0EN6jSh')), num(row['qo3PECw6']))
        area = num(row.get('uv60hgDW'))
        if area not in area_first or key < area_first[area]:
            area_first[area] = key
    # otras banderas las pone la primera vez de una fase de jefe (1C7GDEv4) de una misión
    for row in tsv(repo / 'F_MISSION_PHASE_MST.tsv'):
        flag = num(row.get('1C7GDEv4'))
        if flag:
            flag_mission.setdefault(flag, num(row['qo3PECw6']))
    town_name = texts(mst / 'F_TEXT_TOWN_NAME.ndjson', 'MST_TOWN_NAME_')
    towns, town_index = [], {}
    for row in ndjson(mst / 'F_TOWN_MST.ndjson'):
        tid = num(row['Gh92V3Tx'])
        english = town_name.get(tid, '')
        town_index[tid] = len(towns)
        unlock = flag_mission.get(num(row.get('juA0Z4m7')))
        if unlock is None:   # sin bandera conocida: al superar la primera misión de su región
            unlock = area_first.get(num(row.get('uv60hgDW')), (0, 0))[1]
        towns.append(TOWN.pack(tid, latin(english if english.isascii() else f'Town {tid}', 36),
                               unlock, num(row.get('9Pb24aSy'))))
    # consumibles: el efecto 71 apunta a la habilidad que hace el efecto (F_ABILITY_MST)
    item_name = texts(mst / 'F_TEXT_ITEM_NAME.ndjson', 'MST_ITEM_NAME_')
    item_desc = texts(mst / 'F_TEXT_ITEM_EXPLAIN_SHORT.ndjson', 'MST_ITEM_SHORTDESCRIPTION_')
    loot_items = set()
    for part in tsv(repo / 'F_MONSTER_PARTS_MST.tsv'):
        for channel in ('9BetM2Ds', 'MZn8LC6H', 'g4voc2Aw', 'Vf5DGw07', '3frn4ILX', 'IRf10dwx', 'e5xoiC84'):
            for item in (part.get(channel) or '').split(','):
                f = item.split(':')
                if len(f) >= 4 and f[0] == '20':
                    loot_items.add(num(f[1]))
    # materiales y resultados de las recetas (F_RECIPE_MST, tipo 20) también tienen que tener nombre
    if (mst / 'F_RECIPE_MST.ndjson').exists():
        for r in ndjson(mst / 'F_RECIPE_MST.ndjson'):
            if r.get('gak9Gb3N') == '20':
                loot_items.add(num(r['6uIYE15X']))
            for t in (r.get('HS7V6Ww1') or '').split(',') + (r.get('MHNbK26X') or '').split(','):
                f = t.strip().split(':')
                if len(f) >= 3 and f[0] == '20':
                    loot_items.add(num(f[1]))
    # materiales del despertar (F_UNIT_CLASS_UP_MST / F_NV_EX_CLASS_UP_MST KCk8u0am), prismas y objetos de
    # convertir unidades (F_SACRIFICE_MST tL6G9egd, q1PJQ3eE / 1swM3H4T) y premios de los desafíos (dX6cor8j)
    for fn, keys in (('F_UNIT_CLASS_UP_MST.ndjson', ('KCk8u0am',)), ('F_NV_EX_CLASS_UP_MST.ndjson', ('KCk8u0am',)),
                     ('F_SACRIFICE_MST.ndjson', ('q1PJQ3eE', '1swM3H4T')), ('F_CHALLENGE_MST.ndjson', ('dX6cor8j',))):
        if (mst / fn).exists():
            for r in ndjson(mst / fn):
                if fn == 'F_SACRIFICE_MST.ndjson' and num(r.get('tL6G9egd')):
                    loot_items.add(num(r['tL6G9egd']))
                for key in keys:
                    for t in (r.get(key) or '').split(','):
                        f = t.strip().split(':')
                        if len(f) >= 3 and f[0] == '20':
                            loot_items.add(num(f[1]))
    # premios de los retos y del panel (F_SP_CHALLENGE_MST / F_PANEL_QUEST_MST dX6cor8j y los premios extra de
    # F_PANEL_QUEST_GROUP_MST): sus objetos también tienen que tener nombre
    for fn in ('F_SP_CHALLENGE_MST.ndjson', 'F_PANEL_QUEST_MST.ndjson', 'F_PANEL_QUEST_GROUP_MST.ndjson'):
        if (mst / fn).exists():
            for r in ndjson(mst / fn):
                for key, val in r.items():
                    if key in ('fK3W9qYA', 'zF6QIY2r') or not isinstance(val, str):
                        continue
                    if fn != 'F_PANEL_QUEST_GROUP_MST.ndjson' and key != 'dX6cor8j':
                        continue
                    for t in val.split(','):
                        f = t.strip().split(':')
                        if len(f) >= 3 and f[0] == '20':
                            loot_items.add(num(f[1]))
    # expediciones (F_EXPEDITION_MST: premios 4Ya160s7, reliquias 5Yn160s8 y consumible sO308L0M) y los objetos
    # de sus bolsas al azar y de los hitos (content/expeditions.json del repo)
    if (mst / 'F_EXPEDITION_MST.ndjson').exists():
        for r in ndjson(mst / 'F_EXPEDITION_MST.ndjson'):
            for key in ('4Ya160s7', '5Yn160s8', 'sO308L0M'):
                for t in (r.get(key) or '').split(','):
                    f = t.strip().split(':')
                    if len(f) >= 3 and f[0] == '20':
                        loot_items.add(num(f[1]))
    policy = repo.parent / 'expeditions.json'
    if policy.exists():
        pj = json.loads(policy.read_text(encoding='utf-8'))
        for items in pj['random_item_pools'].values():
            loot_items.update(num(i) for i in items)
        for t in ','.join([m['reward'] for m in pj['milestones']] + [pj['alternate_pot']]).split(','):
            f = t.strip().split(':')
            if len(f) >= 3 and f[0] == '20':
                loot_items.add(num(f[1]))
    # el objeto que abre el hueco de Vision Card (F_DEFINE_MST VISION_CARD_SACRIFICE_ITEM_ID «20:id:cantidad»)
    if (mst / 'F_DEFINE_MST.ndjson').exists():
        for r in ndjson(mst / 'F_DEFINE_MST.ndjson'):
            if r.get('AK8Nn7ta') == 'VISION_CARD_SACRIFICE_ITEM_ID':
                f = str(r.get('YjIUDJ97') or '').split(':')
                if len(f) >= 2 and f[0] == '20':
                    loot_items.add(num(f[1]))
    consumables = {}
    for row in ndjson(mst / 'F_ITEM_MST.ndjson'):
        iid = num(row['tL6G9egd'])
        english = item_name.get(iid, '')
        usable = row.get('2kq0BpnD') == '71'
        # los que no se usan en batalla (materiales) entran si algún monstruo los suelta o se roban; skill 0
        if not english or not english.isascii() or (not usable and iid not in loot_items):
            continue
        consumables[iid] = CONSUMABLE.pack(iid, latin(english, 32), latin(item_desc.get(iid, ''), 48),
                                           num((row.get('Ha9G5sCS') or '0').split(',')[0]) if usable else 0,
                                           num(row.get('E61qF5Lp')), num(row.get('bz6RS3pI')))
    store_town = {num(r['Z20mNDvL']): num(r['Gh92V3Tx']) for r in ndjson(mst / 'F_TOWN_STORE_MST.ndjson')}
    # materia (tipo 22 en tiendas y botín): sus datos van en passives.dat; aquí solo el id
    materia_ids = {num(r['H5jBL0Vf']) for r in ndjson(mst / 'F_MATERIA_MST.ndjson')} \
        if (mst / 'F_MATERIA_MST.ndjson').exists() else set()
    books = {num(r['staFu8U1']) for r in ndjson(mst / 'F_RECIPE_BOOK_MST.ndjson')} \
        if (mst / 'F_RECIPE_BOOK_MST.ndjson').exists() else set()
    stock = set()
    for row in ndjson(mst / 'F_STORE_ITEM_MST.ndjson'):
        town = store_town.get(num(row['Z20mNDvL']))
        eid = num(row['6uIYE15X'])
        if town in town_index and ((row.get('YWF08vZS') == '21' and eid in equips) or
                                   (row.get('YWF08vZS') == '20' and eid in consumables) or
                                   (row.get('YWF08vZS') == '22' and eid in materia_ids) or
                                   (row.get('YWF08vZS') == '60' and eid in books)):   # libro de recetas (recipes.dat)
            # pad = tienda dentro del pueblo (Z20mNDvL % 100: 110401 → 1), para el comando 0x44 del mapa
            stock.add((town_index[town], num(row['Z20mNDvL']) % 100, eid))
    stock_bin = [STOCK.pack(t, s, e) for t, s, e in sorted(stock)]

    # botín (clase 0) y robar (MonsterUnit::createStealItemList: 3frn4ILX normal = 1, IRf10dwx raro = 2,
    # e5xoiC84 único = 3); "tipo:id:cantidad:%", tipos 20 consumible, 21 equipo, 22 materia
    drops = set()
    for part in tsv(repo / 'F_MONSTER_PARTS_MST.tsv'):
        for kind, channels in ((0, ('9BetM2Ds', 'MZn8LC6H', 'g4voc2Aw', 'Vf5DGw07')),
                               (1, ('3frn4ILX',)), (2, ('IRf10dwx',)), (3, ('e5xoiC84',))):
            for channel in channels:
                for item in (part.get(channel) or '').split(','):
                    f = item.split(':')
                    if len(f) >= 4 and ((f[0] == '21' and num(f[1]) in equips) or (f[0] == '22' and num(f[1]) in materia_ids)
                                        or (f[0] == '20' and num(f[1]) in consumables)):
                        drops.add((num(part['xqartN26']), kind, num(f[1]), max(1, min(100, num(f[3])))))
    drop_bin = [DROP.pack(m, e, c, k) for m, k, e, c in sorted(drops)]

    out.write_bytes(struct.pack('<4s6I4x', b'FIT2', len(equips), len(masks), len(towns), len(stock_bin), len(drop_bin),
                                len(consumables))
                    + b''.join(equips[k] for k in sorted(equips)) + b''.join(b for _, b in masks)
                    + b''.join(towns) + b''.join(stock_bin) + b''.join(drop_bin)
                    + b''.join(consumables[k] for k in sorted(consumables)))
    opened = sum(1 for t in towns if struct.unpack_from('<I', t, 40)[0])
    print(f'{len(equips)} equipos, {len(masks)} unidades, {len(towns)} pueblos ({opened} con misión que los abre), '
          f'{len(stock_bin)} artículos en tiendas, {len(drop_bin)} botines y robos, {len(consumables)} consumibles '
          f'-> {out} ({out.stat().st_size / 1e6:.2f} MB)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
