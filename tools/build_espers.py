#!/usr/bin/env python3
"""Arma espers.dat y espers.pak: los espers (invocaciones) con sus rangos, stats, ataque y la misión que da
cada rango; y su ilustración convertida a un .fbu de una sola pose para dibujarla en la PSP.

  python build_espers.py CARPETA_MST missions.dat beast1_common.cpk SALIDA

CARPETA_MST: F_BEAST_MST, F_BEAST_STATUS_MST, F_BEAST_GROW_MST, F_BEAST_EXP_PATTERN_MST, F_TEXT_BEAST_NAME,
             F_TEXT_MISSION, F_TEXT_DUNGEON_NAME, F_MISSION_MST
beast1_common.cpk: native/common_lang/sd/beast/Ver30_beast1_common.cpk (ilustraciones beastNR.png)

Campos del juego:
  F_BEAST_MST: id Iwfx42Wo, orden Z0EN6jSh
  F_BEAST_STATUS_MST (uno por rango 9fW0TePj): nivel máx. aU3o2D4t, ilustración cyzug01G, HP em5hx4FX,
    MP L0MX7edB, ATK o7Ynu1XP, DEF 6tyb58Kc, MAG Y9H6TWnv, SPR sa8Ewx3H ("nivel1,máximo", en centésimas:
    el juego muestra 1/100), resistencias hn42BL3Q, patrón EXP 0W7g6YXS, curva uk6Wh8mw, ataque 76LymtEu
  Cómo se obtiene, igual que el original (player_state.story_beast_for_mission del repo): cada misión lista
  en F_MISSION_MST.dIPkNn61 los interruptores que activa al superarla; "820<EE><R>00" quiere decir "el esper
  EE en el rango R". El rango 1 lo da la misión de historia (Siren's Tower - Top Floor, Fire Beast's Lair...)
  y llega fresco (nivel 1). Los rangos 2 y 3 los dan "Trial of..." y "New Trial of...": despiertan al esper
  si ya está en el nivel máximo de su rango (vuelve a nivel 1); si no lo tienes, lo dan en ese rango
  (Bahamut, que no tiene misión de rango 1).
Formato espers.dat (little endian): "FES1", u32 espers, curvas, tablas EXP; esper 224 B (id, nombre[24],
  nº de rangos, 3 B, misión que da el rango 1, 2 y 3, por rango ×3: nivel máx. u16, curva u8, patrón u8,
  stats nivel 1 ×6, stats máx. ×6, ataque (id + 2 000 000 000), id de ilustración); curvas 136 B; EXP 528 B.
espers.pak: FPK1 con un .fbu por ilustración (id = esper × 10 + rango).
"""
from __future__ import annotations

import io
import json
import struct
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).parent))
from cpk import Cpk  # noqa: E402
from convert_units import align16, pow2, quantize_page, swizzle8  # noqa: E402
from ffbe_anim import ANIM, FBU_MAGIC, FBU_VERSION, FRAME, GROUP, HEADER, PAGE, PART  # noqa: E402

ESPER_SKILL_BASE = 2_000_000_000
RANK = struct.Struct('<HBB6I6III')        # 60
ESPER = struct.Struct('<I24sB3x3I')       # 44
MAX_LEVEL = 130
ART_HEIGHT = 230


def ndjson(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.read_text(encoding='utf8').splitlines() if line.strip()]


def num(text, default: int = 0) -> int:
    try:
        return int(float(text))
    except (TypeError, ValueError):
        return default


def texts(path: Path, prefix: str) -> dict[int, str]:
    out = {}
    for row in ndjson(path):
        key = row.get('key', '')
        if key.startswith(prefix) and key[len(prefix):].isdigit():
            out[int(key[len(prefix):])] = (row.get('v') or [''])[0]
    return out


