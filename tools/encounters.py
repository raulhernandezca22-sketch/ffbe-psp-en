#!/usr/bin/env python3
"""Encuentros reconstruidos de event_encounters.json (lo que sirve battle_content.event_encounter del repo).

Lo usan build_battle_data.py (monstruos, partes y habilidades) y build_missions.py (fases y formaciones) con
los mismos datos, así que los dos arman los mismos ids nuevos.

Cada misión trae su paquete de batalla completo (las etiquetas del servidor):
  an6TB4WS fases, Bi6hVv34 formaciones, wbet57nF monstruos (sprite V9j8wJcC), bV34YIJQ partes,
  Wp39QX52 habilidades de monstruo, BJ6A0KTt / 7KCkJd1E ruptura (fila rota / estado extendido)
El juego de habilidades de cada parte (A5x02C6a) se resuelve como el cliente: primero las filas que añade
event_battles.json (native_battle_support), luego F_MONSTER_SKILL_SET_MST.tsv del repo y por último la tabla
del propio juego (F_MONSTER_SKILL_SET_MST.ndjson); con ese orden salen exactamente las habilidades que trae
cada paquete (2055 de 2058; las otras 3 traen alguna de más).

Los ids de los paquetes se repiten entre misiones y con las tablas del repo con otros datos (mismo id de
monstruo con otras estadísticas, misma habilidad con otros efectos), así que:
  - una habilidad igual a la del repo (salvo el nombre) conserva su id; si no, recibe uno nuevo
    (NEW_SKILL_BASE + n; en battle.dat 1 000 000 000 + ese número)
  - un monstruo igual al del repo (todas sus partes y habilidades) conserva su id; si no, uno nuevo
    (NEW_MONSTER_BASE + n)
  - dos misiones con el mismo contenido comparten el id nuevo
  - las formaciones se llaman "E<misión>:<grupo>" (no chocan con las de F_BATTLE_GROUP_MST)
Las misiones de "clash" (clash_scale) guardan el perfil de referencia: la PSP las escala al nivel elegido.
Solo entran las misiones cuyos monstruos tienen sprite convertido (los .pak de FFBEBATTLE/monsters) o usan el de una
unidad (MonsterPartsMst UnitID).
"""
from __future__ import annotations

import copy
import json
import struct
from pathlib import Path

NEW_MONSTER_BASE = 3_500_000_000
NEW_SKILL_BASE = 900_000_000


def _tsv(path: Path) -> list[dict]:
    lines = path.read_text(encoding='utf8').replace('\r\n', '\n').split('\n')
    fields = json.loads(lines[0].lstrip('#').strip())['fields']
    return [dict(zip(fields, line.split('\t'))) for line in lines[1:] if line]


def _num(text, default: int = 0) -> int:
    try:
        return int(float(text))
    except (TypeError, ValueError):
        return default


def pak_sprites(folder: Path) -> set[int]:
    """Ids de sprite que hay en los .pak (FPK1) de una carpeta."""
    have = set()
    for path in sorted(folder.glob('*.pak')):
        with path.open('rb') as fh:
            head = fh.read(16)
            if head[:4] != b'FPK1':
                continue
            count = struct.unpack_from('<I', head, 4)[0]
            index = fh.read(12 * count)
        have.update(struct.unpack_from('<I', index, 12 * i)[0] for i in range(count))
    return have


def _key(obj) -> str:
    return json.dumps(obj, sort_keys=True, ensure_ascii=False)


