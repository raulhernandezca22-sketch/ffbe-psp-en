#!/usr/bin/env python3
"""Unidades gratis de eventos para el buzón (player_state.deliver_free_event_units del repo).

  python3 build_mail.py REPO CARPETA_MST mail.dat

`source/server/content/free_event_units.json` del repo: 85 unidades de premio de eventos, raids o canjes de
Global (Jill Warrick, Princess of Liberty Ashe…), una copia de cada una por buzón. Se valida igual que el repo:
la unidad existe en F_UNIT_MST, no es de las que no se pueden tener (I3SKJ4q0 = 1) y su serie (woghJa61) es la
raíz que dice la fila; sin repetir raíz.

mail.dat: 'FML1', u32 n; n × (u32 unidad, u32 raíz, char nombre[40]).
"""
import json
import struct
import sys
from pathlib import Path


def main(repo, mst, out):
    rows = json.load(open(Path(repo) / 'source' / 'server' / 'content' / 'free_event_units.json',
                          encoding='utf-8'))['units']
    units = {}
    for line in open(Path(mst) / 'F_UNIT_MST.ndjson', encoding='utf-8'):
        r = json.loads(line)
        units[r['3HriTp6B']] = r
    blob, roots = b'', set()
    for row in rows:
        m = units.get(str(row['unit']))
        if not m or str(m.get('I3SKJ4q0')) == '1' or str(m.get('woghJa61')) != str(row['root']) or row['root'] in roots:
            raise SystemExit('fila no válida: %r' % row)
        roots.add(row['root'])
        name = row['name'].encode('ascii', 'replace')[:39]
        blob += struct.pack('<II40s', int(row['unit']), int(row['root']), name)
    Path(out).write_bytes(struct.pack('<4sI', b'FML1', len(rows)) + blob)
    print(f'{len(rows)} unidades gratis -> {out}')


if __name__ == '__main__':
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(1)
    main(*sys.argv[1:])
