#!/usr/bin/env python3
"""Etapa «mapas» de build_all.py: todo lo de FFBEBATTLE/maps.

  python3 build_mapas.py REPO TRABAJO FFBEBATTLE [--desde pueblos|exploraciones|escenas|mundo|efectos|comprimir]

TRABAJO es la carpeta de trabajo de build_all.py (necesita repo_index.json, mst/, explore_plan.json y xcpk/ de
la etapa «batalla»). Lo que hace, en orden:
  pueblos       maps/towns.dat (build_maps.build_towns) y cada pueblo con sus eventos (build_town_events.py;
                baja los paquetes solo); personajes de campo maps/chara<id>.fmp (los 44 map_character de
                map_common) y los globos de emoción maps/emote.fmp
  exploraciones maps/x<misión>.fmp (build_explorations.py maps, con el plan y los mapas de «batalla»)
  escenas       maps/s<escena>.fmp + maps/sb/<mapa>.fmi (build_scenes.py; baja ~3 GB de paquetes de eventos)
  mundo         maps/area (mapas del mundo, tierras y regiones, nubes, progreso de la historia), maps/gate
                (estandartes del Vórtice), maps/rm (mapas de World of Visions), maps/fx (nombres de los pueblos,
                marca de la siguiente misión, animaciones de las tierras y regiones)
  efectos       maps/fx: las animaciones que piden los guiones de todos los mapas (comando 0x55; build_mapfx.py)
  comprimir     todos los .fmp de maps (fmp_link zip; Forzado por la PSP: la Memory Stick lee despacio)
"""
from __future__ import annotations

import glob
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)


def run(*args: str) -> None:
    t = time.time()
    print('  >', ' '.join(os.path.basename(a) if i == 0 else a for i, a in enumerate(args)), flush=True)
    r = subprocess.run([sys.executable, *args], capture_output=True, text=True)
    out = (r.stdout + r.stderr).strip().splitlines()
    for line in out[-2:]:
        print('    ' + line)
    if r.returncode:
        raise SystemExit(f'falló {args[0]} ({r.returncode})')
    print(f'    ({time.time() - t:.0f} s)', flush=True)


def tool(name: str) -> str:
    return os.path.join(HERE, name)


def version(path: str) -> int:
    m = re.match(r'Ver(\d+)_', os.path.basename(path))
    return int(m.group(1)) if m else -1


def extract(packs: list[str], dst: str, keep=lambda name: True) -> int:
    """Saca de los .cpk (del más viejo al más nuevo: el nuevo pisa) los archivos que pide keep, sin carpetas."""
    from cpk import Cpk
    os.makedirs(dst, exist_ok=True)
    n = 0
    for pack in sorted(packs, key=lambda p: (version(p), 'common_lang' not in p, p)):
        c = Cpk(Path(pack))
        for e in c.entries:
            name = e.path.rsplit('/', 1)[-1]
            if keep(name):
                with open(os.path.join(dst, name), 'wb') as f:
                    f.write(c.read(e))
                n += 1
    return n


