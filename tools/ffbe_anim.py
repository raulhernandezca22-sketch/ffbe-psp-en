"""Lectura de las animaciones originales de unidades de FFBE (cgg/cgs) y del formato .fbu de PSP.

Formato original (confirmado contra exvius-offline/source/exvius/recover_jp_assets.py):
  unit_anime_<id>.png        hoja de sprites (página 0)
  unit_cgg_<id>.csv          un "grupo" (pose) por línea: idx, n_partes, y 11 campos por parte:
                             x, y, flip, blend, opacidad, rotación, imgX, imgY, imgW, imgH, página
  unit_<acción>_cgs_<id>.csv un cuadro por línea: grupo_cgg, offsetX, offsetY, delay
"""
from __future__ import annotations

import csv
import io
import re
import struct
from dataclasses import dataclass, field
from pathlib import Path

KINDS = ('unit', 'monster')   # los monstruos usan el mismo formato con prefijo monster_


def cgs_name(kind: str = 'unit') -> re.Pattern:
    return re.compile(kind + r'_(?P<action>.+)_cgs_(?P<id>\d+)\.csv$')


CGS_NAME = cgs_name('unit')

# Formato .fbu (little endian, igual que la PSP)
FBU_MAGIC = b'FBU1'
FBU_VERSION = 2
HEADER = struct.Struct('<4sIIfHHIIIIIIII4hI')       # 64 bytes
ANIM = struct.Struct('<24sII')                     # 32 bytes
FRAME = struct.Struct('<IffI')                     # 16 bytes
GROUP = struct.Struct('<II')                       # 8 bytes
PART = struct.Struct('<ffHHHHHHhBBBBH')            # 28 bytes
PAGE = struct.Struct('<HHIII')                     # 16 bytes + 1024 paleta + datos
assert HEADER.size == 64 and ANIM.size == 32 and FRAME.size == 16
assert GROUP.size == 8 and PART.size == 28 and PAGE.size == 16


@dataclass
class Part:
    x: float
    y: float
    flip: int       # 0 nada, 1 horizontal, 2 vertical, 3 ambos
    blend: int      # 0 normal, 1 aditivo
    opacity: int    # 0..100
    rotate: int     # grados
    img_x: int
    img_y: int
    img_w: int
    img_h: int
    page: int


@dataclass
class Frame:
    group: int
    ox: float
    oy: float
    delay: int


@dataclass
class UnitAnim:
    unit_id: int
    sheet: Path
    groups: list[list[Part]]
    anims: dict[str, list[Frame]] = field(default_factory=dict)


def _rows(path: Path) -> list[list[str]]:
    result = []
    for row in csv.reader(io.StringIO(path.read_text(encoding='ascii', errors='replace'))):
        while row and row[-1].strip() == '':
            row.pop()
        if row:
            result.append([c.strip() for c in row])
    return result


def _num(text: str) -> float:
    return float(text) if text else 0.0


def load_source_unit(unit_id: int, sheet: Path, cgg: Path, cgs_files: list[Path], kind: str = 'unit') -> UnitAnim:
    groups: list[list[Part]] = []
    for row in _rows(cgg):
        count = int(row[1]) if len(row) > 1 else 0
        parts = []
        for i in range(count):
            f = row[2 + 11 * i: 2 + 11 * (i + 1)]
            if len(f) < 11:
                break
            parts.append(Part(_num(f[0]), _num(f[1]), int(_num(f[2])), int(_num(f[3])),
                              int(_num(f[4])), int(_num(f[5])), int(_num(f[6])), int(_num(f[7])),
                              int(_num(f[8])), int(_num(f[9])), int(_num(f[10]))))
        groups.append(parts)
    unit = UnitAnim(unit_id, sheet, groups)
    for path in sorted(cgs_files):
        match = cgs_name(kind).search(path.name)
        if not match:
            continue
        frames = []
        for row in _rows(path):
            if len(row) < 4:
                continue
            group = int(_num(row[0]))
            if 0 <= group < len(groups):
                frames.append(Frame(group, _num(row[1]), _num(row[2]), max(1, int(_num(row[3])))))
        if frames:
            unit.anims[match.group('action')] = frames
    return unit


def find_units(root: Path, kind: str = 'unit') -> dict[int, dict]:
    """Busca recursivamente los archivos de cada unidad/monstruo. Devuelve {id: {sheet, cgg, cgs: [...]}}."""
    found: dict[int, dict] = {}
    anime, cgg, cgs = f'{kind}_anime_', f'{kind}_cgg_', cgs_name(kind)
    for path in root.rglob(f'{kind}_*'):
        name = path.name
        if name.startswith(anime) and name.endswith('.png'):
            uid = name[len(anime):-4]
            if uid.isdigit():
                found.setdefault(int(uid), {'cgs': []})['sheet'] = path
        elif name.startswith(cgg) and name.endswith('.csv'):
            uid = name[len(cgg):-4]
            if uid.isdigit():
                found.setdefault(int(uid), {'cgs': []})['cgg'] = path
        else:
            match = cgs.search(name)
            if match:
                found.setdefault(int(match.group('id')), {'cgs': []})['cgs'].append(path)
    return {uid: v for uid, v in found.items() if 'sheet' in v and 'cgg' in v and v['cgs']}


# ---------------------------------------------------------------------------- lectura de .fbu

def unswizzle8(data: bytes, width: int, height: int) -> bytes:
    """Inverso del swizzle de texturas de 8 bits de la PSP (bloques de 16 bytes x 8 filas)."""
    out = bytearray(width * height)
    blocks_x = width // 16
    pos = 0
    for by in range(height // 8):
        for bx in range(blocks_x):
            for row in range(8):
                dst = (by * 8 + row) * width + bx * 16
                out[dst:dst + 16] = data[pos:pos + 16]
                pos += 16
    return bytes(out)


def read_fbu(path: Path) -> dict:
    blob = path.read_bytes()
    (magic, version, unit_id, scale, page_count, anim_count, group_count, part_count, frame_count,
     off_anims, off_frames, off_groups, off_parts, off_pages, bx0, by0, bx1, by1, _) = HEADER.unpack_from(blob, 0)
    if magic != FBU_MAGIC or version != FBU_VERSION:
        raise ValueError(f'{path} no es un .fbu v{FBU_VERSION}')
    anims = {}
    for i in range(anim_count):
        name, first, count = ANIM.unpack_from(blob, off_anims + i * ANIM.size)
        anims[name.rstrip(b'\0').decode()] = (first, count)
    frames = [FRAME.unpack_from(blob, off_frames + i * FRAME.size) for i in range(frame_count)]
    groups = [GROUP.unpack_from(blob, off_groups + i * GROUP.size) for i in range(group_count)]
    parts = [PART.unpack_from(blob, off_parts + i * PART.size) for i in range(part_count)]
    pages = []
    pos = off_pages
    for _ in range(page_count):
        w, h, size, _, _ = PAGE.unpack_from(blob, pos)
        palette = blob[pos + 16: pos + 16 + 1024]
        data = blob[pos + 16 + 1024: pos + 16 + 1024 + size]
        pages.append((w, h, palette, data))
        pos += 16 + 1024 + size
        pos = (pos + 15) & ~15
    return {'unit_id': unit_id, 'scale': scale, 'anims': anims, 'frames': frames, 'groups': groups,
            'parts': parts, 'pages': pages, 'bbox': (bx0, by0, bx1, by1), 'size': len(blob)}
