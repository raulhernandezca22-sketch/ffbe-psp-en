#!/usr/bin/env python3
"""Escenas de historia (F_MAP_EVENT_MST) para la PSP.

  python3 build_scenes.py CARPETA_MST CARPETA_CPK SALIDA/

Cómo son en el original:
  * F_MAP_EVENT_MST: Lxj5u3WB LocationType (1 misión, 2 pueblo, 3 mazmorra, 4 mapa del mundo), 6uIYE15X TargetId,
    XFh30CkV EventTiming (1 al entrar, 2 al superar la misión, 3 …), q4f9IdMs recursos (el paquete de la escena
    en event/<mundo>/<id>.cpk y la música), 4SWuwc0M StoryEventId, juA0Z4m7 interruptor que hace falta,
    dIPkNn61 interruptor que pone al terminar, 4y5bgdms ReturnType.
  * El paquete trae <id>_event.bin con el mismo formato que el piso de una exploración
    (`MapDrawManager::loadAppendData`): cabecera = submapa, baldosa x, y, dirección donde empieza, y eventos que se
    añaden al mapa del lugar; uno de ellos arranca solo (StartTerm 4) y al final sale con 0x43.
  * F_MISSION_MST dIPkNn61: interruptores que pone superar la misión (p. ej. 1110103 → 10002200, que pide la
    escena 1001006 y abre Latius Woods).
Salida: maps/s<StoryEventId>.fmp (mapa del lugar + escena) y story.dat:
  'FST1', u32 n.º escenas, u32 n.º pares misión→interruptor;
  escenas de 24 B: u32 story id, u8 tipo de lugar, u8 momento, u8 ReturnType, u8 bandera (1 = sin paquete),
                   u32 lugar, u32 interruptor que hace falta, u32 interruptor que pone, u32 0;
  pares de 8 B: u32 misión, u32 interruptor (ordenados por misión; ver `write_story`).
Solo hay escena si el repo trae su paquete (1,795 StoryEventId de event/, event2/, event3/ y event4/; antes solo se
buscaba en event/ y salían 220); las demás filas van con la bandera 1. Las hojas de cada mapa van una vez en
maps/sb/<mapa>.fmi (ver fmp_link.py).
Para rehacer solo story.dat: python3 build_scenes.py --dat CARPETA_MST story.dat_viejo SALIDA/story.dat
Para rehacer algunas escenas: python3 build_scenes.py CARPETA_MST CARPETA_CPK SALIDA --solo 1721702,1721703
"""
from __future__ import annotations

import os
import json
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import build_explorations as bx   # noqa: E402
import build_maps as bm            # noqa: E402
import fmp_link                    # noqa: E402
import mapbin                      # noqa: E402


def ids_of(text: str) -> list[str]:
    """Lista «a,b,c» de recursos como la lee el cliente: atoi de cada elemento (F_MAP_EVENT_MST trae
    «654031502.400209,…» con un punto de más en 1721702 / 1721703: el cliente carga 654031502)."""
    import re
    out = []
    for item in (text or '').split(','):
        m = re.match(r'\s*(\d+)', item)
        if m:
            out.append(m.group(1))
    return out


