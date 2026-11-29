"""Hornea variantes de fx_variants.json (build_battle_fx.py) a SALIDA/<file>.fbe; se salta las que ya están.
Uso: bake_batch.py fx_variants.json SALIDA [desde] [cuántas]
Escribe SALIDA/_tex.json (texturas por variante) y SALIDA/_log.txt."""
import sys, json, os, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bake, fbe
vs = json.load(open(sys.argv[1])); out = sys.argv[2]
a = int(sys.argv[3]) if len(sys.argv) > 3 else 0; n = int(sys.argv[4]) if len(sys.argv) > 4 else len(vs)
os.makedirs(out, exist_ok=True)
texf = os.path.join(out, '_tex.json')
tex = json.load(open(texf)) if os.path.exists(texf) else {}
bake.setup()
log = open(os.path.join(out, '_log.txt'), 'a')
t0 = time.time(); done = 0
for v in vs[a:a + n]:
    path = os.path.join(out, v['file'] + '.fbe')
    if v['file'] in tex: continue
    if not os.path.exists(bake.BMBDIR + v['bmb'] + '.bmb'):
        log.write('falta %s\n' % v['bmb']); continue
    t = time.time()
    try:
        w = fbe.Writer()
        names, frames = bake.bake(v['bmb'], 1500, tuple(v['rot']), w.add)
        size, used = w.finish(path, names)
    except TimeoutError as e:   # el emulador quedó a medias: anotarlo y que el lanzador reinicie el proceso
        log.write('TIMEOUT %s %r\n' % (v['file'], e)); log.flush()
        tex[v['file']] = []; json.dump(tex, open(texf, 'w')); os._exit(3)
    except MemoryError as e:   # el montón del emulador no se libera: reiniciar el proceso (si ya era el primero, no cabe)
        log.write('HEAP %s\n' % v['file']); log.flush()
        if done: os._exit(3)
        tex[v['file']] = []; json.dump(tex, open(texf, 'w')); continue
    except Exception as e:
        log.write('ERR %s %r\n' % (v['file'], e)); log.flush(); continue
    tex[v['file']] = used
    done += 1
    log.write('%s %d cuadros %d B %.1fs\n' % (v['file'], len(frames), size, time.time() - t)); log.flush()
    if done % 10 == 0: json.dump(tex, open(texf, 'w'))
json.dump(tex, open(texf, 'w'))
print('hechas', done, '%.0fs' % (time.time() - t0))
