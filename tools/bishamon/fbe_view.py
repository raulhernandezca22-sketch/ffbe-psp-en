"""Lee un .fbe y dibuja cuadros como la PSP (para revisar): fbe_view.py archivo.fbe cuadro x y salida.png"""
import sys, struct, zlib
sys.path.insert(0, '/tmp/bmbtool')
import preview, numpy as np
from PIL import Image
K = 0.75 * 1136 / 1080
def read(path):
    b = open(path, 'rb').read()
    nf, nt, on, ot = struct.unpack_from('<HHII', b, 4)
    names = [b[on + 48 * i:on + 48 * i + 48].rstrip(b'\0').decode() for i in range(nt)]
    frames = []
    for f in range(nf):
        o, zl, rl = struct.unpack_from('<III', b, ot + 12 * f)
        d = zlib.decompress(b[o:o + zl]); n = struct.unpack_from('<H', d)[0]; p = 4; draws = []
        for _ in range(n):
            bc, fl, tex, nv = struct.unpack_from('<BBHH', d, p); p += 8; v = []
            for i in range(nv):
                u, vv, c, x, y, z, _ = struct.unpack_from('<hhIhhhh', d, p); p += 16
                col = tuple(((c >> s) & 255) / 255 for s in (0, 8, 16, 24))
                v.append(((x / 4, y / 4, z / 4), col, (u / 4096, vv / 4096), None))
            blend = {0: (0x302, 0x303), 1: (0x302, 1), 5: (1, 1), 4: (1, 0x303)}.get(bc, (0x302, 0x303))
            draws.append({'blend': blend, 'eq': 0x8006, 'tex': (0x10000 + tex) if tex != 0xffff else None, 'sub': None, 'wrap': (0x2901 if fl & 1 else 0x812f, 0x2901 if fl & 2 else 0x812f), 'v': v})
        frames.append(draws)
    return names, frames
if __name__ == '__main__':
    path, fr, x, y, out = sys.argv[1], int(sys.argv[2]), float(sys.argv[3]), float(sys.argv[4]), sys.argv[5]
    names, frames = read(path)
    import glob
    full = []
    for n in names:   # nombres recortados: buscar el png
        full.append(n if '_' not in n[-9:] or len(n) < 40 else (glob.glob('/tmp/bmbx/all/' + n[:31] + '*.png') or [n])[0].split('/')[-1][:-4])
    img = preview.render(full, frames[min(fr, len(frames) - 1)], size=(480, 272), cx=x, cy=y, scale=K)
    img.save(out)
    print(len(frames), 'cuadros')
