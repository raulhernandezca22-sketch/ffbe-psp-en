#!/usr/bin/env python3
"""Retos (SP challenges: «Rookie Quests», «Advanced Quests») y el panel («Rookie Panel Quest») -> spchal.dat (FSP3).

Reglas del servidor del repo (ffbe_player.serve_sp_challenge / sp_challenge_picked / _quest_index):
  * las filas son F_SP_CHALLENGE_MST (V36ygRYs id, zF6QIY2r grupo, Z0EN6jSh orden, Pzn5h0Ga «código:parámetro»,
    oz5Vt6AR ProgressMax, dX6cor8j premio «tipo:id:cantidad»);
  * sin temporada se sirven los grupos SP_CHALLENGE_DEFAULT_GROUPS = (1001, 1101);
  * el nombre del grupo es MST_SPCHALLENGE_SCHEDULE_NAME_<grupo × 10 + 1> (F_TEXT_SPCHALLENGE) y el de cada reto
    MST_SPCHALLENGE_NAME_<id>;
  * el panel (serve_panel_quest / claim_panel_quest): F_PANEL_QUEST_MST con el mismo formato de fila; sin temporada
    se sirve PANEL_QUEST_DEFAULT_GROUPS = (10001,) (horario 100 de F_PANEL_QUEST_GROUP_MST); nombre
    MST_PANEL_QUEST_SCHEDULE_NAME_<horario>, retos MST_PANEL_QUEST_NAME_<id> y MST_PANEL_QUEST_DES_<id>
    (F_TEXT_PANEL_QUEST_NAME);
  * el panel tiene páginas: el cliente pide `sgPanelQuestGroupMstList::getPanelQuestScheduleMstGroups(horario, página)`
    y el horario 100 tiene dos grupos en los datos del juego (10001 y 10002; el repo solo sirve el primero); cada
    grupo trae, además de sus 9 retos, los premios extra (`sgPanelQuestExtraRewardRequest`, `panel_extra` del repo):
    «COMPLETED» = 5e2xo65x (el tablero entero) y «L1»..«L8» = 9neAsUui, VcnF0Qyt, JRpHYrcf, xQGaV4rq, Z9DG2ftx,
    nnh27KwE, xJIcglf6, ybd0k1yF (LINE_COLUMNS del repo, en ese orden); los textos del cliente (F_TEXT_TEXT_EN:
    PANEL_QUEST_LINE_COMPLETE_i «Lines Completed: i», PANEL_QUEST_LINE_COMPLETE_DES_i, PANEL_QUEST_PANEL_COMPLETE_NAME
    «Board Completed!») y el texto del moogle MST_PANEL_QUEST_MOOGLE_TEXT_<horario>, la descripción del horario
    MST_PANEL_QUEST_SCHEDULE_DES_<horario>;
  * los retos de cadena (código 24 / 25) llevan («all» | «element», «turn» | «battle» | «total») según su nombre.

Uso: build_spchal.py CARPETA_MST SALIDA
"""
import json
import os
import re
import struct
import sys

GROUPS = (1001, 1101)
PANEL_SCHEDULES = (100,)
LINE_COLUMNS = ('5e2xo65x', '9neAsUui', 'VcnF0Qyt', 'JRpHYrcf', 'xQGaV4rq', 'Z9DG2ftx', 'nnh27KwE', 'xJIcglf6', 'ybd0k1yF')
PANEL = struct.Struct('<III64s64s' + '96s' * 9 + '40s' * 45)   # grupo, horario, página, textos, premios y nombres
ROW = struct.Struct('<IIIHBBQ64s128s64s512s')   # 792 B


def en(text):
    if isinstance(text, str) and text.startswith('{'):
        try:
            return json.loads(text).get('en', '')
        except ValueError:
            return text
    return text or ''


def clean(text):
    text = re.sub(r'<br\s*/?>', ' ', text)
    text = re.sub(r'<[^>]+>', '', text)
    text = text.replace('★', '*').replace('’', "'").replace('…', '...')
    return re.sub(r'\s+', ' ', text).strip().encode('ascii', 'replace')


def reward_labeler(mst):
    """«tipo:id:cantidad[:…]» → «Nombre xN» (10 unidad, 20 objeto, 21 equipo, 22 materia, 23 objeto clave, 60 receta;
    «30:N» gil, «50:1:N» lapis)."""
    def table(fn, prefix):
        out = {}
        path = os.path.join(mst, fn)
        if os.path.exists(path):
            for r in load(path):
                if r.get('v') and r['key'].startswith(prefix):
                    out[r['key'][len(prefix):]] = r['v'][0]
        return out
    tabs = {'10': table('F_TEXT_UNITS_NAME.ndjson', 'MST_UNIT_NAME_'),
            '20': table('F_TEXT_ITEM_NAME.ndjson', 'MST_ITEM_NAME_'),
            '21': table('F_TEXT_ITEM_EQUIP_NAME.ndjson', 'MST_EQUIP_ITEM_NAME_'),
            '22': table('F_TEXT_MATERIA_NAME.ndjson', 'MST_MATERIA_NAME_'),
            '23': table('F_TEXT_IMPORTANT_ITEM_NAME.ndjson', 'MST_IMPORTANT_ITEM_NAME_'),
            '60': table('F_TEXT_RECIPE_BOOK_NAME.ndjson', 'MST_RECIPEBOOK_NAME_')}

    def label(entry):
        f = entry.split(':')
        if f[0] == '30':
            return f'{f[1]} gil'
        if f[0] == '50':
            return f'{f[2] if len(f) > 2 else f[1]} lapis'
        name = tabs.get(f[0], {}).get(f[1]) or f'#{f[1]}'
        return f'{name} x{f[2] if len(f) > 2 else 1}'
    return label


