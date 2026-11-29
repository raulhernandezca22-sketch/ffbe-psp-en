#!/usr/bin/env python3
"""Videos de Limit Burst y los de sd/unit (movie_sg, movie_sg2, 6th_story) → movies/<nombre>.fmv, y lbmovies.dat.

  python3 build_lb_movies.py CARPETA_MST CARPETA_CPK SALIDA_FFBEBATTLE [--calidad 5] [--solo-tabla]

CARPETA_CPK: donde se bajaron los paquetes de native/common_lang/sd/unit/ (`*LBMovie*.cpk`, `*movie_sg*.cpk`) y
los .usm sueltos de esa carpeta (`Ver0_6th_story*.usm`); se busca en toda la carpeta y, si un video viene dos
veces, gana la Ver más alta. Los que ya están en SALIDA/movies no se vuelven a convertir.

Qué son (libgame.so y los maestros):
  LB_* / SLB_*.usm     F_LIMITBURST_MST q4f9IdMs: el video del Limit Burst de esa unidad (PR2HIc71 = id del LB).
                       BattleScene lo pone antes del LB si UserConfigInfo::getDispLimitBurstMovie (opción «LB
                       Movie»); LibraryUnitLimitBurstMovieScene y GachaPayDetailScene::getCgLbMovie lo enseñan.
  movie_sg             LFA_lapis2v2, LOP_4th_lapis3 (escenas 1600902/1600903), LOP_world_lapis3 (1700103/1700104),
                       lapis3_LOP_4thOP_kiridashi (1750305): los pide el guion (0x74) — no faltaban, estaban en
                       sd/unit. Y 6th_story1…4/4_a/4_b y LSA_lapis4new (movie_sg2): ningún guion de los que hay ni
                       ningún maestro los pide (6th_story2, 3 y 4 son byte a byte LB_LBA, LBB y LBC_lapis4, y se
                       quitan por repetidos); la PSP pone los demás al final de la galería de la Library.
lbmovies.dat: "FLM1", u32 cuántos; cuántos × (u32 id del LB, char[44] nombre sin .usm), por id.
Formato de los .fmv: el de build_summon_movies.py.
"""
from __future__ import annotations

import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_summon_movies as bsm   # noqa: E402
from cpk import Cpk                 # noqa: E402


def version(path: Path) -> int:
    m = re.match(r'Ver(\d+)_', path.name)
    return int(m.group(1)) if m else -1


def lb_table(mst: Path) -> dict[int, str]:
    out = {}
    for line in (mst / 'F_LIMITBURST_MST.ndjson').read_text(encoding='utf8').splitlines():
        r = json.loads(line)
        usm = r.get('q4f9IdMs') or ''
        if usm.endswith('.usm'):
            out[int(r['PR2HIc71'])] = usm[:-4]
    return out


def main() -> int:
    args = sys.argv[1:]
    quality, only_table = 5, '--solo-tabla' in args
    if only_table:
        args.remove('--solo-tabla')
    if '--calidad' in args:
        i = args.index('--calidad')
        quality = int(args[i + 1])
        del args[i:i + 2]
    if len(args) != 3:
        print(__doc__)
        return 2
    mst, src, out = Path(args[0]), Path(args[1]), Path(args[2])
    movies = out / 'movies'
    movies.mkdir(parents=True, exist_ok=True)

    table = lb_table(mst)
    blob = b''.join(struct.pack('<I44s', k, v.encode()[:43]) for k, v in sorted(table.items()))
    (out / 'lbmovies.dat').write_bytes(struct.pack('<4sI', b'FLM1', len(table)) + blob)
    print(f'lbmovies.dat: {len(table)} Limit Burst con video ({len(set(table.values()))} videos distintos)')
    if only_table:
        return 0

    found: dict[str, tuple[int, Path, object]] = {}
    for pack in src.rglob('*.cpk'):
        low = pack.name.lower()
        if 'lbmovie' not in low and 'movie_sg' not in low:
            continue
        c = Cpk(pack)
        for e in c.entries:
            name = e.path.rsplit('/', 1)[-1]
            if name.endswith('.usm') and (name not in found or version(pack) > found[name][0]):
                found[name] = (version(pack), pack, e)
    for loose in src.rglob('*.usm'):
        name = re.sub(r'^Ver\d+_', '', loose.name)
        if name not in found or version(loose) > found[name][0]:
            found[name] = (version(loose), loose, None)

    tmp = movies / '.tmp_lb.usm'
    done = 0
    for name, (_v, path, entry) in sorted(found.items()):
        dest = movies / (name[:-4] + '.fmv')
        if dest.exists():
            continue
        tmp.write_bytes(Cpk(path).read(entry) if entry is not None else path.read_bytes())
        try:
            frames, size = bsm.build(tmp, dest, quality)
        except Exception as e:   # noqa: BLE001 — uno roto no para los demás
            print(f'{name}: no se pudo ({e})')
            continue
        done += 1
        print(f'{name}: {frames} cuadros, {size // 1024} KB', flush=True)
    if tmp.exists():
        tmp.unlink()
    used = set(table.values())
    # 6th_story2, 3 y 4 son el mismo video que LB_LBA/LBB/LBC_lapis4: se quedan solo los de LB
    import hashlib
    lb_sums = {hashlib.md5((movies / (v + '.fmv')).read_bytes()).hexdigest()
               for v in used if (movies / (v + '.fmv')).exists()}
    for p in sorted(movies.glob('*.fmv')):
        if p.stem not in used and hashlib.md5(p.read_bytes()).hexdigest() in lb_sums:
            print(f'{p.name}: igual a un video de LB, fuera')
            p.unlink()
    have = {p.stem for p in movies.glob('*.fmv')}
    print(f'{done} convertidos; de los videos de LB, {len(used & have)} de {len(used)} están en movies/')
    missing = sorted(used - have)
    if missing:
        print('sin paquete en el repo:', ', '.join(missing))
    return 0


if __name__ == '__main__':
    sys.exit(main())
