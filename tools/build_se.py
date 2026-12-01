#!/usr/bin/env python3
"""Efectos de sonido de los mapas (comandos 0x10 y 0x69 de los guiones) para la PSP.

  python3 build_se.py [--adpcm] SE.acb System.acb USADOS.json [USADOS2.json ...] SALIDA
  python3 build_se.py [--adpcm] --todos SE.acb System.acb SALIDA      # todos los cues

MapScriptData::doScript: 0x10 int → LapisSoundPlayer::playCommonSe(id) (SE.acb, loadCommonSeAcb) y
0x69 int → playSystemSe(id) (System.acb, loadSystemSeAcb); el id es el CueId del .acb.  0x6a int cuadros
→ fadeOutSe(cuadros / 30 × 1000 ms), o stopSe() si es 0.  Los dos .acb están en
native/common_lang/sound/se/android/ (Ver36_SE.acb, Ver15_System.acb).

Estructura del .acb (tablas @UTF): Cue (CueId, ReferenceType 3 = Sequence) → Sequence (Type 0 todas
las pistas a la vez, 3 una al azar; TrackIndex u16[]) → Track (EventIndex) → comandos del evento
(CommandTable o TrackEventTable: u16 código, u8 tamaño, datos): 2000 = noteOn (u16 tipo 2, u16 Synth),
2001 = espera (u32 ms) → Synth (ReferenceItems: pares u16 tipo 1 = Waveform / 2 = Synth / 7 = Sequence, u16 índice) →
Waveform (Id o MemoryAwbId en el AWB de dentro, AFS2) → HCA (cifrado de tipo 1, como la música).

USADOS.json = {"16": {"cue": veces, ...}, "105": {...}} (scan_se.py, build_battle_se.py; se pueden dar
varios).  Salida: SALIDA/se/c<cue>.fse (SE.acb) y SALIDA/se/s<cue>.fse (System.acb):
  'FSE1' (por omisión): u16 n.º de variantes, u16 1 = al azar, u32 frecuencia, por variante (16 B) u32 muestras,
  u32 inicio del bucle, u32 fin (0xffffffff = sin bucle), u32 desplazamiento; datos s16 mono.
  Con --adpcm, 'FSE2', u16 n.º de variantes, u16 1 = elegir una al azar / 0 = solo hay una, u32 frecuencia,
  luego por variante (24 B) u32 muestras, u32 inicio del bucle, u32 fin del bucle (0xffffffff = sin bucle),
  u32 desplazamiento, s16 + u8 estado IMA al inicio del bucle, u8 0, u32 0;
  datos IMA ADPCM mono de 4 bits (nibble bajo primero, estado inicial 0, 0; tools/ima.c): el juego entero usa
  ~750 cues (300 MB en PCM, 75 MB así).
"""
from __future__ import annotations

import json
import struct
import shutil
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_bgm import hca_info_and_plain  # noqa: E402
from cpk import read_utf  # noqa: E402

RATE = 44100


def afs2(blob: bytes) -> dict:
    assert blob[:4] == b'AFS2', 'AWB sin AFS2'
    offsize, idsize = blob[5], blob[6]
    count, align = struct.unpack_from('<IH', blob, 8)
    ids = [int.from_bytes(blob[16 + i * idsize:16 + (i + 1) * idsize], 'little') for i in range(count)]
    base = 16 + count * idsize
    offs = [int.from_bytes(blob[base + i * offsize:base + (i + 1) * offsize], 'little') for i in range(count + 1)]
    out = {}
    for i, wid in enumerate(ids):
        s = offs[i]
        s += -s % align
        out[wid] = blob[s:offs[i + 1]]
    return out


