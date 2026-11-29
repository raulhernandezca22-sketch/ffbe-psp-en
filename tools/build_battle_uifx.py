"""Animaciones de la interfaz de batalla (battle_animation.ssbp) → maps/fx/battle_animation__<paquete>.fxa/.fmp.

Uso: python3 build_battle_uifx.py <carpeta con battle_animation.ssbp y sus .png> <carpeta de salida>
     Si la carpeta trae también image/battle/battle.plist + battle.png (del mismo .cpk), escribe además las
     piezas del medidor de cadena en <salida>/fonts (o ../fonts si la salida se llama fx); con
     image/battle_wave/battle_wave.plist + .png, las de la pantalla de avance entre oleadas.
     El .ssbp sale de native/en/sd/resources/Ver162_resources_tutorial.cpk (spritestudio/battle/).

BattleUnit::playStrSsbpEffect("<paquete>/anime", capa, unidad, ancla, 0, 0): el efecto se pone en el
rectángulo de la unidad (vtable 0x9d8) en x + ancho · ancla x, y + alto · ancla y (y hacia arriba) y se
reproduce una vez.  Los que usa BattleUnit::setDamage / decHp (cadenas en 0x2f42adc…0x2f42cf0):
"""
import sys
from pathlib import Path

import ssbp
from build_mapfx import Builder

PACKS = [
    'battle_effect_critical',         # getCriticalFlg y daño ≥ 1, tras System 69; ancla (0.5, 1)
    'battle_effect_miss',             # getMissFlg o getMissCheckFlg con getRandom(1, 100) > getMissCheckPer
    'battle_effect_weakness',         # getDamageDispSize 0 (calcDamageResist subió el daño)
    'battle_effect_resist_physical',  # getPhysicsResistFlg (resistencia física ≥ 1)
    'battle_effect_resist_magic',     # getMagicResistFlg
    'battle_effect_resist',           # getElemResistFlg / getTribeResistFlg
    'battle_effect_guard',            # objetivo defendiendo (+0x3ad) y daño no fijo; ancla (0.5, 0.5)
    'battle_effect_overkill',         # decHp: golpe a una unidad que ya tiene 0 HP, una vez (+0x9a4); (0.5, 0.5)
    'battle_effect_chain',            # BattleChainEffect (cadena), con las cifras de font/battle_chain
    'battle_effect_elechain',         # … y si hubo elementos en común con el golpe anterior
    'battle_effect_spchain',          # chispa: golpe en el mismo cuadro que el anterior (BattleSparkChainEffect, y − 96)
    # rótulos grandes en el centro del campo (SS5PlayerList::addPlayer con getFieldRect)
    'battle_boss',                    # WaveBattleScene::initWaveBattleReady (oleada de jefe), System 71
    'battle_break',                   # MissionBattleManager::setBreakCutinAnime (ruptura)
    'battle_win',                     # EncountBattleScene::initBattleResult (pelea del mapa)
    'battle_congrats',                # WaveBattleScene::initWaveBattleClear (misión normal), y + alto / 3
    'battle_gameover',                # BattleGameOverScene::initEffect (máscara 180, se queda al final)
    # medidor del % de cadena (BattleChainDetailManager): en bucle, se ven u ocultan según el tramo
    'battle_chain_damage_mag_bar_max',       # tramo 3 (≥ 300 %), en lugar de la barra roja
    'battle_chain_damage_mag_light_blue',    # tramo 0 (< 100 %)
    'battle_chain_damage_mag_light_yellow',  # tramo 1 (100..199 %)
    'battle_chain_damage_mag_light_red',     # tramos 2 y 3
    'battle_chain_damage_mag_thunder',       # tramo 3
    # pantalla de avance entre oleadas (WaveBattleScene::animationWaveBattle)
    'battle_progress_line',           # en el punto de wave_battle_top_anime
    'battle_num_bg',                  # en el punto de wave_battle_num_anime
]

# Piezas de image/battle_wave/battle_wave.plist que usa animationWaveBattle; van a fonts/battle_wave_ui a la
# MITAD de tamaño (la pantalla de avance va a escala 0.5 en la PSP): a fondo de arriba, b inicio, c jefe,
# d «BATTLE», e flecha derecha, f flecha izquierda
WAVE_FRAMES = ['battle_prog_bg.png', 'battle_prog_start.png', 'battle_prog_boss.png', 'battlenum_battle.png',
               'battlenum_r.png', 'battlenum_l.png']

