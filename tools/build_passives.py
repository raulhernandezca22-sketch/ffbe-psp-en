#!/usr/bin/env python3
"""Habilidades pasivas: passives.dat para el PSP.

    python tools/build_passives.py CARPETA_MST exvius-offline/source/server/content/battle passives.dat

Pasivas = F_ABILITY_MST con KosY4a18 (CommandType) == 1. Cada pasiva trae uno o varios efectos
separados por '@': 2kq0BpnD (ProcessType) da el tipo y Ha9G5sCS los parámetros (separados por comas;
algunos son listas con '&', p. ej. varias razas). El significado de cada tipo sale de los getters de
BattleUnitPassive en libgame.so (ver docs/DESARROLLO.md, «Habilidades pasivas»).

Qué pasiva tiene cada cosa:
  unidades  F_UNIT_SERIES_LV_ACQUIRE_MST: serie woghJa61, rareza 2EusAP6T, nivel 7wV3QZ80, 1Zsh27mS
  equipo    F_EQUIP_ITEM_MST t42Xb3jV (lista de habilidades que otorga la pieza puesta)
  materia   F_MATERIA_MST GiBvPK84 (id de habilidad) — se guarda ya, para las ranuras de materia
Razas de los monstruos: F_MONSTER_PARTS_MST a9qg8vnP (Tribe, lista separada por comas).

Formato (little endian):
  cabecera  'FPS2', n.º pasivas, n.º efectos, n.º entradas de unidad, n.º unidades, n.º equipos,
            n.º materias, n.º monstruos, tamaño del bloque de dueños
  pasivas   12 B: id, primer efecto (u16), n.º efectos (u8), 0, desplazamiento del nombre (u32)
  efectos   36 B: tipo (u16), n.º parámetros (u8), máscara de parámetros que eran listas '&' (u8),
            8 × i32 (una lista '&' se guarda como máscara de bits de sus valores 0..31)
  unidades  24 B: id, primera entrada (u32), n.º entradas (u16), rareza (u8), sexo | NvType << 4 (u8),
            afinidad mágica blanca/negra/verde/azul (4 × u8), serie (u32), ranuras de materia (u8), 0 × 3
  entradas  8 B: id de habilidad o magia (u32), rareza (u8), nivel (u8), 1 si es pasiva (u16)
  equipos   20 B: id de equipo, 4 habilidades
  materias  40 B: id, habilidad, magia, precio, venta, nombre, texto, dueños (desplazamientos; 0xFFFFFFFF = sin
            dueños), categoría, EquipSlotType, tipo de magia, rango de magia (u8), grupo de límite (u16), límite (u8), 0
  monstruos 8 B: id de monstruo, máscara de razas (bit n = raza n)
  dueños    por materia con dueños: n.º (u16) + series (u32)
  nombres   texto latin-1 terminado en 0
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

HEAD = struct.Struct('<4s7I')      # + tamaño del bloque de dueños (u32) en FPS2
PASSIVE = struct.Struct('<IHBBI')
EFFECT = struct.Struct('<HBB8i')
UNIT = struct.Struct('<IIHBB4BIBB2x')   # 24 B (… ranuras de materia, DropCheckCnt DjNRx0d6)
ENTRY = struct.Struct('<IBBH')
EQUIP = struct.Struct('<I4I')
MATERIA = struct.Struct('<8I4BHBB')    # 40 B
MONSTER = struct.Struct('<IIHH')   # id, razas, LbDropLimit, SummonDropLimit (MonsterPartsMst h8V3AzqP "lb:evo")


def ndjson(path: Path) -> list[dict]:
    with path.open(encoding='utf-8') as f:
        return [json.loads(line) for line in f if line.strip()]


def num(text, default: int = 0) -> int:
    try:
        return int(str(text).strip())
    except (TypeError, ValueError):
        return default


def ids(text) -> list[int]:
    return [num(x) for x in str(text or '').split(',') if x.strip() and num(x)]


def latin(text: str) -> bytes:
    return text.replace('<br>', ' ').encode('latin-1', 'replace')[:47] + b'\0'


def parse_param(value: str) -> tuple[int, bool]:
    value = value.strip()
    if '&' in value:
        mask = 0
        for x in value.split('&'):
            v = num(x, -1)
            if 0 <= v < 32:
                mask |= 1 << v
        return mask - (1 << 32) if mask >= 1 << 31 else mask, True
    v = num(value)
    return max(-2**31, min(2**31 - 1, v)), False


def main() -> None:
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    mst, repo, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])

    names = {}
    for row in ndjson(mst / 'F_TEXT_ABILITY_NAME.ndjson'):
        names[num(row['key'].split('_')[-1])] = row['v'][0] if isinstance(row['v'], list) else row['v']
    passives: dict[int, dict] = {}
    for row in ndjson(mst / 'F_ABILITY_MST.ndjson'):
        if row.get('KosY4a18') == '1':
            passives[num(row['Ga5V42LZ'])] = row

    # quién tiene cada pasiva
    unit_rows = ndjson(mst / 'F_UNIT_MST.ndjson')
    # UnitSeriesLvAcquireMst: LowRare 2EusAP6T, Level 7wV3QZ80, NvType 5Mgpv8hJ, NvExLv f8vk4JrD,
    # UnlockType 59kRbpKz (getAcquieSkillList: fila válida si LowRare <= rareza y, en unidades que no son NV,
    # NvType == 0). LowRare 0 = desde la rareza más baja de la serie. Las filas de despertar EX de NV
    # (NvExLv > 0) y las de desbloqueo aparte (UnlockType) no se pueden conseguir en el PSP.
    low_rarity: dict[int, int] = {}
    for row in unit_rows:
        series, rarity = num(row.get('woghJa61')), num(row.get('9fW0TePj'))
        if series and rarity:
            low_rarity[series] = min(low_rarity.get(series, 99), rarity)
    learned: dict[int, list[tuple[int, int, int, int]]] = {}
    for row in ndjson(mst / 'F_UNIT_SERIES_LV_ACQUIRE_MST.ndjson'):
        if num(row.get('f8vk4JrD')) or num(row.get('59kRbpKz')):
            continue
        series = num(row['woghJa61'])
        rarity = num(row.get('2EusAP6T')) or low_rarity.get(series, 1)
        # todas: habilidades (1Zsh27mS) y magias (i6kc1jN0); la PSP separa las pasivas con la bandera
        for aid in ids(row.get('1Zsh27mS')) + ids(row.get('i6kc1jN0')):
            learned.setdefault(series, []).append((aid, rarity, num(row.get('7wV3QZ80')),
                                                   num(row.get('5Mgpv8hJ'))))
    equip = []
    for row in ndjson(mst / 'F_EQUIP_ITEM_MST.ndjson'):
        got = [a for a in ids(row.get('t42Xb3jV')) if a in passives][:4]
        if got:
            equip.append((num(row['J1YX9kmM']), got))
    # materia: habilidad t42Xb3jV (pasiva o activa) o magia GiBvPK84; categoría 6m9jvhMF; EquipSlotType g5bs7Y4j
    # (1 = solo la ranura extra); precio E61qF5Lp / venta bz6RS3pI. MateriaLimitMst: grupos de materia con un
    # máximo puesto a la vez (cNSmWmn1). Dueños: AbilityMst 6p90IFnC (LimitOwner, series de unidad que pueden
    # llevarla; UnitSkillLimitOwnerUtil::isSkillLimitOwner compara con UnitMst+0xec = serie).
    owners_of = {num(r['Ga5V42LZ']): ids(r.get('6p90IFnC')) for r in ndjson(mst / 'F_ABILITY_MST.ndjson')
                 if r.get('6p90IFnC')}
    magic_rows = {num(r['QV1HE7Wq']): r for r in ndjson(mst / 'F_MAGIC_MST.ndjson')}
    groups: dict[int, tuple[int, int]] = {}
    for gi, row in enumerate(ndjson(mst / 'F_MATERIA_LIMIT_MST.ndjson')):
        for mid in ids(row.get('H5jBL0Vf')):
            groups[mid] = (gi + 1, num(row.get('cNSmWmn1')))
    mat_names = {}
    for fname, key in (('F_TEXT_MATERIA_NAME.ndjson', 'name'), ('F_TEXT_MATERIA_EXPLAIN_SHORT.ndjson', 'desc')):
        if (mst / fname).exists():
            for row in ndjson(mst / fname):
                v = row['v'][0] if isinstance(row['v'], list) else row['v']
                mat_names.setdefault(num(row['key'].split('_')[-1]), {})[key] = v
    materia_rows = sorted(ndjson(mst / 'F_MATERIA_MST.ndjson'), key=lambda r: num(r['H5jBL0Vf']))
    materia = [r for r in materia_rows if num(r['H5jBL0Vf'])]

    used = {r[0] for rows in learned.values() for r in rows if r[0] in passives}
    used |= {a for _, got in equip for a in got}
    used |= {a for r in materia for a in ids(r.get('t42Xb3jV'))[:1] if a in passives}
    # las de las Vision Cards (F_VISION_CARD_LV_ACQUIRE_MST 1Zsh27mS; la PSP las pide por id con passives_extra)
    if (mst / 'F_VISION_CARD_LV_ACQUIRE_MST.ndjson').exists():
        used |= {a for r in ndjson(mst / 'F_VISION_CARD_LV_ACQUIRE_MST.ndjson') for a in ids(r.get('1Zsh27mS'))
                 if a in passives}

    # pasivas y sus efectos
    effects, table, name_blob, kinds = [], [], bytearray(), {}
    index: dict[int, int] = {}
    for aid in sorted(used):
        row = passives[aid]
        types = str(row.get('2kq0BpnD') or '').split('@')
        params = str(row.get('Ha9G5sCS') or '').split('@')
        first = len(effects)
        for kind, param in zip(types, params):
            values, lists = [0] * 8, 0
            parts = [] if param.strip() in ('', 'none') else param.split(',')
            for i, p in enumerate(parts[:8]):
                values[i], is_list = parse_param(p)
                if is_list:
                    lists |= 1 << i
            effects.append(EFFECT.pack(num(kind), min(8, len(parts)), lists, *values))
            kinds[num(kind)] = kinds.get(num(kind), 0) + 1
        index[aid] = len(table)
        table.append(PASSIVE.pack(aid, first, len(effects) - first, 0, len(name_blob)))
        name_blob += latin(names.get(aid, ''))

    # unidades: lo que aprende su serie hasta su rareza
    units, entries = [], []
    for row in sorted(unit_rows, key=lambda r: num(r.get('3HriTp6B'))):
        uid, rarity, nv = num(row.get('3HriTp6B')), num(row.get('9fW0TePj')), num(row.get('5Mgpv8hJ'))
        rows = sorted(r[:3] for r in set(learned.get(num(row.get('woghJa61')), []))
                      if r[1] <= rarity and (nv or not r[3]))
        if not uid:
            continue
        # afinidad mágica 5VtY0SIU (blanca, negra, verde, azul: UnitMst::getMagicLevel), ranuras de materia 19ykfMgL
        aff = [num(x) for x in (str(row.get('5VtY0SIU') or '0,0,0,0').split(',') + ['0'] * 4)[:4]]
        units.append(UNIT.pack(uid, len(entries), len(rows), rarity,
                               (num(row.get('UbSL8C7i')) & 15) | (nv & 15) << 4,   # Sex | NvType << 4
                               *[max(0, min(255, a)) for a in aff], num(row.get('woghJa61')),
                               max(0, min(4, num(row.get('19ykfMgL')))), max(0, min(255, num(row.get('DjNRx0d6'))))))
        entries.extend(ENTRY.pack(aid, r, min(255, lv), 1 if aid in passives else 0) for aid, r, lv in rows)

    monsters = {}
    lines = (repo / 'F_MONSTER_PARTS_MST.tsv').read_text(encoding='utf-8').replace('\r\n', '\n').split('\n')
    fields = json.loads(lines[0].lstrip('#').strip())['fields']
    for part in (dict(zip(fields, line.split('\t'))) for line in lines[1:] if line):
            mask = 0
            for t in ids(part.get('a9qg8vnP')):
                if t < 32:
                    mask |= 1 << t
            mid = num(part['xqartN26'])
            limits = [num(x) for x in str(part.get('h8V3AzqP') or '0:0').replace(',', ':').split(':')] + [0, 0]
            old = monsters.get(mid, (0, None))
            # cristales que puede soltar (MonsterUnit::initialize → getLbDropLimit / getSummonDropLimit); la parte 1 manda
            lim = old[1] if old[1] is not None else (min(65535, limits[0]), min(65535, limits[1]))
            monsters[mid] = (old[0] | mask, lim)

    owner_blob = bytearray()
    mat_bin = []
    for r in materia:
        mid = num(r['H5jBL0Vf'])
        ability = (ids(r.get('t42Xb3jV')) or [0])[0]
        magic = num(r.get('GiBvPK84'))
        owners = owners_of.get(ability, [])
        owner_off = 0xFFFFFFFF
        if owners:
            owner_off = len(owner_blob)
            owner_blob += struct.pack(f'<H{len(owners)}I', len(owners), *owners)
        text = mat_names.get(mid, {})
        name_off = len(name_blob); name_blob += latin(text.get('name', ''))
        desc_off = len(name_blob); name_blob += latin(text.get('desc', ''))
        m = magic_rows.get(magic, {})
        group, limit = groups.get(mid, (0, 0))
        mat_bin.append(MATERIA.pack(mid, ability, magic, num(r.get('E61qF5Lp')), num(r.get('bz6RS3pI')), name_off,
                                    desc_off, owner_off, num(r.get('6m9jvhMF')), num(r.get('g5bs7Y4j')),
                                    num(m.get('6X0fxsdw')), num(m.get('52KBR9qV')), group, min(255, limit), 0))
    blob = HEAD.pack(b'FPS3', len(table), len(effects), len(entries), len(units), len(equip), len(mat_bin),
                     len(monsters)) + struct.pack('<I', len(owner_blob))
    blob += b''.join(table) + b''.join(effects) + b''.join(units) + b''.join(entries)
    blob += b''.join(EQUIP.pack(e, *(got + [0] * 4)[:4]) for e, got in sorted(equip))
    blob += b''.join(mat_bin)
    blob += b''.join(MONSTER.pack(m, k, *lim) for m, (k, lim) in sorted(monsters.items()))
    blob += bytes(owner_blob) + bytes(name_blob)
    out.write_bytes(blob)
    print(f'{len(table)} pasivas, {len(effects)} efectos, {len(units)} unidades ({len(entries)} entradas), '
          f'{len(equip)} equipos, {len(materia)} materias, {len(monsters)} monstruos con raza; '
          f'{len(blob) / 1024:.0f} KB')
    print('tipos más comunes:', sorted(kinds.items(), key=lambda kv: -kv[1])[:25])


if __name__ == '__main__':
    main()
