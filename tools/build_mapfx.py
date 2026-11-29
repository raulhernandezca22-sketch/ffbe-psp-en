"""Efectos de mapa SpriteStudio (comando 0x55 de los guiones de mapa) → archivos para la PSP.

Uso: python3 build_mapfx.py <carpeta con los .ssbp y sus .png> <carpeta de salida> <carpeta con .fmp> [...]
     Busca en los guiones de los .fmp (que llevan los guiones tal cual) los comandos 0x55 y convierte cada
     animación que usan.  Los .ssbp/.png salen de native/common_lang/sd/mapEffect/*.cpk (la Ver más alta).

Por cada animación pedida sale <ssbp sin extensión>__<paquete>.fxa (la animación y las instancias que usa)
y <ssbp sin extensión>__<paquete>.fmp (sus celdas en hojas de 512, como las imágenes de los mapas).

Cómo dibuja el juego (libgame.so, ss::Player del SS5Player de cocos2d-x que trae FFBE):
  * posiciones s16 / 10, rotación Z en grados (antihoraria con y hacia arriba), escala, opacidad 0..255 ya
    heredada (el conversor la guarda multiplicada en cada parte);
  * ancla: Sprite::setAnchorPoint(ancla x, 1 − ancla y) (setPartsParentage), o sea 0 = arriba;
  * las partes cuelgan del punto de su padre (matriz del padre × T(x, y) × R × S), sin el desplazamiento
    del contenido del padre;
  * volteo H/V = volteo de la textura; deformación de vértices: suma a las esquinas (sin dividir);
  * color de parte (bit 15): mezcla (func 0) o multiplicación (func 1); en todo lo que usa la PSP la tasa
    es 1.0 y el color es el mismo en las 4 esquinas (se comprueba);
  * instancias (tipo 3): otra animación del mismo .ssbp con su clave, inicio, fin, velocidad, vueltas y
    flags de vuelta (1 infinito, 2 al revés, 4 ida y vuelta, 8 independiente).

Formato .fxa (little endian, alineado a 4):
  'FXA1', u32 n.º animaciones (la 0 es la pedida), luego n × {u16 cuadros, u16 fps, u32 tabla}
  tabla: u32 por cuadro → {u16 n.º elementos, u16 0, elementos}
  cuadro de textura (kind 0, 60 B): u8 0, u8 mezcla (0 normal, 1 multiplicar, 2 sumar, 3 restar),
      u8 hoja, u8 modo de color (0 nada, 1 mezcla, 2 multiplicación), u32 color RGBA, u8 opacidad, 3 × 0,
      8 float esquinas (arriba izq., arriba der., abajo izq., abajo der.; y hacia arriba),
      4 float u0 v0 u1 v1 (texeles de la hoja, ya volteados)
  instancia (kind 1, 44 B): u8 1, u8 opacidad, u16 animación, 6 float matriz (a b c d tx ty),
      s16 clave, inicio, fin, vueltas, flags, 0, float velocidad
"""
from __future__ import annotations

import math
import re
import struct
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_maps import IMG_REC, MAGIC, align  # noqa: E402
from convert_units import pow2, quantize_page, swizzle8  # noqa: E402
import ssbp  # noqa: E402

PAGE = 512
PAD = 2


def mat_mul(a, b):
    # (a b c d tx ty): x' = a x + c y + tx ; y' = b x + d y + ty
    return (a[0] * b[0] + a[2] * b[1], a[1] * b[0] + a[3] * b[1],
            a[0] * b[2] + a[2] * b[3], a[1] * b[2] + a[3] * b[3],
            a[0] * b[4] + a[2] * b[5] + a[4], a[1] * b[4] + a[3] * b[5] + a[5])


def local(st):
    r = math.radians(st['rz'])
    c, s = math.cos(r), math.sin(r)
    return (c * st['sx'], s * st['sx'], -s * st['sy'], c * st['sy'], st['x'] / 10.0, st['y'] / 10.0)


def apply(m, x, y):
    return m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]


