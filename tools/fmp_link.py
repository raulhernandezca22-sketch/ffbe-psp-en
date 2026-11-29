#!/usr/bin/env python3
"""Comparte las hojas de un mapa entre varios .fmp (escenas de historia sobre el mismo mapa).

Forzado por la PSP: las 1,795 escenas del repo usan solo 552 mapas distintos; cada escena trae el mapa entero
(unos 3.7 MB), así que todas juntas pasarían de 6.5 GB. Con esto cada mapa guarda sus hojas una vez en
`maps/sb/<mapa>.fmi` y cada escena solo lo suyo (eventos, textos y las hojas que no son del mapa, como NPC).

  .fmi: 'FMI1', u32 n.º hojas, 8 B de relleno; luego paleta (1 KB) y píxeles de cada hoja, alineados a 16.
  .fmp enlazado: la palabra de versión (cabecera +4) lleva el bit 31; en +64 van 32 B con el nombre del .fmi
  (sin extensión, terminado en 0) y la tabla de hojas empieza en +96. Una hoja del .fmi tiene en su pal_off y
  pix_off el bit 31 puesto: el resto es el desplazamiento dentro del .fmi.

Uso como módulo: `pack(fmp) -> (fmi, índice)`, `link(fmp, nombre, índice) -> fmp enlazado` y `zip(datos)`.

Además (forzado por la PSP) los .fmp / .fmi pueden ir comprimidos: 'FZL1', u32 tamaño original, zlib. Los mapas
quedan ~6 veces más chicos y se leen antes de la Memory Stick; `fieldmap_load` los descomprime.

  python3 fmp_link.py zip ARCHIVO…      # comprime en su sitio los que no lo estén
  python3 fmp_link.py zippak ARCHIVO…   # paquetes FPK1 (units_lo, monsters, vcards…): cada entrada por separado

En los .pak cada entrada sigue suelta (el juego lee solo la que necesita) pero comprimida con el mismo 'FZL1';
`assets_load` y `fbu_load_range` las descomprimen. Las unidades y los monstruos quedan en ~11 %.
"""
import hashlib
import os
import struct
import sys
import zlib

IMG_REC = 24
LINK = 0x80000000


def _align(n, a=16):
    return (n + a - 1) & ~(a - 1)


def _images(blob):
    h = struct.unpack_from('<16I', blob, 0)
    nimg, tab = h[2], h[4]
    out = []
    for k in range(nimg):
        tw, th, w, hh, pal, pix, sh, nx, grid = struct.unpack_from('<HHHHIIHHI', blob, tab + IMG_REC * k)
        out.append((tw, th, w, hh, pal, pix, sh, nx, grid))
    return h, out


def _key(blob, im):
    tw, th, _w, _h, pal, pix = im[:6]
    if not tw:
        return None
    return hashlib.sha1(bytes(blob[pal:pal + 1024]) + bytes(blob[pix:pix + tw * th])).digest()


def pack(fmp: bytes):
    """Hojas de un mapa → (.fmi, {hash: (pal_off, pix_off)})."""
    _h, ims = _images(fmp)
    out = bytearray(struct.pack('<4sI8x', b'FMI1', len(ims)))
    idx = {}
    for im in ims:
        k = _key(fmp, im)
        if k is None or k in idx:
            continue
        tw, th, pal, pix = im[0], im[1], im[4], im[5]
        out += b'\0' * (_align(len(out)) - len(out))
        po = len(out)
        out += fmp[pal:pal + 1024]
        out += b'\0' * (_align(len(out)) - len(out))
        xo = len(out)
        out += fmp[pix:pix + tw * th]
        idx[k] = (po, xo)
    out += b'\0' * (_align(len(out)) - len(out))
    return bytes(out), idx


