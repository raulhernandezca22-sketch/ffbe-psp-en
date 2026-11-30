#!/usr/bin/env python3
"""Arma missions.dat: mundos, regiones, mazmorras, misiones y sus oleadas de enemigos reales.

  python build_missions.py CARPETA_MST CARPETA_BATALLA_REPO missions.dat [plan_exploraciones.json] [--encuentros CARPETA_PAKS]

--encuentros: las misiones sin fases que el servidor del repo arma con un paquete reconstruido de
event_encounters.json (encounters.py) usan sus fases y formaciones, si todos sus monstruos tienen sprite en
los .pak de CARPETA_PAKS. build_battle_data.py tiene que recibir la misma opción (los ids nuevos de monstruo).

Con el plan de build_explorations.py, cada exploración (misión de campo con mapa y punto de entrada)
lleva una oleada por grupo, en el orden del plan (los .fmp guardan ese número): primero los de los
encuentros (EncountInfo de event_encounters.json, con sus formaciones Bi6hVv34 si no son del juego) y
luego los de las peleas de guion (0x47, ScenarioBattleGroupMst; jefe, con su guion V2mCH5UR).

CARPETA_MST (static/mst_decoded y static/text_decoded de exvius-offline):
  F_WORLD_MST, F_AREA_MST, F_DUNGEON_MST, F_MISSION_MST, F_BATTLE_BG_MST,
  F_TEXT_WORLD_NAME, F_TEXT_AREA_NAME, F_TEXT_DUNGEON_NAME, F_TEXT_MISSION
CARPETA_BATALLA_REPO: exvius-offline/source/server/content/battle
  F_MISSION_PHASE_MST.tsv, F_BATTLE_LOTTERY_MST.tsv, F_BATTLE_GROUP_MST.tsv

Cadena del juego:
  mundo 9Pb24aSy -> región uv60hgDW (orden: continente Esxe71j3, luego Z0EN6jSh) -> mazmorra U9iHsau3 -> misión qo3PECw6 (orden Z0EN6jSh)
  fase (F_MISSION_PHASE_MST): número 6v7y3QcJ, tipo gou39JeI (1 historia, 2 batalla), jefe i2ar9yXM,
       fondo DYTx1Is3, sorteo 6uIYE15X; con bandera juA0Z4m7 (repetición) / 1C7GDEv4 (primera vez)
  sorteo (F_BATTLE_LOTTERY_MST): c2gnh6Jd -> grupo 2fY1IomW con peso ixDq7yJ8
  grupo (F_BATTLE_GROUP_MST): 2fY1IomW -> monstruo xqartN26, posición MxLFKZ13 "x,y", orden Z0EN6jSh,
       presente al empezar WJdBp9f0 == 1
  misión de campo (exploración o escena con pelea scriptada; sin fases en F_MISSION_PHASE_MST): sus grupos
       vienen de content/field_group_bindings.json del repo (los que leen los mapas originales). Los grupos
       con el id de la misión + 2 cifras son los encuentros aleatorios; los de scenario_links son las peleas
       del guion (jefes). En la PSP no hay mapa que recorrer: se juegan 2 encuentros aleatorios (si tiene) y
       después cada pelea del guion, en orden, como jefe.
  fondo (F_BATTLE_BG_MST): DYTx1Is3 -> archivo IS4s7uYk "battle_bg_NNNN_VV.jpg" (id = NNNN*100+VV,
       +1 000 000 para sg_, igual que convert_bgs.py)

Formato (little endian):
  cabecera 48 B: "FMS2", u32 mundos, regiones, mazmorras, misiones, oleadas, sorteos, grupos, huecos
  nodo 64 B (mundos, regiones, mazmorras): id, nombre[40], primer hijo, cantidad de hijos, fondo, 8 B
  misión 64 B: id, nombre[48], primera oleada, u16 oleadas, u16 jefes, fondo
  oleada 16 B: fondo, primer sorteo, u16 cantidad, u8 jefe (BeforeEffectType 1), u8 TurnLimit (k6Y8ysMA,
             solo se muestra, como en el original), u32 guion (BattleScriptId V2mCH5UR; en peleas de escenario,
             el de ScenarioBattleMst en responses.json del repo)
  sorteo 8 B: grupo, u16 peso, u16 reservado
  grupo 8 B: primer hueco, u16 cantidad, u16 reservado
  hueco 8 B: id de monstruo, i16 x, i16 y (ya en coordenadas de la pantalla de la PSP)
"""
from __future__ import annotations

