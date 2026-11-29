"""Nombres reales de los campos ofuscados del juego, leídos del binario original (libgame.so, ARM64).

Cada tabla del servidor tiene un `<Tabla>Response::readParam(...)` que compara la clave con cada token
(strcmp) y salta a un bloque que llama al setter del maestro (`MonsterPartsMst::setCoreFlg`, ...). Este
script desensambla esa función con llvm-objdump y empareja token -> setter.

Uso:
  python tools/token_names.py libgame.so MonsterPartsMst            # una tabla
  python tools/token_names.py libgame.so all > token_names.json     # todas
"""
from __future__ import annotations

import json
import re
import subprocess
import sys
from pathlib import Path

# clases base cuyos setters escriben los campos heredados
BASES: dict[str, tuple[str, ...]] = {}
BASE_BY_SUFFIX = (('SkillMst', 'SkillMstBase'), ('AbilityMst', 'SkillMstBase'), ('MagicMst', 'SkillMstBase'),
                  ('LimitBurstMst', 'SkillMstBase'), ('UnitMst', 'UnitMstBase'), ('ItemMst', 'ItemMstBase'))
INSN = re.compile(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*)$')


def symbols(lib: Path) -> list[tuple[int, str]]:
    out = subprocess.run(['nm', '-D', '--defined-only', '-C', str(lib)], capture_output=True, text=True).stdout
    rows = []
    for line in out.splitlines():
        parts = line.split(' ', 2)
        if len(parts) == 3 and parts[1] in 'TtWw':
            rows.append((int(parts[0], 16), parts[2]))
    rows.sort()
    return rows


def c_string(blob: bytes, addr: int) -> str:
    end = blob.index(b'\0', addr)
    return blob[addr:end].decode('latin-1')


def disasm(lib: Path, start: int, stop: int) -> list[tuple[int, str, str]]:
    dis = subprocess.run(['llvm-objdump', '-d', '-C', '--no-show-raw-insn', f'--start-address={start:#x}',
                          f'--stop-address={stop:#x}', str(lib)], capture_output=True, text=True).stdout
    insns = []
    for line in dis.splitlines():
        m = INSN.match(line)
        if m:
            insns.append((int(m.group(1), 16), m.group(2), m.group(3)))
    return insns


STORE = re.compile(r'^\w+, \[(x\d+)(?:, #(-?0x[0-9a-f]+|-?\d+))?\]')


def first_store_offset(blob: bytes, addr: int) -> int | None:
    """Decodifica las primeras instrucciones de un setter: STR/STRB/STRH/STUR en [x0, #imm] o ADD x0, x0, #imm."""
    for k in range(8):
        w = int.from_bytes(blob[addr + 4 * k: addr + 4 * k + 4], 'little')
        rn = (w >> 5) & 31
        top = w & 0xFFC00000
        if rn == 0 and top in (0x39000000, 0x79000000, 0xB9000000, 0xF9000000, 0xBD000000, 0xFD000000):
            scale = {0x39000000: 1, 0x79000000: 2, 0xB9000000: 4, 0xF9000000: 8, 0xBD000000: 4, 0xFD000000: 8}[top]
            return ((w >> 10) & 0xFFF) * scale
        if rn == 0 and (w & 0x3FE00C00) == 0x38000000:      # STUR*: imm9 sin escalar
            imm = (w >> 12) & 0x1FF
            return imm - 512 if imm & 0x100 else imm
        if (w & 0xFF8003FF) == 0x91000000:                   # ADD x0, x0, #imm (sh=0)
            return (w >> 10) & 0xFFF
        if (w & 0xFC000000) in (0x14000000, 0x94000000) or w == 0xD65F03C0:   # b / bl / ret
            return None
    return None


def setter_offsets(blob: bytes, syms: list[tuple[int, str]], cls: str) -> dict[int, str]:
    """Desplazamiento del campo -> nombre, según el cuerpo de cada `cls::setX`."""
    out: dict[int, str] = {}
    for addr, name in syms:
        if name.startswith(cls + '::set'):
            off = first_store_offset(blob, addr)
            if off is not None:
                out.setdefault(off, name.split('::')[1].split('(')[0][3:])
    return out


def read_param(lib: Path, blob: bytes, syms: list[tuple[int, str]], start: int, cls: str) -> dict[str, str]:
    nxt = next(a for a, _ in syms if a > start)
    insns = disasm(lib, start, nxt)
    offsets = setter_offsets(blob, syms, cls)
    for base in BASES.get(cls, ()) + tuple(b for suffix, b in BASE_BY_SUFFIX if cls.endswith(suffix)):
        for off, name in setter_offsets(blob, syms, base).items():
            offsets.setdefault(off, name)
    index = {a: i for i, (a, _, _) in enumerate(insns)}
    regs: dict[str, int] = {}
    pending: str | None = None
    compares: list[tuple[str, int]] = []
    for addr, op, args in insns:
        if op == 'adrp':
            r, val = args.split(',')[0], int(args.split(',')[1].split()[0], 16)
            regs[r] = val
        elif op == 'add' and args.count(',') == 2 and '#' in args:
            dst, src, imm = [a.strip() for a in args.split(',')]
            if src in regs:
                regs[dst] = regs[src] + int(imm.split()[0].lstrip('#'), 0)
        elif op == 'bl' and '<strcmp' in args:
            pending = c_string(blob, regs['x1']) if 'x1' in regs else None
        elif op in ('cbz', 'cbnz') and pending is not None:
            target = int(args.split(',')[1].split()[0], 16)
            if op == 'cbz':
                compares.append((pending, target))
            else:   # cbnz: la coincidencia sigue en la instrucción siguiente
                compares.append((pending, addr + 4))
            pending = None
    names = {}
    for token, target in compares:
        i = index.get(target)
        if i is None:
            continue
        setter = '?'
        obj = None
        for _, op, args in insns[i:i + 60]:
            if op == 'ldr' and args.endswith('[x19, #0x28]'):
                obj = args.split(',')[0]
            if op == 'bl':
                m = re.search(r'<([^>]*::set[A-Za-z0-9_]*)', args)
                if m:
                    setter = m.group(1).split('::')[-1][3:]
                    break
            m = STORE.match(args)
            if op.startswith('st') and m and obj and m.group(1) == obj:
                off = int(m.group(2) or '0', 0)
                setter = offsets.get(off, f'+{off:#x}')
                break
            if op == 'add' and obj and args.startswith(f'x0, {obj}, #'):
                off = int(args.split('#')[1].split()[0], 0)
                setter = offsets.get(off, f'+{off:#x}')
                break
            if op == 'b' or op == 'ret' or op.startswith('tb'):
                break
        names[token] = setter
    return names


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    lib, table = Path(sys.argv[1]), sys.argv[2]
    blob = lib.read_bytes()
    syms = symbols(lib)
    targets = [(a, n) for a, n in syms if n.endswith('Response::readParam(int, int, char const*, char const*, bool)')]
    out = {}
    for addr, name in targets:
        cls = name.split('Response::')[0]
        if table != 'all' and cls != table:
            continue
        out[cls] = read_param(lib, blob, syms, addr, cls)
    json.dump(out, sys.stdout, ensure_ascii=False, indent=1)
    print()
    return 0


if __name__ == '__main__':
    sys.exit(main())