def link(fmp: bytes, name: str, idx: dict) -> bytes:
    """El .fmp con las hojas que están en el .fmi como referencias (y sin sus bytes)."""
    h, ims = _images(fmp)
    if h[1] & LINK:
        raise ValueError('ya enlazado')
    nimg, tab, sub = h[2], h[4], h[5]
    nb = name.encode('ascii')
    if len(nb) > 31:
        raise ValueError('nombre largo: ' + name)
    new = bytearray(fmp[:64]) + nb + b'\0' * (32 - len(nb))
    new_tab = len(new)
    new += b'\0' * (IMG_REC * nimg)
    new += b'\0' * (_align(len(new)) - len(new))
    shared = 0
    for k, im in enumerate(ims):
        tw, th, w, hh, pal, pix, sh, nx, grid = im
        key = _key(fmp, im)
        if key is None:
            np_, nx_ = 0, 0
        elif key in idx:
            np_, nx_ = idx[key][0] | LINK, idx[key][1] | LINK
            shared += 1
        else:
            new += b'\0' * (_align(len(new)) - len(new))
            np_ = len(new)
            new += fmp[pal:pal + 1024]
            new += b'\0' * (_align(len(new)) - len(new))
            nx_ = len(new)
            new += fmp[pix:pix + tw * th]
        struct.pack_into('<HHHHIIHHI', new, new_tab + IMG_REC * k, tw, th, w, hh, np_, nx_, sh, nx, grid)
    new += b'\0' * (_align(len(new)) - len(new))
    delta = len(new) - sub          # todo lo que va después de las hojas se corre delta bytes
    new += fmp[sub:]
    hv = list(h)
    hv[1] |= LINK
    hv[4] = new_tab
    for i in (5, 6, 8, 10, 11):     # submapas, textos, quién habla, exploración, cofres
        if hv[i]:
            hv[i] += delta
    struct.pack_into('<4s15I', new, 0, b'FMP2', *hv[1:])
    nsub = h[3]
    for k in range(nsub):           # la tabla de submapas guarda desplazamientos absolutos
        o = hv[5] + 4 * k
        struct.pack_into('<I', new, o, struct.unpack_from('<I', new, o)[0] + delta)
    return bytes(new)


def zip(data: bytes) -> bytes:
    if data[:4] == b'FZL1':
        return data
    return b'FZL1' + struct.pack('<I', len(data)) + zlib.compress(data, 9)


def unzip(data: bytes) -> bytes:
    if data[:4] != b'FZL1':
        return data
    return zlib.decompress(data[8:])


def zip_pak(raw: bytes) -> bytes:
    """FPK1: 'FPK1', u32 n, 8 B; n × (u32 id, u32 desplazamiento, u32 tamaño); datos alineados a 16."""
    if raw[:4] != b'FPK1':
        raise ValueError('no es FPK1')
    n = struct.unpack_from('<I', raw, 4)[0]
    ents = [struct.unpack_from('<III', raw, 16 + 12 * i) for i in range(n)]
    head = bytearray(raw[:16 + 12 * n])
    body = bytearray()
    start = len(head) + ((-len(head)) % 16)
    for i, (eid, off, size) in enumerate(ents):
        z = zip(raw[off:off + size])
        body += b'\0' * ((-(start + len(body))) % 16)
        struct.pack_into('<III', head, 16 + 12 * i, eid, start + len(body), len(z))
        body += z
    return bytes(head) + b'\0' * (start - len(head)) + bytes(body)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'zippak':
        for name in sys.argv[2:]:
            with open(name, 'rb') as f:
                raw = f.read()
            n = struct.unpack_from('<I', raw, 4)[0]
            if n and raw[struct.unpack_from('<I', raw, 20)[0]:][:4] == b'FZL1':
                continue
            z = zip_pak(raw)
            with open(name + '.tmp', 'wb') as f:
                f.write(z)
            os.replace(name + '.tmp', name)
            print(name, len(raw) // 1000000, '->', len(z) // 1000000, 'MB')
        sys.exit(0)
    if len(sys.argv) < 3 or sys.argv[1] != 'zip':
        print(__doc__)
        sys.exit(1)
    before = after = 0
    for name in sys.argv[2:]:
        with open(name, 'rb') as f:
            raw = f.read()
        z = zip(raw)
        before += len(raw)
        after += len(z)
        if z is not raw:
            with open(name, 'wb') as f:
                f.write(z)
    print(f'{len(sys.argv) - 2} archivos: {before / 1e6:.1f} MB -> {after / 1e6:.1f} MB')
