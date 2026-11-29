"""Emulador mínimo de libgame.so (ARM64) con Unicorn para ejecutar BISHAMON tal cual."""
import struct, math, sys
from unicorn import *
from unicorn.arm64_const import *
import elfload

IMG, STUBS, EXPORTS = elfload.load()
BASE, STUB = elfload.BASE, elfload.STUB
CB = 0x31000000          # funciones de Python llamables desde el código (callbacks)
HALT = 0x32000000
HEAP = 0x50000000; HEAP_SZ = 0x20000000
STACK = 0x7f000000; STACK_SZ = 0x200000
TLS = 0x7e000000

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
uc.mem_map(BASE, (len(IMG) + 0xffff) & ~0xffff)
uc.mem_write(BASE, IMG)
uc.mem_map(STUB, 0x10000); uc.mem_write(STUB, b'\xc0\x03\x5f\xd6' * (0x10000 // 4))
uc.mem_map(CB, 0x10000); uc.mem_write(CB, b'\xc0\x03\x5f\xd6' * (0x10000 // 4))
uc.mem_map(HALT, 0x1000)
uc.mem_map(HEAP, HEAP_SZ)
uc.mem_map(STACK, STACK_SZ)
uc.mem_map(TLS, 0x10000)
uc.reg_write(UC_ARM64_REG_TPIDR_EL0, TLS + 0x1000)
uc.mem_write(TLS + 0x1000 + 0x28, struct.pack('<Q', 0xdeadbeefcafe1234))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 0x300000)

# --- memoria ---
_heap_ptr = [HEAP + 0x1000]
_sizes = {}
def malloc(n, align=16):
    p = (_heap_ptr[0] + align - 1) & ~(align - 1)
    _heap_ptr[0] = p + max(n, 1)
    if _heap_ptr[0] > HEAP + HEAP_SZ: raise MemoryError('heap')
    _sizes[p] = n
    return p
def rd(a, n): return bytes(uc.mem_read(a, n))
def wr(a, b): uc.mem_write(a, bytes(b))
def u32(a): return struct.unpack('<I', rd(a, 4))[0]
def u64(a): return struct.unpack('<Q', rd(a, 8))[0]
def f32(a): return struct.unpack('<f', rd(a, 4))[0]
def cstr(a):
    out = b''
    while True:
        c = rd(a, 64); i = c.find(b'\0')
        if i >= 0: return (out + c[:i]).decode('latin1')
        out += c; a += 64
def X(i): return uc.reg_read(UC_ARM64_REG_X0 + i)
def S(i): return struct.unpack('<f', struct.pack('<I', uc.reg_read(UC_ARM64_REG_S0 + i) & 0xffffffff))[0]
def D(i): return struct.unpack('<d', struct.pack('<Q', uc.reg_read(UC_ARM64_REG_D0 + i)))[0]
def retx(v): uc.reg_write(UC_ARM64_REG_X0, v & 0xffffffffffffffff)
def rets(v): uc.reg_write(UC_ARM64_REG_S0, struct.unpack('<I', struct.pack('<f', v))[0])
def retd(v): uc.reg_write(UC_ARM64_REG_D0, struct.unpack('<Q', struct.pack('<d', v))[0])
def alloc_str(s):
    b = s.encode() + b'\0'; p = malloc(len(b)); wr(p, b); return p

# --- imports ---
log = []
UNIF = {}
UNIF_NAME = {}
PROG_SUB = set()
gl_calls = []
def _guard_acq():
    g = X(0); retx(0 if rd(g, 1)[0] else 1)
def _guard_rel(): wr(X(0), b'\1')
def _memcpy(): wr(X(0), rd(X(1), X(2))) if X(2) else None; retx(X(0))
def _memset(): wr(X(0), bytes([X(1) & 0xff]) * X(2)) if X(2) else None; retx(X(0))
def _memcmp():
    a, b = rd(X(0), X(2)), rd(X(1), X(2)); retx(0 if a == b else (-1 if a < b else 1))
def _strcmp():
    a, b = cstr(X(0)), cstr(X(1)); retx(0 if a == b else (-1 if a < b else 1))
def _strncmp():
    a, b = cstr(X(0))[:X(2)], cstr(X(1))[:X(2)]; retx(0 if a == b else (-1 if a < b else 1))
def _calloc():
    n = X(0) * X(1); p = malloc(n); wr(p, bytes(n)); retx(p)
def _realloc():
    old = X(0); n = X(1); p = malloc(n)
    if old: wr(p, rd(old, min(n, _sizes.get(old, n))))
    retx(p)
def _posix_memalign():
    p = malloc(X(2), max(16, X(1))); wr(X(0), struct.pack('<Q', p)); retx(0)
def fmath(fn): return lambda: rets(fn(S(0)))
def fmath2(fn): return lambda: rets(fn(S(0), S(1)))
def dmath(fn): return lambda: retd(fn(D(0)))
def _stackfail(): raise RuntimeError('__stack_chk_fail')
def _abort(): raise RuntimeError('abort')
def _logprint(): log.append(cstr(X(2)) if X(2) else '')
def gl(name):
    def h():
        extra = None
        if name == 'glBufferData' and X(2): extra = rd(X(2), X(1))
        elif name == 'glBufferSubData' and X(3): extra = rd(X(3), X(2))
        elif name in ('glUniform4fv',) : extra = rd(X(2), 16 * X(1))
        elif name == 'glUniformMatrix4fv': extra = rd(X(3), 64 * X(1))
        gl_calls.append((name, [X(i) for i in range(_GLN.get(name, 0))], None, extra))
        if name in ('glCreateShader', 'glCreateProgram'): retx(len(gl_calls) + 1); return
        if name in ('glGetShaderiv', 'glGetProgramiv'): wr(X(2), struct.pack('<i', 1)); retx(0); return
        if name in ('glGetUniformLocation', 'glGetAttribLocation'):
            n = cstr(X(1)); UNIF.setdefault(n, len(UNIF) + 1); UNIF_NAME[UNIF[n]] = n; retx(UNIF[n]); return
        if name == 'glBindAttribLocation' and X(1) == 4: PROG_SUB.add(X(0))
        if name.startswith('glGen'):
            n, p = X(0), X(1)
            for i in range(n): wr(p + 4 * i, struct.pack('<I', 100 + len(gl_calls) + i))
        retx(0)
    return h
# enteros que bake.replay lee de cada llamada (el resto no se guarda: leer registros es lo más caro)
_GLN = {'glBindBuffer': 2, 'glBufferData': 3, 'glBufferSubData': 4, 'glVertexAttribPointer': 6, 'glActiveTexture': 1,
        'glBindTexture': 2, 'glTexParameteri': 3, 'glBlendFunc': 2, 'glBlendEquation': 1, 'glUseProgram': 1,
        'glUniform4fv': 3, 'glDrawArrays': 3, 'glDrawElements': 4}
def safe_sqrt(x): return math.sqrt(x) if x >= 0 else float('nan')
IMPL = {
    'malloc': lambda: retx(malloc(X(0))), 'calloc': _calloc, 'realloc': _realloc,
    'memalign': lambda: retx(malloc(X(1), max(16, X(0)))), 'posix_memalign': _posix_memalign,
    'aligned_alloc': lambda: retx(malloc(X(1), max(16, X(0)))),
    'free': lambda: None, '_Znwm': lambda: retx(malloc(X(0))), '_Znam': lambda: retx(malloc(X(0))),
    '_ZdlPv': lambda: None, '_ZdaPv': lambda: None,
    'memcpy': _memcpy, 'memmove': _memcpy, '__memcpy_chk': _memcpy, '__memmove_chk': _memcpy,
    'memset': _memset, '__memset_chk': _memset, 'memcmp': _memcmp,
    'strlen': lambda: retx(len(cstr(X(0)).encode('latin1'))), '__strlen_chk': lambda: retx(len(cstr(X(0)).encode('latin1'))),
    'strcmp': _strcmp, 'strncmp': _strncmp,
    '__cxa_guard_acquire': _guard_acq, '__cxa_guard_release': _guard_rel, '__cxa_guard_abort': lambda: None,
    '__cxa_atexit': lambda: retx(0), '__stack_chk_fail': _stackfail, 'abort': _abort,
    '__android_log_print': _logprint,
    'pthread_mutex_lock': lambda: retx(0), 'pthread_mutex_unlock': lambda: retx(0),
    'pthread_mutex_init': lambda: retx(0), 'pthread_mutex_destroy': lambda: retx(0),
    'sinf': fmath(math.sin), 'cosf': fmath(math.cos), 'tanf': fmath(math.tan), 'sqrtf': fmath(safe_sqrt),
    'asinf': fmath(lambda x: math.asin(max(-1, min(1, x)))), 'acosf': fmath(lambda x: math.acos(max(-1, min(1, x)))),
    'atanf': fmath(math.atan), 'atan2f': fmath2(math.atan2), 'powf': fmath2(lambda a, b: math.pow(a, b) if a > 0 or float(b).is_integer() else float('nan')),
    'fmodf': fmath2(math.fmod), 'floorf': fmath(math.floor), 'ceilf': fmath(math.ceil),
    'expf': fmath(math.exp), 'logf': fmath(lambda x: math.log(x) if x > 0 else float('-inf')),
    'sin': dmath(math.sin), 'cos': dmath(math.cos), 'sqrt': dmath(safe_sqrt), 'atan': dmath(math.atan),
    'roundf': fmath(lambda x: float(math.floor(x + 0.5)) if x >= 0 else -float(math.floor(-x + 0.5))),
    'pthread_mutexattr_init': lambda: retx(0), 'pthread_mutexattr_settype': lambda: retx(0), 'pthread_mutexattr_destroy': lambda: retx(0),
    'syscall': lambda: retx(0), 'gettimeofday': lambda: (wr(X(0), bytes(16)), retx(0)), 'getenv': lambda: retx(0),
    'pthread_once': lambda: retx(0), 'pthread_key_create': lambda: retx(0), 'pthread_getspecific': lambda: retx(0), 'pthread_setspecific': lambda: retx(0),
    'sincosf': lambda: (wr(X(0), struct.pack('<f', math.sin(S(0)))), wr(X(1), struct.pack('<f', math.cos(S(0))))),
}
missing = set()
def stub_hook(uc_, addr, size, ud):
    i = (addr - STUB) // 4
    name = STUBS[i] if i < len(STUBS) else '?'
    f = IMPL.get(name)
    if f is None and name.startswith('gl'): f = gl(name); IMPL[name] = f
    if f is None:
        missing.add(name)
        raise RuntimeError('import sin implementar: ' + name + ' desde 0x%x' % (X(30) - BASE))
    f()
uc.hook_add(UC_HOOK_CODE, stub_hook, begin=STUB, end=STUB + 4 * len(STUBS))
PYCB = []
def pycb(fn):
    a = CB + 4 * len(PYCB); PYCB.append(fn); return a
def cb_hook(uc_, addr, size, ud): PYCB[(addr - CB) // 4]()
uc.hook_add(UC_HOOK_CODE, cb_hook, begin=CB, end=CB + 0xffff)
def call(fn, *args, floats=(), timeout=30_000_000):
    a = EXPORTS[fn] if isinstance(fn, str) else fn
    for i, v in enumerate(args): uc.reg_write(UC_ARM64_REG_X0 + i, v & 0xffffffffffffffff)
    for i, v in enumerate(floats): uc.reg_write(UC_ARM64_REG_S0 + i, struct.unpack('<I', struct.pack('<f', v))[0])
    uc.reg_write(UC_ARM64_REG_SP, STACK + STACK_SZ - 0x1000)
    uc.reg_write(UC_ARM64_REG_LR, HALT)
    try:
        uc.emu_start(a, HALT, timeout=timeout)
    except UcError as e:
        pc = uc.reg_read(UC_ARM64_REG_PC)
        raise RuntimeError(f'{e} pc=0x{pc - BASE:x} lr=0x{X(30) - BASE:x}')
    if uc.reg_read(UC_ARM64_REG_PC) != HALT:
        raise TimeoutError('emulación de más de %d s' % (timeout // 1_000_000))
    return X(0)
def sym(name):
    for k, v in EXPORTS.items():
        if k == name: return v
    raise KeyError(name)

def run_ctors(lo=0, hi=1 << 40, verbose=False):
    ok = bad = 0
    for i in range(27712 // 8):
        a = struct.unpack_from('<Q', IMG, 0x3621ea0 + 8 * i)[0]
        if not (lo <= a - BASE < hi): continue
        try:
            call(a); ok += 1
        except Exception as e:
            bad += 1
            if verbose: print('ctor 0x%x falla: %s' % (a - BASE, e))
    return ok, bad
