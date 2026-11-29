#!/usr/bin/env python3
"""Arma los videos de invocación de los espers (espers/movies/<ataque>.fmv) desde los .usm del juego.

  python build_summon_movies.py CARPETA_MST CARPETA_USM SALIDA [--calidad 5] [--solo SLN001]

CARPETA_MST: F_BEAST_SKILL_MST (ataque del esper 76LymtEu → video q4f9IdMs, p. ej. 10101 → SLN001.usm)
CARPETA_USM: los .usm sacados de native/common_lang/sd/beast/Ver*_beastMovie<N>[b|c]_common.cpk (uno por
             paquete; el 23 trae los tres GRD_*_lapis4)

Lo que hace el original (BattleSummonCutinScene → BattleMovieCutinScene, MovieUtil::createMovieSprite): el
video ocupa la pantalla entera del teléfono (640 × 1136, vertical), a 29.97 cuadros por segundo, con su canal
alfa (@ALP: el principio aparece fundido sobre la batalla) y su sonido (@SFA, HCA o ADX estéreo); tocar la
pantalla lo salta; al terminar, un rectángulo blanco que se desvanece en 1 s.

Lo que cambia por la PSP (pantalla horizontal de 480 × 272): cada cuadro se guarda ya girado 90° (la parte de
arriba del video queda a la izquierda) a 480 × 272, en JPEG para el decodificador de la consola
(sceJpegDecodeMJpeg). La PSP lo muestra así en pantalla completa (modo «Girado»: se gira la consola como un
libro) o lo vuelve a poner de pie a 153 × 272 en el centro (modo «Vertical»); se elige en Opciones.
El alfa solo se guarda en los cuadros que no son opacos (gris en un JPEG aparte); el sonido, en IMA ADPCM
estéreo a 44 100 Hz (un bloque por canal, como tools/ima.c).

Formato .fmv (little endian):
  "FMV1", u32 cuadros, u32 fps×1000 (29970), u32 muestras de sonido, u32 desplazamiento y tamaño del canal
  izquierdo, u32 desplazamiento y tamaño del derecho, 16 B libres (48 B de cabecera);
  por cuadro 16 B: u32 desplazamiento y tamaño del JPEG, u32 desplazamiento y tamaño del JPEG del alfa
  (0, 0 si es opaco)… el byte alto del tamaño del alfa es el alfa medio del cuadro (0..255).
"""
from __future__ import annotations

import io
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).parent))
from build_se import adpcm  # noqa: E402
from cpk import read_utf  # noqa: E402

W, H = 480, 272
RATE = 44100
OPAQUE = 250


def demux(data: bytes) -> tuple[dict, dict]:
    """Separa las secuencias @SFV, @ALP y @SFA del .usm (CRID) y lee sus cabeceras @UTF."""
    streams, info = {}, {}
    p = 0
    while p + 16 <= len(data):
        sig = data[p:p + 4]
        size = struct.unpack_from('>I', data, p + 4)[0]
        hoff, pad = struct.unpack_from('>HH', data, p + 8)
        kind = data[p + 15] & 3
        body = data[p + 8 + hoff:p + 8 + size - pad]
        name = sig[1:].decode('latin-1')
        if sig in (b'@SFV', b'@SFA', b'@ALP'):
            if kind == 0:
                streams.setdefault(name, bytearray()).extend(body)
            elif kind == 1 and name not in info:
                at = body.find(b'@UTF')
                if at >= 0:
                    info[name] = read_utf(body[at:])[0]
        p += 8 + size
    return streams, info


def ffmpeg(*args, data: bytes | None = None) -> bytes:
    return subprocess.run(['ffmpeg', '-v', 'error', *args], input=data, capture_output=True, check=True).stdout


