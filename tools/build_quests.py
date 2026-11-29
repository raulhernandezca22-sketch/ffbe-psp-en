#!/usr/bin/env python3
"""quests.dat: misiones secundarias de los pueblos (F_QUEST_MST / F_QUEST_SUB_MST) para los comandos de mapa
0x4a (aceptar un paso), 0x4b (terminarlo) y 0x26 (preguntar por un paso).

Uso: python3 build_quests.py CARPETA_MST SALIDA/quests.dat
     (F_QUEST_MST, F_QUEST_SUB_MST de static/mst_decoded y F_TEXT_QUEST, F_TEXT_QUEST_SUB_STORY y
     F_TEXT_QUEST_SUB_DETAIL de static/text_decoded)

Cómo es en el original (libgame.so, `MapScriptData::doScript`, 2.ª tabla de saltos en 0x2f78c70):
  * 0x4a / 0x4b (0x1fcc01c): int misión (QuestMst Z34jU7ue), int paso (QuestSubMst 7Svg2kdT); si la misión se ve
    (+0x8c) sale el aviso del minimapa: 1 aceptada, 2 paso hecho, 3 misión hecha (0x4b sin paso siguiente,
    `QuestSubMstList::getNextObject`); en el pueblo manda `TownUpdateRequest` con los dos ids. El servidor del repo
    (`exvius_actions_expedition.mission_update`): aceptar deja el paso en estado 1, terminarlo en 2 (si
    89EvGKHx = 1 y siLGXq94 = 1 cobra los objetos de 25oxcKwN: es una entrega) y, con todos los pasos en 2,
    da una vez la recompensa dX6cor8j de la misión.
  * 0x26 (0x1fca338): byte etiqueta, int misión, int paso, byte modo; con el paso del jugador: modo 0 salta si
    está aceptado y no hecho, 1 si `UserQuestSubInfo::isComplete` (ya cumple lo que pide), 2 si está hecho.
  * `isComplete` (0x1d9c024) según el tipo del paso (siLGXq94): 1 entregar objetos (25oxcKwN
    «tipo:id:cantidad:%», tener la cantidad), 2 derrotar monstruos («monstruo:cantidad», el progreso del paso),
    3 un interruptor (25oxcKwN) encendido.
  * El paso terminado pone sus interruptores dIPkNn61 (el guion no lo hace: la página de después lo pide).

Formato (little endian):
  'FQS2', u32 n.º misiones, u32 n.º pasos
  misión (96 B, por id): u32 id, u8 n.º pasos, u8 n.º premios, u16 QuestType (AgoB52Ey), 4 × (u32 tipo, u32 id, u32 cantidad),
                         char nombre[40]
  paso (96 B, por id): u32 id, u32 misión, u8 orden, u8 tipo (siLGXq94), u8 vista (89EvGKHx), u8 n.º pedidos,
                       6 × (u32 tipo, u32 id, u32 cantidad) (tipo 2: (0, monstruo, cantidad); tipo 3: (0,
                       interruptor, 1): hacen falta todos), 3 × u32 interruptores que pone
  textos de los pasos (240 B, mismo orden): char objetivo[48] (F_TEXT_QUEST_SUB_STORY), char detalle[192]
  (F_TEXT_QUEST_SUB_DETAIL), para el informe de misiones
"""
import json
import struct
import sys
from pathlib import Path


def ndjson(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.read_text(encoding='utf-8').splitlines() if line.strip()]


def triples(text: str) -> list[tuple[int, int, int]]:
    out = []
    for part in (text or '').split(','):
        f = part.split(':')
        if len(f) >= 3 and all(x.lstrip('-').isdigit() for x in f[:3]):
            out.append((int(f[0]), int(f[1]), int(f[2])))
    return out


def ascii_name(text: str, size: int) -> bytes:
    import unicodedata
    text = unicodedata.normalize('NFKD', text.replace('’', "'"))
    b = ''.join(c for c in text if ord(c) < 128).encode('ascii')[:size - 1]
    return b + b'\0' * (size - len(b))


def main() -> int:
    mst, out = Path(sys.argv[1]), Path(sys.argv[2])
    names = {}
    for r in ndjson(mst / 'F_TEXT_QUEST.ndjson'):
        if r['key'].startswith('MST_QUEST_NAME_'):
            names[int(r['key'][15:])] = r['v'][0]
    story, detail = {}, {}
    for fname, prefix, dst in (('F_TEXT_QUEST_SUB_STORY', 'MST_QUESTSUB_STORY_', story),
                               ('F_TEXT_QUEST_SUB_DETAIL', 'MST_QUESTSUB_GOAL_DETAIL_', detail)):
        for r in ndjson(mst / (fname + '.ndjson')):
            if r['key'].startswith(prefix):
                dst[int(r['key'][len(prefix):])] = r['v'][0].replace('<br>', ' ')
    subs_by_q = {}
    subs = []
    for r in ndjson(mst / 'F_QUEST_SUB_MST.ndjson'):
        kind = int(r['siLGXq94'] or 0)
        req = r.get('25oxcKwN') or ''
        if kind == 1:
            reqs = triples(req)
        elif kind == 2:
            reqs = [(0, int(a), int(b)) for a, b in (p.split(':') for p in req.split(',') if ':' in p)]
        else:
            reqs = [(0, int(s), 1) for s in req.split(',') if s.strip().isdigit()]
        sets = [int(s) for s in (r.get('dIPkNn61') or '').split(',') if s.strip().isdigit() and s.strip() != '0']
        assert len(reqs) <= 6 and len(sets) <= 3, r['7Svg2kdT']
        q = int(r['Z34jU7ue'])
        subs_by_q[q] = subs_by_q.get(q, 0) + 1
        rec = struct.pack('<IIBBBB', int(r['7Svg2kdT']), q, int(r['Z0EN6jSh'] or 0), kind, int(r['89EvGKHx'] or 0),
                          len(reqs))
        rec += b''.join(struct.pack('<III', *t) for t in reqs + [(0, 0, 0)] * (6 - len(reqs)))
        rec += b''.join(struct.pack('<I', s) for s in sets + [0] * (3 - len(sets)))
        subs.append((int(r['7Svg2kdT']), rec))
    quests = []
    for r in ndjson(mst / 'F_QUEST_MST.ndjson'):
        q = int(r['Z34jU7ue'])
        rew = triples(r.get('dX6cor8j'))
        assert len(rew) <= 4, q
        rec = struct.pack('<IBBH', q, subs_by_q.get(q, 0), len(rew), int(r.get('AgoB52Ey') or 0))   # QuestType (sq_quest_typeN)
        rec += b''.join(struct.pack('<III', *t) for t in rew + [(0, 0, 0)] * (4 - len(rew)))
        rec += ascii_name(names.get(q, ''), 40)
        quests.append((q, rec))
    quests.sort()
    subs.sort()
    assert all(len(r) == 96 for _, r in quests + subs)
    texts = b''.join(ascii_name(story.get(sid, ''), 48) + ascii_name(detail.get(sid, ''), 192) for sid, _ in subs)
    blob = struct.pack('<4sII', b'FQS2', len(quests), len(subs)) + b''.join(r for _, r in quests) + \
        b''.join(r for _, r in subs) + texts
    out.write_bytes(blob)
    print(len(quests), 'misiones secundarias,', len(subs), 'pasos,', len(blob), 'B')
    return 0


if __name__ == '__main__':
    sys.exit(main())
