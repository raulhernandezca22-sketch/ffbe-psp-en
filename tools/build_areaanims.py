#!/usr/bin/env python3
"""Nubes de los mapas de la historia: las tierras y regiones aún cerradas → maps/area/anims.dat + maps/fx.

WorldScene::drawLand (0x22bb83c): si el SwitchInfo (juA0Z4m7) de la tierra no se cumple, la placa se oculta y
se pone la animación AnimeName (LandMst wHeJE47A, p. ej. «land_12/anime» = nubes quietas, ins_cloudstop_1) de
spritestudio land_animation.ssbp (land_animation_3rd.ssbp en el mundo de temporada) en AnimePos (BjJ57uNX,
«x,y» del mapa, y hacia abajo).  LandScene::initialize hace lo mismo con las regiones (AreaMst wHeJE47A /
BjJ57uNX, area_animation.ssbp).  Los .ssbp y sus .png vienen en native/common_lang/sd/world/Ver39_world1_common.cpk
y native/common_lang/sd/land/Ver34_land1_common.cpk.

Al abrirse (WorldScene::drawLand 0x22bbcb4 / LandScene): si su EffectSwitchInfo (U9hr20s7, LandMst +0x128) aún no
se cumple, la misma animación se pone una vez más (array +0x600) y WorldScene::updateEvent (0x22b92f0) / LandScene
::updateEvent la mueve 1 px a la izquierda y le baja 2 la opacidad cada cuadro; al llegar a 0 manda
UpdateSwitchInfoRequest con ese interruptor (las nubes ya no vuelven); la placa espera 2 s (5.75 en el mundo de
temporada) y aparece en 0.5 s (DelayTime + FadeIn).

FAN2: u32 n; n × (u8 tipo 0 tierra / 1 región, u8 mundo, u16 0, u32 id, i16 x, i16 y (a la mitad),
char animación[40] (nombre del .fxa), char interruptor[48] (SwitchInfo), char efecto[48] (EffectSwitchInfo)).

Uso: build_areaanims.py CARPETA_MST CARPETA_SSBP FFBEBATTLE/maps
"""
import json
import struct
import sys
from pathlib import Path

import ssbp
from build_mapfx import Builder

SSBPS = ['land_animation', 'land_animation_3rd', 'area_animation']


def rows(path):
    with open(path, encoding='utf-8') as f:
        for line in f:
            if line.strip():
                yield json.loads(line)


def main(mst, src, out):
    mst, src, out = Path(mst), Path(src), Path(out)
    (out / 'fx').mkdir(parents=True, exist_ok=True)
    files = {n: ssbp.Ssbp((src / (n + '.ssbp')).read_bytes()) for n in SSBPS if (src / (n + '.ssbp')).exists()}
    recs, built = [], {}
    for kind, table, key in [(0, 'F_LAND_MST', 'Esxe71j3'), (1, 'F_AREA_MST', 'uv60hgDW')]:
        for r in rows(mst / (table + '.ndjson')):
            anim = (r.get('wHeJE47A') or '').split(':')[0]
            pos = (r.get('BjJ57uNX') or '').replace(':', ',').split(',')
            if not anim or len(pos) != 2:
                continue
            pack = anim.split('/')[0]
            order = ['area_animation'] if kind else ['land_animation', 'land_animation_3rd']
            name = next((f'{n}__{pack}' for n in order if n in files and pack in files[n].packs), None)
            if not name:
                continue
            if name not in built:
                n_ss = name.split('__')[0]
                b = Builder(files[n_ss], src)
                b.collect(anim)
                b.pack_cells()
                built[name] = b.write(out / 'fx' / (name + '.fxa'), out / 'fx' / (name + '.fmp'))
            x, y = int(pos[0]), int(pos[1])
            recs.append(struct.pack('<BBHIhh40s48s48s', kind, int(r.get('9Pb24aSy') or 0), 0, int(r[key]), x // 2, y // 2,
                                    name.encode()[:39], (r.get('juA0Z4m7') or '').encode()[:47],
                                    (r.get('U9hr20s7') or '').encode()[:47]))
    (out / 'area').mkdir(parents=True, exist_ok=True)
    (out / 'area' / 'anims.dat').write_bytes(b'FAN2' + struct.pack('<I', len(recs)) + b''.join(recs))
    print(len(recs), 'nubes,', len(built), 'animaciones:', ', '.join(sorted(built)))


if __name__ == '__main__':
    main(*sys.argv[1:4])