def build(usm: Path, out: Path, quality: int) -> tuple[int, int]:
    streams, info = demux(usm.read_bytes())
    frames = int(info['SFV']['total_frames'])
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        (tmp / 'v.m1v').write_bytes(streams['SFV'])
        # escalar a 272 × 480 y girar 90° en sentido antihorario (arriba del video → izquierda)
        ffmpeg('-f', 'mpegvideo', '-i', str(tmp / 'v.m1v'), '-vf', f'scale={H}:{W}:flags=lanczos,transpose=2',
               '-pix_fmt', 'yuvj420p', '-q:v', str(quality), '-frames:v', str(frames), str(tmp / 'f%05d.jpg'))
        jpegs = sorted(tmp.glob('f*.jpg'))
        alpha = b''
        if 'ALP' in streams:
            (tmp / 'a.m1v').write_bytes(streams['ALP'])
            alpha = ffmpeg('-f', 'mpegvideo', '-i', str(tmp / 'a.m1v'), '-vf',
                           f'scale={H}:{W}:flags=bilinear,transpose=2,format=gray', '-frames:v', str(frames),
                           '-f', 'rawvideo', '-')
        pcm = b''
        if 'SFA' in streams:
            (tmp / 'a.hca').write_bytes(streams['SFA'])
            src_rate = int(info['SFA']['sampling_rate'])
            total = int(info['SFA']['total_samples']) * RATE // src_rate
            fmt = 'adx' if streams['SFA'][:2] == b'\x80\x00' else 'hca'   # unos traen ADX en vez de HCA
            pcm = ffmpeg('-f', fmt, '-i', str(tmp / 'a.hca'), '-f', 's16le', '-ac', '2', '-ar', str(RATE), '-')
            pcm = pcm[:total * 4]
        count = len(jpegs)
        table, blob = [], bytearray()
        for i, path in enumerate(jpegs):
            jpg = path.read_bytes()
            off = 48 + count * 16 + len(blob)
            blob += jpg
            while len(blob) % 4:
                blob += b'\0'
            aoff = asize = 0
            mean = 255
            plane = alpha[i * W * H:(i + 1) * W * H]
            if len(plane) == W * H and min(plane) < OPAQUE:
                img = Image.frombytes('L', (W, H), plane)
                mean = sum(img.histogram()[k] * k for k in range(256)) // (W * H)
                buf = io.BytesIO()
                img.convert('RGB').save(buf, 'JPEG', quality=90)
                aoff, asize = 48 + count * 16 + len(blob), len(buf.getvalue())
                blob += buf.getvalue()
                while len(blob) % 4:
                    blob += b'\0'
            table.append(struct.pack('<IIII', off, len(jpg), aoff, asize | (min(255, mean) << 24)))
        samples = len(pcm) // 4
        left = b''.join(pcm[k:k + 2] for k in range(0, samples * 4, 4))
        right = b''.join(pcm[k + 2:k + 4] for k in range(0, samples * 4, 4))
        la = adpcm(left, 0)[0] if samples else b''
        ra = adpcm(right, 0)[0] if samples else b''
        base = 48 + count * 16 + len(blob)
        head = struct.pack('<4sIIIIIII16x', b'FMV1', count, 29970, samples, base, len(la), base + len(la), len(ra))
        out.write_bytes(head + b''.join(table) + bytes(blob) + la + ra)
        return count, out.stat().st_size


def main() -> int:
    args = sys.argv[1:]
    quality = 5
    only = None
    if '--calidad' in args:
        i = args.index('--calidad'); quality = int(args[i + 1]); del args[i:i + 2]
    if '--solo' in args:
        i = args.index('--solo'); only = args[i + 1]; del args[i:i + 2]
    if len(args) != 3:
        print(__doc__)
        return 1
    mst, usm_dir, out = Path(args[0]), Path(args[1]), Path(args[2])
    out.mkdir(parents=True, exist_ok=True)
    total = 0
    for line in (mst / 'F_BEAST_SKILL_MST.ndjson').read_text(encoding='utf-8').splitlines():
        row = json.loads(line)
        movie = row.get('q4f9IdMs') or ''
        if not movie or (only and not movie.startswith(only)):
            continue
        src = usm_dir / movie
        if not src.exists():
            print('falta', movie)
            continue
        frames, size = build(src, out / f"{int(row['76LymtEu'])}.fmv", quality)
        total += size
        print(f"{row['76LymtEu']} {movie}: {frames} cuadros, {size // 1024} KB", flush=True)
    print(f'total {total // 1024 // 1024} MB')
    return 0


if __name__ == '__main__':
    sys.exit(main())
