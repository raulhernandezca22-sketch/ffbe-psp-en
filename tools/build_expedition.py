#!/usr/bin/env python3
"""Expediciones (ExpeditionScene) -> expedition.dat (FEX1).

Reglas del servidor del repo (`exvius_actions_expedition.py` y `content/expeditions.json`) y del cliente
(libgame.so; ver docs/ANALISIS.md, «Expediciones»):
  * F_EXPEDITION_MST (sgExpdMst): Ko86047K id, Up7229W2 dificultad, sZ4964o7 siguiente (cadena del tutorial),
    sx4kyW0i tipo (0 tutorial, 1 evento, 2 normal, 3 TM), 7LIoPpG9 gil, fh31sk7B..Xs627g95 pesos de HP MP ATK DEF
    MAG SPR, 9Fg19502 tope por unidad, 8s85O72e unidades, kN017582 valor del reto, Y7fa7225 unidad requerida
    (su serie, woghJa61), fH306N14 bonos «tipo:a:b», sO308L0M consumible opcional, 4Ya160s7 premios,
    5Yn160s8 reliquias, Kxx2fFgK confianza por rareza base, 7utfhGQa intentos por día, HVEqbROQ evento;
  * F_EXPEDITION_DIFFICULTY_MST: 7Ac7722s duración (s), 2A07z50y puntos semanales, G4L0YIB2 letra del rango;
  * F_DEFINE_MST: EXPEDITION_* (acelerar, refrescar, máximos, nivel de desbloqueo);
  * expeditions.json: grados (20 % gran éxito, 5 % éxito asombroso), 1000 EXP por hora, cadena del tutorial,
    las bolsas de los objetos al azar (categorías de muestra) y los hitos de la semana.

FEX1: cabecera '<4s6I' (n expediciones, dificultades, unidades, bolsas, hitos, 0), 10 × u32 de constantes
(objeto de acelerar, s por objeto, ofertas, en curso, lapis de refrescar, objeto de refrescar, rango, gran éxito %,
asombroso %, EXP por hora), las expediciones (EXPD), dificultades (DIFF), unidades (UNIT: id, título taQ69cIx,
serie woghJa61, rareza base, niveles de magia 5VtY0SIU), bolsas (POOL) y los hitos (MILE; el 103 es el premio
del hito 3 en las semanas impares, «alternate_pot»).

Uso: build_expedition.py CARPETA_MST REPO_SERVER expedition.dat
"""
import json
import struct
import sys
from pathlib import Path

MAT = struct.Struct('<IHBB')                                   # 8: id, cantidad, tipo, 0
BONUS = struct.Struct('<BBHI')                                 # 8: tipo, 0, b (bono), a
EXPD = struct.Struct('<HBBHBBII6hIBBBB8sB3xIHBB')              # 56
NAME = 40
EXPD_SIZE = EXPD.size + 4 * BONUS.size + 10 * MAT.size + NAME  # 200
DIFF = struct.Struct('<BcHI')                                  # 8
UNIT = struct.Struct('<IIIB4B3x')                              # 20
POOL = struct.Struct('<IH2x12I')                               # 56
MILE = struct.Struct('<HH')                                    # + 4 MAT = 36


def rows(path):
    with open(path, encoding='utf-8') as f:
        for line in f:
            if line.strip():
                yield json.loads(line)


def num(v, d=0):
    try:
        return int(v)
    except (TypeError, ValueError):
        return d


def rewards(text, n):
    out = []
    for t in (text or '').split(','):
        f = t.strip().split(':')
        if len(f) >= 3 and f[0].isdigit() and num(f[2]) > 0:   # la Moogle Cave trae una fila de muestra con 0
            out.append(MAT.pack(num(f[1]), min(num(f[2]), 65535), num(f[0]), 0))
    if len(out) > n:
        raise SystemExit(f'demasiados premios en {text!r}')
    return len(out), b''.join(out) + MAT.pack(0, 0, 0, 0) * (n - len(out))


