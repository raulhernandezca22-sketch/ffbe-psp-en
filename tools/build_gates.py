#!/usr/bin/env python3
"""gates.dat: qué misiones salen en la lista y cuáles se pueden jugar, como `GateUtil` del original.

Uso: python3 build_gates.py CARPETA_MST SALIDA/gates.dat [event_archive.json [responses.json]]
     (CARPETA_MST con F_MISSION_MST, F_DUNGEON_MST, F_AREA_MST, F_LAND_MST y F_WORLD_MST de static/mst_decoded)

Reglas (libgame.so):
  * interruptor (0x1d8c2dc): `""` = falso, `"0"` = verdadero; con `|` basta uno de la lista, si no (`,`) todos;
    cada id se mira en los interruptores del jugador (F_SWITCH_MST → tipo e índice).
  * `GateUtil::getInSessionMissionList` / `getInDispSessionMissionList`: la misión sale en la lista de su mazmorra
    si eval(SwitchInfo juA0Z4m7, +0x48) y no eval(SwitchNonInfo 1C7GDEv4, +0x78); la mazmorra sale si tiene
    alguna misión en la lista.
  * `GateUtil::isOpenMission` = eval(SwitchInfo) y `isOpenDungeon` (eval(juA0Z4m7 de la mazmorra) y `isOpenArea`
    (eval(juA0Z4m7 del área, +0xe0) y `isOpenLand` (eval(juA0Z4m7 de la tierra) y `isOpenWorld` (DispFlg 0eSA5v2a
    ≠ 0, ReleaseDate pasada, eval(juA0Z4m7 del mundo))))).
  * `GateUtil::isOpenTown` = eval(juA0Z4m7 del pueblo, +0x40) y `isOpenArea` de su área (+0x30).

  * Misiones con horario (F_MISSION_MST ScheduleType 69fVGgcI ≠ 0, MissionMst +0xf8): solo salen si el servidor
    manda una fila de SpDungeonCondMst con su id y en su periodo (`getMstWithMissionId` + `isPeriod`, 0x1ab6bbc).
    El servidor del repo (`serve_event_gate` con el archivo de eventos) manda filas para todas las misiones de
    `event_archive.json` y responses.json trae las de 2110401 y 8960101; las demás no salen nunca.
  * Vórtice (mundo 2): el repo (`summon_menu.js`) cambia `GateUtil::getInSessionAreaList` por las áreas de
    `event_archive.json` y la pestaña Event solo enseña las de la temporada elegida (`event_archive.menu`:
    permanentes, temporada 1..4 por la fecha de estreno, colaboraciones, otros; por defecto temporada 1); cada
    campaña es una sola casilla con las mazmorras de todas sus áreas (`listings` + `getDungeonListWithAreaId`);
    3279, 3282 y 3264 no salen.

Formato (little endian):
  'FGT3',  u32 n.º misiones, u32 n.º mazmorras, u32 bytes de expresiones, u32 n.º pueblos
  misiones (16 B, por id): u32 id, u32 mazmorra, u32 expr. SwitchInfo, u32 expr. SwitchNonInfo
  (bit 31 de la mazmorra = misión con horario sin fila del servidor: no sale)
  mazmorras (20 B, por id): u32 id, 4 × u32 expr. (mazmorra, área, tierra, mundo)
  pueblos (20 B, por id): u32 id, 4 × u32 expr. (pueblo, área, tierra, mundo)
  u32 n.º áreas del Vórtice; áreas (12 B, por id): u32 id, u8 grupos (bit 0 permanente, 1..4 temporada 1..4,
  5 colaboración, 6 otros), u8 1 = casilla / 0 = no sale (otra área de la campaña o fuera del archivo),
  u16 n.º de áreas unidas, u32 primera en la lista; u32 n.º + ids de las áreas unidas
  expresiones (desplazamiento desde su bloque): u8 tipo (0 falso, 1 verdadero, 2 todos, 3 alguno), u8 n, u16 0,
  n × u32 id
"""
import json
import struct
from datetime import date
import sys
from pathlib import Path


def ndjson(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.read_text(encoding='utf-8').splitlines() if line.strip()]


class Pool:
    def __init__(self):
        self.blob = bytearray()
        self.seen = {}

    def add(self, text) -> int:
        text = '' if text is None else str(text).strip()
        if text in self.seen:
            return self.seen[text]
        if text == '':
            kind, ids = 0, []
        elif text == '0':
            kind, ids = 1, []
        elif '|' in text:
            kind, ids = 3, [int(t) for t in text.split('|') if t.strip()]
        else:
            kind, ids = 2, [int(t) for t in text.split(',') if t.strip()]
        off = len(self.blob)
        self.blob += struct.pack('<BBH', kind, len(ids), 0) + b''.join(struct.pack('<I', i & 0xffffffff) for i in ids)
        self.seen[text] = off
        return off


