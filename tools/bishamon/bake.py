"""Ejecuta los efectos BISHAMON con el motor original (libgame.so en Unicorn) y guarda lo que dibuja cada cuadro.
Uso: bake.py SALIDA nombre [nombre...]   (o @lista.json)"""
import sys, struct, json, os, math
import numpy as np
sys.path.insert(0, '/tmp/bmbtool')
import emu
from emu import *
BMBDIR = '/tmp/bmbx/all/'
SHADERPACK = '/tmp/bmshader/assets/bishamon/bmshaderpack.bin'
TEXNAMES = []
def req_heap():
    a = X(0); size, align = struct.unpack('<II', rd(a, 8)); wr(a + 8, struct.pack('<Q', malloc(size, max(16, align))))
def req_shader():
    a = X(0); data = open(SHADERPACK, 'rb').read(); p = malloc(len(data)); wr(p, data); wr(a, struct.pack('<QI', p, len(data)))
def req_file(ext):
    def f():
        a = X(0); name = cstr(u64(a))
        try: data = open(BMBDIR + name + ext, 'rb').read()
        except OSError: data = b''
        p = malloc(max(1, len(data))); wr(p, data); wr(a + 0x18, struct.pack('<QI', p if data else 0, len(data)))
    return f
def req_tex():
    a = X(0); name = cstr(u64(a)); TEXNAMES.append(name); wr(a + 0x20, struct.pack('<I', 0x10000 + len(TEXNAMES) - 1))
def nop(): pass
def setcb(kind, fn): call(f'_ZN2ml4bmfw19SetResourceCallbackINS0_{len(kind)}{kind}EEEbPFvRT_E', pycb(fn))
def setup():
    run_ctors()
    setcb('ReqHeapMemory', req_heap); setcb('DisHeapMemory', nop)
    setcb('ReqShaderPackageBinary', req_shader); setcb('DisShaderPackageBinary', nop)
    setcb('ReqBMBBinary', req_file('.bmb')); setcb('DisBMBBinary', nop)
    setcb('ReqM3RBinary', req_file('.m3r')); setcb('DisM3RBinary', nop)
    setcb('ReqGFXTexture', req_tex); setcb('DisGFXTexture', nop)
    ip = malloc(16); wr(ip, bytes(16))
    assert call('_ZN2ml4bmfw4InitERKNS0_9InitParamE', ip) & 1
    sc = call('_ZN2ml4bmfw5SceneEv')
    W, H = 640.0, 1136.0
    zeye = H / 1.1547005                     # cocos2d::Director::getZEye
    view = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -zeye, 1]          # lookAt((0,0,zeye) → origen), columnas
    near, far = 10.0, zeye + H / 2
    f = 1 / math.tan(math.radians(30)); asp = W / H
    proj = [f / asp, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) / (near - far), -1, 0, 0, 2 * far * near / (near - far), 0]
    wr(sc, struct.pack('<16f', *view)); wr(sc + 0x40, struct.pack('<16f', *proj))
    wr(sc + 0x84, struct.pack('<II', int(W), int(H))); wr(sc + 0x8c, struct.pack('<ff', near, far))
    wr(sc + 0x98, struct.pack('<3f', -1, -1, 0.2)); wr(sc + 0xa4, bytes(20))
    wr(sc + 0xbc, IMG[0x2f3e598:0x2f3e5a0] + struct.pack('<f', 1)); wr(sc + 0xc8, bytes(4)); wr(sc + 0xcc, struct.pack('<f', 1))

GL_ZERO, GL_ONE = 0, 1
def bake(name, maxf=600, rot=(0, 0, 0), on_frame=None):
    """Devuelve (texturas, cuadros); cada cuadro = lista de draws (estado, vértices)."""
    cp = malloc(0x60); wr(cp, bytes(0x60))
    wr(cp, struct.pack('<QQQ', alloc_str(name), 0, 1)); wr(cp + 0x18, struct.pack('<12f', *[1.0] * 12))
    emu.gl_calls.clear()
    anim = call('_ZN2ml4bmfw15CreateAnimationERKNS0_11CreateParamE', cp)
    if not anim: return [], []
    wr(anim + 0x4, struct.pack('<f', 1.0)); wr(anim + 0x28, struct.pack('<3f', 1, 1, 1))
    rad = struct.pack('<3f', *(math.radians(r) for r in rot))   # BishamonData::setRotate (grados → +0x474) → Animation +0x1c
    wr(anim + 0x1c, rad)
    st = {'buf': {}, 'bound': 0, 'attr': {}, 'tex': {}, 'unit': 0, 'blend': (0x302, 0x303), 'eq': 0x8006,
          'cs': (1, 1, 1, 1), 'wrap': {}, 'ibuf': 0, 'prog': 0}
    frames = []
    replay(st)          # lo que se sube al crear (vértices de modelos, etc.)
    import time as _t
    t0 = _t.time()
    for fr in range(maxf):
        if _t.time() - t0 > 300: raise TimeoutError('más de 300 s')
        emu.gl_calls.clear()
        wr(anim + 0x1c, rad)
        call('_ZN2ml4bmfw9Animation6UpdateEv', anim)
        call('_ZN2ml4bmfw9DrawBeginEv'); call('_ZNK2ml4bmfw9Animation4DrawEv', anim); call('_ZN2ml4bmfw7DrawEndEv')
        fr_ = replay(st)
        if on_frame: on_frame(fr_); frames.append(None)
        else: frames.append(fr_)
        if call('_ZNK2ml4bmfw9Animation9IsExpiredEv', anim) & 1: break
    call('_ZN2ml4bmfw16DestroyAnimationEPNS0_9AnimationE', anim)
    return list(TEXNAMES), frames

