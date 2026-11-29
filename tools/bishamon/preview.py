"""Dibuja cuadros horneados (como el shader original, sin la subtextura) para revisar."""
import numpy as np, math
from PIL import Image
TEXC = {}
def tex(name):
    if name not in TEXC:
        im = Image.open('/tmp/bmbx/all/' + name + '.png').convert('RGBA')
        TEXC[name] = np.asarray(im).astype(np.float32) / 255
    return TEXC[name]
W, H = 640, 1136
ZEYE = H / 1.1547005
def project(p, cx, cy, scale=1.0):
    x, y, z = p[0] * scale, p[1] * scale, p[2] * scale
    w = (ZEYE - z) / ZEYE
    return cx + x / w, cy - y / w
def render(texnames, draws, size=(640, 640), cx=320, cy=320, scale=1.0, bg=(30, 30, 40)):
    img = np.zeros((size[1], size[0], 3), np.float32); img[:] = np.array(bg) / 255
    for d in draws:
        t = tex(texnames[d['tex'] - 0x10000]) if d['tex'] and d['tex'] >= 0x10000 else None
        src, dst = d['blend']
        v = d['v']
        for k in range(0, len(v) - 2, 3):
            tri = v[k:k + 3]
            P = np.array([project(q[0], cx, cy, scale) for q in tri])
            x0, y0 = np.floor(P.min(0)).astype(int); x1, y1 = np.ceil(P.max(0)).astype(int)
            x0, y0 = max(x0, 0), max(y0, 0); x1, y1 = min(x1, size[0] - 1), min(y1, size[1] - 1)
            if x1 < x0 or y1 < y0: continue
            ys, xs = np.mgrid[y0:y1 + 1, x0:x1 + 1] + 0.5
            (ax, ay), (bx, by), (qx, qy) = P
            den = (by - qy) * (ax - qx) + (qx - bx) * (ay - qy)
            if abs(den) < 1e-6: continue
            l0 = ((by - qy) * (xs - qx) + (qx - bx) * (ys - qy)) / den
            l1 = ((qy - ay) * (xs - qx) + (ax - qx) * (ys - qy)) / den
            l2 = 1 - l0 - l1
            m = (l0 >= 0) & (l1 >= 0) & (l2 >= 0)
            if not m.any(): continue
            uv = np.array([q[2] for q in tri]); col = np.array([q[1] for q in tri])
            u = l0 * uv[0][0] + l1 * uv[1][0] + l2 * uv[2][0]; vv = l0 * uv[0][1] + l1 * uv[1][1] + l2 * uv[2][1]
            c = l0[..., None] * col[0] + l1[..., None] * col[1] + l2[..., None] * col[2]
            if t is not None:
                th, tw = t.shape[:2]
                tx = (np.mod(u, 1) * tw).astype(int).clip(0, tw - 1); ty = (np.mod(vv, 1) * th).astype(int).clip(0, th - 1)
                c = c * t[ty, tx]
            a = c[..., 3:4]
            reg = img[y0:y1 + 1, x0:x1 + 1]
            mm = m[..., None]
            if dst == 1: out = reg + c[..., :3] * a
            else: out = reg * (1 - a) + c[..., :3] * a
            img[y0:y1 + 1, x0:x1 + 1] = np.where(mm, np.clip(out, 0, 1), reg)
    return Image.fromarray((img * 255).astype(np.uint8))