def main() -> int:
    mst, out = Path(sys.argv[1]), Path(sys.argv[2])
    pool = Pool()
    worlds = {r['9Pb24aSy']: r for r in ndjson(mst / 'F_WORLD_MST.ndjson')}
    lands = {r['Esxe71j3']: r for r in ndjson(mst / 'F_LAND_MST.ndjson')}
    areas = {r['uv60hgDW']: r for r in ndjson(mst / 'F_AREA_MST.ndjson')}
    def chain(row: dict, own: str) -> tuple:
        a = areas.get(row['uv60hgDW'], {})
        land = lands.get(a.get('Esxe71j3', row.get('Esxe71j3')), {})
        w = worlds.get(land.get('9Pb24aSy', a.get('9Pb24aSy', row.get('9Pb24aSy'))), {})
        # mundo: DispFlg 0 (o sin fila) = cerrado; ReleaseDate: todas son de 2021, ya pasaron
        wexpr = w.get('juA0Z4m7') if w and w.get('0eSA5v2a', '0') != '0' else ''
        return (int(own), pool.add(row.get('juA0Z4m7')), pool.add(a.get('juA0Z4m7') if a else ''),
                pool.add(land.get('juA0Z4m7') if land else ''), pool.add(wexpr))

    dungeons = [chain(d, d['U9iHsau3']) for d in ndjson(mst / 'F_DUNGEON_MST.ndjson')]
    towns = sorted(chain(t, t['Gh92V3Tx']) for t in ndjson(mst / 'F_TOWN_MST.ndjson'))
    archive = json.loads(Path(sys.argv[3]).read_text(encoding='utf-8'))['events'] if len(sys.argv) > 3 else []
    served = {m for e in archive for m in e['missions']}
    if len(sys.argv) > 4:
        resp = json.loads(Path(sys.argv[4]).read_text(encoding='utf-8'))
        for reply in resp.values():
            if isinstance(reply, dict):
                served |= {str(r.get('qo3PECw6')) for r in reply.get('0xkoNP8U', []) if isinstance(r, dict)}
    missions = []
    hidden = 0
    for m in ndjson(mst / 'F_MISSION_MST.ndjson'):
        sched = archive and m.get('69fVGgcI', '0') not in ('', '0') and m['qo3PECw6'] not in served
        hidden += bool(sched)
        missions.append((int(m['qo3PECw6']), int(m['U9iHsau3'] or 0) | (0x80000000 if sched else 0),
                         pool.add(m.get('juA0Z4m7')), pool.add(m.get('1C7GDEv4'))))
    # Vórtice: casillas de campaña por temporada (event_archive.listings / menu)
    starts = (date(2017, 11, 16), date(2020, 1, 30), date(2021, 11, 18))   # gacha_archive.STORY_STARTS
    campaigns = {}
    for row in archive:
        ident = (row.get('source_page'), row.get('banner_title'), row.get('release'), row.get('group'))
        if not ident[0] or not ident[1]:
            ident = ('area', str(row['area']))
        campaigns.setdefault(ident, []).append(row)
    area_rec, alias_ids = {}, []
    vortex = {a for a, r in areas.items() if r.get('9Pb24aSy') == '2'}
    vortex |= {m['uv60hgDW'] for m in ndjson(mst / 'F_MISSION_MST.ndjson') if m['9Pb24aSy'] == '2'}
    if archive:
        for a in vortex:
            area_rec[int(a)] = (0, 0, 0, 0)
        for rows in campaigns.values():
            head = rows[0]
            for r in rows[1:]:
                area_rec[int(r['area'])] = (0, 0, 0, 0)
            if str(head['area']) in ('3279', '3282', '3264'):
                area_rec[int(head['area'])] = (0, 0, 0, 0)
                continue
            g = head['group']
            bits = 0
            if g == 'permanent':
                bits = 1
            else:
                if g == 'collaborations':
                    bits |= 1 << 5
                try:
                    rel = date.fromisoformat(head.get('release') or '')
                    bits |= 1 << (1 + sum(rel >= s for s in starts))
                except ValueError:
                    bits |= 1 << 6
            area_rec[int(head['area'])] = (bits, 1, len(rows) - 1, len(alias_ids))
            alias_ids += [int(r['area']) for r in rows[1:]]
    area_list = sorted(area_rec.items())
    missions.sort()
    dungeons.sort()
    blob = bytearray(struct.pack('<4sIIII', b'FGT3', len(missions), len(dungeons), len(pool.blob), len(towns)))
    blob += b''.join(struct.pack('<IIII', *m) for m in missions)
    blob += b''.join(struct.pack('<IIIII', *d) for d in dungeons)
    blob += b''.join(struct.pack('<IIIII', *t) for t in towns)
    blob += struct.pack('<I', len(area_list))
    blob += b''.join(struct.pack('<IBBHI', a, *r) for a, r in area_list)
    blob += struct.pack('<I', len(alias_ids)) + b''.join(struct.pack('<I', a) for a in alias_ids)
    blob += pool.blob
    out.write_bytes(bytes(blob))
    print(hidden, 'misiones con horario sin fila;', sum(r[1] for _, r in area_list), 'casillas del Vórtice;',
          len(alias_ids), 'áreas unidas')
    print(len(missions), 'misiones,', len(dungeons), 'mazmorras,', len(towns), 'pueblos,', len(pool.blob), 'B de expresiones,', len(blob), 'B')
    return 0


if __name__ == '__main__':
    sys.exit(main())
