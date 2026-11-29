#!/usr/bin/env python3
"""Rango del jugador (TeamLv) -> rank.dat (FRK1).

  * F_TEAM_LV_MST: 7wV3QZ80 nivel, B6H34Mea = la EXP que hay que juntar DENTRO del rango anterior para subir a
    este (la fila 1 vale 0). `UIHeader::setExpBarWidth` (0x209a904) dibuja exp / getNeedUserExp(nivel + 1) y
    `GameUtils::getRestUserExp` (0x19e8de0) da need(nivel + 1) − exp; al subir se resta (add_rank_exp del repo).
  * F_MISSION_MST B6H34Mea = la EXP de rango que da la misión (Earth Shrine - Entrance 10; el repo: «a battle
    grants 10 rank exp»).
  * Al subir de rango, 100 lapis por rango (`MissionResultInfoBase::setLevelupBonusDiaNum`, GfQmi4h5; la cantidad
    la dice la ayuda «Rank Up» del propio cliente: «You will also obtain 100 lapis»; RANKUP_BONUS_LAPIS del repo).

FRK1: u32 niveles, niveles × u32 need (índice = nivel), u32 n, n × (u32 misión, u32 exp) por id.

Uso: build_rank.py CARPETA_MST rank.dat
"""
import json
import struct
import sys
from pathlib import Path


def rows(path):
    with open(path, encoding='utf-8') as f:
        for line in f:
            if line.strip():
                yield json.loads(line)


def main(mst, out):
    mst = Path(mst)
    need = {int(r['7wV3QZ80']): int(r.get('B6H34Mea') or 0) for r in rows(mst / 'F_TEAM_LV_MST.ndjson')}
    top = max(need)
    table = [need.get(i, 0) for i in range(top + 1)]
    missions = sorted((int(r['qo3PECw6']), int(r.get('B6H34Mea') or 0)) for r in rows(mst / 'F_MISSION_MST.ndjson')
                      if int(r.get('B6H34Mea') or 0) > 0)
    blob = b'FRK1' + struct.pack('<I', len(table)) + struct.pack(f'<{len(table)}I', *table)
    blob += struct.pack('<I', len(missions)) + b''.join(struct.pack('<II', m, e) for m, e in missions)
    Path(out).write_bytes(blob)
    print(f'{out}: {top} rangos, {len(missions)} misiones con EXP de rango, {len(blob)} B')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
