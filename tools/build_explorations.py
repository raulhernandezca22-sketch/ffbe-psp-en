#!/usr/bin/env python3
"""Exploraciones (misiones de campo con mapa) para la PSP.

  python3 build_explorations.py plan  CARPETA_MST REPO_SERVER plan.json
  python3 build_explorations.py maps  plan.json CARPETA_CPK SALIDA/    (después de build_missions.py)

Qué es una exploración en el original (libgame.so):
  * F_MISSION_MST Y4VoF8yu = 2 (misión de campo). El mapa es el de su mazmorra (F_DUNGEON_MST q4f9IdMs →
    F_RESOURCE_MAP_MST de tipo «map») y el «piso» de la misión son los recursos de tipo «event» de
    F_MAP_EXT_RESOURCE_MST (Lxj5u3WB 1, 6uIYE15X = misión): `MapDrawManager::loadAppendData` les añade
    eventos a los submapas (salida, entrada, jefes…) y la rejilla de EncountFieldIndex.
  * Encuentros (`MapManager::checkEncount` 0x1fb3f40): en cada paso, con la baldosa → EncountFieldIndexList
    (lista de la cabecera del mapa) → F_ENCOUNT_FIELD_MST (EncountRate de 10 000, NotEncountSteps); el
    grupo sale de la lista EncountInfo (6v0LPiRe) que manda el servidor al empezar la misión: aquí, la que
    trae el repo en event_encounters.json (137 misiones). `EncountInfoList::drawing`: un grupo al azar
    entre los del campo; `checkEnable`: tiene que haber fila con contador h4Sjf96p = veces ya peleado.
  * Peleas de guion (comando 0x47): ScenarioBattleGroupMst (responses.json 29JRaDbd YjHhvN65).
El plan dice, por misión: paquetes del mapa y del piso, y la lista de grupos (oleadas) en el orden en que
build_missions.py las escribe en missions.dat; los .fmp guardan el número de oleada.
"""
from __future__ import annotations

import json
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

ALLMEMBERS = Path('/tmp/allmembers.json')
LATEST = Path(os.environ.get('FFBE_REPO', '/home/claude/elvlin/exvius-offline')) / 'data' / 'latest.json'


def ndjson(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.read_text(encoding='utf8').splitlines() if line.strip()]


def tsv(path: Path) -> list[dict]:
    lines = path.read_text(encoding='utf8').replace('\r\n', '\n').split('\n')
    fields = json.loads(lines[0].lstrip('#').strip())['fields']
    return [dict(zip(fields, line.split('\t'))) for line in lines[1:] if line]


def script_ops(script: bytes):
    p = 0
    while p + 3 <= len(script):
        op, ln = script[p], struct.unpack_from('>H', script, p + 1)[0]
        yield op, script[p + 3:p + 3 + ln]
        p += 3 + ln


INDEX = os.environ.get('FFBE_INDEX')   # índice de repo_fetch.py (build_all.py lo pone); si no, el de siempre


def members() -> dict:
    if INDEX:
        return {k: [v[:3] for v in vs] for k, vs in json.load(open(INDEX))['files'].items()}
    return json.loads(ALLMEMBERS.read_text())


def pack_urls() -> dict:
    if INDEX:
        return json.load(open(INDEX))['packs']
    return {p['id']: p['url'] for p in json.loads(LATEST.read_text())['packs']}


def fetch(name: str, dest: Path, allm: dict) -> Path:
    """Baja un paquete del release del repo por rango HTTP (como fetchmap)."""
    out = dest / name
    if out.exists():
        return out
    dest.mkdir(parents=True, exist_ok=True)
    packs = pack_urls()
    key = next(k for k in allm if k.endswith('/' + name))
    pid, lho, csize = allm[key][-1]
    part = dest / '.part'
    subprocess.run(['curl', '-sfL', '--retry', '3', '-r', f'{lho}-{lho + 30 + 600 + csize}', '-o', str(part),
                    packs[pid]], check=True)
    b = part.read_bytes()
    nl, el = struct.unpack_from('<HH', b, 26)
    comp = struct.unpack_from('<H', b, 8)[0]
    data = b[30 + nl + el:30 + nl + el + csize]
    if comp == 8:
        data = zlib.decompress(data, -15)
    out.write_bytes(data)
    part.unlink()
    return out


