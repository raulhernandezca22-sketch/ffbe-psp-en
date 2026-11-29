#!/usr/bin/env python3
"""Volumen de cada cue de sonido para la PSP: SALIDA/se/vol.dat.

  python3 build_se_vol.py SE.acb System.acb SALIDA

El comando 87 (0x57) de los comandos de la secuencia, la pista y el Synth del .acb lleva el volumen en % (u16; solo
aparece cuando no es 100: en SE.acb, 28..99; en System.acb, que guarda todos los comandos en CommandTable, también).  El volumen de cada variante del cue
(en el orden de build_se.Acb.cue) es el producto de los tres.  Los .fse no cambian: la PSP (se.c) lo aplica al
tocar el sonido.

Formato (little endian): 'FSEV', u32 n; n × (u8 tipo 'c' (SE.acb) / 's' (System.acb), u8 variante, u16 cue,
u16 volumen en milésimas, u16 0), ordenado por (tipo, cue, variante).  Lo que no está = 1000.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_se import Acb  # noqa: E402


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    rows = []
    for kind, path in ((b'c', Path(sys.argv[1])), (b's', Path(sys.argv[2]))):
        acb = Acb(path)
        for cue in sorted(acb.cues):
            if acb.cues[cue]['ReferenceType'] not in (3, 8):
                continue
            for var, vol in enumerate(acb.cue_volumes(cue)):
                milli = int(round(vol * 1000))
                if milli != 1000 and var < 256 and cue < 65536:
                    rows.append((kind[0], var, cue, milli))
    rows.sort(key=lambda r: (r[0], r[2], r[1]))
    out = Path(sys.argv[3]) / 'se'
    out.mkdir(parents=True, exist_ok=True)
    blob = struct.pack('<4sI', b'FSEV', len(rows)) + b''.join(struct.pack('<BBHHH', *r, 0) for r in rows)
    (out / 'vol.dat').write_bytes(blob)
    print(f'{len(rows)} variantes con volumen propio -> {out / "vol.dat"} ({len(blob)} B)')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
