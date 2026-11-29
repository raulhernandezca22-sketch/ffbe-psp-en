#!/usr/bin/env python3
"""Progreso de la historia (F_STORY_SUB_MST) → maps/area/storysub.dat, para la marca «quest_next» del mapa.

StorySubMstList::getNowProgressList (0x1c56844) / getNowProgress (0x1c56614): las filas, en orden, con
eval(SwitchInfo juA0Z4m7) y no eval(OpenSwitch dIPkNn61) (el evaluador 0x1d8c2dc: "" falso, "0" verdadero,
a|b alguno, a,b todos); getNowProgressWithWorld (0x1c566d0) se queda con la de ese mundo (DungeonMst / TownMst
9Pb24aSy del objetivo).  LocationType Lxj5u3WB: 3 mazmorra, 2 pueblo; TargetId 6uIYE15X.
AreaMapManager::drawDungeon / drawTown ponen quest_next/anime (quest_animation.ssbp) sobre el icono del
objetivo (x, y − alto del icono / 2).

Formato FSS1: u32 n; n × (u32 id, u8 lugar, u8 mundo, u16 0, u32 objetivo, char interruptor[48], char abre[48]).

Uso: build_storysub.py CARPETA_MST SALIDA (p. ej. FFBEBATTLE/maps/area)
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
    mst, out = Path(mst), Path(out)
    world = {}
    for r in rows(mst / 'F_DUNGEON_MST.ndjson'):
        world[(3, int(r['U9iHsau3']))] = int(r.get('9Pb24aSy') or 0)
    for r in rows(mst / 'F_TOWN_MST.ndjson'):
        world[(2, int(r['Gh92V3Tx']))] = int(r.get('9Pb24aSy') or 0)
    recs = []
    for r in rows(mst / 'F_STORY_SUB_MST.ndjson'):
        loc, tgt = int(r.get('Lxj5u3WB') or 0), int(r.get('6uIYE15X') or 0)
        sw, op = (r.get('juA0Z4m7') or '').encode()[:47], (r.get('dIPkNn61') or '').encode()[:47]
        recs.append(struct.pack('<IBBHI48s48s', int(r['6a9TDRcj']), loc, world.get((loc, tgt), 0), 0, tgt, sw, op))
    out.mkdir(parents=True, exist_ok=True)
    (out / 'storysub.dat').write_bytes(b'FSS1' + struct.pack('<I', len(recs)) + b''.join(recs))
    print(len(recs), 'filas', (out / 'storysub.dat').stat().st_size, 'B')


if __name__ == '__main__':
    main(*sys.argv[1:3])
