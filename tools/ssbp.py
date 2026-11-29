"""Lector de .ssbp (SpriteStudio 5, versión 1 de los datos binarios, la que usa FFBE para los efectos de mapa).

Estructuras (little endian, desplazamientos desde el inicio del archivo):
  ProjectData: 'SSPB', i32 versión, i32 flags, i32 imageBaseDir, i32 cells, i32 animePacks, s16 nCells, s16 nPacks
  Cell (20 B): i32 nombre, i32 cellMap, s16 índice en el mapa, s16 x, s16 y, u16 ancho, u16 alto, s16 reservado
  CellMap: i32 nombre, i32 imagen, s16 índice, ...
  AnimePackData (16 B): i32 nombre, i32 partes, i32 animaciones, s16 nPartes, s16 nAnimaciones
  PartData (20 B): i32 nombre, s16 índice, s16 padre, s16 tipo (0 nulo, 1 normal, 3 instancia), s16 bounds,
                   s16 mezcla (0 mezcla, 1 multiplicar, 2 sumar, 3 restar), s16 reservado, i32 refname
  AnimationData (24 B): i32 nombre, i32 iniciales, i32 cuadros, i32 userData, i32 labels, s16 nCuadros, s16 fps
  Inicial por parte (80 B): s16 índice, s16, u32 flags, s16 celda, s16 x, s16 y, s16 z, u16 opacidad, s16,
                   15 float: anclaX, anclaY, rotX, rotY, rotZ, escX, escY, tamX, tamY, uvX, uvY, uvRot, uvEscX, uvEscY, radio
  Cuadro: i32 por cuadro → bloque de s16: por parte s16 índice, u32 flags y los valores que marcan los flags
  (en el orden de SS5Player::setFrame; posiciones s16, el resto float, opacidad u16, instancias s32).
"""
from __future__ import annotations

import struct

F_INVISIBLE, F_FLIP_H, F_FLIP_V, F_CELL = 1, 2, 4, 8
F_POSX, F_POSY, F_POSZ, F_ANCX, F_ANCY = 1 << 4, 1 << 5, 1 << 6, 1 << 7, 1 << 8
F_ROTX, F_ROTY, F_ROTZ, F_SCX, F_SCY, F_OPA = 1 << 9, 1 << 10, 1 << 11, 1 << 12, 1 << 13, 1 << 14
F_COLOR, F_VERTEX, F_SIZEX, F_SIZEY = 1 << 15, 1 << 16, 1 << 17, 1 << 18
F_UVX, F_UVY, F_UVROT, F_UVSX, F_UVSY, F_RADIUS = 1 << 19, 1 << 20, 1 << 21, 1 << 22, 1 << 23, 1 << 24
F_I_KEY, F_I_START, F_I_END, F_I_SPEED, F_I_LOOP, F_I_LOOPFLG = 1 << 25, 1 << 26, 1 << 27, 1 << 28, 1 << 29, 1 << 30


class Reader:
    def __init__(self, d: bytes, o: int):
        self.d, self.o = d, o

    def s16(self):
        v = struct.unpack_from('<h', self.d, self.o)[0]; self.o += 2; return v

    def u16(self):
        v = struct.unpack_from('<H', self.d, self.o)[0]; self.o += 2; return v

    def s32(self):
        v = struct.unpack_from('<i', self.d, self.o)[0]; self.o += 4; return v

    def u32(self):
        v = struct.unpack_from('<I', self.d, self.o)[0]; self.o += 4; return v

    def f32(self):
        v = struct.unpack_from('<f', self.d, self.o)[0]; self.o += 4; return v


