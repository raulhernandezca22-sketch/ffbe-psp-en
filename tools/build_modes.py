#!/usr/bin/env python3
"""Arma modes.dat: qué mazmorras del Vórtice son de un modo especial (exvius_actions_modes del repo).

  python3 build_modes.py CARPETA_MST modes.dat [event_archive.json]

F_MISSION_MST gQR24kST (el `MODE` del servidor del repo): 9 torre (Eltira's Spirit Temple, 50 pisos en 10
mazmorras), 12 Dark Visions (desfile, ParadeEntry) o World of Visions (RM, RmEntry), 13 supervivencia,
14 Road to Glory, 50 Clash of Wills.  El 12 se separa por el nombre del área (F_TEXT_AREA_NAME: «Dark Visions…»
es desfile; el resto, RM: Battle with the Benevodons, Footsteps of the High Summoner, Celestial Machinery…).

Formato (little endian): 'FMD1', u32 mazmorras; mazmorras 8 B (u32 id, u8 modo, 3 B) ordenadas por id;
u32 pisos de la torre; los ids de sus misiones en orden de piso (F_MISSION_MST Z0EN6jSh, luego id, como
`_missions('tower')`).  Modos: 1 torre, 2 RM, 3 desfile, 4 supervivencia, 5 gloria, 6 Clash of Wills.
Luego, Dark Visions (exvius_actions_modes `_parade_archive` / `_parade_complete`): u32 misiones; 16 B cada una
(u32 misión, u32 área, u32 puntos base, u32 calendario de premios) ordenadas por misión; u32 premios; 80 B cada uno
(u32 calendario, u32 clave rYGk3Q7t, u32 puntos 1UB3Hqfc, char premios dX6cor8j[68]) ordenados por calendario y
puntos.  Temporada = posición del área entre las «Dark Visions» del archivo de eventos (ordenadas por área; 0 si no
está), calendario = el n-ésimo pvS5A4kE ≥ 65000 de F_SEASON_EVENT_REWARD_MST (o el primero), y los puntos base por
temporada / mazmorra / fase como en el repo (con 0, e3RBi8EF de la misión).
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

MODE_OF_TYPE = {'9': 1, '13': 4, '14': 5, '50': 6}


def ndjson(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.read_text(encoding='utf8').splitlines() if line.strip()]


def main() -> int:
    if len(sys.argv) not in (3, 4):
        print(__doc__)
        return 2
    mst, out = Path(sys.argv[1]), Path(sys.argv[2])
    area_name = {}
    for row in ndjson(mst / 'F_TEXT_AREA_NAME.ndjson'):
        key = row.get('key', '')
        if key.startswith('MST_AREA_NAME_'):
            area_name[key[len('MST_AREA_NAME_'):]] = (row.get('v') or [''])[0]
    dungeons: dict[int, int] = {}
    tower = []
    for row in ndjson(mst / 'F_MISSION_MST.ndjson'):
        t = str(row.get('gQR24kST') or '0')
        if t == '12':
            mode = 3 if area_name.get(row['uv60hgDW'], '').startswith('Dark Visions') else 2
        else:
            mode = MODE_OF_TYPE.get(t)
        if not mode:
            continue
        dungeons[int(row['U9iHsau3'])] = mode
        if mode == 1:
            tower.append((int(row['Z0EN6jSh']), int(row['qo3PECw6'])))
    tower.sort()
    # Dark Visions
    parade, rewards = [], []
    archive = Path(sys.argv[3]) if len(sys.argv) > 3 else None
    reward_rows = ndjson(mst / 'F_SEASON_EVENT_REWARD_MST.ndjson') \
        if (mst / 'F_SEASON_EVENT_REWARD_MST.ndjson').exists() else []
    schedules = sorted({int(r['pvS5A4kE']) for r in reward_rows
                        if str(r.get('pvS5A4kE', '')).isdigit() and int(r['pvS5A4kE']) >= 65000})
    if archive and archive.exists():
        events = json.loads(archive.read_text(encoding='utf8'))['events']
        dark = sorted((e for e in events if e['name'] == 'Dark Visions'), key=lambda e: int(e['area']))
        season_of = {str(e['area']): n for n, e in enumerate(dark, 1)}
        used = set()
        for row in ndjson(mst / 'F_MISSION_MST.ndjson'):
            if str(row.get('gQR24kST')) != '12' or dungeons.get(int(row['U9iHsau3'])) != 3:
                continue
            season = season_of.get(str(row['uv60hgDW']), 0)
            schedule = schedules[min(max(season - 1, 0), len(schedules) - 1)] if schedules else 65000
            dungeon, stage = int(str(row['U9iHsau3'])[-2:]), int(row['Z0EN6jSh'])
            base = int(row.get('e3RBi8EF') or 0)
            if 1 <= season <= 3:
                base = (10000 if dungeon == 1 else 20000 if dungeon == 2 else
                        30000 if stage <= 3 else 50000 if stage == 4 else 100000)
            elif 4 <= season <= 5:
                base = (150000 if stage == 1 else 200000) if dungeon == 5 else (50000 if stage == 1 else 100000)
            elif 6 <= season <= 19:
                base = 50000 if stage == 1 else 100000
            elif 20 <= season <= 30:
                base = (30000 if stage == 1 else 80000) if dungeon <= 4 else (100000 if dungeon == 5 else 200000)
            elif season >= 31:
                base = (30000 if stage == 1 else 50000) if dungeon <= 4 else 80000
            parade.append((int(row['qo3PECw6']), int(row['uv60hgDW']), base, schedule))
            used.add(schedule)
        for r in reward_rows:
            if str(r.get('pvS5A4kE', '')).isdigit() and int(r['pvS5A4kE']) in used:
                rewards.append((int(r['pvS5A4kE']), int(r['1UB3Hqfc']), int(r['rYGk3Q7t']), r.get('dX6cor8j') or ''))
    parade.sort()
    rewards.sort()
    blob = struct.pack('<4sI', b'FMD1', len(dungeons))
    blob += b''.join(struct.pack('<IB3x', d, m) for d, m in sorted(dungeons.items()))
    blob += struct.pack('<I', len(tower)) + b''.join(struct.pack('<I', mid) for _, mid in tower)
    blob += struct.pack('<I', len(parade)) + b''.join(struct.pack('<IIII', *p) for p in parade)
    blob += struct.pack('<I', len(rewards))
    for sch, pts, key, text in rewards:
        assert len(text) < 68, text
        blob += struct.pack('<III', sch, key, pts) + text.encode('ascii').ljust(68, b'\0')
    out.write_bytes(blob)
    print(f'Dark Visions: {len(parade)} misiones, {len(rewards)} premios por puntos')
    count = {m: sum(1 for v in dungeons.values() if v == m) for m in range(1, 7)}
    print(f'{len(dungeons)} mazmorras de modos especiales {count}, torre de {len(tower)} pisos -> {out}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
