"""Junta lo horneado que aún no se mandó a la PC: ship.py SALIDA.tar [extras...]  (borra los .fbe ya empacados)"""
import json, os, sys, shutil, tarfile
sys.path.insert(0, '/home/claude/ffbe-psp/tools/bishamon'); from fbe import short
SH = '/tmp/fx_shipped.json'
shipped = set(json.load(open(SH))) if os.path.exists(SH) else set()
texsh = '/tmp/fx_shipped_tex.json'
tshipped = set(json.load(open(texsh))) if os.path.exists(texsh) else set()
os.system('cd /home/claude/ffbe-psp && python3 tools/build_fx_textures.py /tmp/bmbx/all /tmp/fxtex ' + ' '.join('%s/_tex.json' % d for d in ('/tmp/fxbake', '/tmp/fxbakeA', '/tmp/fxbakeB', '/tmp/fxbakeC') if os.path.exists(d + '/_tex.json')))
tar = tarfile.open(sys.argv[1], 'w'); n = t = 0; done = []
for d in ('/tmp/fxbake', '/tmp/fxbakeA', '/tmp/fxbakeB', '/tmp/fxbakeC'):
    if not os.path.exists(d + '/_tex.json'): continue
    tex = json.load(open(d + '/_tex.json'))
    for f, used in tex.items():
        p = '%s/%s.fbe' % (d, f)
        if f in shipped or not os.path.exists(p): continue
        if os.path.getsize(p) > 14 * 1024 * 1024:   # no cabe en la caché de la PSP (battlefx.c lo ignora): no se manda
            print('demasiado grande:', f, os.path.getsize(p)); shipped.add(f); done.append(p); continue
        tar.add(p, 'FFBEBATTLE/fx/%s.fbe' % f); n += 1; shipped.add(f); done.append(p)
        for u in used:
            s = short(u)
            if s not in tshipped and os.path.exists('/tmp/fxtex/%s.fmp' % s):
                tar.add('/tmp/fxtex/%s.fmp' % s, 'FFBEBATTLE/fx/tex/%s.fmp' % s); t += 1; tshipped.add(s)
for e in sys.argv[2:]:
    tar.add(e, 'FFBEBATTLE/' + os.path.basename(e))
tar.close()
json.dump(sorted(shipped), open(SH, 'w')); json.dump(sorted(tshipped), open(texsh, 'w'))
for p in done:
    if not p.startswith('/tmp/fxbake/'): os.remove(p)   # libera disco (lo de /tmp/fxbake se queda de muestra)
print(n, 'fbe', t, 'texturas', os.path.getsize(sys.argv[1]) // 1000000, 'MB')
