#!/usr/bin/env python3
"""Lector de efectos BISHAMON (.bmb, 'IBMB') de FFBE — en estudio (25 nov 2026).

Uso:
  python3 bmb.py ARCHIVO.bmb        árbol de nodos y texturas
  python3 bmb.py --scan CARPETA     cuenta tipos de nodo en todos los .bmb

Formato (de ml::bm::bmb::* en libgame.so; todo little-endian):
  0x00 'IBMB'   0x04 u32 0x01030101 (IsValidateData)   0x09 bit0 = ya inicializado (punteros resueltos)
  0x10 n texturas  0x14 n modelos  0x18 n texturas de modelo  0x1c n bmsln
  0x20/0x24/0x28/0x2c tabla de nombres (texturas/modelos/tex. modelo/bmsln): offset en la zona de datos;
       cada entrada u64 = offset de cadena en la zona de cadenas
  0x30..0x3c rutas (offset en la zona de cadenas)   0x40 datos de usuario (zona de datos)
  0x44 RootAdvancedFrame  0x48 TotalLifeTime  0x4c FullZSort  0x4d PrioritySort  0x4e Ver15  0x4f Ver16
  0x50 RootLife  0x58 inicio de la zona de cadenas  0x5c inicio de la zona de datos
  0x60 nodo raíz (NodeHeader)
NodeHeader: +0 u32 tipo (0..17), +4 s32 tamaño del nodo, +8 u32 hijos, +0x18 tabla de hijos;
  los hijos van uno tras otro después del nodo (ChildNodeMapping::Execute, 0x289e7a8).
  Campos u64 que son offsets (-1 = ninguno): 'S' = zona de cadenas, 'D' = zona de datos (curvas).
"""
import collections
import struct
import sys
from pathlib import Path

# offsets de cadenas por tipo de nodo (ChildNodeMapping::Execute)
SFIELDS = {0: [0x20, 0x28, 0x30], 1: [0x20, 0x28, 0x30], 8: [0x20, 0x28, 0x30], 15: [0x20, 0x28, 0x30],
           16: [0x20, 0x28, 0x30], 17: [0x20, 0x28, 0x30],
           2: [0x20, 0x28, 0x30, 0x38, 0x40, 0x48, 0x50], 3: [0x20, 0x28, 0x30, 0x38, 0x40, 0x48, 0x50],
           4: [0x20, 0x28, 0x30, 0x38, 0x40], 5: [0x20, 0x28, 0x30, 0x38, 0x40, 0x48, 0x50],
           6: [0x20, 0x28, 0x30, 0x38, 0x40, 0x48, 0x50, 0x58, 0x60], 7: [0x20, 0x28, 0x30, 0x38, 0x40, 0x48, 0x50],
           9: [0x20], 10: [0x20], 11: [0x20], 12: [0x20], 13: [0x20], 14: [0x20]}
NONE = 0xffffffffffffffff


class Bmb:
    def __init__(self, data: bytes):
        if data[:4] != b'IBMB' or struct.unpack_from('<I', data, 4)[0] != 0x01030101:
            raise ValueError('no es IBMB 1.3.1.1')
        self.d = data
        self.sb, self.db = struct.unpack_from('<II', data, 0x58)
        self.total_life = struct.unpack_from('<I', data, 0x48)[0]

    def cstr(self, off):
        if off == NONE:
            return None
        e = self.d.index(b'\0', self.sb + off)
        return self.d[self.sb + off:e].decode('utf8', 'replace')

    def textures(self):
        n = struct.unpack_from('<I', self.d, 0x10)[0]
        t = struct.unpack_from('<I', self.d, 0x20)[0]
        return [self.cstr(struct.unpack_from('<Q', self.d, self.db + t + 8 * i)[0]) for i in range(n)]

    def walk(self, fn, off=0x60, depth=0):
        """Llama fn(tipo, offset, tamaño, profundidad); devuelve el tamaño del subárbol."""
        typ, size, nch = struct.unpack_from('<IiI', self.d, off)
        fn(typ, off, size, depth)
        p = off + size
        for _ in range(nch):
            p += self.walk(fn, p, depth + 1)
        return p - off


def main():
    if sys.argv[1] == '--scan':
        stats, files = collections.Counter(), collections.Counter()
        old = 0
        for f in sorted(Path(sys.argv[2]).glob('*.bmb')):
            s = collections.Counter()
            try:
                b = Bmb(f.read_bytes())
            except ValueError:
                old += 1          # 40 archivos con versión 0x51: IsValidateData los rechaza
                continue
            b.walk(lambda t, o, z, dp: s.update([t]))
            stats += s
            files.update(s.keys())
        for k in sorted(stats):
            print(f'tipo {k}: {stats[k]} nodos en {files[k]} archivos')
        print(f'{old} archivos de otra versión (no válidos para el juego)')
        return
    b = Bmb(Path(sys.argv[1]).read_bytes())
    print('texturas:', b.textures(), 'vida total:', b.total_life)

    def show(t, o, z, dp):
        ss = [b.cstr(struct.unpack_from('<Q', b.d, o + f)[0]) for f in SFIELDS.get(t, [])]
        print('  ' * dp + f'tipo {t} tamaño {z:#x} @{o:#x}', [s for s in ss if s])
    b.walk(show)


if __name__ == '__main__':
    main()
