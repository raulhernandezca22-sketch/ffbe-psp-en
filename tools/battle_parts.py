"""Lee la tabla de partes de battle.dat (FBD7): (monstruo, n.º de parte) -> id del registro de la parte.

Las partes 2.. de los monstruos de varias partes tienen su propio registro (3 000 000 000 + n) y la PSP
busca sus sonidos y efectos del ataque normal con ese id (battlese.dat / battlefx.dat)."""
from __future__ import annotations

import struct
from pathlib import Path


def read_parts(path: Path) -> dict[tuple[int, int], int]:
    b = Path(path).read_bytes()
    assert b[:4] == b'FBD7', 'battle.dat FBD7'
    nparts = struct.unpack_from('<I', b, 28)[0]
    # la primera parte 2.. lleva el registro 3 000 000 000; su fila está detrás de la parte 1 del mismo monstruo
    key, first = struct.pack('<I', 3_000_000_000), len(b)
    while True:
        first = b.rfind(key, 0, first)
        assert first > 28, 'tabla de partes'
        start = first - 8 - 20
        mid = struct.unpack_from('<I', b, first - 8)[0]
        if struct.unpack_from('<IBBHI', b, start) == (mid, 1, b[start + 5], 0, mid) and b[first - 4] == 2:
            break
    out = {}
    for i in range(nparts):
        mid, part, core, _, rid, *_ = struct.unpack_from('<IBBHIhhhh', b, start + 20 * i)
        out[(mid, part)] = rid
    return out


if __name__ == '__main__':
    import sys
    t = read_parts(Path(sys.argv[1]))
    print(len(t), list(t.items())[:6])
