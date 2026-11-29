#!/usr/bin/env python3
"""Arma un ISO de PSP con el juego (FFBEBATTLE) para PPSSPP. En la PSP real NO es la forma recomendada (28 nov 2026):
la PSP-3000 del usuario dio «80010002» al abrirlo, y ARK-4 solo da la memoria grande (MEMSIZE) a los homebrew
del Memory Stick (apitype 0x141/0x152, core/systemctrl/src/plugin.c), no a los ISO: el juego tendría 24 MB y no
le alcanzan. En la PSP real va como homebrew: FFBEBATTLE en ms0:/PSP/GAME/ (y fx en ms0:/FFBEPSP/fx).

  python3 build_iso.py FFBEBATTLE FFBE_PSP.iso [--max-gb 3.9] [--extra CARPETA] [--fuera fx,otra]
                       [--segundos N]     # para a los N s y se sigue al volver a correrlo (sale con 2)

Forzado por la PSP: la Memory Stick es FAT32 y ningún archivo puede pasar de 4 GB, así que el ISO tampoco; el
juego completo ocupa más. El ISO lleva el EBOOT, todos los .dat y las carpetas que quepan (de la más necesaria
a la menos); las que no caben van en ms0:/FFBEPSP/ (ef0:/FFBEPSP/ en la PSP Go), donde el juego también guarda
la partida (ver psp/src/ffpath.h). Con --extra CARPETA esas carpetas se copian ahí, listas para pasar a la raíz
de la Memory Stick con el nombre FFBEPSP; si no, se dice cuáles son.

Estructura del ISO (como un UMD): UMD_DATA.BIN, PSP_GAME/PARAM.SFO (CATEGORY UG, MEMSIZE 1), PSP_GAME/ICON0.PNG,
PSP_GAME/SYSDIR/EBOOT.BIN (el ELF que va dentro de EBOOT.PBP) y PSP_GAME/USRDIR/ con los datos.
ISO 9660 escrito a mano (sin mkisofs): bloques de 2048 B, nombres tal cual con «;1».
"""
import os
import shutil
import struct
import sys
import time

SECTOR = 2048
DISC_ID = 'FFBP00001'
TITLE = 'FFBE PSP'
# de la más necesaria a la menos (lo que no está aquí va antes que todas)
PRIORITY = ['ui', 'fonts', 'maps', 'monsters', 'bgs', 'bgm', 'se', 'espers', 'vcards', 'units_lo', 'units', 'fx']
SKIP_PREFIX = ('save', '_', 'EBOOT', 'PARAM.SFO', 'debug')   # partidas, copias y EBOOT de prueba
SKIP_EXT = ('.txt', '.tsv', '.bak', '.tmp')


def both16(v):
    return struct.pack('<H', v) + struct.pack('>H', v)


def both32(v):
    return struct.pack('<I', v) + struct.pack('>I', v)


STAMP = time.gmtime()   # build_iso fija la fecha del EBOOT: el ISO sale igual si se arma por partes


def dir_date():
    t = STAMP
    return bytes([t.tm_year - 1900, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, 0])


def vol_date():
    return time.strftime('%Y%m%d%H%M%S00', STAMP).encode() + b'\0'


def sfo(entries):
    """PARAM.SFO: entries = [(clave, valor str | int)]."""
    entries = sorted(entries)
    keys = b''
    data = b''
    index = b''
    for k, v in entries:
        if isinstance(v, int):
            raw, fmt, ln, mx = struct.pack('<I', v), 0x0404, 4, 4
        else:
            b = v.encode('utf-8') + b'\0'
            mx = (len(b) + 3) & ~3
            raw, fmt, ln = b + b'\0' * (mx - len(b)), 0x0204, len(b)
        index += struct.pack('<HHIII', len(keys), fmt, ln, mx, len(data))
        keys += k.encode() + b'\0'
        data += raw
    keys += b'\0' * ((-len(keys)) % 4)
    kstart = 20 + len(index)
    dstart = kstart + len(keys)
    return struct.pack('<4sIIII', b'\0PSF', 0x0101, kstart, dstart, len(entries)) + index + keys + data


