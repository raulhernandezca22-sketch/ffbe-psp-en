#!/usr/bin/env python3
"""Animación «NEXT» de los mapas de la historia (quest_animation.ssbp, paquete quest_next) → maps/fx.

AreaMapManager::drawDungeon / drawTown y LandScene::drawNewAndNext la ponen con
SS5PlayerList::addPlayer("quest_animation", "quest_next/anime", …) sobre el objetivo de la historia
(ver build_storysub.py).  El .ssbp y su .png están en native/en/sd/resources/Ver162_resources_tutorial.cpk
(spritestudio/quest_animation/).

Uso: build_quest_anim.py CARPETA_CON_EL_SSBP_Y_EL_PNG FFBEBATTLE/maps/fx
"""
import sys
from pathlib import Path

import ssbp
from build_mapfx import Builder


def main(src, out):
    src, out = Path(src), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    s = ssbp.Ssbp((src / 'quest_animation.ssbp').read_bytes())
    b = Builder(s, src)
    b.collect('quest_next/anime')
    b.pack_cells()
    stem = 'quest_animation__quest_next'
    n = b.write(out / (stem + '.fxa'), out / (stem + '.fmp'))
    print(stem, len(b.cells), 'celdas,', n, 'B')


if __name__ == '__main__':
    main(*sys.argv[1:3])