def mission_ids(path: Path) -> tuple[set[int], list[int]]:
    """Misiones jugables y, en orden de historia, la última misión de cada región de los mundos de historia."""
    b = path.read_bytes()
    counts = struct.unpack_from('<8I', b, 4)
    node = lambda section, i: struct.unpack_from('<I40sIII', b, 48 + (sum(counts[:section]) + i) * 64)
    off = 48 + (counts[0] + counts[1] + counts[2]) * 64
    ids = [struct.unpack_from('<I', b, off + i * 64)[0] for i in range(counts[3])]
    finals = []
    for w in range(counts[0]):
        wid, _, a_first, a_count, _ = node(0, w)
        if wid not in (1, 3, 4):
            continue
        for a in range(a_first, a_first + a_count):
            _, _, d_first, d_count, _ = node(1, a)
            _, _, m_first, m_count, _ = node(2, d_first + d_count - 1)
            finals.append(ids[m_first + m_count - 1])
    return set(ids), finals


def art_fbu(image: Image.Image, art_id: int) -> bytes:
    """Ilustración -> .fbu de una pieza (origen abajo al centro), textura de 256 px como máximo."""
    image = image.convert('RGBA')
    scale = min(ART_HEIGHT / image.height, 250 / image.width)
    w, h = max(1, round(image.width * scale)), max(1, round(image.height * scale))
    small = image.resize((w, h), Image.LANCZOS)
    page = Image.new('RGBA', (pow2(w, 16), pow2(h, 8)), (0, 0, 0, 0))
    page.paste(small, (0, 0))
    body = bytearray(b'\0' * HEADER.size)
    off_anims = len(body)
    body += ANIM.pack(b'idle', 0, 1)
    align16(body)
    off_frames = len(body)
    body += FRAME.pack(0, 0.0, 0.0, 60)
    align16(body)
    off_groups = len(body)
    body += GROUP.pack(0, 1)
    align16(body)
    off_parts = len(body)
    body += PART.pack(-w / 2, -h, w, h, 0, 0, w, h, 0, 0, 0, 0, 100, 0)
    align16(body)
    off_pages = len(body)
    palette, indices = quantize_page(page)
    data = swizzle8(indices, page.width, page.height)
    body += PAGE.pack(page.width, page.height, len(data), 0, 0) + palette + data
    align16(body)
    HEADER.pack_into(body, 0, FBU_MAGIC, FBU_VERSION, art_id, 0.75, 1, 1, 1, 1, 1, off_anims, off_frames,
                     off_groups, off_parts, off_pages, -w // 2, -h, w // 2, 0, 0)
    return bytes(body)


def main() -> int:
    if len(sys.argv) != 5:
        print(__doc__)
        return 2
    mst, missions_dat, cpk_path, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4])
    out.mkdir(parents=True, exist_ok=True)
    playable, _ = mission_ids(missions_dat)
    names = texts(mst / 'F_TEXT_BEAST_NAME.ndjson', 'MST_BEAST_NAME_')
    mission_name = texts(mst / 'F_TEXT_MISSION.ndjson', 'MST_MISSION_NAME_')
    grants: dict[tuple[int, int], int] = {}      # (esper, rango) -> misión cuyo interruptor lo da
    for row in ndjson(mst / 'F_MISSION_MST.ndjson'):
        for raw in str(row.get('dIPkNn61') or '').split(','):
            sid = raw.strip()
            if len(sid) == 8 and sid.startswith('820') and sid.endswith('00') and sid[3:6].isdigit():
                key = (int(sid[3:5]), int(sid[5]))
                grants[key] = min(grants.get(key, 1 << 31), num(row['qo3PECw6']))

    cpk = Cpk(cpk_path)
    status: dict[int, dict[int, dict]] = {}
    for row in ndjson(mst / 'F_BEAST_STATUS_MST.ndjson'):
        status.setdefault(num(row['Iwfx42Wo']), {})[num(row['9fW0TePj'])] = row

    art_entries = {e.path: e for e in cpk.entries}
    arts: dict[int, bytes] = {}
    records = []
    for beast in sorted(ndjson(mst / 'F_BEAST_MST.ndjson'), key=lambda r: num(r.get('Z0EN6jSh'))):
        bid = num(beast['Iwfx42Wo'])
        name = names.get(bid, '')
        if not name or bid not in status:
            continue
        unlock = [grants.get((bid, r), 0) for r in (1, 2, 3)]
        lost = [m for m in unlock if m and m not in playable]
        if lost:
            print(f'  aviso: {name}: misiones {lost} no están en missions.dat')
        rank_rows = []
        for rank in (1, 2, 3):
            row = status[bid].get(rank)
            if not row:
                rank_rows.append(RANK.pack(0, 0, 0, *[0] * 6, *[0] * 6, 0, 0))
                continue
            pairs = [[num(x) for x in (row.get(k) or '0,0').split(',')] + [0, 0]
                     for k in ('em5hx4FX', 'L0MX7edB', 'o7Ynu1XP', '6tyb58Kc', 'Y9H6TWnv', 'sa8Ewx3H')]
            art_name = row.get('cyzug01G') or ''
            art_id = bid * 10 + rank
            if art_name in art_entries and art_id not in arts:
                arts[art_id] = art_fbu(Image.open(io.BytesIO(cpk.read(art_entries[art_name]))), art_id)
            rank_rows.append(RANK.pack(max(1, min(MAX_LEVEL, num(row.get('aU3o2D4t'), 1))), num(row.get('uk6Wh8mw'), 1),
                                       num(row.get('0W7g6YXS'), 30), *[p[0] for p in pairs], *[p[1] for p in pairs],
                                       ESPER_SKILL_BASE + num(row.get('76LymtEu')), art_id if art_id in arts else 0))
        count = len(status[bid])
        record = ESPER.pack(bid, name.encode('latin-1', 'replace')[:23], min(3, count), *unlock) + b''.join(rank_rows)
        records.append(bytearray(record + b'\0' * (224 - len(record))))
    for r in records:
        bid, raw = struct.unpack_from('<I24s', r, 0)
        ms = struct.unpack_from('<3I', r, 32)
        print(f'{bid:2} {raw.rstrip(bytes(1)).decode():14} ' + ' | '.join(
            f'{k + 1}*: {mission_name.get(m, "-") if m else "-"}' for k, m in enumerate(ms)))

    curves = {}
    for row in ndjson(mst / 'F_BEAST_GROW_MST.ndjson'):
        key = (num(row['aU3o2D4t']), num(row['uk6Wh8mw']))
        curves.setdefault(key, [0] * (MAX_LEVEL + 1))[min(MAX_LEVEL, num(row['7wV3QZ80']))] = min(255, num(row['UjKF93ok']))
    exps = {}
    for row in ndjson(mst / 'F_BEAST_EXP_PATTERN_MST.ndjson'):
        exps.setdefault(num(row['0W7g6YXS']), [0] * (MAX_LEVEL + 1))[min(MAX_LEVEL, num(row['7wV3QZ80']))] = num(row['93fnYUJG'])
    curve_blob = b''.join(struct.pack('<HH', lv, kind) + bytes(pct) + b'\0' * (136 - 4 - len(pct))
                          for (lv, kind), pct in sorted(curves.items()))
    exp_blob = b''.join(struct.pack('<HH', pattern, 0) + struct.pack(f'<{MAX_LEVEL + 1}I', *table)
                        for pattern, table in sorted(exps.items()))
    (out / 'espers.dat').write_bytes(struct.pack('<4sIII', b'FES1', len(records), len(curves), len(exps))
                                     + b''.join(records) + curve_blob + exp_blob)

    # paquete de ilustraciones (mismo formato que pack_units.py)
    ids = sorted(arts)
    header = 16 + 12 * len(ids)
    offset = (header + 15) & ~15
    index, blobs = [], []
    for art_id in ids:
        data = arts[art_id]
        index.append(struct.pack('<III', art_id, offset, len(data)))
        blobs.append(data + b'\0' * (-len(data) % 16))
        offset += len(data) + (-len(data) % 16)
    (out / 'espers.pak').write_bytes(struct.pack('<4sI8x', b'FPK1', len(ids)) + b''.join(index)
                                     + b'\0' * (((header + 15) & ~15) - header) + b''.join(blobs))
    print(f'{len(records)} espers, {len(arts)} ilustraciones -> {out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
