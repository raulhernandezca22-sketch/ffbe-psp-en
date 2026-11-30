"""Ordena fx_variants.json para hornear primero lo que más se ve.
prio.py battlefx.dat fx_variants.json salida.json --mst CARPETA_MST --repo CARPETA_BATALLA_REPO
        [--missions missions.dat --worlds 1] [unidad...]
Orden: ataque normal, LB y habilidades aprendidas de las unidades dadas; grupos de los guiones; ataques normales de todas las unidades
y monstruos; habilidades de los monstruos de los mundos dados (missions.dat); ataques de espers; LB de todas las
unidades; el resto por uso."""
import sys, struct, json, re, argparse
from pathlib import Path
ap = argparse.ArgumentParser()
ap.add_argument('dat'); ap.add_argument('variants'); ap.add_argument('out'); ap.add_argument('units', nargs='*', type=int)
ap.add_argument('--mst', default='/tmp/mst'); ap.add_argument('--repo', default='')
ap.add_argument('--missions', default=''); ap.add_argument('--worlds', default='1')
a = ap.parse_args()
b = open(a.dat, 'rb').read()
assert b[:4] == b'FBF2'
ns, nu, nm, ng, ne, nv = struct.unpack_from('<6I', b, 4)
rows = []; o = 28
for n in (ns, nu, nm, ng):
    rows.append({k: (f, c) for k, f, c, _ in struct.iter_unpack('<IIHH', b[o:o + 12 * n])}); o += 12 * n
ev = b[o:o + 24 * ne]; names = [b[o + 24 * ne + 48 * i:o + 24 * ne + 48 * i + 48].rstrip(b'\0').decode() for i in range(nv)]
MON, ESP = 1_000_000_000, 2_000_000_000
def vars_of(t, key, flip):
    if key not in rows[t]: return []
    f, c = rows[t][key]; out = []
    for i in range(f, f + c):
        fr, v, vf = struct.unpack_from('<HHH', ev, 24 * i)
        x = vf if flip else v
        if x < 0xfffe: out.append(names[x])
    return out
def nd(p): return [json.loads(l) for l in open(p, encoding='utf-8') if l.strip()]
def ids(s): return [int(x) for x in re.findall(r'\d+', s or '')]
units = {r['3HriTp6B']: r for r in nd(Path(a.mst) / 'F_UNIT_MST.ndjson')}
acq = {}
for r in nd(Path(a.mst) / 'F_UNIT_SERIES_LV_ACQUIRE_MST.ndjson'):
    acq.setdefault(r['woghJa61'], []).extend(ids(r.get('1Zsh27mS')) + ids(r.get('i6kc1jN0')))
order = []
for u in a.units:
    r = units.get(str(u), {})
    order += vars_of(1, u, False)
    for lb in ids(r.get('PR2HIc71')): order += vars_of(0, lb, False)
    for s in acq.get(r.get('woghJa61', ''), []): order += vars_of(0, s, False)
for k in sorted(rows[3]): order += vars_of(3, k, False)   # grupos de los guiones (comando 5)
for k in sorted(rows[1]): order += vars_of(1, k, False)
for k in sorted(rows[2]): order += vars_of(2, k, True)
if a.missions and a.repo:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]) if (Path(__file__).resolve().parents[1] / 'mission_assets.py').exists() else '/home/claude/ffbe-psp/tools')
    import mission_assets as MA
    mb, counts, off = MA.read_missions(Path(a.missions)); want = {int(w) for w in a.worlds.split(',')}; mons = []
    for w in range(counts[0]):
        wid, = struct.unpack_from('<I', mb, off[0] + w * 64)
        if wid not in want: continue
        af, ac = struct.unpack_from('<II', mb, off[0] + w * 64 + 44)
        for ar in range(af, af + ac):
            df, dc = struct.unpack_from('<II', mb, off[1] + ar * 64 + 44)
            for d in range(df, df + dc):
                mf, mc, _ = struct.unpack_from('<III', mb, off[2] + d * 64 + 44)
                for m in range(mf, mf + mc):
                    fw, nw, _, _ = struct.unpack_from('<IHHI', mb, off[3] + m * 64 + 52)
                    for wv in range(fw, fw + nw):
                        _, fl, lc = struct.unpack_from('<IIH', mb, off[4] + wv * 16)
                        for lot in range(fl, fl + lc):
                            g, = struct.unpack_from('<I', mb, off[5] + lot * 8)
                            fs, sc, rs = struct.unpack_from('<IHH', mb, off[6] + g * 8)
                            for s in list(range(fs, fs + sc)) + list(range(fs + sc, fs + sc + 2 * rs, 2)):
                                mon, = struct.unpack_from('<I', mb, off[7] + s * 8)
                                if mon not in mons: mons.append(mon)
    lines = open(Path(a.repo) / 'F_MONSTER_PARTS_MST.tsv', encoding='utf8').read().replace('\r\n', '\n').split('\n')
    fields = json.loads(lines[0].lstrip('#').strip())['fields']
    skills = {}
    for line in lines[1:]:
        if not line: continue
        r = dict(zip(fields, line.split('\t')))
        skills.setdefault(int(r['xqartN26']), []).extend(ids(r.get('A5x02C6a')))
    for mon in mons:
        for s in skills.get(mon, []): order += vars_of(0, MON + s, True)
    print(len(mons), 'monstruos de los mundos', a.worlds)
for k in sorted(x for x in rows[0] if x >= ESP): order += vars_of(0, k, False)
for r in units.values():
    for lb in ids(r.get('PR2HIc71')): order += vars_of(0, lb, False)
vs = json.load(open(a.variants)); by = {v['file']: v for v in vs}
seen = set(); out = []
for n in order + [v['file'] for v in vs]:
    if n in by and n not in seen: seen.add(n); out.append(by[n])
json.dump(out, open(a.out, 'w'))
print(len(out), 'variantes;', len(set(order) & set(by)), 'antes del resto por uso')