def pbp_parts(path):
    b = open(path, 'rb').read()
    if b[:4] != b'\0PBP':
        raise SystemExit('no es un EBOOT.PBP: ' + path)
    offs = list(struct.unpack_from('<8I', b, 8)) + [len(b)]
    names = ['PARAM.SFO', 'ICON0.PNG', 'ICON1.PMF', 'PIC0.PNG', 'PIC1.PNG', 'SND0.AT3', 'DATA.PSP', 'DATA.PSAR']
    return {n: b[offs[i]:offs[i + 1]] for i, n in enumerate(names)}


class Node:
    def __init__(self, name, path=None, data=None, is_dir=False):
        self.name, self.path, self.data, self.is_dir = name, path, data, is_dir
        self.children = []
        self.lba = 0
        self.size = 0
        self.parent = None
        self.num = 0

    def add(self, child):
        child.parent = self
        self.children.append(child)
        return child

    def ident(self):
        return self.name.encode('ascii') if self.is_dir else (self.name + ';1').encode('ascii')


def record(node, ident, lba, size, is_dir):
    ln = 33 + len(ident)
    ln += ln & 1
    r = struct.pack('<BB', ln, 0) + both32(lba) + both32(size) + dir_date() + bytes([2 if is_dir else 0, 0, 0])
    r += both16(1) + bytes([len(ident)]) + ident
    return r + b'\0' * (ln - len(r))


def dir_records(d):
    recs = [record(d, b'\0', d.lba, d.size, True),
            record(d.parent or d, b'\x01', (d.parent or d).lba, (d.parent or d).size, True)]
    for c in sorted(d.children, key=lambda n: n.ident()):
        recs.append(record(c, c.ident(), c.lba, c.size, c.is_dir))
    return recs


def dir_extent_size(d):
    used, sectors = 0, 1
    for r in dir_records(d):
        if used + len(r) > SECTOR:
            sectors += 1
            used = 0
        used += len(r)
    return sectors * SECTOR


def dir_blob(d):
    out, cur = b'', b''
    for r in dir_records(d):
        if len(cur) + len(r) > SECTOR:
            out += cur + b'\0' * (SECTOR - len(cur))
            cur = b''
        cur += r
    out += cur + b'\0' * (SECTOR - len(cur))
    return out + b'\0' * (d.size - len(out))


def walk_dirs(root):
    """Directorios en el orden de la tabla de rutas (por niveles, por padre y nombre)."""
    order, level = [root], [root]
    while level:
        nxt = []
        for d in level:
            nxt += sorted([c for c in d.children if c.is_dir], key=lambda n: n.ident())
        order += nxt
        level = nxt
    for i, d in enumerate(order):
        d.num = i + 1
    return order


def path_table(dirs, big):
    out = b''
    for d in dirs:
        ident = b'\0' if d.parent is None else d.name.encode('ascii')
        pnum = 1 if d.parent is None else d.parent.num
        if big:
            e = struct.pack('>BBIH', len(ident), 0, d.lba, pnum)
        else:
            e = struct.pack('<BBIH', len(ident), 0, d.lba, pnum)
        e += ident + (b'\0' if len(ident) & 1 else b'')
        out += e
    return out


def add_tree(parent, src, rel_ok):
    for name in sorted(os.listdir(src)):
        p = os.path.join(src, name)
        if not rel_ok(p):
            continue
        if len(name) > 200:
            raise SystemExit('nombre demasiado largo: ' + p)
        # ISO 9660 nivel 2 pide 31 letras como máximo; hay nombres de hasta 62 (maps/fx, bgm). PPSSPP los lee;
        # en la PSP real está por probar (si fallan, esas carpetas pueden ir en ms0:/FFBEPSP/ con --fuera).
        if os.path.isdir(p):
            add_tree(parent.add(Node(name, is_dir=True)), p, rel_ok)
        else:
            n = parent.add(Node(name, path=p))
            n.size = os.path.getsize(p)


