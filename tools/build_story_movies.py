#!/usr/bin/env python3
"""Videos de la historia (los de native/common_lang/sd/movie y los que piden los guiones) → movies/<nombre>.fmv.

  python3 build_story_movies.py CARPETA_CPK SALIDA [--calidad 5]

CARPETA_CPK: donde están los .cpk de sd/movie (y de sd/beast para BMT000, que pide la escena 1086006). Se
busca en toda la carpeta; si un video viene en varios paquetes gana el de la Ver más alta.

Dónde los pone el cliente (libgame.so):
  op_clip.usm       CreateUserSpecificMovieScene::initialize (la presentación al empezar la partida)
  WAP.usm           WorldScene::playEndCallback → playWorldChangeMovie (viaje de Lapis a Paladia y vuelta)
  LOP / LED / OPA   MapScriptData::doScript 0x74 «LOP.usm» (escenas 1363008 / 1363015; mapa 182010800)
  BMT000            0x74 de la escena 1086006 (el video de Bahamut, también de invocación)
  LCB3, storyevent1014   ningún guion ni pantalla los nombra: solo la videoteca (LibraryMovieScene)
LFA_lapis2v2, LOP_4th_lapis3, LOP_world_lapis3 y lapis3_LOP_4thOP_kiridashi no están en sd/movie sino en
sd/unit/Ver5_movie_sg_common.cpk: los convierte build_lb_movies.py.
Formato: el de build_summon_movies.py (FMV1: JPEG de 480 × 272 girados, alfa y sonido IMA ADPCM estéreo).
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_summon_movies as bsm   # noqa: E402
from cpk import Cpk                 # noqa: E402

EXTRA = {'BMT000.usm'}   # de sd/beast, pedidos por guiones


def version(path: Path) -> int:
    m = re.match(r'Ver(\d+)_', path.name)
    return int(m.group(1)) if m else -1


def main() -> int:
    args = sys.argv[1:]
    quality = 5
    if '--calidad' in args:
        i = args.index('--calidad')
        quality = int(args[i + 1])
        del args[i:i + 2]
    if len(args) != 2:
        print(__doc__)
        return 2
    src, out = Path(args[0]), Path(args[1])
    out.mkdir(parents=True, exist_ok=True)
    found: dict[str, tuple[int, Path, object]] = {}
    for pack in src.rglob('*.cpk'):
        low = pack.name.lower()
        is_movie = '_movie' in low or 'lcb3' in low
        is_beast = 'beastmovie' in low
        if not (is_movie or is_beast):
            continue
        c = Cpk(pack)
        for e in c.entries:
            name = e.path.rsplit('/', 1)[-1]
            if not name.endswith('.usm') or (is_beast and name not in EXTRA):
                continue
            if name not in found or version(pack) > found[name][0]:
                found[name] = (version(pack), pack, e)
    tmp = out / '.tmp.usm'
    for name, (_v, pack, e) in sorted(found.items()):
        tmp.write_bytes(Cpk(pack).read(e))
        frames, size = bsm.build(tmp, out / (name[:-4] + '.fmv'), quality)
        print(f'{name}: {frames} cuadros, {size // 1024} KB ({pack.name})')
    if tmp.exists():
        tmp.unlink()
    print(len(found), 'videos ->', out)
    return 0


if __name__ == '__main__':
    sys.exit(main())
