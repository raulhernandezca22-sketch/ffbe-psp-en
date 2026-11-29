#!/usr/bin/env python3
"""Clash of Wills (TFA) para la PSP: tfa.dat (FTF1).

  python3 build_tfa.py REPO CARPETA_MST tfa.dat

Lo que usa el servidor del repo (exvius_fortuna.py y exvius_actions_modes.tfa_*) y el cliente (EventGambitInfo*):
  temporadas  F_MISSION_MST gQR24kST 50: 35 mazmorras de 5 misiones (niveles 1-19, 20-39, 40-59, 60-79, 80-99);
              season_index(área): 7100..7102 → 0..2, 9500..9529 → 3..32, 7103..7104 → 33..34; temporada 7100000 + i
  gambits     F_TFA_GAMBIT_MST (d1499fb3 id, sx4kyW0i tipo, xHZj7Va5 valores, a4hXTIm0 lado: 1 enemigo / 0 grupo,
              Yc8Mm6y7 puntos, b9ee82af % de puntuación, eda4d200 % de premio) + F_TEXT_GAMBIT_NAME/EXPLAIN;
              F_TFA_GAMBIT_EVENT_MST (pvS5A4kE temporada, d4d924eb nivel de misión mínimo, i1kVPwjL gambits)
  Fortuna     content/fortuna_rewards.json: 5 tablas (una por misión) con peso y «rare»; 4 huecos
  niveles     content/clash_level_rewards.json: premios de cada nivel 1..99 de cada área (+ emblemas)

Formato (little endian):
  cabecera  'FTF1', u32 temporadas, gambits, disponibles, fortuna, premios de nivel, huecos
  temporada 80 B: área, mazmorra, temporada, misiones[5], nombre[48]
  gambit   176 B: id, tipo u8, lado u8, puntos u8, 0, puntuación u16, premio u16, valores i16[8], ref u32
                  (tipo 7: IA / juego de habilidades; tipo 8: guion de batalla), nombre[48], explicación[96]
  disponible 12 B: temporada, gambit, misión mínima u8, 0[3]
  fortuna   56 B: misión u8, rare u8, tipo u16, id, cantidad, peso, nombre[40]
  nivel     16 B: índice de temporada u8, nivel u8, emblemas u8, 0, tipo u16, 0, id, cantidad
            (una fila por premio; un nivel sin premios y con emblemas lleva tipo 0)
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path


def ndjson(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.read_text(encoding='utf8').splitlines() if line.strip()]


def num(text, default: int = 0) -> int:
    try:
        return int(float(text))
    except (TypeError, ValueError):
        return default


def season_index(area: int) -> int:
    if 7100 <= area <= 7102:
        return area - 7100
    if 9500 <= area <= 9529:
        return area - 9500 + 3
    if 7103 <= area <= 7104:
        return area - 7103 + 33
    raise ValueError(area)


def latin(text: str, size: int) -> bytes:
    text = text.replace('\u2605', '*')   # ★ (no está en latin-1)
    return text.encode('latin-1', 'replace')[:size - 1].ljust(size, b'\0')


def texts(path: Path) -> dict[str, str]:
    out = {}
    for row in ndjson(path):
        out[row['key'].rsplit('_', 1)[-1]] = (row.get('v') or [''])[0]
    return out


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    repo, mst, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    server = repo / 'source' / 'server' / 'content'
    fortuna = json.loads((server / 'fortuna_rewards.json').read_text(encoding='utf8'))
    levels = json.loads((server / 'clash_level_rewards.json').read_text(encoding='utf8'))['seasons']

    by_dungeon: dict[int, list[dict]] = {}
    for row in ndjson(mst / 'F_MISSION_MST.ndjson'):
        if str(row.get('gQR24kST')) == '50':
            by_dungeon.setdefault(num(row['U9iHsau3']), []).append(row)
    seasons = []
    for did, rows in by_dungeon.items():
        rows.sort(key=lambda r: num(r['Z0EN6jSh']))
        area = num(rows[0]['uv60hgDW'])
        seasons.append((season_index(area), area, did, [num(r['qo3PECw6']) for r in rows][:5]))
    seasons.sort()
    assert [s[0] for s in seasons] == list(range(len(seasons))), 'faltan temporadas'

    names, explains = texts(mst / 'F_TEXT_GAMBIT_NAME.ndjson'), texts(mst / 'F_TEXT_GAMBIT_EXPLAIN.ndjson')
    gambits = []
    for row in ndjson(mst / 'F_TFA_GAMBIT_MST.ndjson'):
        gid, kind = num(row['d1499fb3']), num(row['sx4kyW0i'])
        raw = str(row.get('xHZj7Va5', ''))
        vals, ref = [0] * 8, 0
        if kind == 8:                       # «1:950000001»: guion de batalla
            ref = num(raw.split(':')[-1])
        elif kind == 7:                     # IA y juego de habilidades (el mismo id, 3 veces)
            ref = num(raw.split(',')[0])
        else:
            for i, v in enumerate(raw.split(',')[:8]):
                vals[i] = max(-32768, min(32767, num(v)))
        gambits.append(struct.pack('<IBBBBHH8hI48s96s', gid, kind, num(row['a4hXTIm0']), num(row['Yc8Mm6y7']), 0,
                                   num(row['b9ee82af']), num(row['eda4d200']), *vals, ref,
                                   latin(names.get(str(gid), f'Gambit {gid}'), 48),
                                   latin(explains.get(str(gid), ''), 96)))
    avail = []
    for row in ndjson(mst / 'F_TFA_GAMBIT_EVENT_MST.ndjson'):
        for gid in str(row['i1kVPwjL']).split(','):
            if gid.strip():
                avail.append(struct.pack('<IIB3x', num(row['pvS5A4kE']), num(gid), num(row['d4d924eb'])))
    fortune = []
    for tier, rows in sorted(fortuna['tiers'].items(), key=lambda kv: int(kv[0])):
        for r in rows:
            kind, iid, count = (num(x) for x in r['reward'].split(':'))
            fortune.append(struct.pack('<BBHIII40s', int(tier), int(bool(r['rare'])), kind, iid, count, r['weight'],
                                       latin(r['name'], 40)))
    level_rows = []
    season_bin = []
    for index, area, did, missions in seasons:
        src = levels[str(area)]
        season_bin.append(struct.pack('<III5I48s', area, did, 7100000 + index,
                                      *(missions + [0] * 5)[:5], latin(src['name'], 48)))
        for lv, entry in sorted(src['levels'].items(), key=lambda kv: int(kv[0])):
            emblems = len(entry.get('emblems', []))
            rewards = entry.get('rewards', [])
            if not rewards and emblems:
                level_rows.append(struct.pack('<BBBxHxxII', index, int(lv), emblems, 0, 0, 0))
            for r in rewards:
                level_rows.append(struct.pack('<BBBxHxxII', index, int(lv), emblems, r['kind'], r['id'], r['count']))
    head = struct.pack('<4s6I', b'FTF1', len(season_bin), len(gambits), len(avail), len(fortune), len(level_rows),
                       fortuna['slots'])
    out.write_bytes(head + b''.join(season_bin + gambits + avail + fortune + level_rows))
    kinds = sorted({struct.unpack_from('<H', r, 4)[0] for r in level_rows})
    print(f'{len(season_bin)} temporadas, {len(gambits)} gambits ({len(avail)} disponibles), {len(fortune)} premios '
          f'de Fortuna, {len(level_rows)} premios de nivel (tipos {kinds}) -> {out} ({out.stat().st_size} B)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