def tree_size(path):
    if os.path.isfile(path):
        return os.path.getsize(path)
    t = 0
    for dp, _dn, fn in os.walk(path):
        for f in fn:
            t += (os.path.getsize(os.path.join(dp, f)) + SECTOR - 1) // SECTOR * SECTOR
    return t


def main():
    a = sys.argv[1:]
    if len(a) < 2:
        print(__doc__)
        return 1
    game, iso = a[0], a[1]
    max_bytes = int(float(a[a.index('--max-gb') + 1]) * 1024 ** 3) if '--max-gb' in a else int(3.9 * 1024 ** 3)
    extra = a[a.index('--extra') + 1] if '--extra' in a else None
    forced_out = set(a[a.index('--fuera') + 1].split(',')) if '--fuera' in a else set()

    global STAMP
    secs = float(a[a.index('--segundos') + 1]) if '--segundos' in a else 0
    t0 = time.time()
    STAMP = time.gmtime(int(os.path.getmtime(os.path.join(game, 'EBOOT.PBP'))))
    parts = pbp_parts(os.path.join(game, 'EBOOT.PBP'))
    tops = [n for n in os.listdir(game) if not n.startswith(SKIP_PREFIX) and not n.startswith('.') and not n.endswith(SKIP_EXT)]
    order = sorted(tops, key=lambda n: (PRIORITY.index(n) if n in PRIORITY else -1, n))
    budget = max_bytes - len(parts['DATA.PSP']) - 4 * 1024 * 1024
    inside, outside = [], []
    for n in order:
        s = tree_size(os.path.join(game, n))
        if n not in forced_out and s <= budget:
            inside.append(n)
            budget -= s
        else:
            outside.append(n)

    root = Node('', is_dir=True)
    umd = f'{DISC_ID[:4]}-{DISC_ID[4:]}|{time.strftime("%Y%m%d%H%M%S", STAMP)}00|0001|G'.encode()
    root.add(Node('UMD_DATA.BIN', data=umd))
    pg = root.add(Node('PSP_GAME', is_dir=True))
    pg.add(Node('PARAM.SFO', data=sfo([
        ('BOOTABLE', 1), ('CATEGORY', 'UG'), ('DISC_ID', DISC_ID), ('DISC_NUMBER', 1), ('DISC_TOTAL', 1),
        ('DISC_VERSION', '1.00'), ('MEMSIZE', 1), ('PARENTAL_LEVEL', 1), ('PSP_SYSTEM_VER', '6.60'),
        ('REGION', 32768), ('TITLE', TITLE)])))
    for n in ('ICON0.PNG', 'PIC0.PNG', 'PIC1.PNG'):   # las imágenes del menú de la PSP, las del EBOOT.PBP
        if len(parts[n]) > 8:
            pg.add(Node(n, data=parts[n]))
    pg.add(Node('SYSDIR', is_dir=True)).add(Node('EBOOT.BIN', data=parts['DATA.PSP']))
    usr = pg.add(Node('USRDIR', is_dir=True))
    for n in inside:
        p = os.path.join(game, n)
        if os.path.isdir(p):
            add_tree(usr.add(Node(n, is_dir=True)), p, lambda q: not os.path.basename(q).startswith('.') and not q.endswith(SKIP_EXT))
        else:
            usr.add(Node(n, path=p)).size = os.path.getsize(p)
    for node in [n for n in iter_nodes(root) if n.data is not None]:
        node.size = len(node.data)

    dirs = walk_dirs(root)
    for d in dirs:
        d.size = dir_extent_size(d)
    pt_size = len(path_table(dirs, False))
    pt_sectors = (pt_size + SECTOR - 1) // SECTOR
    lba = 18
    l_pt, m_pt = lba, lba + pt_sectors
    lba += 2 * pt_sectors
    for d in dirs:
        d.lba = lba
        lba += d.size // SECTOR
    files = [n for n in iter_nodes(root) if not n.is_dir]
    for f in files:
        f.lba = lba
        lba += max(1, (f.size + SECTOR - 1) // SECTOR)
    total = lba
    if total * SECTOR > 4 * 1024 ** 3 - 1:
        raise SystemExit('el ISO pasaría de 4 GB')

    pvd = bytearray(SECTOR)
    pvd[0:7] = b'\x01CD001\x01'
    pvd[8:40] = b'PSP GAME'.ljust(32)
    pvd[40:72] = TITLE.upper().replace(' ', '_').encode().ljust(32)
    pvd[80:88] = both32(total)
    pvd[120:124] = both16(1)
    pvd[124:128] = both16(1)
    pvd[128:132] = both16(SECTOR)
    pvd[132:140] = both32(pt_size)
    pvd[140:144] = struct.pack('<I', l_pt)
    pvd[148:152] = struct.pack('>I', m_pt)
    pvd[156:190] = record(root, b'\0', root.lba, root.size, True)
    pvd[190:318] = b' ' * 128
    pvd[318:446] = b' ' * 128
    pvd[446:574] = b'FFBE PSP (homebrew)'.ljust(128)
    pvd[574:702] = b'PSP GAME'.ljust(128)
    pvd[702:813] = b' ' * 111
    d = vol_date()
    pvd[813:830] = d
    pvd[830:847] = d
    pvd[847:864] = b'0' * 16 + b'\0'
    pvd[864:881] = b'0' * 16 + b'\0'
    pvd[881] = 1
    pvd[883:883 + len(umd)] = umd   # como en un UMD: ARK lee aquí el id del juego (readGameIdFromISO)
    term = bytearray(SECTOR)
    term[0:7] = b'\xffCD001\x01'

    done = os.path.getsize(iso) if secs and os.path.exists(iso) else 0
    with open(iso, 'r+b' if done else 'wb') as out:
        out.seek(0)
        out.write(b'\0' * (16 * SECTOR))
        out.write(pvd)
        out.write(term)
        for big in (False, True):
            t = path_table(dirs, big)
            out.write(t + b'\0' * (pt_sectors * SECTOR - len(t)))
        for dd in dirs:
            out.write(dir_blob(dd))
        for f in files:
            span = max(1, (f.size + SECTOR - 1) // SECTOR) * SECTOR
            if f.lba * SECTOR + span <= done:
                continue                      # ya escrito en una vuelta anterior
            if secs and time.time() - t0 > secs:
                out.truncate(f.lba * SECTOR)
                print(f'incompleto: {f.lba * SECTOR / 1024 ** 3:.2f} de {total * SECTOR / 1024 ** 3:.2f} GB; '
                      'vuelve a correrlo igual para seguir')
                return 2
            out.seek(f.lba * SECTOR)
            if f.data is not None:
                out.write(f.data)
                n = len(f.data)
            else:
                n = 0
                with open(f.path, 'rb') as src:
                    while True:
                        buf = src.read(1 << 20)
                        if not buf:
                            break
                        out.write(buf)
                        n += len(buf)
            out.write(b'\0' * (span - n))
        out.truncate(total * SECTOR)
    print(f'{iso}: {total * SECTOR / 1024 ** 3:.2f} GB, {len(files)} archivos')
    print('dentro del ISO:', ', '.join(inside))
    if outside:
        print('van en ms0:/FFBEPSP/ (no caben en el ISO):', ', '.join(outside))
        if extra:
            for n in outside:
                src, dst = os.path.join(game, n), os.path.join(extra, n)
                if os.path.isdir(src):
                    shutil.copytree(src, dst, dirs_exist_ok=True)
                else:
                    os.makedirs(extra, exist_ok=True)
                    shutil.copy2(src, dst)
            print('copiadas en', extra)
    return 0


def iter_nodes(n):
    yield n
    for c in n.children:
        yield from iter_nodes(c)


if __name__ == '__main__':
    sys.exit(main())