class Acb:
    def __init__(self, path: Path):
        self.path = path
        t = read_utf(path.read_bytes())[0]
        self.cues = {r['CueId']: r for r in read_utf(t['CueTable'])}
        self.seqs = read_utf(t['SequenceTable'])
        self.tracks = read_utf(t['TrackTable'])
        self.events = read_utf(t['TrackEventTable'] if t.get('TrackEventTable') else t['CommandTable'])
        self.synths = read_utf(t['SynthTable'])
        self.waves = read_utf(t['WaveformTable'])
        self.awb = afs2(t['AwbFile'])
        self.cache = {}

    def pcm(self, widx: int):
        """Muestras s16 mono a 44.1 kHz de la onda widx y su bucle (inicio, fin) o None."""
        if widx in self.cache:
            return self.cache[widx]
        w = self.waves[widx]
        aid = w.get('MemoryAwbId', w.get('Id'))
        hca, info = hca_info_and_plain(self.awb[aid])
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            (td / 'a.hca').write_bytes(hca)
            subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-i', str(td / 'a.hca'),
                            '-ac', '1', '-ar', str(RATE), str(td / 'a.wav')], check=True)
            with wave.open(str(td / 'a.wav')) as wv:   # cerrado antes de borrar la carpeta (Windows: WinError 32)
                data = wv.readframes(wv.getnframes())
        k = RATE / info['rate']
        start = int(info['delay'] * k)
        end = min(len(data) // 2, int(info['end'] * k))
        samples = data[start * 2:end * 2]
        loop = None
        if info['loop']:
            ls, le = int(info['loop'][0] * k) - start, int(info['loop'][1] * k) - start
            if 0 <= ls < le <= len(samples) // 2:
                loop = (ls, le)
        self.cache[widx] = (samples, loop)
        return self.cache[widx]

    def seq_alternatives(self, qidx: int, depth: int) -> list[list]:
        """Voces de una Sequence como alternativas: las de tipo 2/3/4 (al azar) dan una lista por pista, las demás
        una sola con todas sus pistas a la vez."""
        seq = self.seqs[qidx]
        tracks = [struct.unpack_from('>H', seq['TrackIndex'], i)[0] for i in range(0, len(seq['TrackIndex']), 2)]
        if seq['Type'] in (2, 3, 4):
            return [self.track_voices(t, depth + 1) for t in tracks]
        return [[v for t in tracks for v in self.track_voices(t, depth + 1)]]

    def synth_waves(self, sidx: int, depth: int = 0) -> list:
        """Ondas del Synth: un int por onda, o ('alt', [voces, ...]) para una Sequence a la que remite.

        Tipos de ReferenceItems según el motor de CRI del juego (criAtomCueSheet_SearchWaveformById 0x27d8598, tabla
        de saltos 0x2ff61e8 por tipo − 1): 1 Waveform, 2 y 6 Synth, 3 y 7 Sequence, 5 enlace a otro .acb
        (OutsideLink), 8 BlockSequence.  El 7 lo usan 10 cues de SE.acb (326, 332, 354..361: suman el cue 318, 325 o
        327, p. ej. un golpe al azar entre 3) y los Synth del bloque del cue 110 de System.acb (las secuencias de los
        cues 111 y 112, estallidos al azar)."""
        items = self.synths[sidx]['ReferenceItems']
        out = []
        for i in range(0, len(items), 4):
            typ, idx = struct.unpack_from('>HH', items, i)
            if typ == 1:
                out.append(idx)
            elif typ in (2, 6) and depth < 6:
                out += self.synth_waves(idx, depth + 1)
            elif typ in (3, 7) and depth < 6:
                out.append(('alt', self.seq_alternatives(idx, depth)))
        return out

    def track_voices(self, tidx: int, depth: int = 0) -> list:
        """(retraso en muestras, onda o ('alt', alternativas)) de una pista."""
        if self.tracks[tidx]['EventIndex'] == 0xffff:
            return []
        ev = self.events[self.tracks[tidx]['EventIndex']]['Command']
        p, delay, out = 0, 0, []
        while p + 3 <= len(ev):
            code, size = struct.unpack_from('>HB', ev, p)
            body = ev[p + 3:p + 3 + size]
            p += 3 + size
            if code == 2001 and size == 4:
                delay += struct.unpack('>I', body)[0] * RATE // 1000
            elif code in (2000, 2003) and size >= 4:
                typ, idx = struct.unpack_from('>HH', body)
                if typ == 2:
                    out += [(delay, w) for w in self.synth_waves(idx, depth)]
        return out

    @staticmethod
    def expand(voices: list, limit: int = 16) -> list[list[tuple[int, int]]]:
        """Todas las combinaciones de las alternativas (hasta `limit`): listas de (retraso, onda)."""
        outs = [[]]
        for d, it in voices:
            if isinstance(it, int):
                outs = [o + [(d, it)] for o in outs]
                continue
            new = []
            for o in outs:
                for choice in it[1]:
                    for e in Acb.expand([(d + cd, ci) for cd, ci in choice], limit):
                        new.append(o + e)
            outs = new[:limit]
        return outs

    def block_cue(self, bsidx: int):
        """Cue de tipo 8 (BlockSequence; en el juego solo el 110 de System.acb, fuegos artificiales): las pistas de
        la secuencia (vacías en el 110) y las de su bloque, que dura Length ms y se repite NumLoops veces (65535 = sin
        fin).  Sale una variante con el bloque mezclado y en bucle entero; lo que pasa del final del bloque se suma al
        principio (la vuelta siguiente), como al repetirse."""
        t = read_utf(self.path.read_bytes())[0]
        bseq = read_utf(t['BlockSequenceTable'])[bsidx]
        blocks = read_utf(t['BlockTable'])
        idx = [struct.unpack_from('>H', bseq['BlockIndex'], i)[0] for i in range(0, len(bseq['BlockIndex']), 2)]
        block = blocks[idx[0]]
        n = block['Length'] * RATE // 1000
        tracks = [struct.unpack_from('>H', block['TrackIndex'], i)[0] for i in range(0, len(block['TrackIndex']), 2)]
        mix = [0] * n
        import random
        rng = random.Random(bsidx)           # las alternativas al azar de cada voz, fijas al armar el bucle
        for tr in tracks:
            if self.tracks[tr]['EventIndex'] == 0xffff:
                continue
            for delay, w in rng.choice(self.expand(self.track_voices(tr))):
                smp, _ = self.pcm(w)
                vals = struct.unpack(f'<{len(smp) // 2}h', smp)
                for i, v in enumerate(vals):
                    mix[(delay + i) % n] += v
        pcm = struct.pack(f'<{n}h', *(max(-32768, min(32767, v)) for v in mix))
        return [(pcm, (0, n) if block['NumLoops'] == 65535 else None)], False

    # ---- volumen (comando 87 = 0x57 de SeqCommandTable / TrackCommandTable / SynthCommandTable, o de CommandTable en
    # los .acb viejos: u16 en %; solo aparece cuando no es 100)
    def _cmd_vol(self, table: str, idx) -> float:
        if not hasattr(self, '_cmd'):
            t = read_utf(self.path.read_bytes())[0]
            # los .acb viejos (System.acb) no tienen las tres tablas: todo va en CommandTable
            common = read_utf(t['CommandTable']) if t.get('CommandTable') else []
            self._cmd = {n: (read_utf(t[n]) if t.get(n) else common) for n in
                         ('SeqCommandTable', 'TrackCommandTable', 'SynthCommandTable')}
        rows = self._cmd[table]
        if idx is None or idx >= len(rows):
            return 1.0
        blob, p, vol = rows[idx]['Command'], 0, 1.0
        while p + 3 <= len(blob):
            code, size = struct.unpack_from('>HB', blob, p)
            if code == 87 and size == 2:
                vol *= struct.unpack_from('>H', blob, p + 3)[0] / 100.0
            p += 3 + size
        return vol

    def _synth_vols(self, sidx: int, vol: float, depth: int = 0) -> list[float]:
        vol *= self._cmd_vol('SynthCommandTable', self.synths[sidx].get('CommandIndex'))
        items = self.synths[sidx]['ReferenceItems']
        out = []
        for i in range(0, len(items), 4):
            typ, idx = struct.unpack_from('>HH', items, i)
            if typ == 1:
                out.append(vol)
            elif typ == 2 and depth < 4:
                out += self._synth_vols(idx, vol, depth + 1)
        return out

    def _track_vols(self, tidx: int) -> list[float]:
        vol = self._cmd_vol('TrackCommandTable', self.tracks[tidx].get('CommandIndex'))
        ev = self.events[self.tracks[tidx]['EventIndex']]['Command']
        p, out = 0, []
        while p + 3 <= len(ev):
            code, size = struct.unpack_from('>HB', ev, p)
            body = ev[p + 3:p + 3 + size]
            p += 3 + size
            if code in (2000, 2003) and size >= 4:
                typ, idx = struct.unpack_from('>HH', body)
                if typ == 2:
                    out += self._synth_vols(idx, vol)
        return out

    def cue_volumes(self, cue_id: int) -> list[float]:
        """Volumen de cada variante de cue() (mismo orden): Seq × Track × Synth.  Si una variante mezcla voces con
        volúmenes distintos (pocas pistas del juego), se toma el de la primera."""
        c = self.cues[cue_id]
        if c['ReferenceType'] == 8:
            t = read_utf(self.path.read_bytes())[0]
            bseq = read_utf(t['BlockSequenceTable'])[c['ReferenceIndex']]
            return [self._cmd_vol('SeqCommandTable', bseq.get('CommandIndex'))]
        seq = self.seqs[c['ReferenceIndex']]
        base = self._cmd_vol('SeqCommandTable', seq.get('CommandIndex'))
        tracks = [struct.unpack_from('>H', seq['TrackIndex'], i)[0] for i in range(0, len(seq['TrackIndex']), 2)]
        rnd = seq['Type'] in (2, 3, 4)
        if rnd:   # una por voz (y por cada alternativa de las Sequence a las que remite, como cue())
            out = []
            for t in tracks:
                tv, voices = self._track_vols(t), self.track_voices(t)
                for k, v in enumerate(voices):
                    out += [base * (tv[k] if k < len(tv) else 1.0)] * len(self.expand([v]))
            return out
        vols = [v for t in tracks for v in self._track_vols(t)]
        n = len(self.expand([v for t in tracks for v in self.track_voices(t)]))
        return [base * (vols[0] if vols else 1.0)] * n

    def cue(self, cue_id: int):
        """Variantes (muestras, bucle) del cue y si se elige una al azar."""
        c = self.cues[cue_id]
        if c['ReferenceType'] == 8:
            return self.block_cue(c['ReferenceIndex'])
        if c['ReferenceType'] != 3:
            raise ValueError(f'cue {cue_id}: referencia de tipo {c["ReferenceType"]}')
        seq = self.seqs[c['ReferenceIndex']]
        tracks = [struct.unpack_from('>H', seq['TrackIndex'], i)[0] for i in range(0, len(seq['TrackIndex']), 2)]
        rnd = seq['Type'] in (2, 3, 4)
        # al azar: una variante por pista; si no, todas las pistas juntas; las alternativas de las Sequence a las que
        # remite un Synth (tipo 7) dan más variantes
        groups = [g for t in tracks for v in self.track_voices(t) for g in self.expand([v])] if rnd else \
                 self.expand([v for t in tracks for v in self.track_voices(t)])
        variants = []
        rnd = rnd or len(groups) > 1
        for voices in groups:
            if len(voices) == 1 and voices[0][0] == 0:
                variants.append(self.pcm(voices[0][1]))
                continue
            mix = []
            for delay, w in voices:            # varias ondas a la vez: se mezclan (sin bucle)
                s, _ = self.pcm(w)
                vals = struct.unpack(f'<{len(s) // 2}h', s)
                if len(mix) < delay + len(vals):
                    mix += [0] * (delay + len(vals) - len(mix))
                for i, v in enumerate(vals):
                    mix[delay + i] += v
            variants.append((struct.pack(f'<{len(mix)}h', *(max(-32768, min(32767, v)) for v in mix)), None))
        return variants, rnd and len(variants) > 1


_IMA = None
IMA_STEP = (7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88,
            97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
            724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660,
            4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
            18500, 20350, 22385, 24623, 27086, 29794, 32767)
IMA_IDX = (-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8)


def ima():
    """ima.c compilado con gcc o cc si hay uno (Linux / macOS); si no (Windows casi siempre), None y se usa la
    versión en Python, que da exactamente los mismos bytes."""
    global _IMA
    if _IMA is None:
        _IMA = False
        cc = shutil.which('gcc') or shutil.which('cc')
        if cc and sys.platform != 'win32':
            try:
                import ctypes
                src = Path(__file__).resolve().parent / 'ima.c'
                lib = Path(tempfile.gettempdir()) / 'ffbe_ima.so'
                if not lib.exists() or lib.stat().st_mtime < src.stat().st_mtime:
                    subprocess.run([cc, '-O2', '-shared', '-fPIC', '-o', str(lib), str(src)], check=True)
                _IMA = ctypes.CDLL(str(lib))
            except (OSError, subprocess.CalledProcessError):
                _IMA = False
    return _IMA or None


def ima_py(samples: bytes, loop_start: int):
    """IMA ADPCM igual que ima.c (4 bits por muestra, nibble bajo primero, estado inicial (0, 0))."""
    import array
    a = array.array('h')
    a.frombytes(samples[:len(samples) // 2 * 2])
    if sys.byteorder == 'big':
        a.byteswap()
    n = len(a)
    out = bytearray((n + 1) // 2)
    pred = index = 0
    lp = li = 0
    step_t, idx_t = IMA_STEP, IMA_IDX
    for i in range(n):
        if i == loop_start:
            lp, li = pred, index
        step = step_t[index]
        diff = a[i] - pred
        code = 0
        if diff < 0:
            code = 8
            diff = -diff
        vd = step >> 3
        if diff >= step:
            code |= 4
            diff -= step
            vd += step
        step >>= 1
        if diff >= step:
            code |= 2
            diff -= step
            vd += step
        step >>= 1
        if diff >= step:
            code |= 1
            vd += step
        pred = pred - vd if code & 8 else pred + vd
        if pred > 32767:
            pred = 32767
        elif pred < -32768:
            pred = -32768
        index += idx_t[code]
        if index < 0:
            index = 0
        elif index > 88:
            index = 88
        if i & 1:
            out[i >> 1] |= code << 4
        else:
            out[i >> 1] = code
    return bytes(out), lp, li


def adpcm(samples: bytes, loop_start: int):
    lib = ima()
    if lib is None:
        return ima_py(samples, loop_start)
    import ctypes
    n = len(samples) // 2
    out = ctypes.create_string_buffer((n + 1) // 2)
    lp, li = ctypes.c_int16(), ctypes.c_uint8()
    lib.ima_encode(ctypes.c_char_p(samples), n, out, loop_start, ctypes.byref(lp), ctypes.byref(li))
    return out.raw, lp.value, li.value


def write_fse(path: Path, variants, rnd: bool, use_adpcm: bool = False) -> int:
    if not use_adpcm:
        return write_fse1(path, variants, rnd)
    head = bytearray(struct.pack('<4sHHI', b'FSE2', len(variants), 1 if rnd else 0, RATE))
    off = len(head) + 24 * len(variants)
    body = bytearray()
    for samples, loop in variants:
        ls, le = loop if loop else (0xffffffff, 0xffffffff)
        data, lp, li = adpcm(samples, ls if loop else -1)
        head += struct.pack('<IIIIhBBI', len(samples) // 2, ls, le, off + len(body), lp, li, 0, 0)
        body += data
        body += b'\0' * (-len(body) % 4)
    path.write_bytes(bytes(head) + bytes(body))
    return len(head) + len(body)


def write_fse1(path: Path, variants, rnd: bool) -> int:
    head = bytearray(struct.pack('<4sHHI', b'FSE1', len(variants), 1 if rnd else 0, RATE))
    off = len(head) + 16 * len(variants)
    body = bytearray()
    for samples, loop in variants:
        ls, le = loop if loop else (0xffffffff, 0xffffffff)
        head += struct.pack('<IIII', len(samples) // 2, ls, le, off + len(body))
        body += samples
    path.write_bytes(bytes(head) + bytes(body))
    return len(head) + len(body)


def main() -> int:
    use_adpcm = '--adpcm' in sys.argv
    if use_adpcm:
        sys.argv.remove('--adpcm')
    everything = '--todos' in sys.argv        # todos los cues de los dos .acb (build_all.py: sin listas de usados)
    if everything:
        sys.argv.remove('--todos')
    se, system, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[-1])
    used = {'16': {}, '105': {}}
    for p in sys.argv[3:-1]:                       # varias listas: se juntan
        for op, cues in json.load(open(p)).items():
            for c, n in cues.items():
                used.setdefault(op, {})[c] = used.get(op, {}).get(c, 0) + n
    (out / 'se').mkdir(parents=True, exist_ok=True)
    total = errores = 0
    for op, acb_path, pre in (('16', se, 'c'), ('105', system, 's')):
        acb = Acb(acb_path)
        for cue in sorted(acb.cues) if everything else sorted(int(c) for c in used.get(op, {})):
            if (out / 'se' / f'{pre}{cue}.fse').exists():
                total += (out / 'se' / f'{pre}{cue}.fse').stat().st_size
                continue
            if cue not in acb.cues:
                print('no existe', pre, cue)
                continue
            try:
                variants, rnd = acb.cue(cue)
            except Exception as ex:  # noqa: BLE001
                print('ERROR', pre, cue, ex)
                errores += 1
                continue
            n = write_fse(out / 'se' / f'{pre}{cue}.fse', variants, rnd, use_adpcm)
            total += n
            loops = sum(1 for _, l in variants if l)
            print(f'{pre}{cue}: {len(variants)} variante(s){" al azar" if rnd else ""}, '
                  f'{sum(len(s) for s, _ in variants) // 2} muestras{", bucle" if loops else ""}, {n} B')
    print(f'total {total / 1e6:.1f} MB' + (f', {errores} sonidos con error' if errores else ''))
    return 1 if errores else 0   # build_all.py no da la etapa por terminada


if __name__ == '__main__':
    raise SystemExit(main())
