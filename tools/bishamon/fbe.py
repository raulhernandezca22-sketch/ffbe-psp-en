"""Escribe un efecto horneado como .fbe (FBE1) para la PSP.
Cabecera 32 B: 'FBE1', u16 cuadros, u16 texturas, u32 off_nombres, u32 off_tabla, u32 tamaño, u32 cuadro más grande sin comprimir, 8 B libres.
Nombres: 48 B por textura. Tabla: por cuadro u32 offset, u32 tamaño comprimido, u32 tamaño (zlib). Cuadro: u16 n_draws, u16 0; draw: u8 mezcla, u8 flags,
u16 textura (0xffff = ninguna), u16 n_vértices, u16 0; vértices de 16 B: s16 u, v (×4096), u32 color ABGR, s16 x, y, z (×4), s16 0."""
import struct, zlib, binascii
import numpy as np
def short(name, limit=40):
    """Nombre de archivo de la PSP (cabe en 48 B): si es largo, recorte + crc32."""
    return name if len(name) <= limit else '%s_%08x' % (name[:limit - 9], binascii.crc32(name.encode()) & 0xffffffff)
GL_ONE, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_COLOR, GL_ZERO, GL_SRC_COLOR = 1, 0x302, 0x303, 0x306, 0, 0x300
def blend_code(d):
    s, t = d['blend']; eq = d['eq']
    if eq == 0x800b: return 2                       # restar (REVERSE_SUBTRACT)
    if (s, t) == (GL_SRC_ALPHA, GL_ONE): return 1
    if (s, t) == (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA): return 0
    if (s, t) in ((GL_DST_COLOR, GL_ZERO), (GL_ZERO, GL_SRC_COLOR)): return 3
    if (s, t) == (GL_ONE, GL_ONE_MINUS_SRC_ALPHA): return 4
    if (s, t) == (GL_ONE, GL_ONE): return 5
    return 0
STATS = {}
def clamp16(v): return 0 if v != v else max(-32768, min(32767, int(round(v))))
def _c(x): return 0 if x != x else max(0, min(255, int(x * 255 + .5)))
def col(c): return (_c(c[3]) << 24) | (_c(c[2]) << 16) | (_c(c[1]) << 8) | _c(c[0])
def _old(c): return (int(c[3] * 255 + .5) << 24) | (int(c[2] * 255 + .5) << 16) | (int(c[1] * 255 + .5) << 8) | int(c[0] * 255 + .5)
def write(path, texnames, frames):
    used = sorted({d['tex'] for f in frames for d in f if d['tex']} | {d['sub'] for f in frames for d in f if d.get('sub')})
    tmap = {t: i for i, t in enumerate(used)}
    names = b''.join(short(texnames[t - 0x10000]).encode().ljust(48, b'\0') if t - 0x10000 < len(texnames) else b'\0' * 48 for t in used)
    body = bytearray(); table = []; maxraw = 0
    for f in frames:
        fb = bytearray()
        draws = []
        for d in f:
            if not d['v']: continue
            draws.append((blend_code(d), d['wrap'], d['tex'], [(q[2], q[1], q[0]) for q in d['v']]))
            if d.get('sub') and any(q[3] and q[3][1][3] > 0 and max(q[3][1][:3]) > 0 for q in d['v']):
                STATS['sub'] = STATS.get('sub', 0) + 1
                draws.append((1, d['wrap'], d['sub'], [(q[3][0], (q[3][1][0], q[3][1][1], q[3][1][2], min(1, q[3][1][3] * q[1][3])), q[0]) for q in d['v']]))
        fb += struct.pack('<HH', len(draws), 0)
        for bc, wrap, tex, verts in draws:
            fl = (1 if wrap[0] == 0x2901 else 0) | (2 if wrap[1] == 0x2901 else 0)
            fb += struct.pack('<BBHHH', bc, fl, tmap.get(tex, 0xffff), len(verts), 0)
            for uv, c, p in verts:
                fb += struct.pack('<hhIhhhh', clamp16(uv[0] * 4096), clamp16(uv[1] * 4096), col(c),
                                    clamp16(p[0] * 4), clamp16(p[1] * 4), clamp16(p[2] * 4), 0)
        z = zlib.compress(bytes(fb), 9)
        table.append((len(body), len(z), len(fb))); body += z; maxraw = max(maxraw, len(fb))
    off_names = 32; off_table = off_names + len(names); off_body = off_table + 12 * len(frames)
    out = struct.pack('<4sHHIIII8x', b'FBE1', len(frames), len(used), off_names, off_table, 0, maxraw) + names
    out += b''.join(struct.pack('<III', off_body + o, zl, rl) for o, zl, rl in table) + body
    out = out[:16] + struct.pack('<I', len(out)) + out[20:]
    open(path, 'wb').write(out)
    return len(out), [texnames[t - 0x10000] for t in used]


