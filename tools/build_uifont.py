#!/usr/bin/env python3
"""Fuente de los textos -> ui/font.uif.

La del juego es FOT-SkipStd-E.otf (assets/font/ de static/client/game-assets.apk del repo): redondeada y muy
gruesa; a 9 px y con el contorno negro de 1 px de los textos del juego, en la pantalla de la PSP las letras se
empastaban.  Forzado por la PSP: va **M PLUS Rounded 1c Bold** (libre, OFL; github.com/google/fonts,
ofl/mplusrounded1c), también redondeada y del mismo corte, a 10 px y con una sombra de 1 px abajo a la derecha
en lugar del contorno (`--sombra`), que no tapa el hueco de las letras.  Con `--borde` sale como antes.

Cada letra (Latin-1, 32..255) en una celda de 16 × 16 de un atlas de 256 × 256 RGBA: blanca con la sombra o el
contorno en negro, para que el color de render_text tiña el relleno y lo negro quede negro.  'UIF1', u8 celda,
u8 tamaño, u8 subida (px de arriba de la celda a la línea de mayúsculas), u8 0, 256 avances en px, y los píxeles.

Uso: build_uifont.py FUENTE.ttf SALIDA.uif [tamaño] [--sombra | --borde]
"""
import struct
import sys

from PIL import Image, ImageDraw, ImageFont


def main(src, out, size=9, style='--borde'):
    size = int(size)
    shadow = style == '--sombra'
    font = ImageFont.truetype(src, size)
    cell = 16
    atlas = Image.new('RGBA', (cell * 16, cell * 16), (0, 0, 0, 0))
    adv = bytearray(256)
    cap_top = font.getbbox('H')[1]
    for code in range(32, 256):
        if 127 <= code < 160:
            continue
        ch = chr(code)
        g = Image.new('RGBA', (cell, cell), (0, 0, 0, 0))
        d = ImageDraw.Draw(g)
        if shadow:
            d.text((2, 2), ch, font=font, fill=(0, 0, 0, 255))
            d.text((1, 1), ch, font=font, fill=(255, 255, 255, 255))
        else:
            d.text((1, 1), ch, font=font, fill=(255, 255, 255, 255), stroke_width=1, stroke_fill=(0, 0, 0, 255))
        atlas.paste(g, ((code % 16) * cell, (code // 16) * cell))
        adv[code] = max(1, min(cell, int(round(font.getlength(ch))) + 1))
    adv[32] = max(3, int(round(font.getlength(' '))))
    blob = struct.pack('<4sBBBB', b'UIF1', cell, size, cap_top + 1, 0) + bytes(adv) + atlas.tobytes()
    open(out, 'wb').write(blob)
    print(out, len(blob), 'B; subida', cap_top + 1)


if __name__ == '__main__':
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    style = next((a for a in sys.argv[1:] if a in ('--sombra', '--borde')), '--borde')
    main(*args, style=style)