def load(path):
    with open(path, encoding='utf-8') as f:
        return [json.loads(line) for line in f if line.strip()]


def main(mst, out):
    names = {}
    for fn in ('F_TEXT_SPCHALLENGE.ndjson', 'F_TEXT_PANEL_QUEST_NAME.ndjson'):
        for r in load(os.path.join(mst, fn)):
            if r.get('v'):
                names[r['key']] = r['v'][0]
    groups = []   # (id, tipo 0 retos / 1 panel, nombre, filas)
    sp = load(os.path.join(mst, 'F_SP_CHALLENGE_MST.ndjson'))
    for g in GROUPS:
        rows = [r for r in sp if int(r['zF6QIY2r']) == g]
        groups.append((g, 0, names.get(f'MST_SPCHALLENGE_SCHEDULE_NAME_{g * 10 + 1}', str(g)), rows,
                       lambda q: names.get(f'MST_SPCHALLENGE_NAME_{q["V36ygRYs"]}') or en(q.get('G4L0YIB2')),
                       lambda q: en(q.get('6uvHX2JG'))))
    pq = load(os.path.join(mst, 'F_PANEL_QUEST_MST.ndjson'))
    pgroups = load(os.path.join(mst, 'F_PANEL_QUEST_GROUP_MST.ndjson'))
    panels = []
    for sched in PANEL_SCHEDULES:
        pages = sorted((r for r in pgroups if int(r['fK3W9qYA']) == sched), key=lambda r: int(r['zF6QIY2r']))
        for page, pg in enumerate(pages):
            g = int(pg['zF6QIY2r'])
            rows = [r for r in pq if int(r['zF6QIY2r']) == g]
            groups.append((g, 1, names.get(f'MST_PANEL_QUEST_SCHEDULE_NAME_{sched}', str(g)), rows,
                           lambda q: names.get(f'MST_PANEL_QUEST_NAME_{q["V36ygRYs"]}', q['V36ygRYs']),
                           lambda q: names.get(f'MST_PANEL_QUEST_DES_{q["V36ygRYs"]}', '')))
            panels.append((g, sched, page, pg))
    nrows = sum(len(g[3]) for g in groups)
    blob = bytearray(struct.pack('<4sII', b'FSP3', len(groups), nrows))
    for g, kind, name, *_ in groups:
        blob += struct.pack('<II32s', g, kind, clean(name))
    for g, kind, name, rows, title_of, desc_of in groups:
        rows.sort(key=lambda r: (int(r['Z0EN6jSh']), int(r['V36ygRYs'])))
        for r in rows:
            qid = r['V36ygRYs']
            cond, _, param = r['Pzn5h0Ga'].partition(':')
            title = title_of(r)
            chain = 0
            if cond in ('24', '25'):
                low = title.lower()
                element = cond == '25' or 'element chain' in low
                scope = 1 if any(s in low for s in ('1 turn', 'one turn')) else 2 if 'in a quest' in low else 3
                chain = (4 if element else 0) | scope
            rank = int(r.get('52KBR9qV') or 0)
            reward = r['dX6cor8j'].replace(' ', '')
            assert len(reward) < 128, reward
            blob += ROW.pack(int(qid), g, int(r['Z0EN6jSh']), int(cond or 0), chain, rank,
                             int(r.get('oz5Vt6AR') or 0), param.strip().encode()[:63], reward.encode(),
                             clean(title)[:63], clean(desc_of(r))[:511])
    # premios extra de cada página del panel (con sus nombres en inglés para enseñarlos)
    label = reward_labeler(mst)
    blob += struct.pack('<I', len(panels))
    for g, sched, page, pg in panels:
        codes, labs = [], []
        for col in LINE_COLUMNS:
            code = (pg.get(col) or '').replace(' ', '')
            assert len(code) < 96, code
            codes.append(code.encode())
            entries = [label(e) for e in code.split(',') if e][:5]
            labs += [clean(t)[:39] for t in entries] + [b''] * (5 - len(entries))
        blob += PANEL.pack(g, sched, page, clean(names.get(f'MST_PANEL_QUEST_SCHEDULE_DES_{sched}', ''))[:63],
                           clean(names.get(f'MST_PANEL_QUEST_MOOGLE_TEXT_{sched}', ''))[:63], *codes, *labs)
    open(out, 'wb').write(blob)
    print(f'{out}: {nrows} retos en {len(groups)} grupos, {len(blob)} B')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
