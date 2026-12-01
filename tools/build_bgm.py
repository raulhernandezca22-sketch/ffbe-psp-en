#!/usr/bin/env python3
"""Música (BGM) de FFBE para la PSP.

  python3 build_bgm.py MST SERVER CPKDIR SALIDA [--world 1] [--names a.acb,b.acb] [--kbps 96] [--desde-datos FFBEBATTLE]

Cada pista del original es un `.acb` de CRI (native/common_lang/sound/bgm/android/VerN_<nombre>.acb) con
un AWB dentro (AFS2) y una sola onda HCA.  La HCA de FFBE usa el cifrado de tipo 1 (tabla fija, sin
clave: `ciph` = 1), que se quita aquí; ffmpeg la decodifica.  El bloque `loop` de la HCA da el bucle en
bloques de 1024 muestras (como vgmstream: inicio = bloque × 1024 + retraso de inicio, fin = bloque × 1024
+ 1024 − relleno; ffmpeg no salta el retraso del codificador, así que esas posiciones valen tal cual).

La PSP decodifica MP3 con su hardware (sceMp3), así que cada pista se parte en dos MP3: la introducción
(del retraso del codificador HCA al inicio del bucle) y el cuerpo del bucle (del inicio al fin).  LAME
mete 1105 muestras de retraso al principio de cada MP3 (576 del codificador + 529 del decodificador,
medido); la PSP se las salta y corta cada parte en su número exacto de muestras, así el bucle no tiene
hueco.  Pistas sin bucle (fanfarrias) = solo introducción.

Salida: SALIDA/bgm/<nombre>.fbm
  'FBM1', u32 frecuencia, u32 muestras a saltar (1105), u32 muestras de la intro, u32 muestras del bucle,
  u32 desplazamiento y tamaño de la intro, u32 desplazamiento y tamaño del bucle, relleno hasta 64 B,
  luego los dos MP3.
(y SALIDA/acb/ con los .acb bajados, de caché). music.dat lo escribe build_missions.py.
"""
from __future__ import annotations

import argparse
import json
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_explorations as bx  # noqa: E402

MP3_SKIP = 1105


def crc16(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x8005) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def _table1() -> bytes:
    t = [0] * 256
    v = 0
    for i in range(1, 255):
        v = (v * 13 + 11) & 0xFF
        if v in (0, 0xFF):
            v = (v * 13 + 11) & 0xFF
        t[i] = v
    t[255] = 0xFF
    return bytes(t)


TABLE1 = _table1()


def hca_from_acb(data: bytes) -> bytes:
    i = data.find(b'HCA\0')
    if i < 0:
        i = data.find(bytes([0xC8, 0xC3, 0xC1, 0x00]))   # cabecera enmascarada (no se ha visto en FFBE)
    if i < 0:
        raise ValueError('sin HCA')
    hsize = struct.unpack('>H', data[i + 6:i + 8])[0]
    hdr = data[i:i + hsize]
    fi = hdr.find(b'fmt\0')
    blocks = struct.unpack('>I', hdr[fi + 8:fi + 12])[0]
    ci = hdr.find(b'comp')
    if ci < 0:
        ci = hdr.find(b'dec\0')
    bsize = struct.unpack('>H', hdr[ci + 4:ci + 6])[0]
    return data[i:i + hsize + blocks * bsize]


def hca_info_and_plain(d: bytes):
    """Quita el cifrado de tipo 1 (recalculando los CRC) y devuelve (hca, info)."""
    d = bytearray(d)
    hsize = struct.unpack('>H', d[6:8])[0]
    fi = d.find(b'fmt\0')
    ch = d[fi + 4]
    rate = int.from_bytes(d[fi + 5:fi + 8], 'big')
    blocks, delay, pad = struct.unpack('>IHH', d[fi + 8:fi + 16])
    ci = d.find(b'comp')
    if ci < 0 or ci > hsize:
        ci = d.find(b'dec\0')
    bsize = struct.unpack('>H', d[ci + 4:ci + 6])[0]
    loop = None
    li = d.find(b'loop')
    if 0 <= li < hsize:
        ls, le, lsd, lep = struct.unpack('>IIHH', d[li + 4:li + 16])
        loop = (ls * 1024 + lsd, le * 1024 + 1024 - lep)
    ph = d.find(b'ciph')
    typ = struct.unpack('>H', d[ph + 4:ph + 6])[0] if 0 <= ph < hsize else 0
    if typ not in (0, 1):
        raise ValueError(f'cifrado HCA de tipo {typ}')
    if typ == 1:
        d[ph + 4:ph + 6] = b'\0\0'
        d[hsize - 2:hsize] = struct.pack('>H', crc16(d[:hsize - 2]))
        for b in range(blocks):
            o = hsize + b * bsize
            body = bytes(TABLE1[x] for x in d[o:o + bsize - 2])
            d[o:o + bsize - 2] = body
            d[o + bsize - 2:o + bsize] = struct.pack('>H', crc16(body))
    total = blocks * 1024 - pad
    return bytes(d), {'channels': ch, 'rate': rate, 'delay': delay, 'end': total, 'loop': loop}


