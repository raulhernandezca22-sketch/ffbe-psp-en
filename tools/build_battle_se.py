#!/usr/bin/env python3
"""Sonidos de las acciones de batalla → battlese.dat (+ lista de cues para build_se.py).

  python3 build_battle_se.py CARPETA_MST CARPETA_BATALLA_REPO F_EFFECT_GROUP_MST.ndjson SALIDA

Cada habilidad (F_ABILITY_MST, F_MAGIC_MST, F_LIMITBURST_MST, F_BEAST_SKILL_MST, F_MONSTER_SKILL_MST) y el
ataque normal de cada unidad (F_UNIT_MST) y monstruo (F_MONSTER_PARTS_MST, parte 1) traen
**EffectFrame 5A8SmwyC** = "cuadro:grupo:…&cuadro:grupo:…"; cada grupo de F_EFFECT_GROUP_MST trae
**SoundFrame 1fVZ3rKd** = "cuadro:cue:tipo,…" y `GameUtils::playSEWithGroupID` suena cada uno: tipo 1 →
`playBattleCommonSe` (SE.acb), si no → `playBattleSystemSe` (System.acb).  El sonido va en el cuadro del
grupo + el suyo.

Las claves son las de battle.dat (build_battle_data.py): magias y habilidades por su id (las habilidades
pisan a las magias con el mismo id, como allí), LB por su id, espers + 2 000 000 000, monstruos + 1 000 000 000.

battlese.dat ('FBS1', little endian): u32 n.º de habilidades, de unidades, de monstruos, de sonidos;
tres tablas de 12 B {u32 clave, u32 primer sonido, u16 n.º, u16 0} ordenadas por clave; sonidos de 4 B
{u16 cuadro, u16 cue | 0x8000 si es de System.acb}.
También escribe SALIDA/battle_se_used.json en el formato de build_se.py.
"""
from __future__ import annotations

import json
import struct
from battle_parts import read_parts
import sys
from pathlib import Path

ESPER_SKILL_BASE = 2_000_000_000
MONSTER_SKILL_BASE = 1_000_000_000


def num(x, d=0):
    try:
        return int(float(str(x).strip()))
    except (TypeError, ValueError):
        return d


def ndjson(path: Path):
    return [json.loads(line) for line in path.open(encoding='utf-8') if line.strip()]


def tsv(path: Path) -> list[dict]:
    """Las TSV del repo: primera línea "# {json con fields}", luego filas separadas por tabuladores."""
    lines = path.read_text(encoding='utf8').replace('\r\n', '\n').split('\n')
    fields = json.loads(lines[0].lstrip('#').strip())['fields']
    return [dict(zip(fields, line.split('\t'))) for line in lines[1:] if line]


