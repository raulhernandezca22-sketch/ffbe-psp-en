#!/usr/bin/env python3
"""Cues de sonido que usan los guiones de mapa (0x10 → SE.acb, 0x69 → System.acb).

  python3 scan_se.py CARPETA_DE_CPK usados.json

Lee map.bin y los <id>_event.bin de todos los .cpk de mapas/escenas/pisos de la carpeta y cuenta los
cues; la salida es la entrada de build_se.py.
"""
import collections
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cpk import Cpk  # noqa: E402
import mapbin  # noqa: E402


def pages(o):
    if isinstance(o, dict):
        if isinstance(o.get('script'), (bytes, bytearray)):
            yield o
        for v in o.values():
            yield from pages(v)
    elif isinstance(o, list):
        for v in o:
            yield from pages(v)


def main() -> int:
    used = {0x10: collections.Counter(), 0x69: collections.Counter()}
    for f in sorted(Path(sys.argv[1]).glob('*.cpk')):
        try:
            cp = Cpk(f)
        except ValueError:
            continue
        for e in cp.entries:
            if not (e.path.endswith('map.bin') or e.path.endswith('_event.bin')):
                continue
            try:
                data = cp.read(e)
                m = mapbin.parse(data) if e.path.endswith('map.bin') else mapbin.parse_append(data)
            except Exception:  # noqa: BLE001
                continue
            for pg in pages(m):
                s, p = pg['script'], 0
                while p + 3 <= len(s):
                    op, n = s[p], (s[p + 1] << 8) | s[p + 2]
                    if op in used and n >= 4:
                        used[op][struct.unpack('>i', s[p + 3:p + 7])[0]] += 1
                    p += 3 + n
    json.dump({str(k): {str(c): n for c, n in v.items()} for k, v in used.items()}, open(sys.argv[2], 'w'))
    print({hex(k): len(v) for k, v in used.items()})
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