class Builder:
    def __init__(self, s: ssbp.Ssbp, src: Path):
        self.s, self.src = s, src
        self.anims: list[str] = []
        self.index: dict[str, int] = {}
        self.cells: set[int] = set()

    def anim_id(self, name: str) -> int:
        if name not in self.index:
            self.index[name] = len(self.anims)
            self.anims.append(name)
        return self.index[name]

    def collect(self, root: str):
        todo = [root]
        self.anim_id(root)
        while todo:
            name = todo.pop()
            pk, an = name.split('/')
            pp = self.s.packs[pk]
            for prt in pp['parts']:
                if prt['type'] == 3:
                    ref = prt['ref'] if '/' in prt['ref'] else prt['ref'] + '/anime'
                    if ref not in self.index:
                        self.anim_id(ref)
                        todo.append(ref)
            for f in range(pp['anims'][an]['nframes']):
                for b in self.s.frame(pk, an, f):
                    if prt_type(pp, b) == 1 and b['cell'] >= 0 and not (b['flags'] & 1):
                        self.cells.add(b['cell'])

    def pack_cells(self):
        """Celdas a la mitad (o menos, si no caben en 512) en hojas de 512 × 512 por estantes."""
        imgs = {}
        pieces = []
        for c in sorted(self.cells):
            cell = self.s.cells[c]
            if cell['image'] not in imgs:
                imgs[cell['image']] = Image.open(self.src / cell['image']).convert('RGBA')
            im = imgs[cell['image']].crop((cell['x'], cell['y'], cell['x'] + cell['w'], cell['y'] + cell['h']))
            k = 0.5
            while max(cell['w'], cell['h']) * k > PAGE - 2 * PAD:
                k /= 2
            w, h = max(1, round(cell['w'] * k)), max(1, round(cell['h'] * k))
            im = im.convert('RGBa').resize((w, h), Image.Resampling.LANCZOS).convert('RGBA')
            pieces.append((c, im))
        pieces.sort(key=lambda p: -p[1].height)
        pages = []           # [imagen, x, y, alto del estante]
        self.place = {}
        for c, im in pieces:
            w, h = im.width + 2 * PAD, im.height + 2 * PAD
            for pi, pg in enumerate(pages):
                if pg[1] + w > PAGE:
                    pg[1], pg[2], pg[3] = 0, pg[2] + pg[3], 0
                if pg[1] + w <= PAGE and pg[2] + h <= PAGE:
                    break
            else:
                pages.append([Image.new('RGBA', (PAGE, PAGE), (0, 0, 0, 0)), 0, 0, 0])
                pi, pg = len(pages) - 1, pages[-1]
            x, y = pg[1] + PAD, pg[2] + PAD
            # borde repetido: el filtro bilineal no mezcla con lo de al lado
            ext = Image.new('RGBA', (w, h))
            ext.paste(im.resize((w, h), Image.Resampling.NEAREST), (0, 0))
            ext.paste(im, (PAD, PAD))
            pg[0].paste(ext, (x - PAD, y - PAD))
            self.place[c] = (pi, x, y, x + im.width, y + im.height)
            pg[1] += w
            pg[3] = max(pg[3], h)
        self.pages = [pg[0].crop((0, 0, PAGE, min(PAGE, pg[2] + pg[3]))) for pg in pages]

    def frame_items(self, name: str, f: int) -> bytes:
        pk, an = name.split('/')
        pp = self.s.packs[pk]
        states = self.s.frame(pk, an, f)
        byidx = {b['index']: b for b in states}
        mats = {}

        def world(i):
            if i not in mats:
                b = byidx[i]
                p = pp['parts'][i]['parent']
                m = local(b)
                mats[i] = mat_mul(world(p), m) if p >= 0 else m
            return mats[i]

        out = bytearray()
        n = 0
        for b in states:
            prt = pp['parts'][b['index']]
            if b['flags'] & 1:                 # invisible
                continue
            op = max(0, min(255, b['opacity']))
            if prt['type'] == 3:
                ref = prt['ref'] if '/' in prt['ref'] else prt['ref'] + '/anime'
                out += struct.pack('<BBH6f6hf', 1, op, self.index[ref], *world(b['index']),
                                   b['ikey'], b['istart'], b['iend'], b['iloop'], b['iloopflg'], 0, b['ispeed'])
                n += 1
                continue
            if prt['type'] != 1 or b['cell'] < 0 or b['cell'] not in self.place:
                continue
            m = world(b['index'])
            w, h = b['w'], b['h']
            ax, ay = b['ax'], 1.0 - b['ay']
            x0, x1 = -ax * w, (1 - ax) * w
            y0, y1 = -ay * h, (1 - ay) * h
            corners = [(x0, y1), (x1, y1), (x0, y0), (x1, y0)]     # arriba izq., arriba der., abajo izq., abajo der.
            if b['vertex']:
                corners = [(cx + vx, cy + vy) for (cx, cy), (vx, vy) in zip(corners, b['vertex'])]
            xy = []
            for cx, cy in corners:
                xy += apply(m, cx, cy)
            pi, u0, v0, u1, v1 = self.place[b['cell']]
            if b['flags'] & 2:
                u0, u1 = u1, u0
            if b['flags'] & 4:
                v0, v1 = v1, v0
            cmode, col = 0, 0xffffffff
            if b['color']:
                func, cols = b['color']
                c = cols[0] or (1.0, 255, 255, 255, 255)
                cmode = {0: 1, 1: 2}.get(func, 0)
                col = c[1] | c[2] << 8 | c[3] << 16 | 0xff << 24
            blend = prt['blend'] if 0 <= prt['blend'] <= 3 else 0
            out += struct.pack('<BBBBIB3x8f4f', 0, blend, pi, cmode, col, op, *xy, u0, v0, u1, v1)
            n += 1
        return struct.pack('<HH', n, 0) + bytes(out)

    def write(self, out_fxa: Path, out_fmp: Path):
        blob = bytearray(b'FXA1' + struct.pack('<I', len(self.anims)))
        heads = len(blob)
        blob += b'\0' * (8 * len(self.anims))
        for k, name in enumerate(self.anims):
            pk, an = name.split('/')
            a = self.s.packs[pk]['anims'][an]
            nf = a['nframes']
            table = len(blob)
            blob += b'\0' * (4 * nf)
            seen = {}
            for f in range(nf):
                data = self.frame_items(name, f)
                if data not in seen:
                    seen[data] = len(blob)
                    blob += data
                struct.pack_into('<I', blob, table + 4 * f, seen[data])
            struct.pack_into('<HHI', blob, heads + 8 * k, nf, a['fps'], table)
        out_fxa.write_bytes(blob)
        write_pages(self.pages, out_fmp)
        return len(blob)


