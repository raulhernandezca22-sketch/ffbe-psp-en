#!/usr/bin/env python3
"""Mejorar unidades (UnitTopScene: Enhance / Awaken / Convert / Sell) -> unitup.dat (FUU3).

Reglas del cliente y del servidor del repo (ver docs/ANALISIS.md, «Fusión, despertar, convertir y vender»):
  * fusión (`player_state.mix_units`, `GameUtils::getMixExp` 0x19f1684): cada material da
    (si es de EXP (2odVXyT8 = 1) su EXP total, si no su EXP total / 2.5) + N85uJT1d + bono por rareza
    (100/200/500/1000/1500/3000/5000);
  * despertar (`exvius_actions._unit_class_up`, F_UNIT_CLASS_UP_MST): id destino t74crqAL, gil 7UR4J2SE y
    materiales KCk8u0am («20:objeto:cantidad»); el destino NV (UnitMst JPW8Vs40 > 0) va por `_awaken_unit`;
  * convertir (`exvius_actions.sacrifice`, F_SACRIFICE_MST): la fila de la unidad, de su grupo NV o de su serie;
    da el prisma tL6G9egd (si no es 0) y los objetos 1swM3H4T o q1PJQ3eE;
  * vender (`sell_units`): el gil u18nfD7p de la unidad.

FUU3: u32 n unidades, n clase, n conversión, n confianza, n EX; unidades de 24 B (id, serie, grupo NV, gil de venta, ajuste de
fusión, rareza, tipo de uso, 2 libres, ajuste de LB) ordenadas por id; despertares de 64 B (origen, destino, gil,
n materiales, destino NV, 6 × (u32 id, u16 cantidad, u8 tipo, u8 0)); conversiones de 60 B (clave, prisma,
n objetos, rareza, 6 × (u32 id, u16 cantidad, u8 tipo, u8 0)), ordenadas por clave; confianza de 28 B
(id, y para TMR y STMR: u8 tipo, u8 0, u16 cantidad, u32 premio, u16 necesarios (1000 = 100 %), u16 bono de
fusión), ordenadas por id; EX de 120 B (grupo NV, nivel, n materiales, n premios, 0, gil, 6 estadísticas
u16, 6 materiales y 6 premios como arriba), ordenados por grupo y nivel.
  * EX de las NV (`exvius_actions_shops.unit_ex_class_up`, `player_state.unit_ex_stats`): cobra materiales y gil,
    sube el EX (hasta 3), suma las estadísticas 3X2V5mxS de cada nivel alcanzado y da sus premios.
  * confianza (`player_state._plan_trust_fusion` / `advance_unit_trust`; notas v0.1.30 del repo: cada unidad del
    grupo tiene 30 % de +1 % de TMR por misión superada).

Uso: build_unitup.py CARPETA_MST unitup.dat
"""
import json
import struct
import sys

UNIT = struct.Struct('<IIIIIBBHI')          # 24
MAT = struct.Struct('<IHBB')                 # 8


def rows(path):
    with open(path, encoding='utf-8') as f:
        for line in f:
            yield json.loads(line)


def num(v, d=0):
    try:
        return int(v)
    except (TypeError, ValueError):
        return d


def mats(text, n=6):
    out = []
    for t in (text or '').split(','):
        f = t.strip().split(':')
        if len(f) >= 3 and f[0].isdigit():
            out.append((num(f[1]), min(num(f[2]), 65535), num(f[0])))
    out = out[:n]
    return out, b''.join(MAT.pack(i, c, k, 0) for i, c, k in out) + MAT.pack(0, 0, 0, 0) * (n - len(out))


def main(mst, out):
    units = {}
    for r in rows(f'{mst}/F_UNIT_MST.ndjson'):
        uid = num(r['3HriTp6B'])
        units[uid] = r
    ublob = b''.join(UNIT.pack(uid, num(r.get('woghJa61')), num(r.get('JPW8Vs40')), num(r.get('u18nfD7p')),
                               num(r.get('N85uJT1d')), num(r.get('9fW0TePj')), num(r.get('2odVXyT8')), 0,
                               num(r.get('1Rf2VDoI')))
                     for uid, r in sorted(units.items()))
    cblob, nc = b'', 0
    for r in rows(f'{mst}/F_UNIT_CLASS_UP_MST.ndjson'):
        src, dst = num(r['3HriTp6B']), num(r['t74crqAL'])
        if src not in units or dst not in units:
            continue
        m, mb = mats(r.get('KCk8u0am'))
        nv = 1 if num(units[dst].get('JPW8Vs40')) > 0 else 0
        cblob += struct.pack('<IIIBB2x', src, dst, num(r.get('7UR4J2SE')), len(m), nv) + mb
        nc += 1
    sac = {}
    for r in rows(f'{mst}/F_SACRIFICE_MST.ndjson'):
        key = num(r['woghJa61'])
        m, mb = mats(r.get('1swM3H4T') or r.get('q1PJQ3eE'))
        sac[key] = struct.pack('<IIBB2x', key, num(r.get('tL6G9egd')), len(m), num(r.get('jBVop84T'))) + mb
    sblob = b''.join(sac[k] for k in sorted(sac))
    # confianza (TMR 9mu4boy7 / STMR C74EmZ1I): «tipo:id:cantidad:necesarios:?:?:bono de fusión»
    tblob, nt = b'', 0
    for uid, r in sorted(units.items()):
        descs = []
        for key in ('9mu4boy7', 'C74EmZ1I'):
            f = [num(x) for x in str(r.get(key) or '').split(':')]
            f += [0] * (7 - len(f))
            descs.append(f if r.get(key) else [0] * 7)
        if not any(d[0] for d in descs):
            continue
        tblob += struct.pack('<I', uid) + b''.join(struct.pack('<BBHIHH', d[0], 0, min(d[2], 65535), d[1],
                                                                min(d[3], 65535), min(d[6], 65535)) for d in descs)
        nt += 1
    # EX de las NV (F_NV_EX_CLASS_UP_MST: grupo JPW8Vs40, nivel f8vk4JrD 1..3, gil, estadísticas 3X2V5mxS,
    # materiales KCk8u0am y premios dX6cor8j)
    xblob, nx = b'', 0
    for r in sorted(rows(f'{mst}/F_NV_EX_CLASS_UP_MST.ndjson'), key=lambda r: (num(r['JPW8Vs40']), num(r['f8vk4JrD']))):
        grp = num(r['JPW8Vs40'])
        if grp <= 1:
            continue
        st = [num(x) for x in str(r.get('3X2V5mxS') or '').split(',')]
        st = (st + [0] * 6)[:6] if len(st) == 6 else [0] * 6
        m, mb = mats(r.get('KCk8u0am'))
        w, wb = mats(str(r.get('dX6cor8j') or '').replace(' ', ''))
        xblob += struct.pack('<IBBBBI6H', grp, num(r['f8vk4JrD']), len(m), len(w), 0, num(r.get('7UR4J2SE')),
                             *[min(v, 65535) for v in st]) + mb + wb
        nx += 1
    with open(out, 'wb') as f:
        f.write(struct.pack('<4sIIIII', b'FUU3', len(units), nc, len(sac), nt, nx) + ublob + cblob + sblob + tblob
                + xblob)
    print(f'{out}: {len(units)} unidades, {nc} despertares, {len(sac)} conversiones, {nt} con confianza, {nx} EX')


if __name__ == '__main__':
    main(*sys.argv[1:3])
