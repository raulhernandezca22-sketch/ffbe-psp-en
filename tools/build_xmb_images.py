#!/usr/bin/env python3
"""Las imágenes del juego en el menú de la PSP (XMB): ICON0.PNG (144 × 80), PIC0.PNG (310 × 180, la que sale a
la derecha al elegir el juego) y PIC1.PNG (480 × 272, el fondo).

  python3 build_xmb_images.py CARPETA_CPK_GALERIA SALIDA

Salen del primer fondo de la galería del juego (F_GALLERY_MST 1: `1_640x960.png` de Ver2_gallery1_common.cpk,
el arte de portada con el logo): PIC1 = el arte apaisado (los personajes), ICON0 y PIC0 = el logo. Las escribe en
SALIDA; el Makefile de psp/battle las mete en el EBOOT.PBP y build_iso.py en PSP_GAME/ del ISO.
"""
import io
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    from PIL import Image, ImageEnhance, ImageFilter
    from cpk import Cpk
    src = None
    for pack in Path(sys.argv[1]).rglob('*gallery*.cpk'):
        c = Cpk(pack)
        for e in c.entries:
            if e.path.endswith('1_640x960.png'):
                src = c.read(e)
    if src is None:
        print('falta 1_640x960.png (Ver2_gallery1_common.cpk)')
        return 1
    out = Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    art = Image.open(io.BytesIO(src)).convert('RGB')          # 640 × 960

    # fondo: los personajes a lo ancho, un poco oscurecido para que se lean los textos del menú
    wide = art.resize((480, 720), Image.LANCZOS).crop((0, 70, 480, 342))
    wide = ImageEnhance.Brightness(wide).enhance(0.8)
    wide.save(out / 'PIC1.PNG', optimize=True)

    # el logo (FINAL FANTASY / BRAVE EXVIUS / SQUARE ENIX) sobre su propio fondo claro
    logo = art.crop((56, 610, 596, 940))                      # 540 × 330
    pic0 = logo.resize((294, 180), Image.LANCZOS).convert('RGBA')
    mask = Image.new('L', (294, 180), 0)                      # bordes difuminados: se funde con el fondo
    mask.paste(255, (14, 12, 280, 168))
    pic0.putalpha(mask.filter(ImageFilter.GaussianBlur(9)))
    canvas = Image.new('RGBA', (310, 180), (0, 0, 0, 0))
    canvas.paste(pic0, (8, 0))
    canvas.save(out / 'PIC0.PNG', optimize=True)

    # icono: el logo encima del arte desenfocado
    icon = art.resize((144, 216), Image.LANCZOS).crop((0, 40, 144, 120)).filter(ImageFilter.GaussianBlur(2))
    small = logo.resize((126, 77), Image.LANCZOS)
    icon.paste(small, (9, 2))
    icon.save(out / 'ICON0.PNG', optimize=True)
    for n in ('ICON0.PNG', 'PIC0.PNG', 'PIC1.PNG'):
        print(n, (out / n).stat().st_size, 'B')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
