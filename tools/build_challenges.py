#!/usr/bin/env python3
"""challenges.dat: los desafíos de cada misión (F_CHALLENGE_MST), como los del juego.

  python3 build_challenges.py CARPETA_MST CARPETA_BATALLA_DEL_REPO challenges.dat

CARPETA_MST: F_CHALLENGE_MST, F_TEXT_CHALLENGE_NAME, F_MAGIC_MST (static/mst_decoded y text_decoded)
CARPETA_BATALLA_DEL_REPO: source/server/content/battle (F_BATTLE_GROUP_MST.tsv y classic_hard_challenge_repair.json)

F_CHALLENGE_MST (ChallengeMst): qo3PECw6 misión, V36ygRYs id, Z0EN6jSh orden, Pzn5h0Ga condiciones
«tipo:p:p…» separadas por comas (todas tienen que cumplirse), dX6cor8j premio «tipo:id:cantidad» (50 lapis,
20 objeto, 21 equipo, 22 materia, 60 receta, 30 gil, 10 unidad, 23 objeto clave…).  El cliente solo lleva el
registro de la pelea (MissionChallengeLog: objetos, magias, LB, espers, caídos, ataques de elemento, a quién se
derrotó y con qué, turnos…) y el servidor decide; el del repo (CONDITION_CHECKS de ffbe_battle) no está publicado,
así que cada tipo se lee de su texto (F_TEXT_CHALLENGE_NAME) — ver psp/src/challenges.c.
El 76 / 77 («Defeat Odin's party within 15 turns») dan el grupo de batalla: aquí se cambia por su primer monstruo
(F_BATTLE_GROUP_MST), que es lo que la PSP ve en la oleada.  El 12:3 («No recovery magic») mira el atributo de
la magia (MagicMst yjY4GK3X = 3, curar): se guarda la lista de esas magias.

Formato (little endian): 'FCH2', u32 misiones, u32 desafíos, u32 magias de curar, u32 unidades, u32 categorías,
  u32 misiones sin continuar;
  misión 12 B (u32 id, u32 primer desafío, u32 cuántos), ordenadas por id;
  desafío 164 B: u32 id, u32 misión, u8 n.º condiciones, u8 tipo del premio, u16 0, u32 id del premio,
    u32 cantidad, 4 × (u16 tipo, u16 n.º parámetros, 4 × i32), char texto[64];
  u32 × magias de curar (ordenadas); unidad 12 B (u32 id, u32 primera categoría, u32 cuántas), ordenadas;
  u32 × categorías; u32 × misiones que no dejan continuar (MissionMst ContinuePermit = fV4Jn13q[1] = 0), ordenadas.
Las reglas de cada tipo son las de source/server/exvius_challenges.py del repo (_evaluate), que lee el registro del
cliente (MissionChallengeLog::toJsonGroup); las que no están ahí (68, 33, 1, 5, 6, 13, 16, 28, 34, 38, 40, 41, 73,
75) salen de su texto.
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

REC = struct.Struct('<IIBBHII')


def ndjson(path: Path):
    return [json.loads(line) for line in path.read_text(encoding='utf-8').splitlines() if line.strip()]


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    mst, content, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    rows = ndjson(mst / 'F_CHALLENGE_MST.ndjson')
    rep = content / 'classic_hard_challenge_repair.json'   # correcciones del repo (merge_fields por misión + id)
    if rep.exists():
        fix = json.loads(rep.read_text())
        by = {(r['qo3PECw6'], r['V36ygRYs']): r for r in fix.get('rows', [])}
        for r in rows:
            r.update(by.get((r['qo3PECw6'], r['V36ygRYs']), {}))
    text = {}
    for r in ndjson(mst / 'F_TEXT_CHALLENGE_NAME.ndjson'):
        text[r['key'].rsplit('_', 1)[1]] = (r.get('v') or [''])[0]
    first_monster = {}
    for line in (content / 'F_BATTLE_GROUP_MST.tsv').read_text(encoding='utf-8').splitlines():
        if line.startswith('#'):
            continue
        f = line.split('\t')
        first_monster.setdefault(f[0], int(f[1]))
    heal = sorted(int(r['QV1HE7Wq']) for r in ndjson(mst / 'F_MAGIC_MST.ndjson') if str(r.get('yjY4GK3X')) == '3')

    rows.sort(key=lambda r: (int(r['qo3PECw6']), int(r.get('Z0EN6jSh') or 0), int(r['V36ygRYs'])))
    recs, index = [], []
    for r in rows:
        mid = int(r['qo3PECw6'])
        conds = []
        for c in [c for c in str(r.get('Pzn5h0Ga') or '').split(',') if c][:4]:
            f = c.split(':')
            t = int(f[0]) if f[0].strip().isdigit() else 0xffff
            p = [int(x) if x.strip().lstrip('-').isdigit() else 0 for x in f[1:5]]
            if t in (76, 77) and p:
                p[0] = first_monster.get(f[1], 0)
            conds.append((t, len(p), (p + [0] * 4)[:4]))
        reward = [x for x in str(r.get('dX6cor8j') or '').strip().split(',') if x]
        rk = rid = rc = 0
        if reward:
            f = [x.strip() for x in reward[0].split(':')]
            if len(f) >= 3 and all(x.isdigit() for x in f[:3]):
                rk, rid, rc = int(f[0]), int(f[1]), int(f[2])
        name = ''.join(ch for ch in text.get(r['V36ygRYs'], '') if 32 <= ord(ch) < 127)
        b = REC.pack(int(r['V36ygRYs']), mid, len(conds), rk, 0, rid, rc)
        for t, n, p in conds + [(0, 0, [0] * 4)] * (4 - len(conds)):
            b += struct.pack('<HH4i', t, n, *p)
        b += name.encode('ascii')[:63].ljust(64, b'\0')
        assert len(b) == 164
        if not index or index[-1][0] != mid:
            index.append([mid, len(recs), 0])
        index[-1][2] += 1
        recs.append(b)
    # categorías de cada unidad (UnitMst GPUkhv72 = sub-categorías: elementos 1000000x, papeles 2000000x, series
    # 3001xxxx, grupos 4000xxxx; exvius_challenges.py del repo las usa para 170..173)
    units, pool = [], []
    for r in ndjson(mst / 'F_UNIT_MST.ndjson'):
        cats = [int(x) for x in str(r.get('GPUkhv72') or '').split(',') if x.strip().isdigit()]
        if cats:
            units.append((int(r['3HriTp6B']), len(pool), len(cats)))
            pool += cats
    units.sort()
    # MissionMst ContinuePermit (fV4Jn13q[1] -> setContinuePermit, +0xb8): las que no dejan continuar
    nocont = sorted(int(r['qo3PECw6']) for r in ndjson(mst / 'F_MISSION_MST.ndjson')
                    if len(str(r.get('fV4Jn13q') or '').split(':')) > 1 and str(r['fV4Jn13q']).split(':')[1] == '0')
    blob = struct.pack('<4s6I', b'FCH2', len(index), len(recs), len(heal), len(units), len(pool), len(nocont))
    blob += b''.join(struct.pack('<III', *i) for i in index) + b''.join(recs) + struct.pack(f'<{len(heal)}I', *heal)
    blob += b''.join(struct.pack('<III', *u) for u in units) + struct.pack(f'<{len(pool)}I', *pool)
    blob += struct.pack(f'<{len(nocont)}I', *nocont)
    out.write_bytes(blob)
    print(f'{len(recs)} desafíos de {len(index)} misiones, {len(heal)} magias de curar, {len(units)} unidades con categoría, '
          f'{len(nocont)} misiones sin continuar -> {out} ({len(blob) // 1024} KB)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