def replay(st):
    draws = []
    for n, x, s, extra in emu.gl_calls:
        if n == 'glBindBuffer':
            if x[0] == 0x8892: st['bound'] = x[1]
            else: st['ibuf'] = x[1]
        elif n == 'glBufferData':
            st['buf'][st['bound'] if x[0] == 0x8892 else ('i', st['ibuf'])] = bytearray(extra) if extra is not None else bytearray(x[1])
        elif n == 'glBufferSubData':
            key = st['bound'] if x[0] == 0x8892 else ('i', st['ibuf'])
            b = st['buf'].setdefault(key, bytearray()); off = x[1]
            if len(b) < off + len(extra): b.extend(bytes(off + len(extra) - len(b)))
            b[off:off + len(extra)] = extra
        elif n == 'glVertexAttribPointer':
            st['attr'][x[0]] = (st['bound'], x[1], x[2], x[3], x[4], x[5])
        elif n == 'glActiveTexture': st['unit'] = x[0] - 0x84c0
        elif n == 'glBindTexture': st['tex'][st['unit']] = x[1]
        elif n == 'glTexParameteri' and x[1] in (0x2802, 0x2803):
            st['wrap'][(st['tex'].get(st['unit']), x[1])] = x[2]
        elif n == 'glBlendFunc': st['blend'] = (x[0], x[1])
        elif n == 'glBlendEquation': st['eq'] = x[0]
        elif n == 'glUseProgram': st['prog'] = x[0]
        elif n == 'glUniform4fv' and extra is not None and emu.UNIF_NAME.get(x[0]) == 'colorScale':
            st['cs'] = struct.unpack('<4f', extra[:16])
        elif n in ('glDrawArrays', 'glDrawElements'):
            mode = x[0]
            if n == 'glDrawArrays': idx = list(range(x[1], x[1] + x[2]))
            else:
                cnt, typ, off = x[1], x[2], x[3]
                ib = st['buf'].get(('i', st['ibuf'])) if st['ibuf'] else None
                if ib is None: ib = rd(off, cnt * 4); off = 0
                fmt = '<%dH' % cnt if typ == 0x1403 else ('<%dB' % cnt if typ == 0x1401 else '<%dI' % cnt)
                idx = list(struct.unpack_from(fmt, ib, off))
            if mode == 5:     # strip → triángulos
                tri = []
                for i in range(len(idx) - 2):
                    a, b, c = idx[i], idx[i + 1], idx[i + 2]
                    if a == b or b == c or a == c: continue
                    tri += [a, b, c] if i % 2 == 0 else [b, a, c]
                idx = tri
            elif mode != 4: continue
            I = np.asarray(idx, dtype=np.int64)
            def attr(k, default):
                """Atributo k de los vértices I como arreglo (N, len(default)); default donde no hay datos."""
                n = len(default); out = np.tile(np.asarray(default, np.float32), (len(I), 1))
                if k not in st['attr'] or not len(I): return out
                bufid, size, typ, norm, stride, off = st['attr'][k]
                if typ not in (0x1406, 0x1401): return out
                esz = 4 if typ == 0x1406 else 1
                if stride == 0: stride = size * esz
                m = min(size, n)
                if bufid == 0:          # arreglo en memoria del cliente: off es un puntero
                    span = int(I.max()) * stride + size * esz
                    b = np.frombuffer(bytes(rd(off, span)), np.uint8); base = I * stride
                else:
                    raw = st['buf'].get(bufid)
                    if raw is None: return out
                    b = np.frombuffer(bytes(raw), np.uint8); base = off + I * stride
                ok = base + size * esz <= len(b)
                if not ok.any(): return out
                bo = base[ok][:, None] + np.arange(m * esz)[None, :]
                g = b[bo]
                v = g.view('<f4').reshape(-1, m) if typ == 0x1406 else g.astype(np.float32) / 255.0
                out[ok, :m] = v
                return out
            has_sub = 4 in st['attr'] and 5 in st['attr'] and st['prog'] in emu.PROG_SUB
            P = attr(0, (0, 0, 0)); C = attr(1, (1, 1, 1, 1)); UV = attr(2, (0, 0)); T1 = attr(3, (1, 1, 1, 1))
            COL = np.minimum(1.0, C * T1 * np.asarray(st['cs'], np.float32))
            SUB = (attr(4, (0, 0)), attr(5, (0, 0, 0, 0))) if has_sub else None
            tb = st['tex'].get(0); ts = st['tex'].get(1)
            draws.append({'blend': st['blend'], 'eq': st['eq'], 'tex': tb, 'sub': ts if has_sub else None,
                          'wrap': (st['wrap'].get((tb, 0x2802), 0x2901), st['wrap'].get((tb, 0x2803), 0x2901)),
                          'a': (P, COL, UV, SUB)})
    return draws
