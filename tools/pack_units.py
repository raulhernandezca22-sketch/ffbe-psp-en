#!/usr/bin/env python3
"""Junta muchos .fbu en pocos paquetes .pak para la PSP.

  python pack_units.py CARPETA_FBU CARPETA_SALIDA [--max-mb 380]

Con miles de archivos sueltos la SD de la PSP tarda en listar y abrir cada uno;
con paquetes grandes solo se lee un índice y se salta al lugar de cada unidad.

Formato .pak (little endian):
  cabecera  "FPK1", u32 cantidad, u32 reservado, u32 reservado        (16 bytes)
  índice    cantidad x (u32 id_unidad, u32 offset, u32 tamaño)        (ordenado por id)
  datos     cada .fbu completo, alineado a 16 bytes
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path


def write_pack(path: Path, units: list[tuple[int, Path]]) -> int:
    header = struct.pack('<4sIII', b'FPK1', len(units), 0, 0)
    offset = len(header) + 12 * len(units)
    offset = (offset + 15) & ~15
    index, blobs = [], []
    for unit_id, file in units:
        blob = file.read_bytes()
        index.append(struct.pack('<III', unit_id, offset, len(blob)))
        pad = (-len(blob)) % 16
        blobs.append(blob + b'\0' * pad)
        offset += len(blob) + pad
    with path.open('wb') as out:
        out.write(header)
        out.write(b''.join(index))
        out.write(b'\0' * ((-(len(header) + 12 * len(units))) % 16))
        for blob in blobs:
            out.write(blob)
    return offset


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('source', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--max-mb', type=int, default=380)
    parser.add_argument('--name', default='units', help='prefijo de los paquetes (units, monsters)')
    args = parser.parse_args()
    units = sorted((int(p.stem), p) for p in args.source.glob('*.fbu') if p.stem.isdigit())
    if not units:
        print('No hay archivos .fbu en', args.source)
        return 1
    args.out.mkdir(parents=True, exist_ok=True)
    limit = args.max_mb * 1024 * 1024
    groups, current, size = [], [], 0
    for unit_id, path in units:
        item = path.stat().st_size + 16 + 12
        if current and size + item > limit:
            groups.append(current)
            current, size = [], 0
        current.append((unit_id, path))
        size += item
    if current:
        groups.append(current)
    for number, group in enumerate(groups):
        target = args.out / f'{args.name}_{number:02d}.pak'
        total = write_pack(target, group)
        print(f'{target.name}: {len(group)} unidades ({group[0][0]}–{group[-1][0]}), {total / 1e6:.0f} MB')
    print(f'\n{len(units)} unidades en {len(groups)} paquetes.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