def prt_type(pp, b):
    return pp['parts'][b['index']]['type']


def write_pages(pages: list, out_path: Path):
    """.fmp sin submapas (como maps/emote.fmp): solo las hojas."""
    recs = []
    for pg in pages:
        tw, th = pow2(pg.width, 16), pow2(pg.height, 8)
        canvas = Image.new('RGBA', (tw, th), (0, 0, 0, 0))
        canvas.paste(pg, (0, 0))
        pal, idx = quantize_page(canvas)
        recs.append((tw, th, pg.width, pg.height, pal, swizzle8(idx, tw, th)))
    blob = bytearray(64)
    table = len(blob)
    blob += b'\0' * (IMG_REC * len(recs))
    align(blob)
    for k, (tw, th, w, h, pal, pix) in enumerate(recs):
        pal_off = len(blob)
        blob += pal
        align(blob)
        pix_off = len(blob)
        blob += pix
        align(blob)
        struct.pack_into('<HHHHIIHHI', blob, table + IMG_REC * k, tw, th, w, h, pal_off, pix_off, 0, 0xffff, 0)
    end = len(blob)
    struct.pack_into('<4sIIIIIIIIII', blob, 0, MAGIC, 0, len(recs), 0, table, end, end, 0, end, 0, 64)
    out_path.write_bytes(blob)


def scan_fmps(dirs: list[Path]) -> list[tuple[str, str]]:
    """(ssbp, "paquete/anim") de todos los 0x55 de los guiones: op 0x55, u16 largo, int id, string .ssbp,
    string paquete, string "paquete/anim&..." (strings: u16 largo big endian + bytes)."""
    pat = re.compile(rb'\x55(..)(....)\x00(.)([A-Za-z0-9_]+\.ssbp)', re.S)
    found = set()
    for d in dirs:
        for f in sorted(d.glob('*.fmp')):
            b = f.read_bytes()
            if b[:4] == b'FZL1':            # .fmp comprimido (fmp_link zip): los guiones van dentro
                import zlib
                b = zlib.decompress(b[8:])
            for m in pat.finditer(b):
                o = m.end()
                try:
                    n = int.from_bytes(b[o:o + 2], 'big'); o += 2 + n
                    n = int.from_bytes(b[o:o + 2], 'big'); anims = b[o + 2:o + 2 + n].decode('ascii')
                except (UnicodeDecodeError, IndexError):
                    continue
                for a in anims.split('&'):
                    if '/' in a:
                        found.add((m.group(4).decode(), a))
    return sorted(found)


def main() -> int:
    src, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    cache = {}
    total = 0
    for fn, an in scan_fmps([Path(p) for p in sys.argv[3:]]):
        if not (src / fn).exists():
            print('falta', fn)
            continue
        s = cache.get(fn) or cache.setdefault(fn, ssbp.Ssbp((src / fn).read_bytes()))
        b = Builder(s, src)
        b.collect(an)
        b.pack_cells()
        stem = fn[:-5] + '__' + an.split('/')[0]
        n = b.write(out / (stem + '.fxa'), out / (stem + '.fmp'))
        sz = (out / (stem + '.fmp')).stat().st_size
        total += n + sz
        print(f'{stem}: {len(b.anims)} anim., {len(b.cells)} celdas, {len(b.pages)} hojas, {n} + {sz} B')
    print('total', total)
    return 0


if __name__ == '__main__':
    sys.exit(main())