class Encounters:
    def __init__(self, server: Path, mst: Path, sprites: set[int]):
        repo = server / 'content' / 'battle'
        data = json.loads((server / 'event_encounters.json').read_text(encoding='utf8'))['missions']
        support = json.loads((server / 'event_battles.json').read_text(encoding='utf8')).get('native_battle_support', {})
        sets: dict[str, str] = {}
        client = mst / 'F_MONSTER_SKILL_SET_MST.ndjson'
        if client.exists():
            for line in client.read_text(encoding='utf8').splitlines():
                if line.strip():
                    row = json.loads(line)
                    sets[row['A5x02C6a']] = row.get('7qxLC5hP', '')
        for row in _tsv(repo / 'F_MONSTER_SKILL_SET_MST.tsv'):
            sets[row['A5x02C6a']] = row.get('7qxLC5hP', '')
        for row in support.get('F_MONSTER_SKILL_SET_MST', []):
            sets[row['A5x02C6a']] = row.get('7qxLC5hP', '')
        repo_skills = {r['6E5u1xrs']: r for r in _tsv(repo / 'F_MONSTER_SKILL_MST.tsv')}
        for row in support.get('F_MONSTER_SKILL_MST', []):
            repo_skills.setdefault(row['6E5u1xrs'], row)
        repo_parts: dict[str, list[dict]] = {}
        for row in _tsv(repo / 'F_MONSTER_PARTS_MST.tsv'):
            repo_parts.setdefault(row['xqartN26'], []).append(row)
        repo_sprite = {r['xqartN26']: r.get('V9j8wJcC') for r in _tsv(repo / 'F_MONSTER_MST.tsv')}

        def no_name(row: dict) -> dict:
            return {k: v for k, v in row.items() if k != 'G4L0YIB2'}

        self.skill_rows: dict[int, dict] = {}       # sid nuevo -> fila (solo las que no son del repo)
        self.monsters: dict[int, dict] = {}         # id -> {'parts': [...], 'sprite', 'name'}  (solo nuevos)
        self.breaks: dict[str, dict] = {}           # MonsterBreakID -> datos como break_status.json
        self.missions: dict[int, dict] = {}         # misión -> {'phases', 'groups', 'reserves'}
        skill_ids: dict[str, int] = {}
        monster_ids: dict[str, int] = {}
        skipped = 0
        for mid_text in sorted(data, key=_num):
            entry = data[mid_text]
            bundle = entry['bundle']
            mons = bundle.get('wbet57nF', [])
            if not bundle.get('an6TB4WS') or not mons:
                continue
            # un monstruo con UnitID (3HriTp6B) se dibuja con el sprite de esa unidad (units_lo, todas convertidas)
            with_unit = {r['xqartN26'] for r in bundle.get('bV34YIJQ', []) if _num(r.get('3HriTp6B'))}
            if any(_num(m.get('V9j8wJcC')) not in sprites and m['xqartN26'] not in with_unit for m in mons):
                skipped += 1
                continue
            parts_rows = copy.deepcopy(bundle.get('bV34YIJQ', []))
            # Clash of Wills (clash_scale): battle_content.event_encounter del repo escala cada parte con nivel de
            # referencia > 1 al nivel elegido (HP × L² / ref², ATK/DEF/MAG/SPR × L / ref). Aquí se guarda el perfil
            # de referencia tal cual y la PSP lo escala al empezar la pelea (tfa.c), con el nivel que elijas
            # habilidades
            local_skill: dict[str, int] = {}
            for row in bundle.get('Wp39QX52', []):
                sid = row['6E5u1xrs']
                base = repo_skills.get(sid)
                if base is not None and no_name(base) == no_name(row):
                    local_skill[sid] = _num(sid)
                    continue
                k = _key(row)
                if k not in skill_ids:
                    skill_ids[k] = NEW_SKILL_BASE + len(skill_ids) + 1
                    self.skill_rows[skill_ids[k]] = row
                local_skill[sid] = skill_ids[k]
            # ruptura
            ext = {r['e56NZY42']: r for r in bundle.get('7KCkJd1E', [])}
            for row in bundle.get('BJ6A0KTt', []):
                bid = row['e56NZY42']
                e = ext.get(bid)
                if not e or bid in self.breaks:
                    continue
                self.breaks[bid] = {
                    'break_hp': _num(e.get('CX5D2V1j')), 'turns': _num(e.get('JX6mCav4'), 1),
                    'break_delta_after_first': _num(e.get('8HnQR9Wx')) if e.get('zW97Bico') == '1' else 0,
                    'broken': {'atk': _num(row.get('9NBV1XCS')), 'def': _num(row.get('Pn5w9dfh')),
                               'mag': _num(row.get('84FJM3PD')), 'spr': _num(row.get('T8xMDAZ4'))},
                    'resists': {'hn42BL3Q': row.get('hn42BL3Q', '')}, 'RHe5r72C': e.get('RHe5r72C', '')}
            # monstruos
            by_monster: dict[str, list[dict]] = {}
            for row in parts_rows:
                by_monster.setdefault(row['xqartN26'], []).append(row)
            local_monster: dict[str, int] = {}
            for m in mons:
                old = m['xqartN26']
                rows = sorted(by_monster.get(old, []), key=lambda r: _num(r.get('6Yc4RkdM'), 1))
                if not rows:
                    continue
                for row in rows:
                    ids = [x for x in sets.get(str(row.get('A5x02C6a') or ''), '').split(',') if x.strip()]
                    row['_skills'] = [local_skill.get(x, _num(x)) for x in ids]
                same = (repo_sprite.get(old) == m.get('V9j8wJcC')
                        and _key([no_name(r) for r in sorted(repo_parts.get(old, []),
                                                              key=lambda r: _num(r.get('6Yc4RkdM'), 1))])
                        == _key([no_name({k: v for k, v in r.items() if k != '_skills'}) for r in rows])
                        and all(s == _num(x) for r in rows for s, x in
                                zip(r['_skills'], [x for x in sets.get(str(r.get('A5x02C6a') or ''), '').split(',')
                                                   if x.strip()])))
                if same:
                    local_monster[old] = _num(old)
                    continue
                k = _key([m.get('V9j8wJcC'), m.get('G4L0YIB2'), rows])
                if k not in monster_ids:
                    new = NEW_MONSTER_BASE + len(monster_ids) + 1
                    monster_ids[k] = new
                    self.monsters[new] = {'parts': [dict(r, xqartN26=str(new)) for r in rows],
                                          'sprite': _num(m.get('V9j8wJcC')), 'name': m.get('G4L0YIB2', ''),
                                          'source': _num(old)}
                local_monster[old] = monster_ids[k]
            # formaciones y fases
            groups: dict[str, list[dict]] = {}
            reserves: dict[str, list[dict]] = {}
            for row in bundle.get('Bi6hVv34', []):
                if row['xqartN26'] not in local_monster:
                    continue
                gkey = f"E{mid_text}:{row['2fY1IomW']}"
                row = dict(row, xqartN26=str(local_monster[row['xqartN26']]), **{'2fY1IomW': gkey})
                (groups if row.get('WJdBp9f0', '1') == '1' else reserves).setdefault(gkey, []).append(row)
            phases = []
            for row in bundle['an6TB4WS']:
                pool = f"E{mid_text}:{row.get('6uIYE15X', '')}"
                if pool in groups:
                    row = dict(row, **{'6uIYE15X': pool})
                phases.append(row)
            self.missions[_num(mid_text)] = {'phases': phases, 'groups': groups, 'reserves': reserves}
        self.skipped = skipped

    def skill_list(self, part: dict) -> list[int] | None:
        return part.get('_skills')