import json
import re
import struct
import sys
from pathlib import Path

NODE = struct.Struct('<I40sIII8x')
MISSION = struct.Struct('<I48sIHHI')
PHASE = struct.Struct('<IIHBBI')   # fondo, primer sorteo, sorteos, jefe, límite de turnos, guion
LOT = struct.Struct('<IHH')
GROUP = struct.Struct('<IHH')
SLOT = struct.Struct('<Ihh')
assert NODE.size == 64 and MISSION.size == 64 and PHASE.size == 16
WORLD_ORDER = [1, 3, 4, 5, 6, 10, 2]          # historia por temporadas, eventos de historia, Vortex
BG_NAME = re.compile(r'^(sg_)?battle_bg_(\d+)(?:_(\d+))?\.jpg$')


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


def texts(path: Path, prefix: str) -> dict[int, str]:
    out = {}
    for row in ndjson(path):
        key = row.get('key', '')
        if key.startswith(prefix) and key[len(prefix):].isdigit():
            out[int(key[len(prefix):])] = (row.get('v') or [''])[0]
    return out


def latin(text: str, size: int) -> bytes:
    return (text or '').replace('<br>', ' ').encode('latin-1', 'replace')[:size - 1]


def readable(text: str, fallback: str) -> str:
    return text if text and text.isascii() else fallback


def to_screen(position: str) -> tuple[int, int]:
    """Campo de FFBE (vertical, enemigos a la izquierda) -> zona izquierda de 340x272 de la PSP."""
    try:
        x, y = (int(v) for v in position.split(','))
    except ValueError:
        x, y = 160, 340
    sx = 8 + x * 0.62
    sy = 24 + y * 0.5
    return int(max(24, min(205, sx))), int(max(80, min(262, sy)))