# Piezas del medidor en image/battle/battle.plist (GameSprite::createWithSpriteFrameName); van a
# fonts/battle_chain_damage_mag_ui.fnb/.fmp como letras: a fondo, b fondo de la barra, c azul, d amarilla, e roja
UI_FRAMES = ['battle_chain_damage_mag_bg.png', 'battle_chain_damage_mag_gauge_bg.png',
             'battle_chain_damage_mag_bar_blue.png', 'battle_chain_damage_mag_bar_yellow.png',
             'battle_chain_damage_mag_bar_red.png']


def atlas_frames(plist_path: Path, png_path: Path, names: list):
    import re
    from PIL import Image
    plist = plist_path.read_text(encoding='utf-8')
    atlas = Image.open(png_path).convert('RGBA')
    crops = []
    for name in names:
        m = re.search(r'<key>' + re.escape(name) + r'</key>\s*<dict>.*?<string>\{\{(\d+),(\d+)\},\{(\d+),(\d+)\}\}</string>'
                      r'.*?<key>rotated</key>\s*<(true|false)/>', plist, re.S)
        x, y, w, h, rot = int(m[1]), int(m[2]), int(m[3]), int(m[4]), m[5] == 'true'
        img = atlas.crop((x, y, x + (h if rot else w), y + (w if rot else h)))
        if rot:
            img = img.rotate(90, expand=True)
        crops.append(img)
    return crops


def write_glyph_pack(crops: list, path_stem: Path) -> tuple:
    """Imágenes sueltas como letras a, b, c… de una fuente FNB1 + su hoja .fmp (bmfont_draw_glyph)."""
    import struct
    from PIL import Image
    from build_mapfx import write_pages
    width = max(i.width for i in crops)
    sheet = Image.new('RGBA', (width, sum(i.height + 1 for i in crops)), (0, 0, 0, 0))
    blob = bytearray(b'FNB1' + struct.pack('<HH', len(crops), max(i.height for i in crops)))
    y = 0
    for k, img in enumerate(crops):
        sheet.paste(img, (0, y))
        blob += struct.pack('<HHHHHhhh', ord('a') + k, 0, y, img.width, img.height, 0, 0, img.width)
        y += img.height + 1
    path_stem.parent.mkdir(parents=True, exist_ok=True)
    path_stem.with_suffix('.fnb').write_bytes(blob)
    write_pages([sheet], path_stem.with_suffix('.fmp'))
    return sheet.size


def fonts_dir(out: Path) -> Path:
    if out.name == 'fx' and out.parent.name == 'maps':   # FFBEBATTLE/maps/fx → FFBEBATTLE/fonts
        return out.parent.parent / 'fonts'
    return out.parent / 'fonts' if out.name == 'fx' else out / 'fonts'


def build_wave_ui(src: Path, out: Path) -> None:
    from PIL import Image
    crops = [c.resize((max(1, round(c.width / 2)), max(1, round(c.height / 2))), Image.LANCZOS)
             for c in atlas_frames(src / 'battle_wave.plist', src / 'battle_wave.png', WAVE_FRAMES)]
    size = write_glyph_pack(crops, fonts_dir(out) / 'battle_wave_ui')
    print('fonts/battle_wave_ui:', size)


def build_ui(src: Path, out: Path) -> None:
    crops = atlas_frames(src / 'battle.plist', src / 'battle.png', UI_FRAMES)
    size = write_glyph_pack(crops, fonts_dir(out) / 'battle_chain_damage_mag_ui')
    print('fonts/battle_chain_damage_mag_ui:', size)


def main() -> int:
    src, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    s = ssbp.Ssbp((src / 'battle_animation.ssbp').read_bytes())
    for pack in PACKS:
        b = Builder(s, src)
        b.collect(pack + '/anime')
        b.pack_cells()
        stem = 'battle_animation__' + pack
        n = b.write(out / (stem + '.fxa'), out / (stem + '.fmp'))
        sz = (out / (stem + '.fmp')).stat().st_size
        print(f'{stem}: {len(b.anims)} anim., {len(b.cells)} celdas, {len(b.pages)} hojas, {n} + {sz} B')
    if (src / 'battle.plist').exists() and (src / 'battle.png').exists():
        build_ui(src, out)
    if (src / 'battle_wave.plist').exists() and (src / 'battle_wave.png').exists():
        build_wave_ui(src, out)
    return 0


if __name__ == '__main__':
    sys.exit(main())