def main(mst: Path, cpk_dir: Path, out: Path, only: set | None = None) -> None:
    cpk_dir.mkdir(parents=True, exist_ok=True)   # caché de los paquetes bajados
    allm = bx.members()
    by_name = {}
    for k in allm:                         # varias versiones del mismo paquete: la más nueva (VerN mayor)
        f = k.split('/')[-1]
        if ('/sd/map' in k or '/sd/event' in k) and '/test/' not in k and f.startswith('Ver') and f.endswith('.cpk'):
            stem = f.split('_', 1)[1]
            if stem not in by_name or int(f[3:].split('_')[0]) > int(by_name[stem][3:].split('_')[0]):
                by_name[stem] = f
    res = {r['Nnb20keZ']: r for r in bx.ndjson(mst / 'F_RESOURCE_MAP_MST.ndjson')}
    dungeons = {r['U9iHsau3']: r for r in bx.ndjson(mst / 'F_DUNGEON_MST.ndjson')}
    missions = {r['qo3PECw6']: r for r in bx.ndjson(mst / 'F_MISSION_MST.ndjson')}
    towns = {r['Gh92V3Tx']: r for r in bx.ndjson(mst / 'F_TOWN_MST.ndjson')}

    def maps_of(ids: str) -> list[str]:
        return [res[i]['pJ56sAEo'] for i in ids_of(ids) if i in res and res[i]['drE35YcF'] == 'map']

    def place_maps(kind: str, target: str) -> list[str]:
        if kind == '1':
            m = missions.get(target, {})
            return maps_of(m.get('q4f9IdMs', '') + ',' + dungeons.get(m.get('U9iHsau3'), {}).get('q4f9IdMs', ''))
        if kind == '3':
            # 1800226 trae de objetivo la misión 14029102 en lugar de su mazmorra 140291: el cliente nunca la
            # encuentra (no sale); para guardar la escena se usa el mapa de esa mazmorra
            d = dungeons.get(target) or dungeons.get(target[:6], {})
            return maps_of(d.get('q4f9IdMs', ''))
        if kind == '2':
            return maps_of(towns.get(target, {}).get('q4f9IdMs', ''))
        return []

    dlg = bm.load_dialogue(bm.CONTENT / 'dialogue_en.json')
    npc = bm.load_npc_mst(mst / 'F_NPC_MST.ndjson')
    treasures, names = bm.load_treasures(), bm.load_item_names()
    (out / 'maps' / 'sb').mkdir(parents=True, exist_ok=True)
    scenes, done, jobs = [], set(), []
    for r in bx.ndjson(mst / 'F_MAP_EVENT_MST.ndjson'):
        sid = int(r['4SWuwc0M'])
        if only and sid not in only:
            continue
        evs = [res[i]['pJ56sAEo'] for i in ids_of(r['q4f9IdMs']) if i in res and res[i]['drE35YcF'] == 'event']
        evs = [by_name[e] for e in evs if e in by_name]
        if not evs or sid in done:
            continue
        apps = []
        for name in evs:
            c = bm.Cpk(bx.fetch(name, cpk_dir, allm))
            apps.append((name, {e.path.split('/')[-1]: c.read(e) for e in c.entries}))
        want = None
        for _name, files in apps:
            stem = _name.split('_', 1)[1][:-4] if _name.startswith('Ver') else _name[:-4]
            v = files.get(stem + '_event.bin')     # el paquete puede traer otros _event.bin de más
            if v is not None:
                want = mapbin.parse_append(v)['hdr'][0]
        base = None
        own = [res[i]['pJ56sAEo'] for i in ids_of(r['q4f9IdMs']) if i in res and res[i]['drE35YcF'] == 'map']
        for mp in own + place_maps(r['Lxj5u3WB'], r['6uIYE15X']):   # el mapa puede venir en la propia escena
            if mp not in by_name:
                continue
            path = bx.fetch(by_name[mp], cpk_dir, allm)
            c = bm.Cpk(path)
            ids = [sm['id'] for sm in mapbin.parse(c.read(next(e for e in c.entries if e.path.endswith('map.bin'))))['maps']]
            if want in ids:
                base = path
                break
        if base is None:
            print(sid, 'sin mapa para el submapa', want, r['Lxj5u3WB'], r['6uIYE15X'])
            continue
        done.add(sid)
        jobs.append((base, sid, evs))
    # Forzado por la PSP: las hojas de cada mapa van una vez en maps/sb/<mapa>.fmi (fmp_link.py)
    tmp = out / 'maps' / '.tmp.fmp'
    cur, idx = None, None
    for base, sid, evs in sorted(jobs, key=lambda j: (j[0].name, j[1])):
        if base != cur:
            cur = base
            bm.IMG_CACHE.clear()
            stem = base.name.split('_', 1)[1][:-4] if base.name.startswith('Ver') else base.name[:-4]
            try:
                bm.build(base, tmp, dlg, npc, bm.NPC_DIR, treasures, names)
                fmi, idx = fmp_link.pack(tmp.read_bytes())
                (out / 'maps' / 'sb' / (stem + '.fmi')).write_bytes(fmp_link.zip(fmi))
            except Exception as exc:  # noqa: BLE001
                print(base.name, 'ERROR del mapa', exc)
                idx = None
        apps = []
        for name in evs:
            c = bm.Cpk(bx.fetch(name, cpk_dir, allm))
            apps.append((name, {e.path.split('/')[-1]: c.read(e) for e in c.entries}))
        try:
            bm.build(base, tmp, dlg, npc, bm.NPC_DIR, treasures, names, apps)
            raw = tmp.read_bytes()
            data = fmp_link.zip(fmp_link.link(raw, stem, idx) if idx is not None else raw)
            (out / 'maps' / f's{sid}.fmp').write_bytes(data)
        except Exception as exc:  # noqa: BLE001
            print(sid, 'ERROR', exc)
            continue
        scenes.append(sid)
        print(sid, base.name, len(data))
    if tmp.exists():
        tmp.unlink()
    have = set(scenes)
    if only and (out / 'story.dat').exists():   # --solo: las demás escenas siguen como estaban
        old = (out / 'story.dat').read_bytes()
        n = struct.unpack_from('<I', old, 4)[0]
        have |= {struct.unpack_from('<IBBBB', old, 12 + 24 * i)[0] for i in range(n)
                 if not struct.unpack_from('<IBBBB', old, 12 + 24 * i)[4]}
    write_story(mst, have, out / 'story.dat')