def encode(wav: Path, start: int, end: int, out: Path, kbps: int) -> int:
    with wave.open(str(wav)) as w:   # cerrado antes de borrar la carpeta temporal (Windows: WinError 32)
        w.setpos(start)
        frames = w.readframes(end - start)
        nch, rate = w.getnchannels(), w.getframerate()
    part = out.with_suffix('.part.wav')
    with wave.open(str(part), 'wb') as o:
        o.setnchannels(nch)
        o.setsampwidth(2)
        o.setframerate(rate)
        o.writeframes(frames)
    subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-i', str(part), '-ac', '2',
                    '-c:a', 'libmp3lame', '-b:a', f'{kbps}k', '-write_xing', '0', '-id3v2_version', '0',
                    str(out)], check=True)
    part.unlink()
    return end - start


def convert(acb: bytes, out: Path, kbps: int) -> dict:
    hca, info = hca_info_and_plain(hca_from_acb(acb))
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / 'a.hca').write_bytes(hca)
        subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-i', str(td / 'a.hca'),
                        '-ac', '2', str(td / 'a.wav')], check=True)
        with wave.open(str(td / 'a.wav')) as w:
            n = w.getnframes()
        start = info['delay']
        loop = info['loop']
        if loop and start < loop[0] < loop[1] <= n:
            a = encode(td / 'a.wav', start, loop[0], td / 'i.mp3', kbps) if loop[0] - start > 1152 else 0
            b = encode(td / 'a.wav', loop[0], loop[1], td / 'l.mp3', kbps)
        else:
            a = encode(td / 'a.wav', start, min(info['end'], n), td / 'i.mp3', kbps)
            b = 0
        intro = (td / 'i.mp3').read_bytes() if a else b''
        body = (td / 'l.mp3').read_bytes() if b else b''
    head = bytearray(64)
    struct.pack_into('<4sIIIIIIII', head, 0, b'FBM1', info['rate'], MP3_SKIP, a, b,
                     64, len(intro), 64 + len(intro), len(body))
    out.write_bytes(bytes(head) + intro + body)
    return {'intro': a, 'loop': b, 'bytes': out.stat().st_size}


def ndjson(path: Path):
    return [json.loads(line) for line in path.open(encoding='utf-8') if line.strip()]


def phase_rows(server: Path):
    lines = (server / 'content/battle/F_MISSION_PHASE_MST.tsv').read_text(encoding='utf-8').replace('\r\n', '\n').split('\n')
    fields = json.loads(lines[0].lstrip('#').strip())['fields']
    return [dict(zip(fields, line.split('\t'))) for line in lines[1:] if line]


