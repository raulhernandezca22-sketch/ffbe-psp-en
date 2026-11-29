#!/usr/bin/env python3
"""Rótulo con el nombre del pueblo (comando de mapa 0x6e, `MapEffectMapName`).

Uso: python3 build_townname.py CARPETA SALIDA/maps/fx
     CARPETA con map_townname.ssbp / .png (spritestudio/map_townname de native/en/sd/resources/Ver202_resources.cpk)
     y los townname_<pueblo>.png (native/en/sd/town/Ver97_town1.cpk; los que solo están en japonés,
     de native/common_lang/sd/town/Ver0_town1.cpk).

Original (`MapScriptData::doScript` 0x1fcbfb0): 0x6e = string imagen + int cuadros → `MapEffectMapName::setParams`
con la animación "townname_bg/anime" de spritestudio/map_townname/map_townname.ssbp (0x79, `setEventParams`, usa
"eventname_bg/anime"; ningún mapa de la PSP lo usa).  Salen `maps/fx/map_townname__townname_bg.fxa/.fmp` (el
fondo, como cualquier efecto de mapa) y `maps/fx/townname_<pueblo>.fmp` (la imagen a la mitad, una hoja).
"""
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_mapfx  # noqa: E402
import ssbp  # noqa: E402


def main() -> int:
    src, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    s = ssbp.Ssbp((src / 'map_townname.ssbp').read_bytes())
    b = build_mapfx.Builder(s, src)
    b.collect('townname_bg/anime')
    b.pack_cells()
    n = b.write(out / 'map_townname__townname_bg.fxa', out / 'map_townname__townname_bg.fmp')
    print('fondo', len(b.anims), 'anim.,', n, 'B')
    count = 0
    for png in sorted(src.glob('townname_*.png')):
        if png.stem == 'townname_dummy':
            continue
        im = Image.open(png).convert('RGBA')
        im = im.resize((max(1, im.width // 2), max(1, im.height // 2)), Image.LANCZOS)
        build_mapfx.write_pages([im], out / (png.stem + '.fmp'))
        count += 1
    print(count, 'nombres')
    return 0


if __name__ == '__main__':
    sys.exit(main())
