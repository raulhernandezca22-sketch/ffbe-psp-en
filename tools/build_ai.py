#!/usr/bin/env python3
"""Arma ai.dat: los guiones de IA de los monstruos (F_AI_MST) en un formato que la PSP evalúa rápido.

  python build_ai.py CARPETA_MST CARPETA_BATALLA_REPO ai.dat

Formato de cada regla de F_AI_MST (id 8a6gAwN9, orden w7VR6ypY, probabilidad ixDq7yJ8 en %):
  B2FW5Qjq  "u1@u2@u3@u4@#f1@f2@f3@f4@f5@"
            u = "tipo:id:condición:valor" sobre una unidad: 0 nada, 1 el propio monstruo, 2 el monstruo con
                ese id, 3/8 el monstruo del hueco N, 4 propio (lo que le hicieron), 5 el bando del jugador,
                7 la unidad del jugador del hueco N.
                condiciones: alive, hp_pr_under/over, flg_on/off, physics_<elemento>/magic_<elemento>
                (recibió daño así el turno anterior), before_turn_hit_attack / magic_attack /
                special_attack / lb / ab / item_attack, abnormal_state, stdown_buff, stup_buff,
                outside_field, limited_act…
            f = condición de banderas: skill:N (la habilidad N del juego de habilidades: no es condición,
                elige la habilidad), flg_on/off:N, flg2_on/off:N, flg_cntup_act/over/under:C,V (contador C
                igual / mayor / menor que V), limited_act:N (como mucho N usos), actbetween:N (cada N
                turnos), act:N (N-ésima acción del turno), hp_pr_under/over:X…
  VuUTL8v6  objetivo: random, disp_order, hp_min, hp_max, atk_max, def_max, int_max, mind_max, mp_max…
  z5hB3P01  "acción@pares@pares2": acción attack / skill / wait / turn_end / guard; pares = id,valor de
            banderas que pone (11-20 banderas del turno, que se borran al empezar cada turno; 1-10
            permanentes; 26-30 contadores 1-5: 1 suma uno, 0 reinicia); pares2 = banderas flg2 (31+).
Acciones por turno del monstruo: F_MONSTER_PARTS_MST 4Y2DGP7m "mín,máx".

Formato (little endian): "FAI1", u32 IAs, u32 reglas, 4 B; índice de 12 B (id, primera regla, cantidad u16, 0)
ordenado por id; regla de 96 B:
  u16 probabilidad×100, u8 acción, u8 habilidad, u8 objetivo, u8 nº cond. de unidad, u8 nº cond. de bandera, 0,
  4 × cond. de unidad (u8 tipo, u8 condición, i16 valor, u32 id), 4 × cond. de bandera (u8 tipo, 0, i16 a,
  i16 b, 0), 6 pares (i8 id, i8 valor) de banderas y 6 de flg2.
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

RULE = struct.Struct('<HBBBBBB' + 'BBhI' * 4 + 'BBhhh' * 4 + '12b12b')
assert RULE.size == 96, RULE.size

ACTIONS = {'attack': 0, 'skill': 1, 'wait': 2, 'turn_end': 3, 'guard': 4}
TARGETS = {'random': 0, 'disp_order': 1, 'atk_max': 2, 'hp_max': 3, 'mind_max': 4, 'hp_min': 5, 'def_max': 6,
           'int_max': 7, 'mp_max': 8, 'atk_min': 9, 'mp_min': 10, 'mind_min': 11, 'def_min': 12, 'int_min': 13,
           'hp_pr_under': 5, 'bad_status': 0, 'good_status': 0}
ELEMENTS = ['fire', 'ice', 'thunder', 'water', 'aero', 'quake', 'light', 'dark']
# condiciones de unidad
UC = {'alive': 1, 'hp_pr_under': 2, 'hp_pr_over': 3, 'flg_on': 4, 'flg_off': 5, 'physics': 6, 'magic': 7,
      'before_turn_hit_attack': 8, 'before_turn_magic_attack': 9, 'before_turn_special_attack': 10,
      'before_turn_lb': 11, 'before_turn_ab': 12, 'before_turn_item_attack': 13, 'abnormal_state': 14,
      'stdown_buff': 15, 'stup_buff': 16, 'outside_field': 17, 'limited_act': 18}
UC_UNKNOWN = 99
# condiciones de bandera
FC = {'non': 0, 'skill': 0, '': 0, 'flg_on': 1, 'flg_off': 2, 'flg2_on': 3, 'flg2_off': 4, 'flg_cntup_act': 5,
      'flg_cntup_over': 6, 'flg_cntup_under': 7, 'limited_act': 8, 'actbetween': 9, 'act': 10,
      'hp_pr_under': 11, 'hp_pr_over': 12, 'stup_buff': 13, 'stdown_buff': 14, 'flg2_cntup_act': 15,
      'flg2_cntup_over': 16, 'flg2_cntup_under': 17}
FC_SELF = 50     # 50 + código de condición de unidad: condición sobre el propio monstruo
FC_UNKNOWN = 99


def num(text, default: int = 0) -> int:
    try:
        return int(float(text))
    except (TypeError, ValueError):
        return default


def unit_cond(text: str) -> tuple[int, int, int, int] | None:
    p = text.split(':')
    if len(p) < 4 or p[0] in ('0', 'non', ''):
        return None
    cond, value = p[2], num(p[3])
    target_id = num(p[1])
    for prefix in ('physics_', 'magic_'):
        if cond.startswith(prefix) and cond[len(prefix):] in ELEMENTS:
            return num(p[0]), UC[prefix[:-1]], value, ELEMENTS.index(cond[len(prefix):])
    code = UC.get(cond, UC_UNKNOWN)
    if code in (UC['flg_on'], UC['flg_off']) and not target_id:
        target_id = value   # "1:0:flg_on:12": bandera 12 del propio monstruo
    return num(p[0]), code, value, target_id


def flag_cond(text: str) -> tuple[int, int, int] | None:
    kind, _, args = text.partition(':')
    if kind in ('non', 'skill', ''):
        return None
    values = [num(x) for x in args.split(',')] + [0, 0]
    if kind in FC:
        return FC[kind], values[0], values[1]
    for prefix in ('physics_', 'magic_'):
        if kind.startswith(prefix) and kind[len(prefix):] in ELEMENTS:
            return FC_SELF + UC[prefix[:-1]], ELEMENTS.index(kind[len(prefix):]), values[0]
    if kind in UC:
        return FC_SELF + UC[kind], values[0], values[1]
    return FC_UNKNOWN, 0, 0


def pairs(text: str) -> list[int]:
    values = [num(x, -1) for x in text.split(',') if x.strip() != ''][:12]
    out = []
    for i in range(0, len(values) - 1, 2):
        if values[i] > 0 and values[i + 1] >= 0:
            out += [max(-128, min(127, values[i])), values[i + 1]]
    return (out + [0] * 12)[:12]


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    mst, out = Path(sys.argv[1]), Path(sys.argv[3])
    by_ai: dict[int, list[dict]] = {}
    for line in (mst / 'F_AI_MST.ndjson').read_text(encoding='utf8').splitlines():
        if line.strip():
            row = json.loads(line)
            by_ai.setdefault(num(row['8a6gAwN9']), []).append(row)
    index, rules = [], []
    for ai_id in sorted(by_ai):
        rows = sorted(by_ai[ai_id], key=lambda r: num(r['w7VR6ypY']))[:250]
        index.append(struct.pack('<IIHH', ai_id, len(rules), len(rows), 0))
        for r in rows:
            cond, _, flags = (r.get('B2FW5Qjq') or '').partition('#')
            ucs = [c for c in (unit_cond(x) for x in cond.split('@')) if c][:4]
            skill = 0
            fcs = []
            for item in flags.split('@'):
                if item.startswith('skill:'):
                    skill = num(item[6:])
                f = flag_cond(item)
                if f:
                    fcs.append(f)
            fcs = fcs[:4]
            action_text = (r.get('z5hB3P01') or 'attack').split('@')
            action = ACTIONS.get(action_text[0], 0)
            target = TARGETS.get((r.get('VuUTL8v6') or 'random').split(':')[0], 0)
            chance = max(0, min(10000, round(float(r.get('ixDq7yJ8') or 100) * 100)))
            u_flat = []
            for c in ucs + [(0, 0, 0, 0)] * (4 - len(ucs)):
                u_flat += [c[0], c[1], max(-32768, min(32767, c[2])), c[3]]
            f_flat = []
            for c in fcs + [(0, 0, 0)] * (4 - len(fcs)):
                f_flat += [c[0], 0, max(-32768, min(32767, c[1])), max(-32768, min(32767, c[2])), 0]
            set1 = pairs(action_text[1]) if len(action_text) > 1 else [0] * 12
            set2 = pairs(action_text[2]) if len(action_text) > 2 else [0] * 12
            rules.append(RULE.pack(chance, action, min(255, skill), target, len(ucs), len(fcs), 0,
                                   *u_flat, *f_flat, *set1, *set2))
    out.write_bytes(struct.pack('<4sII4x', b'FAI1', len(index), len(rules)) + b''.join(index) + b''.join(rules))
    print(f'{len(index)} IAs, {len(rules)} reglas -> {out} ({out.stat().st_size / 1e6:.1f} MB)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