class Writer:
    """Igual que write() pero cuadro a cuadro (los efectos grandes no caben enteros en memoria)."""
    def __init__(self):
        self.tmap = {}; self.body = bytearray(); self.table = []; self.maxraw = 0
    def tex(self, t):
        if t not in self.tmap: self.tmap[t] = len(self.tmap)
        return self.tmap[t]
    def add(self, f):
        """f: draws de bake.replay con 'a' = (posiciones, colores, uv, (uv2, escala2) o None)."""
        parts = []
        nd = 0
        for d in f:
            P, COL, UV, SUB = d['a']
            if not len(P): continue
            fl = (1 if d['wrap'][0] == 0x2901 else 0) | (2 if d['wrap'][1] == 0x2901 else 0)
            q = self.pack(blend_code(d), fl, d['tex'], P, COL, UV); parts += q; nd += len(q)
            if SUB is not None:
                UV2, T2 = SUB
                if ((T2[:, 3] > 0) & (T2[:, :3].max(1) > 0)).any():
                    STATS['sub'] = STATS.get('sub', 0) + 1
                    C2 = T2.copy(); C2[:, 3] = np.minimum(1, T2[:, 3] * COL[:, 3])
                    q = self.pack(1, fl, d['sub'], P, C2, UV2); parts += q; nd += len(q)
        fb = struct.pack('<HH', nd, 0) + b''.join(parts)
        z = zlib.compress(fb, 9)
        self.table.append((len(self.body), len(z), len(fb))); self.body += z; self.maxraw = max(self.maxraw, len(fb))
    def pack(self, bc, fl, tex, P, COL, UV):
        n = len(P)
        def q16(a, k): a = np.nan_to_num(a * k, nan=0.0, posinf=32767, neginf=-32768); return np.clip(np.rint(a), -32768, 32767).astype('<i2')
        c = np.clip(np.rint(np.nan_to_num(COL, nan=0.0) * 255), 0, 255).astype(np.uint32)
        v = np.zeros(n, dtype=[('u', '<i2'), ('v', '<i2'), ('c', '<u4'), ('x', '<i2'), ('y', '<i2'), ('z', '<i2'), ('p', '<i2')])
        uv = q16(UV, 4096); pos = q16(P, 4)
        v['u'], v['v'] = uv[:, 0], uv[:, 1]
        v['c'] = c[:, 0] | c[:, 1] << 8 | c[:, 2] << 16 | c[:, 3] << 24
        v['x'], v['y'], v['z'] = pos[:, 0], pos[:, 1], pos[:, 2]
        t = self.tex(tex) if tex else 0xffff
        # una tanda guarda su cuenta en u16: las de más de 65,535 vértices se parten (triángulos enteros)
        return [struct.pack('<BBHHH', bc, fl, t, len(v[i:i + 65535]), 0) + v[i:i + 65535].tobytes() for i in range(0, n, 65535)]
    def finish(self, path, texnames):
        used = sorted(self.tmap, key=self.tmap.get)
        names = b''.join(short(texnames[t - 0x10000]).encode().ljust(48, b'\0') if t - 0x10000 < len(texnames) else b'\0' * 48 for t in used)
        off_names = 32; off_table = off_names + len(names); off_body = off_table + 12 * len(self.table)
        out = struct.pack('<4sHHIIII8x', b'FBE1', len(self.table), len(used), off_names, off_table, 0, self.maxraw) + names
        out += b''.join(struct.pack('<III', off_body + o, zl, rl) for o, zl, rl in self.table) + self.body
        out = out[:16] + struct.pack('<I', len(out)) + out[20:]
        open(path, 'wb').write(out)
        return len(out), [texnames[t - 0x10000] for t in used]