def main(mst, repo, out):
    mst, repo = Path(mst), Path(repo)
    policy = json.loads((repo / 'content' / 'expeditions.json').read_text(encoding='utf-8'))
    define = {r['AK8Nn7ta']: r['YjIUDJ97'] for r in rows(mst / 'F_DEFINE_MST.ndjson')}

    def d(key):
        return define[key]

    accel = d('EXPEDITION_ACCELERATE_ID').split(':')
    refresh = d('EXPEDITION_REFRESH_ID').split(':')
    lapis = next(num(e.split(':')[2]) for e in d('EXPEDITION_REFRESH_EXCHANGE').split(',') if e.startswith('50:'))
    consts = [num(accel[1]), num(d('EXPEDITION_ADV_DUR')), num(d('EXPEDITION_MAX_AVAILABLE')),
              num(d('EXPEDITION_MAX_ONGOING')), lapis, num(refresh[1]), num(d('EXPEDITION_UNLOCK_LVL')),
              policy['great_chance'], policy['amazing_chance'], policy['xp_per_hour']]

    expd = []
    for r in sorted(rows(mst / 'F_EXPEDITION_MST.ndjson'), key=lambda r: num(r['Ko86047K'])):
        bonus = []
        for t in (r.get('fH306N14') or '').split(','):
            f = t.split(':')
            if len(f) == 3:
                bonus.append(BONUS.pack(num(f[0]), 0, num(f[2]), num(f[1])))
        cons = [num(x) for x in (r.get('sO308L0M') or '').split(':') if x]   # «tipo:id:cantidad:bono», uno
        if cons and (len(cons) != 4 or cons[0] not in (20, 23)):
            raise SystemExit('consumible opcional sin soporte: ' + r['sO308L0M'])
        cons = cons or [0, 0, 0, 0]
        nb = len(bonus)
        bonus = b''.join(bonus[:4]) + BONUS.pack(0, 0, 0, 0) * (4 - nb)
        nr, rew = rewards(r.get('4Ya160s7'), 6)
        nl, rel = rewards(r.get('5Yn160s8'), 4)
        trust = bytes(num(x) for x in (r.get('Kxx2fFgK') or '').split(':') if x)
        w = [num(r.get(k)) for k in ('fh31sk7B', 'PC97pWQj', '9NBV1XCS', 'Pn5w9dfh', 'aP17413E', 'Xs627g95')]
        name = r['G4L0YIB2'].encode('latin-1', 'replace')[:NAME - 1]
        expd.append(EXPD.pack(num(r['Ko86047K']), num(r['Up7229W2']), num(r['sx4kyW0i']), num(r['sZ4964o7']),
                               num(r['8s85O72e']), num(r['9Fg19502']), num(r['7LIoPpG9']), num(r['kN017582']), *w,
                               num(r.get('Y7fa7225')), nb, nr, nl, num(r.get('7utfhGQa')), trust.ljust(8, b'\0'),
                               num(r.get('HVEqbROQ')), cons[1], cons[2], cons[0], cons[3])
                    + bonus + rew + rel + name.ljust(NAME, b'\0'))
    diff = [DIFF.pack(num(r['Up7229W2']), r['G4L0YIB2'][:1].encode(), num(r['2A07z50y']), num(r['7Ac7722s']))
            for r in sorted(rows(mst / 'F_EXPEDITION_DIFFICULTY_MST.ndjson'), key=lambda r: num(r['Up7229W2']))]

    rarity = {}
    umst = list(rows(mst / 'F_UNIT_MST.ndjson'))
    for r in umst:
        rarity[num(r['3HriTp6B'])] = num(r.get('9fW0TePj'))
    low = {}
    for i, k in rarity.items():
        low[i // 10] = min(low.get(i // 10, 99), k)
    units = []
    for r in sorted(umst, key=lambda r: num(r['3HriTp6B'])):
        uid, series = num(r['3HriTp6B']), num(r.get('woghJa61'))
        magic = [num(x) for x in (r.get('5VtY0SIU') or '').split(',')][:4]
        magic += [0] * (4 - len(magic))
        # rareza base: la de la primera de su serie (exvius_actions_expedition: la menor que existe)
        base = low.get(uid // 10, rarity.get(uid, 0))
        units.append(UNIT.pack(uid, num(r.get('taQ69cIx')), series, base, *magic))

    pools = []
    for cat, items in sorted(policy['random_item_pools'].items(), key=lambda kv: num(kv[0])):
        items = [num(i) for i in items][:12]
        pools.append(POOL.pack(num(cat), len(items), *(items + [0] * (12 - len(items)))))

    miles = []
    for m in policy['milestones']:
        n, rew = rewards(m['reward'], 4)
        miles.append(MILE.pack(num(m['id']), m['points']) + rew)
    alt = next(m for m in policy['milestones'] if m['id'] == '3')
    n, rew = rewards(policy['alternate_pot'] + ',23:110003:5', 4)
    miles.append(MILE.pack(103, alt['points']) + rew)

    blob = struct.pack('<4s6I', b'FEX1', len(expd), len(diff), len(units), len(pools), len(miles), 0)
    blob += struct.pack('<10I', *consts)
    blob += b''.join(expd) + b''.join(diff) + b''.join(units) + b''.join(pools) + b''.join(miles)
    Path(out).write_bytes(blob)
    print(f'{out}: {len(expd)} expediciones, {len(diff)} dificultades, {len(units)} unidades, {len(pools)} bolsas, '
          f'{len(miles)} hitos ({len(blob)} B)')


if __name__ == '__main__':
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(2)
    main(*sys.argv[1:4])
