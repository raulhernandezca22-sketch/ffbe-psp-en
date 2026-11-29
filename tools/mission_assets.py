#!/usr/bin/env python3
"""Arma paquetes .pak solo con los monstruos y fondos que usan ciertos mundos de missions.dat.

  python mission_assets.py missions.dat battle.dat MONSTRUOS_FBU FONDOS SALIDA [--worlds 1,3] [--max-mb 24]

MONSTRUOS_FBU: carpeta con los .fbu de monstruos (convert_units.py --kind monster) o sus .pak.
FONDOS: carpeta con los bgs_NN.pak de convert_bgs.py.
Escribe SALIDA/monsters/monsters_NN.pak y SALIDA/bgs/bgs_NN.pak (máx. --max-mb cada uno).
Sin --worlds incluye todos los mundos.
"""
from __future__ import annotations

import argparse
import struct
from pathlib import Path

NODE, MISSION, WAVE, LOT, GROUP, SLOT = 64, 64, 16, 8, 8, 8
ACTOR = 256


def read_missions(path: Path):
    b = path.read_bytes()
    assert b[:4] == b'FMS2'
    counts = struct.unpack_from('<8I', b, 4)
    offsets, o = [], 48
    for count, size in zip(counts, (NODE, NODE, NODE, MISSION, WAVE, LOT, GROUP, SLOT)):
        offsets.append(o)
        o += count * size
    return b, counts, offsets


def sprites_by_monster(path: Path) -> dict[int, int]:
    b = path.read_bytes()
    assert b[:4] in (b'FBD3', b'FBD5', b'FBD6', b'FBD7')
    units, monsters, _ = struct.unpack_from('<III', b, 4)
    size = {b'FBD6': 264, b'FBD7': 272}.get(b[:4], ACTOR)
    base = (16 if b[:4] == b'FBD3' else 32) + units * size
    out = {}
    for i in range(monsters):
        o = base + i * size
        out[struct.unpack_from('<I', b, o)[0]] = struct.unpack_from('<I', b, o + 112)[0]
    return out


def script_sprites(path: Path | None) -> dict[int, set[int]]:
    """guion -> sprites que pide su comando 11 (cambiar sprite del monstruo), de scripts.dat (FSC1)."""
    if not path or not path.exists():
        return {}
    b = path.read_bytes()
    _, ns, ne, nc, _ = struct.unpack_from('<4sIIII', b, 0)
    so, eo = 20, 20 + ns * 12
    co = eo + ne * 24
    out: dict[int, set[int]] = {}
    for i in range(ns):
        sid, first, count = struct.unpack_from('<III', b, so + i * 12)
        for e in range(first, first + count):
            _, _, ncmd, fc = struct.unpack_from('<BBHI', b, eo + e * 24)
            for c in range(fc, fc + ncmd):
                cid, _, a0, a1 = struct.unpack_from('<HHii', b, co + c * 20)
                if cid == 11 and a1 > 0:
                    out.setdefault(sid, set()).add(a1)
    return out


def needed(missions: Path, battle: Path, worlds: set[int] | None,
           scripts: Path | None = None) -> tuple[set[int], set[int]]:
    b, counts, off = read_missions(missions)
    sprite_of = sprites_by_monster(battle)
    by_script = script_sprites(scripts)
    sprites, bgs = set(), set()
    for w in range(counts[0]):
        wid, = struct.unpack_from('<I', b, off[0] + w * NODE)
        if worlds and wid not in worlds:
            continue
        a_first, a_count = struct.unpack_from('<II', b, off[0] + w * NODE + 44)
        for a in range(a_first, a_first + a_count):
            d_first, d_count = struct.unpack_from('<II', b, off[1] + a * NODE + 44)
            for d in range(d_first, d_first + d_count):
                m_first, m_count, dbg = struct.unpack_from('<III', b, off[2] + d * NODE + 44)
                bgs.add(dbg)
                for m in range(m_first, m_first + m_count):
                    first_wave, waves, _, mbg = struct.unpack_from('<IHHI', b, off[3] + m * MISSION + 52)
                    bgs.add(mbg)
                    for wv in range(first_wave, first_wave + waves):
                        wbg, first_lot, lot_count = struct.unpack_from('<IIH', b, off[4] + wv * WAVE)
                        script, = struct.unpack_from('<I', b, off[4] + wv * WAVE + 12)
                        sprites |= by_script.get(script, set())
                        bgs.add(wbg)
                        for lot in range(first_lot, first_lot + lot_count):
                            group, = struct.unpack_from('<I', b, off[5] + lot * LOT)
                            first_slot, slot_count, reserves = struct.unpack_from('<IHH', b, off[6] + group * GROUP)
                            # presentes y luego los refuerzos (tipo 87), cada uno con un registro de datos detrás
                            for s in list(range(first_slot, first_slot + slot_count)) + \
                                    list(range(first_slot + slot_count, first_slot + slot_count + 2 * reserves, 2)):
                                monster, = struct.unpack_from('<I', b, off[7] + s * SLOT)
                                if monster in sprite_of:
                                    sprites.add(sprite_of[monster])
    bgs.discard(0)
    return sprites, bgs


