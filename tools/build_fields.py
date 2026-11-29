"""Arma fields.dat: los efectos de campo (BattleFieldEffectMst) que ponen las habilidades de tipo 160 y el
comando 30 de los guiones de batalla.

Uso:
  python tools/build_fields.py CARPETA_MST fields.dat

CARPETA_MST lleva F_FIELD_EFFECT_MST.ndjson y F_TEXT_FIELD_EFFECT_EXPLAIN_SHORT.ndjson (static/mst_decoded y
static/text_decoded del zip exvius-data-001).

Columnas de F_FIELD_EFFECT_MST: Kj4V1iGe id, 2kq0BpnD tipos "a@b@c", Ha9G5sCS parámetros por tipo "x,y,...@...",
k6Y8ysMA turnos (-1 = sin fin). Cada parámetro es "jugador&enemigo" o un solo valor para los dos lados
(BattleFieldEffectParam::getParam: índice 0 jugador, 1 enemigo).
Tipos (BattleFieldEffectArea::get*, libgame.so): 1 ATK/DEF/MAG/SPR %, 2 resistencia a los 8 elementos,
3 recupera HP/MP/LB al terminar el turno del lado, 4 al empezarlo, 5 evasión física, 6 evasión mágica,
7 daño físico %, 8 daño mágico %, 9 daño de LB %, 10/11/12 daño físico/mágico/de LB de cada elemento %,
13 daño del salto %.

Formato (little endian): "FFE1", u32 campos; campos de 216 B ordenados por id: u32 id, i16 turnos, u8 tipos,
u8 0, 4 × (u8 tipo, u8 0, 8 × i16 jugador, 8 × i16 enemigo), 72 B de texto corto en inglés (latin-1, con \\0).
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

MAX_TYPES = 4
TEXT = 72


def num(text: str) -> int:
    try:
        return int(text)
    except ValueError:
        return 0


def side_values(param: str) -> tuple[list[int], list[int]]:
    player, enemy = [], []
    for x in param.split(',')[:8]:
        parts = x.split('&')
        a = num(parts[0])
        b = num(parts[1]) if len(parts) > 1 else a
        player.append(max(-32768, min(32767, a)))
        enemy.append(max(-32768, min(32767, b)))
    while len(player) < 8:
        player.append(0)
        enemy.append(0)
    return player, enemy


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    mst, out = Path(sys.argv[1]), Path(sys.argv[2])
    text = {}
    for line in open(mst / 'F_TEXT_FIELD_EFFECT_EXPLAIN_SHORT.ndjson', encoding='utf8'):
        row = json.loads(line)
        key = row['key'].rsplit('_', 1)[-1]
        if key.isdigit():
            text[int(key)] = row['v'][0]
    records = []
    for line in open(mst / 'F_FIELD_EFFECT_MST.ndjson', encoding='utf8'):
        row = json.loads(line)
        fid = num(row['Kj4V1iGe'])
        types = [num(t) for t in row['2kq0BpnD'].split('@')][:MAX_TYPES]
        params = row['Ha9G5sCS'].split('@')
        body = b''
        for i, t in enumerate(types):
            player, enemy = side_values(params[i] if i < len(params) else '')
            body += struct.pack('<BB8h8h', t, 0, *player, *enemy)
        body += b'\0' * (34 * (MAX_TYPES - len(types)))
        desc = text.get(fid, '').encode('latin-1', 'replace')[:TEXT - 1]
        records.append((fid, struct.pack('<IhBB', fid, num(row['k6Y8ysMA']), len(types), 0) + body +
                        desc + b'\0' * (TEXT - len(desc))))
    records.sort()
    blob = b''.join(r for _, r in records)
    assert len(blob) == len(records) * 216
    out.write_bytes(b'FFE1' + struct.pack('<I', len(records)) + blob)
    print(f'{len(records)} efectos de campo -> {out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
