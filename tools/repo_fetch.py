#!/usr/bin/env python3
"""Baja del repo exvius-offline solo los archivos que hacen falta para la PSP, sin bajar los ~18 GB enteros.

Los datos del repo van en paquetes .zip de GitHub Releases (lista en `data/latest.json`); cada zip se guarda sin
comprimir (o con deflate), así que con peticiones HTTP por rango se lee su directorio central y luego se baja cada
archivo suelto.

  python3 repo_fetch.py index  REPO/data/latest.json indice.json      # lee el directorio de los 23 paquetes
  python3 repo_fetch.py list   indice.json 'static/mst_decoded/*'     # qué hay
  python3 repo_fetch.py get    indice.json 'PATRÓN' [PATRÓN…] SALIDA [--flat]

`get` deja cada archivo en SALIDA/<ruta del zip> (o en SALIDA/<nombre> con --flat) y se salta los que ya están
con su tamaño. Si un archivo está en varios paquetes, se usa el último del índice (el más nuevo). Hace falta
`curl` (va por el proxy del sistema si lo hay).
"""
import fnmatch
import json
import os
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor


def http_range(url, start, end):
    r = subprocess.run(['curl', '-sfL', '-r', f'{start}-{end}', url], capture_output=True, timeout=1800)
    if r.returncode:
        raise RuntimeError(f'curl {r.returncode}: {url} {start}-{end}')
    return r.stdout


def read_directory(url, size):
    """(nombre, desplazamiento de la cabecera local, tamaño comprimido, método) de cada archivo del zip."""
    tail = http_range(url, max(0, size - 65558), size - 1)
    i = tail.rfind(b'PK\x05\x06')
    if i < 0:
        raise RuntimeError('sin EOCD: ' + url)
    n, cd_size, cd_off = struct.unpack_from('<HII', tail, i + 10)
    if cd_off == 0xFFFFFFFF or n == 0xFFFF:   # zip64
        j = tail.rfind(b'PK\x06\x07', 0, i)
        (eocd64,) = struct.unpack_from('<Q', tail, j + 8)
        rec = http_range(url, eocd64, eocd64 + 55)
        n, cd_size, cd_off = struct.unpack_from('<QQQ', rec, 32)
    cd = http_range(url, cd_off, cd_off + cd_size - 1)
    out, p = [], 0
    for _ in range(n):
        if cd[p:p + 4] != b'PK\x01\x02':
            break
        method, csize, usize, nl, el, cl = (struct.unpack_from('<H', cd, p + 10)[0],) + struct.unpack_from('<IIHHH', cd, p + 20)
        (lho,) = struct.unpack_from('<I', cd, p + 42)
        name = cd[p + 46:p + 46 + nl].decode('utf-8', 'replace')
        extra = cd[p + 46 + nl:p + 46 + nl + el]
        q = 0
        while q + 4 <= len(extra):   # zip64: los tamaños y el desplazamiento que no caben en 32 bits
            hid, hsz = struct.unpack_from('<HH', extra, q)
            if hid == 1:
                vals, r = [], q + 4
                for v in (usize, csize, lho):
                    if v == 0xFFFFFFFF:
                        vals.append(struct.unpack_from('<Q', extra, r)[0]); r += 8
                    else:
                        vals.append(v)
                usize, csize, lho = vals
            q += 4 + hsz
        if not name.endswith('/'):
            out.append((name, lho, csize, method))
        p += 46 + nl + el + cl
    return out


def cmd_index(latest, out):
    packs = json.load(open(latest, encoding='utf-8'))['packs']
    index = {'packs': {p['id']: p['url'] for p in packs}, 'files': {}}
    for p in packs:
        try:
            rows = read_directory(p['url'], int(p['size']))
        except Exception as exc:  # noqa: BLE001 - un paquete roto no para los demás
            print('  falló', p['id'], exc)
            continue
        for name, lho, csize, method in rows:
            index['files'].setdefault(name, []).append([p['id'], lho, csize, method])
        print(f"{p['id']}: {len(rows)} archivos")
    json.dump(index, open(out, 'w'), separators=(',', ':'))
    print(f"{out}: {len(index['files'])} archivos en {len(index['packs'])} paquetes")


def matches(index, patterns):
    return sorted(n for n in index['files'] if any(fnmatch.fnmatch(n, pat) for pat in patterns))


def fetch_one(index, name, dest):
    pid, lho, csize, method = index['files'][name][-1]
    if os.path.exists(dest) and method == 0 and os.path.getsize(dest) == csize:
        return 0
    url = index['packs'][pid]
    head = http_range(url, lho, lho + 29)
    nl, el = struct.unpack_from('<HH', head, 26)
    data = http_range(url, lho + 30 + nl + el, lho + 30 + nl + el + csize - 1) if csize else b''
    if method == 8:
        data = zlib.decompress(data, -15)
    os.makedirs(os.path.dirname(dest) or '.', exist_ok=True)
    with open(dest + '.part', 'wb') as f:
        f.write(data)
    os.replace(dest + '.part', dest)
    return len(data)


def cmd_get(index_path, args):
    flat = '--flat' in args
    args = [a for a in args if a != '--flat']
    patterns, out = args[:-1], args[-1]
    index = json.load(open(index_path))
    names = matches(index, patterns)

    def job(name):
        dest = os.path.join(out, os.path.basename(name) if flat else name)
        return fetch_one(index, name, dest)

    # los comprimidos (deflate) no se pueden comparar por tamaño: SALIDA/.bajados.json guarda de qué paquete y
    # posición salió cada uno, para no volver a bajarlos en la siguiente corrida
    hecho_path = os.path.join(out, '.bajados.json')
    try:
        hecho = json.load(open(hecho_path))
    except (OSError, ValueError):
        hecho = {}

    def job2(name):
        dest = os.path.join(out, os.path.basename(name) if flat else name)
        src = index['files'][name][-1]
        if hecho.get(name) == src[:3] and os.path.exists(dest):
            return 0
        n = fetch_one(index, name, dest)
        hecho[name] = src[:3]
        return n

    os.makedirs(out, exist_ok=True)
    try:
        with ThreadPoolExecutor(8) as ex:
            total = sum(ex.map(job2, names))
    finally:
        with open(hecho_path + '.part', 'w') as f:
            json.dump(hecho, f, separators=(',', ':'))
        os.replace(hecho_path + '.part', hecho_path)
    print(f'{len(names)} archivos, {total / 1e6:.1f} MB nuevos en {out}')


def main(argv):
    if len(argv) >= 3 and argv[0] == 'index':
        cmd_index(argv[1], argv[2])
    elif len(argv) >= 3 and argv[0] == 'list':
        index = json.load(open(argv[1]))
        for n in matches(index, argv[2:]):
            print(n, index['files'][n][-1][2])
    elif len(argv) >= 4 and argv[0] == 'get':
        cmd_get(argv[1], argv[2:])
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
