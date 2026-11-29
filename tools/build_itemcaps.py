#!/usr/bin/env python3
"""Cuántas copias de cada objeto se pueden tener (F_ITEM_MST 9J6uRe8f) -> itemcap.dat (FCAP).

En el juego casi todos los objetos llegan hasta 999, pero las monedas y fichas de cambio no: 9J6uRe8f vale
99999 (1,820 objetos: Obnixus Drop, monedas de invocación…), 9999 (866) o 50000 (1). La PSP topaba todo en 999.
Solo se guardan los que no son 999.

FCAP: '<4sI' + n × '<II' (id, tope), ordenado por id.

Uso: build_itemcaps.py CARPETA_MST itemcap.dat
"""
import json
import struct
import sys


def main(mst, out):
    rows = []
    for line in open(f'{mst}/F_ITEM_MST.ndjson', encoding='utf-8'):
        r = json.loads(line)
        cap = int(r.get('9J6uRe8f') or 999)
        if cap != 999:
            rows.append((int(r['tL6G9egd']), cap))
    rows.sort()
    open(out, 'wb').write(struct.pack('<4sI', b'FCAP', len(rows)) + b''.join(struct.pack('<II', *x) for x in rows))
    print(f'{out}: {len(rows)} objetos con otro tope')


if __name__ == '__main__':
    main(*sys.argv[1:3])