def wanted(mst: Path, server: Path, world: str | None, cpkdir: Path) -> set[str]:
    """Pistas de un mundo: batalla (fases), campo de las misiones (bs60p4LC), pueblos (bs60p4LC),
    las que piden los guiones de mapa (0xf, por nombre) y las fijas (menú la003, fin de batalla la009)."""
    res = {r['Nnb20keZ']: r['pJ56sAEo'] for r in ndjson(mst / 'F_RESOURCE_MAP_MST.ndjson')
           if r['drE35YcF'] == 'sound'}
    missions = {r['qo3PECw6']: r for r in ndjson(mst / 'F_MISSION_MST.ndjson')}
    out = {'la003_mypage_normal1.acb', 'la009_battleend.acb', 'la005_battle1.acb', 'la006_battle_normalboss.acb'}
    for p in phase_rows(server):
        m = missions.get(p['qo3PECw6'])
        if m and (world is None or m['9Pb24aSy'] == world) and p.get('YS9kfCX7') in res:
            out.add(res[p['YS9kfCX7']])
    for m in missions.values():
        if (world is None or m['9Pb24aSy'] == world) and m.get('bs60p4LC') in res:
            out.add(res[m['bs60p4LC']])
    for t in ndjson(mst / 'F_TOWN_MST.ndjson'):
        if (world is None or t['9Pb24aSy'] == world) and t.get('bs60p4LC') in res:
            out.add(res[t['bs60p4LC']])
    import build_maps as bm
    import mapbin

    def scan(evs):
        for ev in evs:
            for pg in ev['pages']:
                sc = pg['script']
                i = 0
                while i + 3 <= len(sc):
                    op, ln = sc[i], (sc[i + 1] << 8) | sc[i + 2]
                    if op == 0xf:                 # playBgm(nombre)
                        n = struct.unpack('>H', sc[i + 3:i + 5])[0]
                        out.add(sc[i + 5:i + 5 + n].decode('latin1'))
                    i += 3 + ln
    for f in sorted(cpkdir.glob('*.cpk')):      # guiones de mapas, pisos y escenas ya bajados
        c = bm.Cpk(f)
        stem = f.name.split('_', 1)[1][:-4]
        for e in c.entries:
            fn = e.path.split('/')[-1]
            try:
                if fn == 'map.bin':
                    for sm in mapbin.parse(c.read(e))['maps']:
                        scan(sm['events'])
                elif fn == stem + '_event.bin':
                    for sm in mapbin.parse_append(c.read(e))['maps']:
                        scan(sm['events'])
            except Exception:  # noqa: BLE001
                pass
    return out



def from_data(folder: Path, known: set[str]) -> set[str]:
    """Las pistas que usa el juego armado: las de music.dat que alguna oleada, misión, pueblo o escena nombra
    (build_missions.write_music; su tabla de nombres trae todos los recursos de sonido) y las que los guiones
    piden por nombre (comandos 12 y 19, en el bloque de texto de scripts.dat)."""
    import re
    out: set[str] = set()
    music = folder / 'music.dat'
    if music.exists():
        d = music.read_bytes()
        n, waves, mis, towns, scenes = struct.unpack_from('<5I', d, 4)
        at = 24
        names = {}
        for _ in range(n):
            rid, nm = struct.unpack_from('<I44s', d, at)
            names[rid] = nm.split(b'\0')[0].decode('latin1')
            at += 48
        used = set(struct.unpack_from(f'<{waves}I', d, at))
        at += 4 * waves
        for _ in range(mis + towns + scenes):
            used.add(struct.unpack_from('<II', d, at)[1])
            at += 8
        out |= {names[r] + '.acb' for r in used if r in names}
    scripts = folder / 'scripts.dat'
    if scripts.exists():
        out |= {m.decode() + '.acb' for m in re.findall(rb'[A-Za-z0-9_]+', scripts.read_bytes())}
    return out & known

def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('mst', type=Path)
    ap.add_argument('server', type=Path)
    ap.add_argument('cpkdir', type=Path)
    ap.add_argument('out', type=Path)
    ap.add_argument('--world', default='1')
    ap.add_argument('--names', default='')
    ap.add_argument('--kbps', type=int, default=96)
    ap.add_argument('--desde-datos', type=Path, default=None,
                    help='suma las pistas que nombra algún .dat de esa carpeta (music.dat, scripts.dat…)')
    args = ap.parse_args()
    names = set(filter(None, args.names.split(','))) or wanted(args.mst, args.server, args.world or None,
                                                               args.cpkdir)
    allm = bx.members()
    by = {}
    for k in allm:
        f = k.split('/')[-1]
        if '/sound/bgm/' in k and f.startswith('Ver'):
            stem = f.split('_', 1)[1]
            if stem not in by or int(f[3:].split('_')[0]) > int(by[stem][3:].split('_')[0]):
                by[stem] = f
    if args.desde_datos and not args.names:   # pistas que piden los datos ya armados
        names |= from_data(args.desde_datos, set(by))
    (args.out / 'bgm').mkdir(parents=True, exist_ok=True)
    cache = args.out / 'acb'
    cache.mkdir(exist_ok=True)
    total = 0
    for nm in sorted(names):
        dst = args.out / 'bgm' / (nm[:-4] + '.fbm')
        if dst.exists():
            total += dst.stat().st_size
            continue
        if nm not in by:
            print('falta', nm)
            continue
        try:
            r = convert(Path(bx.fetch(by[nm], cache, allm)).read_bytes(), dst, args.kbps)
            total += r['bytes']
            print(nm, r)
        except Exception as ex:  # noqa: BLE001
            print('ERROR', nm, ex)
    print(f'{len(names)} pistas, {total / 1e6:.1f} MB')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
