#!/usr/bin/env python3
"""Saca de los paquetes .cpk de FFBE los archivos de animación de las unidades.

  python extract_units.py CARPETA_DATOS CARPETA_SALIDA [--kind=monster]

Busca en CARPETA_DATOS (recursivo) los archivos VerN_unitNN*.cpk, que en los zip de
exvius-offline están en native/*/sd/unit/. Si un archivo viene en varios paquetes,
gana la versión más nueva y, a igual versión, la de los parches exvius-content.
Extrae unit_anime_*.png, unit_cgg_*.csv y unit_*_cgs_*.csv.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cpk import Cpk  # noqa: E402

def pack_regex(kind: str) -> re.Pattern:
    if kind == 'vc':   # Vision Cards: VerN_visioncard1_common.cpk … VerN_visioncard_sg_common.cpk (sd/visioncard)
        return re.compile(r'^Ver(\d+)_(visioncard.*)\.cpk$', re.IGNORECASE)
    return re.compile(r'^Ver(\d+)_(' + kind + r'\d+.*)\.cpk$', re.IGNORECASE)


def wanted_regex(kind: str) -> re.Pattern:
    return re.compile('^' + kind + r'_(anime_\d+\.png|cgg_\d+\.csv|.+_cgs_\d+\.csv)$')


def vc_name(name: str) -> str:
    """Vision Cards: la animación es vc_vignette_anime_<id>.png + vc_cgg_<id>.csv + vc_cgs_<id>.csv
    (VisionCardUI::createMediumAnimeUI); se guardan con los nombres de una unidad de una sola acción."""
    if name.startswith('vc_vignette_anime_'):
        return 'vc_anime_' + name[len('vc_vignette_anime_'):]
    if re.match(r'^vc_cgs_\d+\.csv$', name):
        return 'vc_idle_cgs_' + name[len('vc_cgs_'):]
    return name


def valid(name: str, data: bytes) -> bool:
    if name.endswith('.png'):
        return data[:8] == b'\x89PNG\r\n\x1a\n'
    head = data[:64]
    return bool(head) and all(32 <= b < 127 or b in (9, 10, 13) for b in head)


def unit_packs(root: Path, kind: str = 'unit') -> list[Path]:
    """Todos los paquetes de unidades, de menor a mayor prioridad.

    Un mismo archivo puede venir en varios paquetes (versiones viejas, parches de
    exvius-content-*). Se extraen en orden y el de mayor prioridad se escribe al final:
    primero por número de versión (VerN), luego los de exvius-content (parches).
    """
    packs = []
    for path in root.rglob('*.cpk'):
        match = pack_regex(kind).match(path.name)
        if not match:
            continue
        patched = any('content' in part.lower() for part in path.parts)
        packs.append((int(match.group(1)), patched, str(path), path))
    return [p for *_, p in sorted(packs)]


def extract(root: Path, out: Path, quiet: bool = False, kind: str = 'unit') -> int:
    out.mkdir(parents=True, exist_ok=True)
    written: set[str] = set()
    wanted = wanted_regex(kind)
    for path in unit_packs(root, kind):
        try:
            archive = Cpk(path)
        except Exception as error:
            print(f'{path.name}: no se pudo leer ({error})')
            continue
        count = bad = 0
        for entry in archive.entries:
            name = entry.path.rsplit('/', 1)[-1]
            if kind == 'vc':
                name = vc_name(name)
            if not wanted.match(name):
                continue
            data = archive.read(entry)
            if not valid(name, data):   # p. ej. Ver0_unit22.cpk viene cifrado: se ignora
                bad += 1
                continue
            (out / name).write_bytes(data)
            written.add(name)
            count += 1
        del archive
        if bad:
            print(f'{path.name}: {bad} archivos ilegibles (cifrados o dañados), se ignoran')
        if not quiet:
            print(f'{path.name}: {count} archivos')
    return len(written)


def main() -> int:
    args = [a for a in sys.argv[1:] if not a.startswith('--kind=')]
    kind = next((a.split('=', 1)[1] for a in sys.argv[1:] if a.startswith('--kind=')), 'unit')
    if len(args) != 2:
        print(__doc__)
        return 2
    root, out = Path(args[0]), Path(args[1])
    total = extract(root, out, kind=kind)
    if not total:
        print('No encontré paquetes de unidades (VerN_unitNN_common.cpk).')
        return 1
    print(f'\n{total} archivos extraídos en {out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