def main() -> int:
    enc = None
    if '--encuentros' in sys.argv:   # monstruos y habilidades de event_encounters.json (encounters.py)
        i = sys.argv.index('--encuentros')
        paks = Path(sys.argv[i + 1])
        del sys.argv[i:i + 2]
        from encounters import Encounters, pak_sprites
        enc = (Encounters, pak_sprites, paks)
    mst, repo, groups_path, out = (Path(a) for a in sys.argv[1:5])
    groups = {}
    for g in ndjson(groups_path):
        snd = []
        for e in filter(None, (g.get('1fVZ3rKd') or '').split(',')):
            p = e.split(':')
            if len(p) >= 3 and p[0].strip() and p[1].strip():
                snd.append((num(p[0]), num(p[1]), num(p[2])))
        groups[num(g['qIy86WvJ'])] = snd

    def sounds(effect_frame: str) -> list[tuple[int, int, int]]:
        out_ = []
        for e in filter(None, (effect_frame or '').split('&')):
            p = e.split(':')
            if len(p) < 2:
                continue
            for f, cue, kind in groups.get(num(p[1]), []):
                if 0 <= cue < 0x8000 and num(p[0]) + f >= 0:   # hay unos pocos con cue absurdo (5017360)
                    out_.append((num(p[0]) + f, cue, kind))
        return sorted(out_)

    skills, units, monsters = {}, {}, {}
    for row in ndjson(mst / 'F_MAGIC_MST.ndjson'):
        skills[num(row['QV1HE7Wq'])] = sounds(row.get('5A8SmwyC'))
    for row in ndjson(mst / 'F_ABILITY_MST.ndjson'):
        skills[num(row['Ga5V42LZ'])] = sounds(row.get('5A8SmwyC'))
    for row in ndjson(mst / 'F_LIMITBURST_MST.ndjson'):
        skills[num(row['PR2HIc71'])] = sounds(row.get('5A8SmwyC'))
    if (mst / 'F_BEAST_SKILL_MST.ndjson').exists():
        for row in ndjson(mst / 'F_BEAST_SKILL_MST.ndjson'):
            skills[ESPER_SKILL_BASE + num(row['76LymtEu'])] = sounds(row.get('5A8SmwyC'))
    for row in tsv(repo / 'F_MONSTER_SKILL_MST.tsv'):
        skills[MONSTER_SKILL_BASE + num(row['6E5u1xrs'])] = sounds(row.get('5A8SmwyC'))
    for row in ndjson(mst / 'F_UNIT_MST.ndjson'):
        units[num(row['3HriTp6B'])] = sounds(row.get('5A8SmwyC'))
    # partes 2.. de los monstruos de varias partes: con su id de registro de battle.dat (3 000 000 000 + n)
    part_ids = read_parts(Path(sys.argv[5])) if len(sys.argv) > 5 else {}
    for row in tsv(repo / 'F_MONSTER_PARTS_MST.tsv'):
        part = num(row.get('6Yc4RkdM'), 1)
        if part == 1:
            monsters[num(row['xqartN26'])] = sounds(row.get('5A8SmwyC'))
        elif (num(row['xqartN26']), part) in part_ids:
            monsters[part_ids[(num(row['xqartN26']), part)]] = sounds(row.get('5A8SmwyC'))
    if enc:
        e = enc[0](repo.parent.parent, mst, enc[1](enc[2]))
        for sid, row in e.skill_rows.items():
            skills[MONSTER_SKILL_BASE + sid] = sounds(row.get('5A8SmwyC'))
        for new, m in e.monsters.items():
            for row in m['parts']:
                part = num(row.get('6Yc4RkdM'), 1)
                if part == 1:
                    monsters[new] = sounds(row.get('5A8SmwyC'))
                elif (new, part) in part_ids:
                    monsters[part_ids[(new, part)]] = sounds(row.get('5A8SmwyC'))

    events = bytearray()
    tables = []
    # System.acb que la PSP toca por su cuenta (cristal de LB 49 / de invocación 100, oleada 70, jefe 71,
    # derrota 76: BattleItem*Crystal::exitItemMove, WaveBattleScene, BattleGameOverScene)
    used = {'16': {}, '105': {'49': 1, '100': 1, '70': 1, '71': 1, '76': 1}}
    nev = 0
    for table in (skills, units, monsters):
        rows = bytearray()
        for key in sorted(k for k, v in table.items() if v):
            snd = table[key][:65535]
            rows += struct.pack('<IIHH', key, nev, len(snd), 0)
            for f, cue, kind in snd:
                events += struct.pack('<HH', min(f, 65535), (cue & 0x7fff) | (0 if kind == 1 else 0x8000))
                bucket = used['16' if kind == 1 else '105']
                bucket[str(cue)] = bucket.get(str(cue), 0) + 1
            nev += len(snd)
        tables.append((len(rows) // 12, rows))
    blob = struct.pack('<4sIIII', b'FBS1', tables[0][0], tables[1][0], tables[2][0], nev)
    for _, rows in tables:
        blob += rows
    blob += events
    out.mkdir(parents=True, exist_ok=True)
    (out / 'battlese.dat').write_bytes(blob)
    (out / 'battle_se_used.json').write_text(json.dumps(used))
    print(f'habilidades {tables[0][0]}, unidades {tables[1][0]}, monstruos {tables[2][0]}, sonidos {nev}, '
          f'cues {len(used["16"])} + {len(used["105"])}, {len(blob)} B')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
