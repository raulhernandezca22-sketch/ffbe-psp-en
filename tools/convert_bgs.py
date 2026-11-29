#!/usr/bin/env python3
"""Convierte los fondos de batalla de FFBE (paquetes battleBg*.cpk) a fondos de PSP.

  python convert_bgs.py CARPETA_DATOS CARPETA_SALIDA [--top 0.30]

Cada fondo original es una imagen vertical (~680x860 útiles dentro de 960x1024). Para la
pantalla horizontal de la PSP se escala a 480 px de ancho y se toma una franja de 272 px
de alto que empieza en --top (fracción de la altura útil): así queda el horizonte arriba
y el piso, donde se paran las unidades, abajo.

Salida: bgs_NN.pak (formato FPK1, como las unidades) con un .fbg por fondo:
  "FBG1", u16 ancho (480), u16 alto (272), u32 stride (512), u32 reservado,
  luego 512 x 272 píxeles RGB565 (la PSP los dibuja directo como textura de 16 bits).
id = número del fondo x 100 + variante (battle_bg_0214_02 -> 21402); los sg_ suman 1 000 000.
"""
from __future__ import annotations

import argparse
import io
import re
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cpk import Cpk  # noqa: E402

PACK = re.compile(r'^Ver(\d+)_battle', re.IGNORECASE)
NAME = re.compile(r'^(sg_)?battle_bg_(\d+)(?:_(\d+))?\.jpg$')
W, H, STRIDE = 480, 272, 512


def packs(root: Path) -> list[Path]:
    found = []
    for path in root.rglob('*.cpk'):
        match = PACK.match(path.name)
        if match:
            patched = any('content' in p.lower() for p in path.parts)
            found.append((int(match.group(1)), patched, str(path), path))
    return [p for *_, p in sorted(found)]


def content_box(image: Image.Image) -> tuple[int, int, int, int]:
    """Recuadro útil: quita los bordes negros que rodean la imagen original."""
    gray = np.asarray(image.convert('L'), dtype=np.uint8)
    rows = np.where(gray.mean(axis=1) > 10)[0]
    cols = np.where(gray.mean(axis=0) > 10)[0]
    if not len(rows) or not len(cols):
        return (0, 0, image.width, image.height)
    return (int(cols[0]), int(rows[0]), int(cols[-1]) + 1, int(rows[-1]) + 1)


def to_psp(image: Image.Image, top: float) -> bytes:
    image = image.convert('RGB').crop(content_box(image))
    height = max(H, round(image.height * W / image.width))
    image = image.resize((W, height), Image.Resampling.LANCZOS)
    y = min(max(0, round(height * top)), height - H)
    image = image.crop((0, y, W, y + H))
    rgb = np.asarray(image, dtype=np.uint16)
    pixels = (rgb[..., 0] >> 3) | ((rgb[..., 1] >> 2) << 5) | ((rgb[..., 2] >> 3) << 11)   # GU_PSM_5650
    canvas = np.zeros((H, STRIDE), dtype='<u2')
    canvas[:, :W] = pixels
    return struct.pack('<4sHHII', b'FBG1', W, H, STRIDE, 0) + canvas.tobytes()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('data', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--top', type=float, default=0.30)
    parser.add_argument('--max-mb', type=int, default=23)
    parser.add_argument('--preview', type=Path, help='también guarda PNG de muestra aquí')
    args = parser.parse_args()

    sources: dict[int, tuple[Path, object]] = {}
    for path in packs(args.data):
        try:
            archive = Cpk(path)
        except Exception as error:
            print(f'{path.name}: no se pudo leer ({error})')
            continue
        for entry in archive.entries:
            match = NAME.match(entry.path.rsplit('/', 1)[-1])
            if match:
                bg_id = int(match.group(2)) * 100 + int(match.group(3) or 0) + (1_000_000 if match.group(1) else 0)
                sources[bg_id] = (path, entry)   # los paquetes vienen de menor a mayor prioridad
    if not sources:
        print('No encontré fondos battle_bg_*.jpg')
        return 1

    args.out.mkdir(parents=True, exist_ok=True)
    if args.preview:
        args.preview.mkdir(parents=True, exist_ok=True)
    blobs: list[tuple[int, bytes]] = []
    cache: dict[Path, Cpk] = {}
    for bg_id in sorted(sources):
        path, entry = sources[bg_id]
        if path not in cache:
            cache.clear()
            cache[path] = Cpk(path)
        try:
            image = Image.open(io.BytesIO(cache[path].read(entry)))
            blob = to_psp(image, args.top)
        except Exception as error:
            print(f'{bg_id}: ERROR {error}')
            continue
        blobs.append((bg_id, blob))
        if args.preview:
            px = np.frombuffer(blob[16:], dtype='<u2').reshape(H, STRIDE)[:, :W]
            rgb = np.stack([(px & 31) << 3, ((px >> 5) & 63) << 2, (px >> 11) << 3], -1).astype(np.uint8)
            Image.fromarray(rgb).save(args.preview / f'{bg_id}.png')

    # paquetes FPK1
    limit = args.max_mb * 1024 * 1024
    groups, current, size = [], [], 0
    for item in blobs:
        if current and size + len(item[1]) > limit:
            groups.append(current)
            current, size = [], 0
        current.append(item)
        size += len(item[1]) + 28
    if current:
        groups.append(current)
    for number, group in enumerate(groups):
        header = struct.pack('<4sIII', b'FPK1', len(group), 0, 0)
        offset = (len(header) + 12 * len(group) + 15) & ~15
        index, data = b'', b''
        for bg_id, blob in group:
            blob += b'\0' * ((-len(blob)) % 16)
            index += struct.pack('<III', bg_id, offset + len(data), len(blob))
            data += blob
        body = header + index
        body += b'\0' * ((-len(body)) % 16)
        (args.out / f'bgs_{number:02d}.pak').write_bytes(body + data)
    print(f'{len(blobs)} fondos en {len(groups)} paquetes ({sum(len(b) for _, b in blobs) / 1e6:.0f} MB).')
    return 0


if __name__ == '__main__':
    sys.exit(main())