def sources(folder: Path) -> dict[int, tuple[Path, int, int]]:
    """id -> (archivo, offset, tamaño) de .fbu sueltos y de paquetes .pak."""
    out = {}
    for pak in sorted(folder.glob('*.pak')):
        with pak.open('rb') as f:
            magic, count = struct.unpack('<4sI8x', f.read(16))
            if magic != b'FPK1':
                continue
            for _ in range(count):
                rid, offset, size = struct.unpack('<III', f.read(12))
                out.setdefault(rid, (pak, offset, size))
    for loose in folder.glob('*.fbu'):
        if loose.stem.isdigit():
            out[int(loose.stem)] = (loose, 0, loose.stat().st_size)
    return out


def write_packs(items: list[tuple[int, tuple[Path, int, int]]], out: Path, prefix: str, max_bytes: int) -> int:
    out.mkdir(parents=True, exist_ok=True)
    packs, current, size = [], [], 0
    for rid, src in sorted(items):
        if current and size + src[2] + 16 > max_bytes:
            packs.append(current)
            current, size = [], 0
        current.append((rid, src))
        size += src[2] + 16 + 12
    if current:
        packs.append(current)
    for n, pack in enumerate(packs):
        header = 16 + 12 * len(pack)
        offset = (header + 15) & ~15
        index, blobs = [], []
        for rid, (path, start, length) in pack:
            with path.open('rb') as f:
                f.seek(start)
                data = f.read(length)
            index.append(struct.pack('<III', rid, offset, len(data)))
            pad = (-len(data)) % 16
            blobs.append(data + b'\0' * pad)
            offset += len(data) + pad
        body = struct.pack('<4sI8x', b'FPK1', len(pack)) + b''.join(index)
        body += b'\0' * (((header + 15) & ~15) - header)
        (out / f'{prefix}_{n:02d}.pak').write_bytes(body + b''.join(blobs))
    return len(packs)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('missions', type=Path)
    ap.add_argument('battle', type=Path)
    ap.add_argument('monsters', type=Path)
    ap.add_argument('bgs', type=Path)
    ap.add_argument('out', type=Path)
    ap.add_argument('--worlds', default='')
    ap.add_argument('--max-mb', type=float, default=24)
    ap.add_argument('--scripts', type=Path, default=None, help='scripts.dat: suma los sprites que piden los guiones')
    args = ap.parse_args()
    worlds = {int(w) for w in args.worlds.split(',') if w.strip()} or None
    sprites, bgs = needed(args.missions, args.battle, worlds, args.scripts)
    mon_src, bg_src = sources(args.monsters), sources(args.bgs)
    mons = [(i, mon_src[i]) for i in sprites if i in mon_src]
    backs = [(i, bg_src[i]) for i in bgs if i in bg_src]
    limit = int(args.max_mb * 1024 * 1024)
    n_mon = write_packs(mons, args.out / 'monsters', 'monsters', limit)
    n_bg = write_packs(backs, args.out / 'bgs', 'bgs', limit)
    print(f'monstruos: {len(mons)}/{len(sprites)} en {n_mon} paquetes · fondos: {len(backs)}/{len(bgs)} en {n_bg} paquetes'
          f' -> {args.out}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