class Ssbp:
    def __init__(self, data: bytes):
        self.d = d = data
        assert d[:4] == b'SSPB', 'no es SSBP'
        self.version = self.i32(4)
        cells, packs, ncell, npack = self.i32(16), self.i32(20), self.i16(24), self.i16(26)
        self.cells = []
        for k in range(ncell):
            o = cells + 20 * k
            cm = self.i32(o + 4)
            self.cells.append({'name': self.cstr(self.i32(o)), 'map': self.cstr(self.i32(cm)),
                               'image': self.cstr(self.i32(cm + 4)), 'mapindex': self.i16(cm + 8),
                               'x': self.i16(o + 10), 'y': self.i16(o + 12),
                               'w': struct.unpack_from('<H', d, o + 14)[0], 'h': struct.unpack_from('<H', d, o + 16)[0]})
        self.packs = {}
        for k in range(npack):
            o = packs + 16 * k
            name = self.cstr(self.i32(o))
            po, ao, np_, na = self.i32(o + 4), self.i32(o + 8), self.i16(o + 12), self.i16(o + 14)
            parts = []
            for p in range(np_):
                q = po + 20 * p
                parts.append({'name': self.cstr(self.i32(q)), 'index': self.i16(q + 4), 'parent': self.i16(q + 6),
                              'type': self.i16(q + 8), 'bounds': self.i16(q + 10), 'blend': self.i16(q + 12),
                              'ref': self.cstr(self.i32(q + 16))})
            anims = {}
            for a in range(na):
                q = ao + 24 * a
                anims[self.cstr(self.i32(q))] = {'init': self.i32(q + 4), 'frames': self.i32(q + 8),
                                                 'nframes': self.i16(q + 20), 'fps': self.i16(q + 22)}
            self.packs[name] = {'parts': parts, 'anims': anims}

    def i32(self, o):
        return struct.unpack_from('<i', self.d, o)[0]

    def i16(self, o):
        return struct.unpack_from('<h', self.d, o)[0]

    def cstr(self, o):
        if o <= 0:
            return ''
        return self.d[o:self.d.index(b'\0', o)].decode('latin1')

    def initial(self, pack: str, anim: str) -> list[dict]:
        p = self.packs[pack]
        a = p['anims'][anim]
        out = []
        for k in range(len(p['parts'])):
            r = Reader(self.d, a['init'] + 80 * k)
            st = {'index': r.s16()}
            r.s16()
            st['flags'] = r.u32()
            st['cell'] = r.s16()
            st['x'], st['y'], st['z'] = r.s16(), r.s16(), r.s16()
            st['opacity'] = r.u16()
            r.s16()
            for f in ('ax', 'ay', 'rx', 'ry', 'rz', 'sx', 'sy', 'w', 'h', 'uvx', 'uvy', 'uvr', 'uvsx', 'uvsy', 'radius'):
                st[f] = r.f32()
            st.update({'ikey': 0, 'istart': 0, 'iend': 0, 'ispeed': 1.0, 'iloop': 0, 'iloopflg': 0,
                       'color': None, 'vertex': None})
            out.append(st)
        return out

    def frame(self, pack: str, anim: str, n: int, init: list[dict] | None = None) -> list[dict]:
        """Estado de todas las partes en el cuadro n, en orden de dibujo."""
        p = self.packs[pack]
        a = p['anims'][anim]
        init = init or self.initial(pack, anim)
        r = Reader(self.d, self.i32(a['frames'] + 4 * n))
        out = []
        for _ in range(len(p['parts'])):
            idx = r.s16()
            fl = r.u32()
            b = dict(init[idx])
            b['index'], b['flags'] = idx, fl
            if fl & F_CELL: b['cell'] = r.s16()
            if fl & F_POSX: b['x'] = r.s16()
            if fl & F_POSY: b['y'] = r.s16()
            if fl & F_POSZ: b['z'] = r.s16()
            for bit, key in ((F_ANCX, 'ax'), (F_ANCY, 'ay'), (F_ROTX, 'rx'), (F_ROTY, 'ry'), (F_ROTZ, 'rz'),
                             (F_SCX, 'sx'), (F_SCY, 'sy')):
                if fl & bit: b[key] = r.f32()
            if fl & F_OPA: b['opacity'] = r.u16()
            for bit, key in ((F_SIZEX, 'w'), (F_SIZEY, 'h'), (F_UVX, 'uvx'), (F_UVY, 'uvy'), (F_UVROT, 'uvr'),
                             (F_UVSX, 'uvsx'), (F_UVSY, 'uvsy'), (F_RADIUS, 'radius')):
                if fl & bit: b[key] = r.f32()
            # instancia (bits 25..30): s16 cuadro clave, inicio, fin; float velocidad; s16 vueltas, flags de vuelta
            if fl & F_I_KEY: b['ikey'] = r.s16()
            if fl & F_I_START: b['istart'] = r.s16()
            if fl & F_I_END: b['iend'] = r.s16()
            if fl & F_I_SPEED: b['ispeed'] = r.f32()
            if fl & F_I_LOOP: b['iloop'] = r.s16()
            if fl & F_I_LOOPFLG: b['iloopflg'] = r.s16()
            if fl & F_VERTEX:
                vf = r.u16()
                b['vertex'] = [(r.s16(), r.s16()) if vf & (1 << c) else (0, 0) for c in range(4)]
            if fl & F_COLOR:
                tf = r.u16()
                func, cf = tf & 0xff, tf >> 8
                cols = []
                if cf & 0x10:
                    rate = r.f32(); rg = r.u16(); ba = r.u16()
                    cols = [(rate, rg & 0xff, rg >> 8, ba & 0xff, ba >> 8)] * 4
                else:
                    for c in range(4):
                        if cf & (1 << c):
                            rate = r.f32(); rg = r.u16(); ba = r.u16()
                            cols.append((rate, rg & 0xff, rg >> 8, ba & 0xff, ba >> 8))
                        else:
                            cols.append(None)
                b['color'] = (func, cols)
            out.append(b)
        self._last_end = r.o
        return out
