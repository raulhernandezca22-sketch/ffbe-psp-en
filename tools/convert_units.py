#!/usr/bin/env python3
"""Convierte las animaciones de unidades de FFBE al formato .fbu que lee el visor de PSP.

Uso:
  python convert_units.py CARPETA_DATOS CARPETA_SALIDA [--scale 0.5] [--ids 100000102 ...]

CARPETA_DATOS es donde descomprimiste los zip de exvius-offline. Se recorre completa:
  - Los paquetes VerN_unitNN_common.cpk se abren solos y sus archivos se guardan en
    CARPETA_SALIDA/_fuente (la segunda vez ya no se vuelven a extraer).
  - También sirven archivos sueltos: unit_anime_<id>.png, unit_cgg_<id>.csv, unit_<acción>_cgs_<id>.csv.
Usa tu propia copia de los datos del juego.

Qué hace con cada unidad:
  1. Recorta cada pieza de la hoja original y la reescala (--scale).
  2. Reempaca las piezas en páginas de máximo 512x512 (límite de textura de la PSP).
  3. Reduce cada página a 256 colores con alfa (textura de 8 bits + paleta = 1/4 de la RAM).
  4. Aplica el "swizzle" de la PSP para que la GPU la lea rápido.
  5. Escribe <id>.fbu con páginas, piezas, poses y animaciones.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from extract_units import extract, unit_packs  # noqa: E402
from ffbe_anim import (ANIM, FBU_MAGIC, FBU_VERSION, FRAME, GROUP, HEADER, PAGE, PART,  # noqa: E402
                       find_units, load_source_unit)

MAX_PAGE = 512
PAD = 1  # borde transparente entre piezas para que el filtrado lineal no mezcle vecinas


def pow2(n: int, minimum: int) -> int:
    size = minimum
    while size < n:
        size *= 2
    return size


def swizzle8(data: bytes, width: int, height: int) -> bytes:
    out = bytearray(width * height)
    pos = 0
    for by in range(height // 8):
        for bx in range(width // 16):
            for row in range(8):
                src = (by * 8 + row) * width + bx * 16
                out[pos:pos + 16] = data[src:src + 16]
                pos += 16
    return bytes(out)


def crop_piece(sheet: Image.Image, x: int, y: int, w: int, h: int) -> Image.Image:
    """Recorta con transparencia donde el rectángulo sale de la hoja (pasa en datos originales)."""
    piece = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    box = (max(0, x), max(0, y), min(sheet.width, x + w), min(sheet.height, y + h))
    if box[0] < box[2] and box[1] < box[3]:   # algunas piezas originales apuntan fuera de la hoja
        piece.paste(sheet.crop(box), (max(0, -x), max(0, -y)))
    return piece


def scale_piece(piece: Image.Image, scale: float, resample: int) -> tuple[Image.Image, tuple[int, int]]:
    """Devuelve (textura, tamaño en pantalla). Las piezas enormes (efectos de pantalla completa)
    se guardan con menos resolución para que quepan en 512x512, pero se dibujan a su tamaño real."""
    w = max(1, round(piece.width * scale))
    h = max(1, round(piece.height * scale))
    limit = MAX_PAGE - 2 * PAD
    tw, th = w, h
    if tw > limit or th > limit:
        ratio = min(limit / tw, limit / th)
        tw, th = max(1, int(tw * ratio)), max(1, int(th * ratio))
    if (tw, th) == piece.size:
        return piece, (w, h)
    # Premultiplicar el alfa evita halos oscuros en los bordes al reescalar.
    return piece.convert('RGBa').resize((tw, th), resample).convert('RGBA'), (w, h)


def pack(sizes: dict[tuple, tuple[int, int]]) -> tuple[dict[tuple, tuple[int, int, int]], list[tuple[int, int]]]:
    """Empaquetado por estantes. Devuelve {clave: (página, u, v)} y el tamaño usado de cada página."""
    order = sorted(sizes, key=lambda k: (-sizes[k][1], -sizes[k][0]))
    placed: dict[tuple, tuple[int, int, int]] = {}
    pages: list[list[int]] = []  # [x_estante, y_estante, alto_estante, ancho_usado, alto_usado]
    for key in order:
        w, h = sizes[key]
        if w + 2 * PAD > MAX_PAGE or h + 2 * PAD > MAX_PAGE:
            raise ValueError(f'pieza de {w}x{h} no cabe en una textura de PSP; usa un --scale menor')
        for index, page in enumerate(pages):
            x, y, shelf = page[0], page[1], page[2]
            if x + w + 2 * PAD > MAX_PAGE:          # siguiente estante
                x, y, shelf = 0, y + shelf, 0
            if y + h + 2 * PAD <= MAX_PAGE:
                placed[key] = (index, x + PAD, y + PAD)
                page[0], page[1], page[2] = x + w + 2 * PAD, y, max(shelf, h + 2 * PAD)
                page[3] = max(page[3], page[0])
                page[4] = max(page[4], y + page[2])
                break
        else:
            pages.append([w + 2 * PAD, 0, h + 2 * PAD, w + 2 * PAD, h + 2 * PAD])
            placed[key] = (len(pages) - 1, PAD, PAD)
    return placed, [(p[3], p[4]) for p in pages]


def quantize_page(page: Image.Image) -> tuple[bytes, bytes]:
    """Imagen RGBA -> (paleta de 256 colores RGBA, índices de 8 bits)."""
    indexed = page.quantize(colors=256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
    raw = indexed.getpalette(rawmode='RGBA') or []
    palette = bytearray(1024)
    for i in range(min(256, len(raw) // 4)):
        r, g, b, a = raw[4 * i: 4 * i + 4]
        palette[4 * i: 4 * i + 4] = bytes((r, g, b, a) if a else (0, 0, 0, 0))
    return bytes(palette), indexed.tobytes()


def align16(blob: bytearray) -> None:
    blob.extend(b'\0' * (-len(blob) % 16))


def convert(unit_id: int, files: dict, out_dir: Path, scale: float, resample: int) -> dict:
    unit = load_source_unit(unit_id, files['sheet'], files['cgg'], files['cgs'], files.get('kind', 'unit'))
    sheet = Image.open(unit.sheet).convert('RGBA')
    warnings = []

    # 1-2. piezas únicas, reescaladas y empacadas
    pieces: dict[tuple, Image.Image] = {}
    dest: dict[tuple, tuple[int, int]] = {}
    for parts in unit.groups:
        for p in parts:
            if p.page != 0:
                continue
            key = (p.img_x, p.img_y, p.img_w, p.img_h)
            if key not in pieces and p.img_w > 0 and p.img_h > 0:
                pieces[key], dest[key] = scale_piece(crop_piece(sheet, *key), scale, resample)
    skipped_pages = {p.page for parts in unit.groups for p in parts if p.page != 0}
    if skipped_pages:
        warnings.append(f'piezas en páginas {sorted(skipped_pages)} omitidas (hoja adicional sin nombre conocido)')
    placed, used = pack({k: v.size for k, v in pieces.items()})

    page_images = [Image.new('RGBA', (pow2(w, 16), pow2(h, 8)), (0, 0, 0, 0)) for w, h in used]
    for key, (index, u, v) in placed.items():
        page_images[index].paste(pieces[key], (u, v))

    # 3. tablas
    part_rows, group_rows = [], []
    for parts in unit.groups:
        group_rows.append((len(part_rows), 0))
        count = 0
        for p in parts:
            key = (p.img_x, p.img_y, p.img_w, p.img_h)
            if key not in placed:
                continue
            index, u, v = placed[key]
            w, h = dest[key]
            tw, th = pieces[key].size
            part_rows.append((p.x * scale, p.y * scale, w, h, u, v, tw, th, int(p.rotate), index,
                              p.flip & 3, 1 if p.blend else 0, max(0, min(100, p.opacity)), 0))
            count += 1
        group_rows[-1] = (group_rows[-1][0], count)

    anim_rows, frame_rows = [], []
    for name, frames in unit.anims.items():
        anim_rows.append((name.encode()[:23], len(frame_rows), len(frames)))
        frame_rows.extend((f.group, f.ox * scale, f.oy * scale, f.delay) for f in frames)

    # caja que envuelve la animación de reposo (o la primera), para centrar la unidad
    base = unit.anims.get('idle') or next(iter(unit.anims.values()))
    xs, ys = [], []
    for f in base:
        first, count = group_rows[f.group]
        for row in part_rows[first:first + count]:
            xs += [row[0] + f.ox * scale, row[0] + row[2] + f.ox * scale]
            ys += [row[1] + f.oy * scale, row[1] + row[3] + f.oy * scale]
    bbox = (int(min(xs)), int(min(ys)), int(max(xs)), int(max(ys))) if xs else (0, 0, 0, 0)

    # 4-5. escribir
    body = bytearray(b'\0' * HEADER.size)
    off_anims = len(body)
    for row in anim_rows:
        body += ANIM.pack(*row)
    align16(body)
    off_frames = len(body)
    for row in frame_rows:
        body += FRAME.pack(*row)
    align16(body)
    off_groups = len(body)
    for row in group_rows:
        body += GROUP.pack(*row)
    align16(body)
    off_parts = len(body)
    for row in part_rows:
        body += PART.pack(*row)
    align16(body)
    off_pages = len(body)
    for image in page_images:
        palette, indices = quantize_page(image)
        data = swizzle8(indices, image.width, image.height)
        body += PAGE.pack(image.width, image.height, len(data), 0, 0) + palette + data
        align16(body)
    HEADER.pack_into(body, 0, FBU_MAGIC, FBU_VERSION, unit_id, scale, len(page_images), len(anim_rows),
                     len(group_rows), len(part_rows), len(frame_rows), off_anims, off_frames, off_groups,
                     off_parts, off_pages, *bbox, 0)
    out = out_dir / f'{unit_id}.fbu'
    out.write_bytes(body)
    return {'id': unit_id, 'file': out, 'kb': len(body) // 1024, 'pages': [im.size for im in page_images],
            'anims': list(unit.anims), 'warnings': warnings}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('data', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--scale', type=float, default=0.5, help='escala de los sprites (0.5 por defecto)')
    parser.add_argument('--resample', choices=['box', 'nearest', 'lanczos'], default='box',
                        help='box: promedio (suave); nearest: pixel art duro')
    parser.add_argument('--ids', type=int, nargs='*', help='solo estas unidades')
    parser.add_argument('--kind', choices=['unit', 'monster', 'vc'], default='unit', help='unidades, monstruos o Vision Cards (vc_anime_ / vc_cgg_ / vc_idle_cgs_ de sd/visioncard)')
    args = parser.parse_args()
    resample = {'box': Image.Resampling.BOX, 'nearest': Image.Resampling.NEAREST,
                'lanczos': Image.Resampling.LANCZOS}[args.resample]

    args.out.mkdir(parents=True, exist_ok=True)
    units = find_units(args.data, args.kind)
    if unit_packs(args.data, args.kind):
        print('Extrayendo animaciones de los paquetes .cpk...')
        extract(args.data, args.out / '_fuente', quiet=True, kind=args.kind)
        units.update({k: v for k, v in find_units(args.out / '_fuente', args.kind).items() if k not in units})
    for files in units.values():
        files['kind'] = args.kind
    if args.ids:
        units = {k: v for k, v in units.items() if k in set(args.ids)}
    if not units:
        print('No encontré unidades: ni paquetes VerN_unitNN_common.cpk ni archivos unit_anime/cgg/cgs.')
        return 1
    total = 0
    failed = 0
    for unit_id in sorted(units):
        try:
            info = convert(unit_id, units[unit_id], args.out, args.scale, resample)
        except Exception as error:  # una unidad rota no detiene el lote
            failed += 1
            print(f'{unit_id}: ERROR {error}')
            continue
        total += info['kb']
        pages = ', '.join(f'{w}x{h}' for w, h in info['pages'])
        print(f"{unit_id}: {info['kb']} KB, páginas [{pages}], animaciones: {' '.join(info['anims'])}")
        for warning in info['warnings']:
            print(f'    aviso: {warning}')
    print(f'\n{len(units) - failed} unidades convertidas, {failed} con error, {total / 1024:.1f} MB en total.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