def plan(mst: Path, server: Path, out: Path) -> None:
    allm = members()
    by_name = {}
    for k in allm:                         # varias versiones del mismo paquete: la más nueva (VerN mayor)
        f = k.split('/')[-1]
        if ('/sd/map' in k or '/sd/event/' in k) and f.startswith('Ver') and f.endswith('.cpk'):
            stem = f.split('_', 1)[1]
            if stem not in by_name or int(f[3:].split('_')[0]) > int(by_name[stem][3:].split('_')[0]):
                by_name[stem] = f
    res = {r['Nnb20keZ']: r for r in ndjson(mst / 'F_RESOURCE_MAP_MST.ndjson')}
    dungeons = {r['U9iHsau3']: r for r in ndjson(mst / 'F_DUNGEON_MST.ndjson')}
    ext: dict[str, list[str]] = {}
    for r in ndjson(mst / 'F_MAP_EXT_RESOURCE_MST.ndjson'):
        if r['Lxj5u3WB'] == '1':
            ext.setdefault(r['6uIYE15X'], []).extend(x for x in r['Y4PER0gB'].split(',') if x)
    encounters = json.loads((server / 'event_encounters.json').read_text(encoding='utf8'))['missions']
    resp = json.loads((server / 'responses.json').read_text(encoding='utf8'))['29JRaDbd']
    scen_group = {}
    for row in resp['YjHhvN65']:            # ScenarioBattleGroupMst: el juego toma la primera fila
        scen_group.setdefault(row['ja07xgLF'], row['2fY1IomW'])
    native_groups = {r['2fY1IomW'] for r in tsv(server / 'content/battle/F_BATTLE_GROUP_MST.tsv')}
    plan_out = {}
    for m in ndjson(mst / 'F_MISSION_MST.ndjson'):
        if m.get('Y4VoF8yu') != '2':
            continue
        mid = m['qo3PECw6']
        ids = [x for x in (m.get('q4f9IdMs', '') + ',' + dungeons.get(m['U9iHsau3'], {}).get('q4f9IdMs', '')).split(',') if x]
        maps = [res[i]['pJ56sAEo'] for i in ids if i in res and res[i]['drE35YcF'] == 'map']
        apps = [res[i]['pJ56sAEo'] for i in ext.get(mid, []) if i in res and res[i]['drE35YcF'] == 'event']
        apps = [by_name[a] for a in apps if a in by_name]
        bundle = (encounters.get(mid) or {}).get('bundle') or {}
        rows = bundle.get('6v0LPiRe') or []
        if not maps or maps[0] not in by_name or not (apps or rows):
            continue
        local = {}
        for g in bundle.get('Bi6hVv34') or []:
            local.setdefault(g['2fY1IomW'], []).append(g)
        enc, groups = [], []
        seen = set()
        for r in rows:
            gid = r['2fY1IomW']
            if gid not in native_groups and gid not in local:
                continue
            key = (int(r['YzGa63QM']), gid, int(r['h4Sjf96p']))
            if key in seen:            # una fila por parte del monstruo: basta una por (campo, grupo, contador)
                continue
            seen.add(key)
            enc.append(key)
            if gid not in groups:
                groups.append(gid)
        plan_out[mid] = {'map': by_name[maps[0]], 'appends': apps, 'encounters': enc,
                         'groups': groups, 'local_groups': {g: local[g] for g in groups if g in local}}
    out.write_text(json.dumps({'missions': plan_out, 'scenario_groups': scen_group}, ensure_ascii=False))
    print(len(plan_out), 'exploraciones;', sum(1 for p in plan_out.values() if p['encounters']), 'con encuentros')


