#!/usr/bin/env python3
"""Dibuja una animación en la PC con las mismas reglas que el visor de PSP y la guarda como GIF.

  python preview.py archivo.fbu idle salida.gif            # lo que verá la PSP
  python preview.py --source CARPETA_DATOS 100000102 idle salida.gif [--scale 0.5]

Sirve para comparar: si el GIF del .fbu se ve igual que el de la fuente, el convertidor está bien.
Si los dos se ven distinto al juego original, hay que ajustar las reglas de dibujo (DRAW_REVERSED,
ROT_SIGN), que son las mismas que se cambian en la PSP con SELECT.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ffbe_anim import find_units, load_source_unit, read_fbu, unswizzle8  # noqa: E402

DRAW_REVERSED = True   # confirmado con unidades reales: la primera pieza de la pose queda encima
ROT_SIGN = 1           # +1: grados positivos giran en sentido horario en pantalla


def draw_piece(canvas: np.ndarray, piece: Image.Image, x: float, y: float, flip: int, blend: int,
               opacity: int, rotate: int, rot_sign: int) -> None:
    if flip & 1:
        piece = piece.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
    if flip & 2:
        piece = piece.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
    cx, cy = x + piece.width / 2, y + piece.height / 2
    if rotate:
        piece = piece.rotate(-rot_sign * rotate, resample=Image.Resampling.BILINEAR, expand=True)
    left, top = round(cx - piece.width / 2), round(cy - piece.height / 2)
    src = np.asarray(piece, dtype=np.float32) / 255.0
    h, w = canvas.shape[:2]
    x0, y0, x1, y1 = max(0, left), max(0, top), min(w, left + src.shape[1]), min(h, top + src.shape[0])
    if x0 >= x1 or y0 >= y1:
        return
    s = src[y0 - top:y1 - top, x0 - left:x1 - left]
    d = canvas[y0:y1, x0:x1]
    alpha = s[..., 3:4] * (opacity / 100.0)
    if blend:   # aditivo: destino + origen * alfa
        d[..., :3] = np.minimum(1.0, d[..., :3] + s[..., :3] * alpha)
        d[..., 3:4] = np.maximum(d[..., 3:4], alpha)
    else:
        d[..., :3] = s[..., :3] * alpha + d[..., :3] * (1 - alpha)
        d[..., 3:4] = alpha + d[..., 3:4] * (1 - alpha)


def render(frames: list[list[tuple]], size: tuple[int, int], origin: tuple[float, float],
           reversed_order: bool, rot_sign: int) -> list[Image.Image]:
    images = []
    for pieces in frames:
        canvas = np.zeros((size[1], size[0], 4), dtype=np.float32)
        canvas[..., :3] = (0.12, 0.13, 0.25)
        canvas[..., 3] = 1
        for piece, x, y, flip, blend, opacity, rotate in (reversed(pieces) if reversed_order else pieces):
            draw_piece(canvas, piece, x + origin[0], y + origin[1], flip, blend, opacity, rotate, rot_sign)
        images.append(Image.fromarray((canvas * 255).astype(np.uint8), 'RGBA'))
    return images


def frames_from_fbu(path: Path, anim: str):
    fbu = read_fbu(path)
    if anim not in fbu['anims']:
        raise SystemExit(f"'{anim}' no existe. Disponibles: {', '.join(fbu['anims'])}")
    pages = []
    for w, h, palette, data in fbu['pages']:
        idx = np.frombuffer(unswizzle8(data, w, h), dtype=np.uint8).reshape(h, w)
        pal = np.frombuffer(palette, dtype=np.uint8).reshape(256, 4)
        pages.append(Image.fromarray(pal[idx], 'RGBA'))
    first, count = fbu['anims'][anim]
    out, delays, xs, ys = [], [], [], []
    for group, ox, oy, delay in fbu['frames'][first:first + count]:
        g_first, g_count = fbu['groups'][group]
        pieces = []
        for x, y, w, h, u, v, tw, th, rot, page, flip, blend, opacity, _ in fbu['parts'][g_first:g_first + g_count]:
            piece = pages[page].crop((u, v, u + tw, v + th))
            if (tw, th) != (w, h):
                piece = piece.resize((w, h), Image.Resampling.BILINEAR)
            pieces.append((piece, x + ox, y + oy, flip, blend, opacity, rot))
            xs += [x + ox, x + ox + w]
            ys += [y + oy, y + oy + h]
        out.append(pieces)
        delays.append(delay)
    bbox = (min(xs), min(ys), max(xs), max(ys)) if xs else fbu['bbox']
    return out, delays, bbox


def frames_from_source(root: Path, unit_id: int, anim: str, scale: float):
    files = find_units(root).get(unit_id) or find_units(root, 'monster').get(unit_id)
    if not files:
        raise SystemExit(f'No encontré la unidad {unit_id} en {root}')
    kind = 'unit' if find_units(root).get(unit_id) else 'monster'
    unit = load_source_unit(unit_id, files['sheet'], files['cgg'], files['cgs'], kind)
    if anim not in unit.anims:
        raise SystemExit(f"'{anim}' no existe. Disponibles: {', '.join(unit.anims)}")
    sheet = Image.open(unit.sheet).convert('RGBA')
    out, delays, xs, ys = [], [], [], []
    for f in unit.anims[anim]:
        pieces = []
        for p in unit.groups[f.group]:
            if p.page != 0 or p.img_w <= 0 or p.img_h <= 0:
                continue
            piece = sheet.crop((p.img_x, p.img_y, p.img_x + p.img_w, p.img_y + p.img_h))
            if scale != 1:
                piece = piece.convert('RGBa').resize((max(1, round(p.img_w * scale)), max(1, round(p.img_h * scale))),
                                                     Image.Resampling.BOX).convert('RGBA')
            x, y = (p.x + f.ox) * scale, (p.y + f.oy) * scale
            pieces.append((piece, x, y, p.flip, p.blend, p.opacity, p.rotate))
            xs += [x, x + piece.width]
            ys += [y, y + piece.height]
        out.append(pieces)
        delays.append(f.delay)
    bbox = (min(xs), min(ys), max(xs), max(ys)) if xs else (0, 0, 0, 0)
    return out, delays, bbox


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--source', type=Path, help='carpeta con los datos originales')
    parser.add_argument('--scale', type=float, default=0.5)
    parser.add_argument('--order', choices=['reversed', 'forward'], default='reversed' if DRAW_REVERSED else 'forward')
    parser.add_argument('--rot-sign', type=int, choices=[1, -1], default=ROT_SIGN)
    parser.add_argument('args', nargs='+', help='archivo.fbu ANIM SALIDA.gif  |  ID ANIM SALIDA.gif con --source')
    a = parser.parse_args()
    if len(a.args) != 3:
        parser.error('faltan argumentos')
    target, anim, output = a.args
    if a.source:
        frames, delays, bbox = frames_from_source(a.source, int(target), anim, a.scale)
    else:
        frames, delays, bbox = frames_from_fbu(Path(target), anim)
    margin = 40
    size = (int(bbox[2] - bbox[0]) + 2 * margin, int(bbox[3] - bbox[1]) + 2 * margin)
    origin = (margin - bbox[0], margin - bbox[1])
    images = render(frames, size, origin, a.order == 'reversed', a.rot_sign)
    # el delay está en cuadros de 60 Hz
    images[0].save(output, save_all=True, append_images=images[1:], loop=0,
                   duration=[max(20, round(d * 1000 / 60)) for d in delays], disposal=2)
    print(f'{output}: {len(images)} cuadros, {size[0]}x{size[1]}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