def main() -> int:
    args = sys.argv[1:]
    paks = None
    if '--encuentros' in args:
        i = args.index('--encuentros')
        paks = Path(args[i + 1])
        del args[i:i + 2]
    sys.argv[1:] = args
    if len(sys.argv) not in (4, 5):
        print(__doc__)
        return 2
    mst, repo, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    explore = {}
    if len(sys.argv) == 5:
        explore = {int(k): v for k, v in json.loads(Path(sys.argv[4]).read_text())['missions'].items()
                   if v.get('start')}

    bg_ids = {}
    for row in ndjson(mst / 'F_BATTLE_BG_MST.ndjson'):
        match = BG_NAME.match(row.get('IS4s7uYk') or '')
        if match:
            bg_ids[num(row['DYTx1Is3'])] = (int(match.group(2)) * 100 + int(match.group(3) or 0)
                                            + (1_000_000 if match.group(1) else 0))
    # bgids.dat (junto a missions.dat): DYTx1Is3 → id del fondo convertido, para el comando de mapa 0x1d
    # (BattleState::setBattleBgID), que da el DYTx1Is3 tal cual
    pairs = sorted(bg_ids.items())
    Path(sys.argv[3]).with_name('bgids.dat').write_bytes(
        struct.pack('<4sI', b'FBI1', len(pairs)) + b''.join(struct.pack('<II', a, b) for a, b in pairs))
    world_name = texts(mst / 'F_TEXT_WORLD_NAME.ndjson', 'MST_DUNGEONS_NAME_')
    area_name = texts(mst / 'F_TEXT_AREA_NAME.ndjson', 'MST_AREA_NAME_')
    dungeon_name = texts(mst / 'F_TEXT_DUNGEON_NAME.ndjson', 'MST_DUNGEONS_NAME_')
    mission_name = texts(mst / 'F_TEXT_MISSION.ndjson', 'MST_MISSION_NAME_')

    worlds = {num(r['9Pb24aSy']): r for r in ndjson(mst / 'F_WORLD_MST.ndjson')}
    areas = {num(r['uv60hgDW']): r for r in ndjson(mst / 'F_AREA_MST.ndjson')}
    dungeons = {num(r['U9iHsau3']): r for r in ndjson(mst / 'F_DUNGEON_MST.ndjson')}
    missions = {num(r['qo3PECw6']): r for r in ndjson(mst / 'F_MISSION_MST.ndjson')}

    lottery: dict[str, list[tuple[str, int]]] = {}
    for row in tsv(repo / 'F_BATTLE_LOTTERY_MST.tsv'):
        if num(row['ixDq7yJ8']) > 0:
            lottery.setdefault(row['c2gnh6Jd'], []).append((row['2fY1IomW'], num(row['ixDq7yJ8'])))
    group_rows: dict[str, list[dict]] = {}
    reserve_rows: dict[str, list[dict]] = {}   # InitialDisp 0: refuerzos que llama el tipo 87 (CallMax m9BvFk2X)
    for row in tsv(repo / 'F_BATTLE_GROUP_MST.tsv'):
        if row.get('WJdBp9f0', '1') == '1':
            group_rows.setdefault(row['2fY1IomW'], []).append(row)
        else:
            reserve_rows.setdefault(row['2fY1IomW'], []).append(row)
    for p in explore.values():               # formaciones propias de los encuentros del repo
        for gid, rows in p.get('local_groups', {}).items():
            if gid not in group_rows:
                group_rows[gid] = [r for r in rows if r.get('WJdBp9f0', '1') == '1']
    phases_of: dict[int, list[dict]] = {}
    for row in tsv(repo / 'F_MISSION_PHASE_MST.tsv'):
        phases_of.setdefault(num(row['qo3PECw6']), []).append(row)
    # misiones de evento sin fases propias que el servidor del repo arma con las de otra misión
    # (event_battles.json + battle_content.EventSource): las fases de combate de `source`, renombradas, `waves`
    # de ellas (si faltan, se repite la última; el recorte por F_CHALLENGE_MST de los jefes no se hace)
    event_path = repo.parent.parent / 'event_battles.json'
    borrowed = 0
    if event_path.exists():
        for mid_text, b in json.loads(event_path.read_text(encoding='utf8'))['missions'].items():
            mid, src = num(mid_text), num(b.get('source'))
            if mid in phases_of or src not in phases_of or b.get('part_overrides') or b.get('monster_overrides'):
                continue
            combat = sorted((r for r in phases_of[src] if r.get('gou39JeI') == '2'), key=lambda r: num(r['6v7y3QcJ']))
            count = num(b.get('waves')) or len(combat)
            if not combat:
                continue
            phases_of[mid] = [dict(combat[min(i, len(combat) - 1)], qo3PECw6=str(mid), **{'6v7y3QcJ': str(i + 1)})
                              for i in range(count)]
            borrowed += 1
    print(borrowed, 'misiones de evento con las fases de otra (event_battles.json)')
    if paks:
        from encounters import Encounters, pak_sprites
        enc = Encounters(repo.parent.parent, mst, pak_sprites(paks))
        rebuilt = over = 0
        # battle_content.battle_bundle del repo: event_encounter(mid) va antes que las fases del MST y que
        # event_battles.json (solo las respuestas escritas a mano de responses.json mandan sobre él, y no hay
        # ninguna de batalla); las exploraciones van por su propio camino (field_bundle)
        for mid, m in sorted(enc.missions.items()):
            if mid in explore or mid not in missions:
                continue
            over += mid in phases_of
            group_rows.update(m['groups'])
            reserve_rows.update(m['reserves'])
            phases_of[mid] = m['phases']
            rebuilt += 1
        print(rebuilt, f'misiones con su paquete reconstruido (event_encounters.json; {over} en lugar de sus fases);',
              enc.skipped, 'sin sprites de algún monstruo')

    groups_out, slots_out, group_index = [], [], {}
    bindings_path = repo.parent / 'field_group_bindings.json'
    bindings = json.loads(bindings_path.read_text(encoding='utf8')) if bindings_path.exists() else {}
    scripted = {str(link.get('group')) for key in ('scenario_links', 'typed_scenario_links')
                for links in bindings.get(key, {}).values() for link in (links or [])}
    field_random: dict[int, list[str]] = {}
    for gid in group_rows:
        if gid in scripted:     # pelea del guion de alguna misión (las Trials comparten prefijo con la torre)
            continue
        if len(gid) > 2 and gid[:-2].isdigit():
            field_random.setdefault(int(gid[:-2]), []).append(gid)

    # pelea de escenario -> guion (ScenarioBattleMst que sirve el servidor del repo: grupo 2fY1IomW, guion V2mCH5UR)
    scenario_script: dict[str, int] = {}
    responses = repo.parent.parent / 'responses.json'
    if responses.exists():
        def walk(o):
            if isinstance(o, dict):
                if 'ja07xgLF' in o and 'V2mCH5UR' in o:
                    yield o
                for v in o.values():
                    yield from walk(v)
            elif isinstance(o, list):
                for v in o:
                    yield from walk(v)
        for row in walk(json.loads(responses.read_text(encoding='utf8'))):
            if row.get('V2mCH5UR'):
                scenario_script[str(row['2fY1IomW'])] = num(row['V2mCH5UR'])

    def scenario_groups(mid: int) -> list[str]:
        out = []
        for key in ('scenario_links', 'typed_scenario_links'):
            for link in (bindings.get(key, {}).get(str(mid)) or []):
                gid = str(link.get('group') or '')
                if gid in group_rows and gid not in out:
                    out.append(gid)
        return out

    def group_ref(gid: str) -> int | None:
        if gid in group_index:
            return group_index[gid]
        rows = sorted(group_rows.get(gid, []), key=lambda r: num(r['Z0EN6jSh']))
        if not rows:
            return None
        reserves = sorted(reserve_rows.get(gid, []), key=lambda r: num(r['Z0EN6jSh']))
        group_index[gid] = len(groups_out)
        # GROUP.pad = refuerzos; van detrás de los presentes, dos registros cada uno: (monstruo, x, y) y
        # (DispOrder Z0EN6jSh, CallMax m9BvFk2X, 0) (MonsterParty::callReinforceMonster)
        groups_out.append(GROUP.pack(len(slots_out), len(rows), len(reserves)))
        for r in rows:
            slots_out.append(SLOT.pack(num(r['xqartN26']), *to_screen(r.get('MxLFKZ13', ''))))
        for r in reserves:
            slots_out.append(SLOT.pack(num(r['xqartN26']), *to_screen(r.get('MxLFKZ13', ''))))
            slots_out.append(SLOT.pack(num(r['Z0EN6jSh']), min(32767, max(0, num(r.get('m9BvFk2X')))), 0))
        return group_index[gid]

    def order(row: dict, key: str) -> tuple[int, int]:
        return num(row.get('Z0EN6jSh')), num(row.get(key))

    # misiones agrupadas por mazmorra, mazmorras por región, regiones por mundo
    by_dungeon: dict[int, list[int]] = {}
    for mid, row in missions.items():
        by_dungeon.setdefault(num(row.get('U9iHsau3')), []).append(mid)
    by_area: dict[int, list[int]] = {}
    for did, row in dungeons.items():
        by_area.setdefault(num(row.get('uv60hgDW')), []).append(did)
    by_world: dict[int, list[int]] = {}
    for aid, row in areas.items():
        by_world.setdefault(num(row.get('9Pb24aSy')), []).append(aid)

    world_out, phase_out, lot_out = [], [], []
    wave_bgm = []          # music.dat: BGM (F_RESOURCE_MAP_MST) de cada oleada, en el orden de phase_out
    for wid in WORLD_ORDER:
        if wid not in worlds:
            continue
        area_list = []
        for aid in sorted(by_world.get(wid, []),
                          key=lambda a: (num(areas[a].get('Esxe71j3')),) + order(areas[a], 'uv60hgDW')):
            dungeon_list = []
            for did in sorted(by_area.get(aid, []), key=lambda d: order(dungeons[d], 'U9iHsau3')):
                dungeon = dungeons[did]
                dungeon_bg = bg_ids.get(num(dungeon.get('DYTx1Is3')), 0)
                mission_list = []
                for mid in sorted(by_dungeon.get(did, []), key=lambda m: order(missions[m], 'qo3PECw6')):
                    mission = missions[mid]
                    mission_bg = bg_ids.get(num(mission.get('DYTx1Is3')), dungeon_bg)
                    first_phase, bosses = len(phase_out), 0
                    for phase in sorted(phases_of.get(mid, []), key=lambda p: num(p['6v7y3QcJ'])):
                        # juA0Z4m7: la fase solo sale si ya se cumplió una bandera (repetición); su
                        # pareja con 1C7GDEv4 es la de la primera vez, que es la que se usa.
                        if phase.get('gou39JeI') != '2' or phase.get('juA0Z4m7'):
                            continue
                        pool = phase.get('6uIYE15X', '')
                        members = lottery.get(pool) or [(pool, 100)]
                        first_lot = len(lot_out)
                        for gid, weight in members:
                            ref = group_ref(gid)
                            if ref is not None:
                                lot_out.append(LOT.pack(ref, min(65535, weight), 0))
                        if len(lot_out) == first_lot:
                            continue
                        boss = 1 if phase.get('i2ar9yXM') == '1' else 0
                        bosses += boss
                        phase_out.append(PHASE.pack(bg_ids.get(num(phase.get('DYTx1Is3')), mission_bg),
                                                    first_lot, len(lot_out) - first_lot, boss,
                                                    min(255, num(phase.get('k6Y8ysMA'))),     # TurnLimit
                                                    num(phase.get('V2mCH5UR'))))             # BattleScriptId
                        wave_bgm.append(num(phase.get('YS9kfCX7')))                          # BGM de la fase
                    if mid in explore:                          # exploración: una oleada por grupo
                        scen = set(explore[mid].get('scenarios', {}).values())
                        for gid in explore[mid]['groups']:
                            ref = group_ref(gid)
                            if ref is None:
                                raise SystemExit(f'exploración {mid}: grupo {gid} sin monstruos')
                            lot_out.append(LOT.pack(ref, 100, 0))
                            boss = 1 if gid in scen else 0
                            bosses += boss
                            phase_out.append(PHASE.pack(mission_bg, len(lot_out) - 1, 1, boss, 0,
                                                        scenario_script.get(gid, 0) if boss else 0))
                            # encuentro: la de batalla normal; pelea de guion: sigue la que puso el guion (0)
                            wave_bgm.append(0 if boss else 400005)
                    elif len(phase_out) == first_phase and not phases_of.get(mid):   # misión de campo
                        fights = scenario_groups(mid)
                        rand = sorted(g for g in field_random.get(mid, []) if g not in fights)
                        rand = [g for g in rand if group_ref(g) is not None]
                        plan = ([rand, rand] if rand else []) + [[g] for g in fights]
                        for k, members in enumerate(plan):
                            first_lot = len(lot_out)
                            for gid in members:
                                ref = group_ref(gid)
                                if ref is not None:
                                    lot_out.append(LOT.pack(ref, 100, 0))
                            if len(lot_out) == first_lot:
                                continue
                            boss = 1 if k >= len(plan) - len(fights) else 0
                            bosses += boss
                            script = scenario_script.get(members[0], 0) if len(members) == 1 else 0
                            phase_out.append(PHASE.pack(mission_bg, first_lot, len(lot_out) - first_lot, boss, 0,
                                                        script))
                            # misión de campo sin mapa: encuentros con la normal, peleas de guion con la de jefe
                            # (aproximado: el original la pone desde el guion del mapa, que aquí no se recorre)
                            wave_bgm.append(400006 if boss else 400005)
                    waves = len(phase_out) - first_phase
                    if waves:
                        name = readable(mission_name.get(mid, ''), f'Quest {mid}')
                        # fV4Jn13q "x:y:huida:objetos:..." (MissionMstList::parseObject: [2] -> setEscapePermit);
                        # el bit 15 de `bosses` marca las misiones de las que no se puede huir
                        permit = (missions[mid].get('fV4Jn13q') or '').split(':')
                        no_escape = 1 if len(permit) > 2 and num(permit[2]) == 0 else 0
                        mission_list.append(MISSION.pack(mid, latin(name, 48), first_phase, waves,
                                                         min(bosses, 0x7FFF) | no_escape << 15, mission_bg))
                if mission_list:
                    name = readable(dungeon_name.get(did, ''), f'Dungeon {did}')
                    dungeon_list.append((did, name, mission_list, dungeon_bg))
            if dungeon_list:
                area_list.append((aid, readable(area_name.get(aid, ''), f'Region {aid}'), dungeon_list))
        if not area_list:
            continue
        world_out.append((wid, readable(world_name.get(wid, ''), f'World {wid}'), area_list))

    # aplanar con índices de primer hijo
    worlds_bin, areas_bin, dungeons_bin, missions_bin = [], [], [], []
    for wid, wname, area_list in world_out:
        worlds_bin.append(NODE.pack(wid, latin(wname, 40), len(areas_bin), len(area_list), 0))
        for aid, aname, dungeon_list in area_list:
            areas_bin.append(NODE.pack(aid, latin(aname, 40), len(dungeons_bin), len(dungeon_list),
                                       dungeon_list[0][3]))
            for did, dname, mission_list, dbg in dungeon_list:
                dungeons_bin.append(NODE.pack(did, latin(dname, 40), len(missions_bin), len(mission_list), dbg))
                missions_bin.extend(mission_list)

    assert len(wave_bgm) == len(phase_out)
    write_music(Path(sys.argv[3]).with_name('music.dat'), mst, wave_bgm, missions)
    header = struct.pack('<4s8I12x', b'FMS2', len(worlds_bin), len(areas_bin), len(dungeons_bin),
                         len(missions_bin), len(phase_out), len(lot_out), len(groups_out), len(slots_out))
    out.write_bytes(header + b''.join(worlds_bin + areas_bin + dungeons_bin + missions_bin + phase_out
                                      + lot_out + groups_out + slots_out))
    print(f'{len(worlds_bin)} mundos, {len(areas_bin)} regiones, {len(dungeons_bin)} mazmorras, '
          f'{len(missions_bin)} misiones, {len(phase_out)} oleadas, {len(groups_out)} grupos, '
          f'{len(slots_out)} enemigos -> {out} ({out.stat().st_size / 1e6:.1f} MB)')
    return 0