def write_story(mst: Path, have: set, path: Path) -> None:
    """story.dat (FST1): todas las filas de F_MAP_EVENT_MST en su orden (24 B: StoryEventId, lugar, momento,
    ReturnType, bandera, objetivo, interruptor que pide, interruptor que pone, 0; bandera 1 = no hay paquete de
    la escena en el repo: la PSP solo pone su interruptor cuando le tocaría salir) y los pares misión →
    interruptor que da superarla, con la regla de `player_state.clear_mission` del repo: de dIPkNn61 solo los de
    tipo 101 o 9004 (F_SWITCH_MST 5opcUT9t) y, en misiones de un mundo de historia (F_WORLD_MST dw2nvP3r 1), también
    103, 200, 201 y 9002 (`MAIN_STORY_CLEAR_SWITCH_TYPES`). Los de espers (820/821) los da el estado de los espers."""
    sw_type = {r['8vAYn3IX']: r['5opcUT9t'] for r in bx.ndjson(mst / 'F_SWITCH_MST.ndjson')}
    wtype = {r['9Pb24aSy']: r.get('dw2nvP3r') for r in bx.ndjson(mst / 'F_WORLD_MST.ndjson')}
    rows, seen = [], set()
    for r in bx.ndjson(mst / 'F_MAP_EVENT_MST.ndjson'):
        sid = int(r['4SWuwc0M'])
        row = (sid, int(r['Lxj5u3WB']), int(r['XFh30CkV']), int(r['4y5bgdms'] or 0), 0 if sid in have else 1,
               int(r['6uIYE15X']), int(r['juA0Z4m7'] or 0), int(r['dIPkNn61'] or 0))
        if row not in seen:
            seen.add(row)
            rows.append(row)
    pairs = []
    for m in bx.ndjson(mst / 'F_MISSION_MST.ndjson'):
        story = wtype.get(m['9Pb24aSy']) == '1'
        for s in str(m.get('dIPkNn61') or '').split(','):
            s = s.strip()
            t = sw_type.get(s)
            if s.isdigit() and int(s) > 0 and (t in ('101', '9004') or (story and t in ('103', '200', '201', '9002'))):
                pairs.append((int(m['qo3PECw6']), int(s)))
    pairs.sort()
    blob = bytearray(struct.pack('<4sII', b'FST1', len(rows), len(pairs)))
    for sid, kind, timing, ret, flag, target, need, sets in rows:
        blob += struct.pack('<IBBBBIIII', sid, kind, timing, ret, flag, target, need, sets, 0)
    for mid, sw in pairs:
        blob += struct.pack('<II', mid, sw)
    path.write_bytes(bytes(blob))
    print(len(rows), 'filas de escenas,', sum(1 for r in rows if r[4] == 0), 'con paquete;', len(pairs),
          'interruptores de misiones')

if __name__ == '__main__':
    if sys.argv[1] == '--dat':      # solo story.dat: --dat CARPETA_MST story.dat_viejo SALIDA (las escenas hechas)
        old = Path(sys.argv[3]).read_bytes()
        n = struct.unpack_from('<I', old, 4)[0]
        have = {struct.unpack_from('<IBBBB', old, 12 + 24 * i)[0] for i in range(n)
                if not struct.unpack_from('<IBBBB', old, 12 + 24 * i)[4]}
        write_story(Path(sys.argv[2]), have, Path(sys.argv[4]))
    else:
        args = sys.argv[1:]
        only = None
        if '--solo' in args:        # --solo 1721702,1721703: solo esas escenas (story.dat conserva las demás)
            i = args.index('--solo')
            only = {int(x) for x in args[i + 1].split(',')}
            del args[i:i + 2]
        main(Path(args[0]), Path(args[1]), Path(args[2]), only)
