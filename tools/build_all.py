#!/usr/bin/env python3
"""Arma la carpeta FFBEBATTLE de la PSP desde cero con los datos del repo exvius-offline (cada quien su copia).

  git clone https://github.com/Elvlin/exvius-offline REPO
  python3 build_all.py REPO FFBEBATTLE [--trabajo CARPETA] [--etapas indice,mst,datos]

Etapas (en orden; las que ya están hechas se saltan solas porque cada archivo bajado se reutiliza):
  indice   lee el directorio de los paquetes de `REPO/data/latest.json` (repo_fetch.py index)
  mst      baja static/mst_decoded y static/text_decoded (~370 archivos, ~280 MB)
  datos    las tablas que solo necesitan esos datos y el servidor del repo (rank, recipes, quests, morale,
           unitup, spchal, itemcap, login, expedition, vcards, exchange, gates, modes, challenges, gacha, tfa)
           y la Library (library.dat y los fondos de la galería)
  sprites  unidades, monstruos (+ los de eventos del volcado DaddyRaegen/ffbe_asset_dump, con git), fondos y Vision
           Cards; baja ~2.5 GB de .cpk y los deja comprimidos
  batalla  battle, passives, items, ai, fields, el plan de las exploraciones (baja ~770 MB de mapas), missions
           (+ bgids, music), scripts y espers; necesita SALIDA/monsters de la etapa de sprites para los encuentros

  mapas    pueblos, exploraciones, escenas, mapas del mundo, Vórtice, World of Visions y efectos de mapa
  sonido   música (bgm), efectos de sonido (maps/se + vol.dat) y los de batalla (battlese.dat); ffmpeg
  interfaz piezas de la interfaz, fuente, iconos, fuentes de números, rótulos de batalla y tutoriales (Help)
  videos   videos de invocación de los espers (espers/movies) y de la historia (movies); ffmpeg

Comprobado el 27 nov 2026 contra la carpeta probada en PPSSPP: cada etapa sale igual (byte a byte, o igual al
descomprimir: la zlib de otra máquina da otros bytes), salvo donde la herramienta de ahora es más completa (más
efectos de sonido, efectos de mapa y personajes de campo; el ancho total de las hojas partidas de las
exploraciones; la versión más nueva de las imágenes de mapEffect). Falta solo hornear los efectos de pelea
BISHAMON (fx/, ~13 h, opcional: sin ellos el juego funciona sin efectos de pelea ni animación de invocación).
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import time
from urllib.parse import quote

HERE = os.path.dirname(os.path.abspath(__file__))


def run(*args):
    t = time.time()
    print('  >', ' '.join(os.path.basename(a) if i == 0 else a for i, a in enumerate(args)), flush=True)
    r = subprocess.run([sys.executable, *args], capture_output=True, text=True)
    out = (r.stdout + r.stderr).strip().splitlines()
    for line in out[-2:]:
        print('    ' + line)
    if r.returncode:
        raise SystemExit(f'falló {args[0]} ({r.returncode})')
    print(f'    ({time.time() - t:.0f} s)')


def tool(name):
    return os.path.join(HERE, name)


def stage_indice(repo, work, out):
    index = os.path.join(work, 'repo_index.json')
    if not os.path.exists(index):
        run(tool('repo_fetch.py'), 'index', os.path.join(repo, 'data', 'latest.json'), index)


def stage_mst(repo, work, out):
    run(tool('repo_fetch.py'), 'get', os.path.join(work, 'repo_index.json'), 'static/mst_decoded/*',
        'static/text_decoded/*', os.path.join(work, 'mst'), '--flat')


def stage_datos(repo, work, out):
    m = os.path.join(work, 'mst')
    s = os.path.join(repo, 'source', 'server')
    o = lambda name: os.path.join(out, name)   # noqa: E731
    run(tool('build_rank.py'), m, o('rank.dat'))
    run(tool('build_recipes.py'), m, o('recipes.dat'))
    run(tool('build_quests.py'), m, o('quests.dat'))
    run(tool('build_morale.py'), m, o('morale.dat'))
    run(tool('build_unitup.py'), m, o('unitup.dat'))
    run(tool('build_spchal.py'), m, o('spchal.dat'))
    run(tool('build_itemcaps.py'), m, o('itemcap.dat'))
    run(tool('build_login.py'), os.path.join(s, 'login_calendar.json'), o('login.dat'), '2021-Jun',
        os.path.join(s, 'catchup_bonus.json'))
    run(tool('build_expedition.py'), m, s, o('expedition.dat'))
    run(tool('build_vcards.py'), m, m, s, o('vcards.dat'))
    run(tool('build_exchange.py'), repo, m, m, o('exchange.dat'))
    run(tool('build_gates.py'), m, o('gates.dat'), os.path.join(s, 'event_archive.json'), os.path.join(s, 'responses.json'))
    run(tool('build_modes.py'), m, o('modes.dat'), os.path.join(s, 'event_archive.json'))
    run(tool('build_challenges.py'), m, os.path.join(s, 'content', 'battle'), o('challenges.dat'))
    run(tool('build_gacha.py'), repo, m, m, out)
    run(tool('build_tfa.py'), repo, m, os.path.join(out, 'tfa.dat'))   # Clash of Wills
    # Library (Guides): library.dat y los 10 fondos de la galería (sd/gallery, 1.8 MB) → library/
    run(tool('repo_fetch.py'), 'get', os.path.join(work, 'repo_index.json'), 'native/*/sd/gallery/*', os.path.join(work, 'cpk'))
    run(tool('build_library.py'), m, os.path.join(work, 'cpk'), out)


DUMP = 'https://github.com/DaddyRaegen/ffbe_asset_dump'
RAW = 'https://raw.githubusercontent.com/DaddyRaegen/ffbe_asset_dump'


GIT_OPTS = ['-c', 'core.longpaths=true', '-c', 'http.version=HTTP/1.1']   # Windows: rutas largas y HTTP/2 inestable


def git_dump(dump, *args, intentos=3):
    """git sobre el volcado con reintentos; devuelve True si salió bien (imprime el motivo si no)."""
    for n in range(intentos):
        r = subprocess.run(['git', *GIT_OPTS, '-C', dump, *args], capture_output=True, text=True)
        if r.returncode == 0:
            return True
        err = (r.stderr or r.stdout).strip().splitlines()
        motivo = err[-1] if err else f'código {r.returncode}'
        print(f'    git falló (intento {n + 1}/{intentos}): {motivo}', flush=True)
        time.sleep(3 * (n + 1))
    return False


def dump_ok(f):
    """Archivo del volcado completo: los .png deben abrir enteros (una descarga cortada no pasa) y nada vacío."""
    if not os.path.isfile(f) or os.path.getsize(f) == 0:
        return False
    if f.endswith('.png'):
        try:
            from PIL import Image
            with Image.open(f) as im:
                im.load()
        except Exception:
            return False
    return True


def checkout_dump(dump, paths, lote=40):
    """Baja del volcado solo los archivos pedidos. Primero directo por HTTP (raw.githubusercontent.com, con curl y
    reintentos): en Windows el `git checkout` de un clon parcial a veces no logra pedir los blobs ("unable to read
    sha1 file"). Lo que no baje así se intenta con git. Se puede volver a correr: solo pide lo que falta o quedó a
    medias. Devuelve la lista de los que fallaron (monstruos de eventos, opcionales)."""
    commit = subprocess.run(['git', '-C', dump, 'rev-parse', 'HEAD'], capture_output=True, text=True).stdout.strip()

    def listo(p):
        return dump_ok(os.path.join(dump, *p.split('/')))

    pend = [p for p in paths if not listo(p)]
    if pend and commit:
        for k in range(0, len(pend), lote):
            cmd = ['curl', '-sS', '-L', '--fail', '--retry', '3', '--retry-delay', '2', '--create-dirs']
            for p in pend[k:k + lote]:
                cmd += ['-o', os.path.join(dump, *p.split('/')), f'{RAW}/{commit}/{quote(p)}']
            subprocess.run(cmd)
            print(f'    volcado: {min(k + lote, len(pend))}/{len(pend)}', flush=True)
    for p in [p for p in pend if not listo(p)]:
        git_dump(dump, 'checkout', 'HEAD', '--', p, intentos=2)
    return [p for p in paths if not listo(p)]


def missing_monsters(dump, paks):
    """Los monstruos del volcado público que no vienen en los .cpk del repo (los de eventos de Global)."""
    sys.path.insert(0, HERE)
    from encounters import pak_sprites
    from pathlib import Path
    have = pak_sprites(Path(paks))
    ls = subprocess.run(['git', '-C', dump, 'ls-tree', '-r', '--name-only', 'HEAD', 'monster_animated'],
                        capture_output=True, text=True).stdout.split()
    ids = sorted({int(n.rsplit('_', 1)[1][:-4]) for n in ls
                  if n.startswith('monster_animated/monster_anime_') and n.rsplit('_', 1)[1][:-4].isdigit()})
    return [i for i in ids if i not in have]


def stage_sprites(repo, work, out):
    """unidades (units_lo), monstruos (monsters, + monsters2 del volcado DaddyRaegen/ffbe_asset_dump), fondos (bgs)
    y Vision Cards (vcards), comprimidos (fmp_link zippak). Baja ~2.5 GB de .cpk y necesita git."""
    cpk = os.path.join(work, 'cpk')
    run(tool('repo_fetch.py'), 'get', os.path.join(work, 'repo_index.json'), 'native/*/sd/unit/*',
        'native/*/sd/monster/*', 'native/*/sd/battlebg/*', 'native/*/sd/visioncard/*', cpk)
    fbu = lambda name: os.path.join(work, 'fbu_' + name)   # noqa: E731
    o = lambda name: os.path.join(out, name)               # noqa: E731
    run(tool('convert_units.py'), cpk, fbu('units'), '--scale', '0.5')
    run(tool('pack_units.py'), fbu('units'), o('units_lo'), '--max-mb', '23')
    shutil.rmtree(fbu('units'), ignore_errors=True)   # ya empacados: ~2 GB menos
    run(tool('convert_units.py'), cpk, fbu('monsters'), '--kind', 'monster', '--scale', '0.75')
    run(tool('pack_units.py'), fbu('monsters'), o('monsters'), '--max-mb', '23', '--name', 'monsters')
    shutil.rmtree(fbu('monsters'), ignore_errors=True)   # ya empacados: ~2 GB menos
    # monstruos de eventos de Global que no están en los .cpk del repo: el volcado público los trae sueltos
    dump = os.path.join(work, 'ffbe_asset_dump')
    if not os.path.isdir(os.path.join(dump, '.git')):
        shutil.rmtree(dump, ignore_errors=True)   # un clon a medias de otra corrida
        if subprocess.run(['git', *GIT_OPTS, 'clone', '--filter=blob:none', '--no-checkout', DUMP, dump]).returncode:
            raise SystemExit('falló git clone del volcado DaddyRaegen/ffbe_asset_dump: revisa tu conexión y vuelve '
                             'a correr el mismo comando (sigue donde se quedó)')
    ids = missing_monsters(dump, o('monsters'))
    print(f'    {len(ids)} monstruos del volcado')
    if ids:
        ls = subprocess.run(['git', '-C', dump, 'ls-tree', '-r', '--name-only', 'HEAD', 'monster_animated',
                             'monster_animated_csv'], capture_output=True, text=True).stdout.split()
        want = {str(i) for i in ids}
        paths = [n for n in ls if n.rsplit('_', 1)[-1].split('.')[0] in want]
        fallidos = checkout_dump(dump, paths)
        if fallidos:
            print(f'    aviso: {len(fallidos)} de {len(paths)} archivos del volcado no se pudieron bajar; se sigue sin '
                  'esos monstruos de eventos. Para reintentarlos, vuelve a correr la etapa sprites más tarde.')
    if ids and len(fallidos) < len(paths):
        run(tool('convert_units.py'), dump, fbu('monsters2'), '--kind', 'monster', '--scale', '0.75')
        run(tool('pack_units.py'), fbu('monsters2'), o('monsters'), '--max-mb', '23', '--name', 'monsters2')
        shutil.rmtree(fbu('monsters2'), ignore_errors=True)   # ya empacados: ~2 GB menos
    run(tool('convert_bgs.py'), cpk, o('bgs'))
    run(tool('convert_units.py'), cpk, fbu('vc'), '--kind', 'vc', '--scale', '0.5')
    run(tool('pack_units.py'), fbu('vc'), o('vcards'), '--max-mb', '24', '--name', 'vcards')
    shutil.rmtree(fbu('vc'), ignore_errors=True)   # ya empacados: ~2 GB menos
    import glob
    paks = [p for d in ('units_lo', 'monsters', 'bgs', 'vcards') for p in sorted(glob.glob(os.path.join(out, d, '*.pak')))]
    run(tool('fmp_link.py'), 'zippak', *paks)   # Forzado por la PSP: la Memory Stick lee despacio


def stage_batalla(repo, work, out):
    """battle.dat, passives, items, ai, fields, missions (+ bgids, music), scripts. Los encuentros reconstruidos
    solo entran si sus monstruos tienen sprite: lee los índices de SALIDA/monsters/*.pak (etapa sprites)."""
    m = os.path.join(work, 'mst')
    b = os.path.join(repo, 'source', 'server', 'content', 'battle')
    s = os.path.join(repo, 'source', 'server')
    o = lambda name: os.path.join(out, name)   # noqa: E731
    paks = os.path.join(out, 'monsters')
    if not os.path.isdir(paks):
        print('  aviso: no hay SALIDA/monsters (etapa sprites): los encuentros reconstruidos no entrarán')
    enc = ['--encuentros', paks]
    run(tool('build_battle_data.py'), m, b, o('battle.dat'), *enc)
    run(tool('build_passives.py'), m, b, o('passives.dat'))
    run(tool('build_items.py'), m, b, o('items.dat'))
    run(tool('build_ai.py'), m, b, o('ai.dat'))
    run(tool('build_fields.py'), m, o('fields.dat'))
    plan = os.path.join(work, 'explore_plan.json')
    os.environ['FFBE_INDEX'] = os.path.join(work, 'repo_index.json')
    run(tool('build_explorations.py'), 'plan', m, s, plan)
    run(tool('build_explorations.py'), 'scan', plan, os.path.join(work, 'xcpk'))   # baja ~770 MB de mapas
    run(tool('build_missions.py'), m, b, o('missions.dat'), plan, *enc)
    run(tool('build_scripts.py'), m, o('missions.dat'), o('scripts.dat'))
    # espers: espers.dat y espers.pak (ilustraciones) necesitan missions.dat; miniaturas de los espers
    cpk = os.path.join(work, 'cpk')
    run(tool('repo_fetch.py'), 'get', os.path.join(work, 'repo_index.json'), 'native/*/sd/beast/*', cpk)
    import glob
    beast = sorted(glob.glob(os.path.join(cpk, '**', '*beast1_common*.cpk'), recursive=True))
    if beast:
        run(tool('build_espers.py'), m, o('missions.dat'), beast[0], o('espers'))
        os.replace(o('espers/espers.dat'), o('espers.dat'))   # el juego lo lee junto a los demás .dat
        run(tool('build_esper_thumbs.py'), m, o('espers'), *beast)
        run(tool('fmp_link.py'), 'zippak', o('espers/espers.pak'))


def stage_sonido(repo, work, out):
    """Música (bgm: las pistas de los mundos, más las que nombran music.dat y scripts.dat), efectos de sonido
    (maps/se: todos los cues de SE.acb y System.acb, con su vol.dat) y los de las acciones de batalla
    (battlese.dat). Va después de «batalla»: usa battle.dat, music.dat, scripts.dat y los mapas de las
    exploraciones (TRABAJO/xcpk). Necesita ffmpeg; baja ~1.3 GB de .acb."""
    m = os.path.join(work, 'mst')
    s = os.path.join(repo, 'source', 'server')
    o = lambda name: os.path.join(out, name)   # noqa: E731
    os.environ['FFBE_INDEX'] = os.path.join(work, 'repo_index.json')
    snd = os.path.join(work, 'sonido')
    run(tool('repo_fetch.py'), 'get', os.path.join(work, 'repo_index.json'), 'native/common_lang/sound/se/*', snd,
        '--flat')
    import glob
    se = sorted(glob.glob(os.path.join(snd, '*_SE.acb')))[-1]
    system = sorted(glob.glob(os.path.join(snd, '*_System.acb')))[-1]
    tmp = os.path.join(work, 'battlese')
    run(tool('build_battle_se.py'), m, os.path.join(s, 'content', 'battle'), os.path.join(m, 'F_EFFECT_GROUP_MST.ndjson'),
        tmp, o('battle.dat'), '--encuentros', o('monsters'))
    shutil.copy(os.path.join(tmp, 'battlese.dat'), o('battlese.dat'))
    # todos los cues (1,010; ~60 MB más que solo los usados, pero no depende de recorrer guiones y menús)
    run(tool('build_se.py'), '--todos', se, system, o('maps'))
    run(tool('build_se_vol.py'), se, system, o('maps'))
    bgm = os.path.join(work, 'bgm')
    run(tool('build_bgm.py'), m, s, os.path.join(work, 'xcpk'), bgm, '--world', '', '--desde-datos', out)
    os.makedirs(o('bgm'), exist_ok=True)
    for f in glob.glob(os.path.join(bgm, 'bgm', '*.fbm')):
        dst = os.path.join(o('bgm'), os.path.basename(f))
        if not os.path.exists(dst) or os.path.getsize(dst) != os.path.getsize(f):
            shutil.copy(f, dst)


def stage_videos(repo, work, out):
    """Videos de invocación de los espers (espers/movies/*.fmv): los .usm de los paquetes beastMovie (sd/beast,
    ~500 MB; los baja la etapa «batalla») → build_summon_movies.py; y los de la historia (sd/movie) →
    build_story_movies.py → movies/*.fmv. Necesita ffmpeg."""
    import glob
    sys.path.insert(0, HERE)
    from pathlib import Path
    from cpk import Cpk
    cpk = os.path.join(work, 'cpk')
    run(tool('repo_fetch.py'), 'get', os.path.join(work, 'repo_index.json'), 'native/*/sd/beast/*', cpk)
    usm = os.path.join(work, 'usm')
    os.makedirs(usm, exist_ok=True)
    packs = [p for p in glob.glob(os.path.join(cpk, '**', '*.cpk'), recursive=True)
             if 'beastmovie' in os.path.basename(p).lower()]   # Ver12_beastmovie1_common.cpk va en minúsculas
    for pack in sorted(packs):
        archive = Cpk(Path(pack))
        for entry in archive.entries:
            name = entry.path.rsplit('/', 1)[-1]
            dst = os.path.join(usm, name)
            if name.lower().endswith('.usm') and not os.path.exists(dst):
                with open(dst, 'wb') as f:
                    f.write(archive.read(entry))
    run(tool('build_summon_movies.py'), os.path.join(work, 'mst'), usm, os.path.join(out, 'espers', 'movies'))
    # videos de la historia (sd/movie, ~90 MB: op_clip, WAP, LED, LOP, OPA, LCB3, storyevent1014) y BMT000 de
    # sd/beast → movies/*.fmv (build_story_movies.py)
    run(tool('repo_fetch.py'), 'get', os.path.join(work, 'repo_index.json'), 'native/*/sd/movie/*', cpk)
    run(tool('build_story_movies.py'), cpk, os.path.join(out, 'movies'))
    # videos de Limit Burst (sd/unit/*LBMovie*, ~2.4 GB) y los de sd/unit (movie_sg: los de las temporadas 2 y 3 que
    # piden las escenas; 6th_story) → movies/, y lbmovies.dat (build_lb_movies.py)
    for pat in ('native/*/sd/unit/*LBMovie*', 'native/*/sd/unit/*movie_sg*', 'native/*/sd/unit/*.usm'):
        run(tool('repo_fetch.py'), 'get', os.path.join(work, 'repo_index.json'), pat, cpk)
    run(tool('build_lb_movies.py'), os.path.join(work, 'mst'), cpk, out)


def flat(work, name, patterns):
    """Carpeta TRABAJO/<name> con enlaces (o copias) planos a los .cpk bajados que cumplen los patrones."""
    import fnmatch
    import glob
    dst = os.path.join(work, name)
    os.makedirs(dst, exist_ok=True)
    for f in glob.glob(os.path.join(work, 'cpk', '**', '*.cpk'), recursive=True):
        rel = os.path.relpath(f, os.path.join(work, 'cpk')).replace(os.sep, '/')
        if any(fnmatch.fnmatch(rel, p) for p in patterns):
            link = os.path.join(dst, os.path.basename(f))
            if not os.path.exists(link):
                try:
                    os.symlink(os.path.abspath(f), link)
                except OSError:            # Windows sin permiso de enlaces
                    shutil.copy(f, link)
    return dst


def stage_interfaz(repo, work, out):
    """Piezas de la interfaz (ui/ui.fmp + ui.idx), fuente del juego (ui/font.uif, de FOT-SkipStd-E.otf), iconos
    de habilidades, objetos y Vision Cards (ui/icons), de las unidades (ui/units), fuentes de números
    (fonts/, de common.cpk) y rótulos de batalla (fonts/battle_*, de battle_animation.ssbp). Usa los .cpk de
    unidades y Vision Cards de la etapa «sprites»; baja la APK del juego del repo (~100 MB) y los recursos."""
    import zipfile
    from pathlib import Path
    sys.path.insert(0, HERE)
    from cpk import Cpk
    m = os.path.join(work, 'mst')
    idx = os.path.join(work, 'repo_index.json')
    cpk = os.path.join(work, 'cpk')
    o = lambda name: os.path.join(out, name)   # noqa: E731
    run(tool('repo_fetch.py'), 'get', idx, 'native/*/sd/resources/*', 'native/*/sd/item/*', 'native/*/sd/visioncard/*',
        'native/*/sd/unit/*', cpk)
    run(tool('repo_fetch.py'), 'get', idx, 'static/client/game-assets.apk', os.path.join(work, 'apk'), '--flat')
    apk = zipfile.ZipFile(os.path.join(work, 'apk', 'game-assets.apk'))
    for inner in ('assets/cpk/common.cpk', 'assets/font/FOT-SkipStd-E.otf'):
        if not os.path.exists(os.path.join(work, 'apk', inner)):
            apk.extract(inner, os.path.join(work, 'apk'))
    run(tool('build_ui.py'), flat(work, 'cpk_ui', ['native/*/sd/resources/*', 'native/*/sd/visioncard/*']), o('ui'))
    # la letra: M PLUS Rounded 1c Bold (libre, OFL), redondeada como la FOT-SkipStd-E del juego pero legible a 10 px
    # en la pantalla de la PSP (ver build_uifont.py); con --borde y la del juego sale la de antes
    mplus = os.path.join(work, 'MPLUSRounded1c-Bold.ttf')
    if not os.path.exists(mplus):
        subprocess.run(['curl', '-sfL', '-o', mplus,
                        'https://raw.githubusercontent.com/google/fonts/main/ofl/mplusrounded1c/MPLUSRounded1c-Bold.ttf'],
                       check=True)
    run(tool('build_uifont.py'), mplus, o('ui/font.uif'), '10', '--sombra')
    run(tool('build_icons.py'), m, flat(work, 'cpk_items', ['native/*/sd/item/*', 'native/*/sd/visioncard/*']), o('ui'))
    run(tool('build_unit_icons.py'), flat(work, 'cpk_units', ['native/*/sd/unit/*']), o('ui'))
    run(tool('build_fonts.py'), os.path.join(work, 'apk', 'assets', 'cpk', 'common.cpk'), o('fonts'))
    # rótulos de batalla: spritestudio/battle/ (battle_animation.ssbp y sus .png) de Ver162_resources_tutorial.cpk
    battle = os.path.join(work, 'battle_animation')
    os.makedirs(battle, exist_ok=True)
    import glob
    for pack in glob.glob(os.path.join(cpk, '**', '*resources_tutorial.cpk'), recursive=True):
        c = Cpk(Path(pack))
        for e in c.entries:
            if e.path.startswith(('spritestudio/battle/', 'image/battle/battle.', 'image/battle_wave/battle_wave.')):
                with open(os.path.join(battle, e.path.rsplit('/', 1)[-1]), 'wb') as f:
                    f.write(c.read(e))
    # .fxa/.fmp de los rótulos en maps/fx; el medidor de cadena y la pantalla entre oleadas en fonts/
    run(tool('build_battle_uifx.py'), battle, o('maps/fx'))
    # tutoriales con imágenes (MENU → Help y los que salen solos): native/*/sd/tuto/*.cpk → tutorials.dat + tuto/
    run(tool('repo_fetch.py'), 'get', idx, 'native/*/sd/tuto/*', cpk)
    run(tool('build_tutorials.py'), m, flat(work, 'cpk_tuto', ['native/*/sd/tuto/*']), out)
    run(tool('fmp_link.py'), 'zip', *sorted(glob.glob(os.path.join(o('maps/fx'), 'battle_animation__*.fmp'))))


def stage_mapas(repo, work, out):
    """Pueblos, exploraciones, escenas, mapas del mundo, del Vórtice y de World of Visions y efectos de mapa
    (build_mapas.py). Va después de «batalla» (plan de las exploraciones y sus mapas)."""
    run(tool('build_mapas.py'), repo, work, out)


STAGES = {'indice': stage_indice, 'mst': stage_mst, 'datos': stage_datos, 'sprites': stage_sprites,
          'batalla': stage_batalla, 'mapas': stage_mapas, 'sonido': stage_sonido,
          'interfaz': stage_interfaz, 'videos': stage_videos}


def requisitos(repo, salida, etapas):
    """Revisa antes de empezar lo que más falla al armar (en inglés y español: el aviso lo lee cualquiera)."""
    malos = []
    if sys.version_info < (3, 10):
        malos.append(f'Python 3.10+ needed / se necesita Python 3.10+ (tienes {sys.version.split()[0]})')
    for mod, pip in (('PIL', 'pillow'), ('numpy', 'numpy')):
        try:
            __import__(mod)
        except ImportError:
            malos.append(f'missing Python module / falta el módulo: {pip}  ->  python -m pip install {pip}')
    progs = ['git', 'curl'] + (['ffmpeg'] if {'sonido', 'videos'} & set(etapas) else [])
    for prog in progs:
        if not shutil.which(prog):
            malos.append(f'missing program / falta el programa: {prog} (must be in PATH / debe estar en el PATH)')
    if not os.path.isfile(os.path.join(repo, 'data', 'latest.json')):
        malos.append(f'"{repo}" is not a clone of Elvlin/exvius-offline (no data/latest.json) / no es un clon de '
                     'exvius-offline: git clone https://github.com/Elvlin/exvius-offline REPO')
    if malos:
        raise SystemExit('Cannot start / no se puede empezar:\n  - ' + '\n  - '.join(malos))
    libre = shutil.disk_usage(os.path.dirname(os.path.abspath(salida)) or '.').free / 2**30
    if libre < 30:
        print(f'aviso / warning: only {libre:.0f} GB free, the full build needs ~30 GB / solo hay {libre:.0f} GB '
              'libres y todo el armado necesita ~30 GB')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('repo')
    ap.add_argument('salida')
    ap.add_argument('--trabajo', default=None, help='carpeta para lo bajado (por defecto SALIDA/../_trabajo)')
    ap.add_argument('--etapas', default=None, help='solo estas etapas (separadas por coma), aunque ya estén hechas')
    ap.add_argument('--todo', action='store_true', help='rehacer todas las etapas, también las ya terminadas')
    a = ap.parse_args()
    etapas = a.etapas.split(',') if a.etapas else list(STAGES)
    malas = [e for e in etapas if e not in STAGES]
    if malas:
        raise SystemExit(f'unknown stage / etapa desconocida: {", ".join(malas)} (valid / válidas: {", ".join(STAGES)})')
    requisitos(a.repo, a.salida, etapas)
    work =a.trabajo or os.path.join(os.path.dirname(os.path.abspath(a.salida)), '_trabajo')
    os.makedirs(work, exist_ok=True)
    os.makedirs(a.salida, exist_ok=True)
    # _trabajo/etapas_hechas.json: las etapas que terminaron sin error. Al volver a correr el mismo comando se
    # saltan y se sigue desde la que falló (--todo las rehace; --etapas X corre X aunque ya esté hecha).
    hechas_path = os.path.join(work, 'etapas_hechas.json')
    try:
        hechas = set(json.load(open(hechas_path)))
    except (OSError, ValueError):
        hechas = set()
    for name in etapas:
        if name in hechas and not a.etapas and not a.todo:
            print(f'== {name}: already done, skipped / ya hecha, se salta (--todo to redo / para rehacerla)')
            continue
        print(f'== {name}')
        STAGES[name](a.repo, work, a.salida)
        hechas.add(name)
        with open(hechas_path, 'w') as f:
            json.dump(sorted(hechas), f)
    print('listo / done:', a.salida)


if __name__ == '__main__':
    main()