def scan_scenarios(plan_path: Path, cpk_dir: Path) -> None:
    """Añade al plan las peleas de guion (0x47) que piden los eventos del mapa y del piso."""
    import build_maps as bm
    import mapbin
    doc = json.loads(plan_path.read_text())
    allm = members()
    scen_group = doc['scenario_groups']
    for mid, p in doc['missions'].items():
        ids = []
        for name in [p['map']] + p['appends']:
            path = fetch(name, cpk_dir, allm)
            files = {e.path.split('/')[-1]: bm.Cpk(path).read(e) for e in bm.Cpk(path).entries}
            evs = []
            if 'map.bin' in files:
                for sm in mapbin.parse(files['map.bin'])['maps']:
                    evs += sm['events']
            stem = name.split('_', 1)[1][:-4] if name.startswith('Ver') else name[:-4]
            v = files.get(stem + '_event.bin')     # el paquete puede traer otros _event.bin de más
            if v is not None:
                for am in mapbin.parse_append(v)['maps']:
                    evs += am['events']
            if any(e['type'] == 18 for e in evs):
                p['start'] = True
            for e in evs:
                for pg in e['pages']:
                    for op, d in script_ops(pg['script']):
                        if op == 0x47 and len(d) >= 4:
                            sid = str(struct.unpack('>i', d[:4])[0])
                            if sid not in ids:
                                ids.append(sid)
        p['scenarios'] = {sid: scen_group[sid] for sid in ids if sid in scen_group}
        for sid, gid in p['scenarios'].items():
            if gid not in p['groups']:
                p['groups'].append(gid)
    plan_path.write_text(json.dumps(doc, ensure_ascii=False))
    print('peleas de guion:', sum(len(p['scenarios']) for p in doc['missions'].values()))


def build_all(plan_path: Path, cpk_dir: Path, out_dir: Path, only: list[str] | None = None) -> None:
    import build_maps as bm
    doc = json.loads(plan_path.read_text())
    allm = members()
    fields = {int(r['YzGa63QM']): (int(r['qw8kK9Pc']), int(r['xHZj7Va5']))
              for r in ndjson(bm.MST / 'F_ENCOUNT_FIELD_MST.ndjson')}
    dlg = bm.load_dialogue(bm.CONTENT / 'dialogue_en.json')
    npc = bm.load_npc_mst(bm.MST / 'F_NPC_MST.ndjson')
    treasures, names = bm.load_treasures(), bm.load_item_names()
    out_dir.mkdir(parents=True, exist_ok=True)
    for mid, p in sorted(doc['missions'].items()):
        if (only and mid not in only) or not p.get('start'):
            continue
        wave = {g: k for k, g in enumerate(p['groups'])}
        info = {'mission': int(mid), 'field_mst': fields,
                'encounters': [(f, wave[g], c) for f, g, c in p['encounters'] if g in wave],
                'scenarios': [(int(s), wave[g]) for s, g in p.get('scenarios', {}).items() if g in wave]}
        apps = []
        for name in p['appends']:
            path = fetch(name, cpk_dir, allm)
            c = bm.Cpk(path)
            apps.append((name, {e.path.split('/')[-1]: c.read(e) for e in c.entries}))
        cpk = fetch(p['map'], cpk_dir, allm)
        try:
            r = bm.build(cpk, out_dir / f'x{mid}.fmp', dlg, npc, bm.NPC_DIR, treasures, names, apps, info)
            print(mid, r['bytes'], 'B', len(info['encounters']), 'encuentros', len(info['scenarios']), 'guion')
        except Exception as exc:  # noqa: BLE001
            print(mid, 'ERROR', exc)


if __name__ == '__main__':
    cmd = sys.argv[1]
    if cmd == 'plan':
        plan(Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4]))
    elif cmd == 'scan':
        scan_scenarios(Path(sys.argv[2]), Path(sys.argv[3]))
    elif cmd == 'maps':
        build_all(Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4]), sys.argv[5:] or None)