def write_music(path: Path, mst: Path, wave_bgm: list, missions: dict) -> None:
    """music.dat: 'FMU1', u32 n.º de nombres, oleadas, misiones, pueblos, escenas; nombres (u32 id de
    F_RESOURCE_MAP_MST + 44 B del .acb sin extensión); u32 BGM por oleada; pares (misión, BGM de su mapa
    bs60p4LC), (pueblo, bs60p4LC) y (StoryEventId, primer recurso de sonido de F_MAP_EVENT_MST), ordenados."""
    res = {num(r['Nnb20keZ']): r['pJ56sAEo'] for r in ndjson(mst / 'F_RESOURCE_MAP_MST.ndjson')
           if r.get('drE35YcF') == 'sound'}
    mis = sorted((mid, num(r.get('bs60p4LC'))) for mid, r in missions.items() if num(r.get('bs60p4LC')) in res)
    towns = sorted((num(r['Gh92V3Tx']), num(r.get('bs60p4LC'))) for r in ndjson(mst / 'F_TOWN_MST.ndjson')
                   if num(r.get('bs60p4LC')) in res)
    scenes = []
    for r in ndjson(mst / 'F_MAP_EVENT_MST.ndjson'):
        snd = [num(x) for x in (r.get('q4f9IdMs') or '').split(',') if num(x) in res]
        if snd and num(r.get('4SWuwc0M')):
            scenes.append((num(r['4SWuwc0M']), snd[0]))
    scenes = sorted(set(scenes))
    names = sorted(res.items())
    out = bytearray(struct.pack('<4s5I', b'FMU1', len(names), len(wave_bgm), len(mis), len(towns), len(scenes)))
    for rid, nm in names:
        out += struct.pack('<I44s', rid, nm[:-4].encode('latin1')[:43] if nm.endswith('.acb') else nm.encode()[:43])
    out += struct.pack(f'<{len(wave_bgm)}I', *[w if w in res else 0 for w in wave_bgm])
    for table in (mis, towns, scenes):
        for a, b in table:
            out += struct.pack('<II', a, b)
    path.write_bytes(bytes(out))


if __name__ == '__main__':
    sys.exit(main())