def main() -> int:
    args = sys.argv[1:]
    start = 'pueblos'
    if '--desde' in args:                  # para seguir tras un corte (las bajadas se reutilizan)
        i = args.index('--desde')
        start = args[i + 1]
        del args[i:i + 2]
    if len(args) != 3:
        print(__doc__)
        return 2
    steps = ['pueblos', 'exploraciones', 'escenas', 'mundo', 'efectos', 'comprimir']
    do = lambda step: steps.index(step) >= steps.index(start)   # noqa: E731
    repo, work, out = (os.path.abspath(a) for a in args)
    idx = os.path.join(work, 'repo_index.json')
    m = os.path.join(work, 'mst')
    maps = os.path.join(out, 'maps')
    os.makedirs(maps, exist_ok=True)
    cpk = os.path.join(work, 'cpk')
    npc = os.path.join(work, 'npc')
    common = os.path.join(work, 'mapcommon')
    os.environ.update(FFBE_REPO=repo, FFBE_INDEX=idx, FFBE_MST=m, FFBE_NPC=npc, FFBE_MAPCOMMON=common,
                      FFBE_TOWNSRC=os.path.join(work, 'townsrc'))
    run(tool('repo_fetch.py'), 'get', idx, 'native/*/sd/npc/*', 'native/*/sd/common/*map_common*',
        'native/*/sd/mapEffect/*', 'native/*/sd/character/*', 'native/*/sd/world/*', 'native/*/sd/land/*', 'native/*/sd/town/*',
        'native/en/sd/resources/Ver202_resources.cpk', 'native/en/sd/resources/Ver162_resources_tutorial.cpk', cpk)
    run(tool('repo_fetch.py'), 'get', idx, 'static/cpk_extract/*/area/*', os.path.join(work, 'area_src'))
    packs = lambda pat: glob.glob(os.path.join(cpk, '**', pat), recursive=True)   # noqa: E731
    print('  npc:', extract(packs('*npc*.cpk'), npc, lambda n: n.endswith('.png')))
    print('  map_common:', extract(packs('*map_common*.cpk'), common))
    # map_character1..6 (los protagonistas, 640 × 1280) de sd/character pisan a los viejos de map_common (448 × 1600)
    print('  character:', extract(packs('*_character.cpk'), common))

    for f in glob.glob(os.path.join(common, 'map_character*.png')):   # PNJ con la figura de un personaje
        shutil.copy(f, os.path.join(npc, os.path.basename(f)))
    import build_maps as bm   # lee FFBE_* al importarse
    if do('pueblos'):
        print('  towns.dat:', bm.build_towns(Path(maps) / 'towns.dat', Path(m)))
        run(tool('build_town_events.py'), m, npc, maps)
        charas = sorted(glob.glob(os.path.join(common, 'map_character*.png')))
        for png in charas:
            cid = os.path.basename(png)[len('map_character'):-4]
            if cid.isdigit():
                bm.build_chara(Path(png), Path(maps) / f'chara{cid}.fmp')
        print('  personajes de campo:', len(charas))
        bm.build_emote(Path(common) / 'emotion_icon.png', Path(maps) / 'emote.fmp')
    if do('exploraciones'):
        run(tool('build_explorations.py'), 'maps', os.path.join(work, 'explore_plan.json'),
            os.path.join(work, 'xcpk'), maps)
    if do('escenas'):
        for intento in range(3):           # una bajada cortada se reintenta (lo ya bajado se reutiliza)
            try:
                run(tool('build_scenes.py'), m, os.path.join(work, 'scenecpk'), out)   # escribe SALIDA/maps/ y story.dat
                break
            except SystemExit:
                if intento == 2:
                    raise

    fx = os.path.join(maps, 'fx')
    area = os.path.join(maps, 'area')
    if do('mundo'):
        # imágenes del mundo en una carpeta plana: las ya extraídas del repo (static/cpk_extract/*/area; el
        # inglés pisa al común) y lo que va dentro de los paquetes del mundo, las tierras, los pueblos y los
        # recursos
        img = os.path.join(work, 'imagenes')
        os.makedirs(img, exist_ok=True)
        for lang in ('common_lang', 'en'):
            for f in glob.glob(os.path.join(work, 'area_src', 'static', 'cpk_extract', lang, 'area', '**', '*'),
                               recursive=True):
                if os.path.isfile(f):
                    shutil.copy(f, os.path.join(img, os.path.basename(f)))
        extract(packs('*world*.cpk') + packs('*land*.cpk'), img)
        extract(packs('*town1*.cpk'), img, lambda n: n.startswith('townname_'))
        wanted = re.compile(r'^(quest_ext\d|quest_animation|map_townname|runningevent_|conti_plate)')
        extract(packs('*Ver202_resources.cpk') + packs('*Ver162_resources_tutorial.cpk'), img,
                lambda n: bool(wanted.match(n)))
        for f in glob.glob(os.path.join(common, '*.png')) + glob.glob(os.path.join(npc, 'npc*.png')):
            shutil.copy(f, os.path.join(img, os.path.basename(f)))   # build_rmmap usa la hoja de un PNJ
        run(tool('build_areaanims.py'), m, img, maps)
        run(tool('build_quest_anim.py'), img, fx)
        run(tool('build_townname.py'), img, fx)
        run(tool('build_areamap.py'), m, img, area)
        run(tool('build_rmmap.py'), m, img, os.path.join(maps, 'rm'))
        run(tool('build_gatebanners.py'), m, img, os.path.join(maps, 'gate'))
        run(tool('build_storysub.py'), m, area)
    if do('efectos'):
        # efectos de los mapas: los .ssbp de mapEffect (la Ver más alta pisa) que piden los guiones
        mfx = os.path.join(work, 'mapeffect')
        extract(packs('*mapEffect*.cpk'), mfx)
        run(tool('build_mapfx.py'), mfx, fx, maps)
    fmps = sorted(glob.glob(os.path.join(maps, '*.fmp')) + glob.glob(os.path.join(maps, '*', '*.fmp')))
    for k in range(0, len(fmps), 400):
        run(tool('fmp_link.py'), 'zip', *fmps[k:k + 400])
    return 0

if __name__ == '__main__':
    sys.exit(main())
