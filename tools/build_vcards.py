#!/usr/bin/env python3
"""Vision Cards (VisionCardMst y compañía) -> vcards.dat (FVC1).

Reglas (ver docs/ANALISIS.md, «Vision Cards»):
  * F_VISION_CARD_MST: 5giCMUd2 id, 9fW0TePj rareza, efb6J8AZ serie, taQ69cIx título, aU3o2D4t nivel máximo,
    0W7g6YXS patrón de EXP, uk6Wh8mw curva, HP..SPR «nivel 1, máximo, …», hn42BL3Q / D9Nb7jgd resistencias,
    u18nfD7p venta, N85uJT1d EXP de fusión, 2odVXyT8 tarjeta de EXP;
  * estadística al nivel L (`GameUtils::getVisionCardParamFromLv` 0x19f06d0) =
    nivel1 + (máximo − nivel1) × VisionCardGrowMst::getGrowthRate(nivel máximo, curva, L) / 100;
  * F_VISION_CARD_EXP_PATTERN_MST: EXP de cada nivel (no acumulada; `_card_progress` del repo);
  * F_VISION_CARD_LV_ACQUIRE_MST: pasivas que da la tarjeta desde ese nivel (1Zsh27mS);
  * F_VISION_CARD_ABILITY_ACT_COND_MST: tarjeta, habilidad a4hXTIm0 y reglas 9qQg2zjH de F_RULE_MST
    (`VisionCardAbilityActCondMst::isActiveAbility`: «@» = alguna, «,» = todas; cada regla de tipo
    76rpk94Z = 1 con Pzn5h0Ga «tipo:bandera:valores…», «@» = alguna, «,» = todas: 1001 unidad o serie,
    1003 título, 1005 sexo, 1009 rareza, 1015 papel, 1021 subcategoría);
  * las NV invocadas traen su tarjeta (`nv_vision_cards.json` del repo).

FVC1: '<4s8I' (n tarjetas, pasivas, patrones de EXP, crecimiento, unidades, NV, tamaño del texto, 0) y luego
tarjetas (CARD), pasivas (ACQ), EXP (EXPR), crecimiento (GROW), unidades (UNIT), NV (pares unidad, tarjeta)
y el bloque de texto (nombres, condiciones y su descripción).

Uso: build_vcards.py CARPETA_MST CARPETA_TEXTOS REPO_SERVER vcards.dat
"""
import json
import struct
import sys
from pathlib import Path

CARD = struct.Struct('<IIIIIBBBxHH12h8b8BHHI')   # 76
ACQ = struct.Struct('<IIIIBxxx')               # 20: tarjeta, habilidad, condición, texto, nivel
EXPR = struct.Struct('<HBxI')                  # 8
GROW = struct.Struct('<BBHH2x')                # 8: nivel máx., nivel, curva, %
UNIT = struct.Struct('<IIIBBBB8I')             # 48
NONE = 0xFFFFFFFF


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


def texts(path):
    out = {}
    if Path(path).exists():
        for r in rows(path):
            v = r.get('v') or ['']
            out[r['key']] = v[0]
    return out


def main(mst, txt, repo, out):
    mst, txt, repo = Path(mst), Path(txt), Path(repo)
    blob = bytearray(b'\0')

    def put(s):
        if not s:
            return NONE
        off = len(blob)
        blob.extend(s.encode('latin-1', 'replace') + b'\0')
        return off

    names = texts(txt / 'F_TEXT_VISION_CARD_NAME.ndjson')
    condtxt = texts(txt / 'F_TEXT_VISION_CARD_ABILITY_ACT_COND.ndjson')
    rules = {r['Nd1B6ioG']: r for r in rows(mst / 'F_RULE_MST.ndjson')}
    ability_ok = {r['Ga5V42LZ'] for r in rows(mst / 'F_ABILITY_MST.ndjson')}

    def rule_expr(text):
        """Las reglas de la condición resueltas: «|» = alguna regla, «&» = todas; dentro de cada regla sus
        propias «@» / «,». Una regla que no es de tipo 1 da falso («!»); una que no está se salta."""
        sep = '|' if '@' in text else '&'
        parts = []
        for rid in [x for x in text.replace('@', ',').split(',') if x]:
            r = rules.get(rid)
            if r is None:
                continue
            parts.append(r['Pzn5h0Ga'] if str(r.get('76rpk94Z')) == '1' and r.get('Pzn5h0Ga') else '!')
        return sep.join(parts)

    cond = {}
    for r in rows(mst / 'F_VISION_CARD_ABILITY_ACT_COND_MST.ndjson'):
        for ab in (r.get('a4hXTIm0') or '').split(','):
            cond[(r['5giCMUd2'], ab)] = (rule_expr(r['9qQg2zjH']), condtxt.get(r['6uvHX2JG'], ''))

    acq, missing = {}, []
    for r in rows(mst / 'F_VISION_CARD_LV_ACQUIRE_MST.ndjson'):
        # 1Zsh27mS puede ser una lista separada por comas ("238802,230407"): una fila por habilidad.
        for ab in (r.get('1Zsh27mS') or '').split(','):
            if ab and ab in ability_ok:
                acq.setdefault(r['5giCMUd2'], []).append(dict(r, **{'1Zsh27mS': ab}))
            elif ab:
                missing.append(ab)

    cards, acqs = [], []
    for r in sorted(rows(mst / 'F_VISION_CARD_MST.ndjson'), key=lambda r: num(r['5giCMUd2'])):
        cid = r['5giCMUd2']
        name = names.get('MST_VISION_CARD_NAME_' + cid, '')
        if not name or not name.isascii():
            name = f'Vision Card {cid}'
        stats = []
        for k in ('em5hx4FX', 'L0MX7edB', 'o7Ynu1XP', '6tyb58Kc', 'Y9H6TWnv', 'sa8Ewx3H'):
            v = [num(x) for x in (r.get(k) or '0,0').split(',')] + [0, 0]
            stats += [v[0], v[1]]
        elem = ([num(x) for x in (r.get('hn42BL3Q') or '').split(',')] + [0] * 8)[:8]
        ail = ([num(x) for x in (r.get('D9Nb7jgd') or '').split(',')] + [0] * 8)[:8]
        mine = sorted(acq.get(cid, []), key=lambda a: num(a['7wV3QZ80']))
        first = len(acqs)
        for a in mine:
            expr, desc = cond.get((cid, a['1Zsh27mS']), ('', ''))
            acqs.append(ACQ.pack(num(cid), num(a['1Zsh27mS']), put(expr), put(desc), num(a['7wV3QZ80'])))
        cards.append(CARD.pack(num(cid), num(r.get('efb6J8AZ')), num(r.get('taQ69cIx')), num(r.get('u18nfD7p')),
                               num(r.get('N85uJT1d')), num(r.get('9fW0TePj')), num(r.get('aU3o2D4t'), 1),
                               num(r.get('2odVXyT8')), num(r.get('0W7g6YXS')), num(r.get('uk6Wh8mw')), *stats,
                               *[max(-128, min(127, x)) for x in elem], *[max(0, min(255, x)) for x in ail],
                               first, len(mine), put(name[:47])))
    exps = [EXPR.pack(num(r['0W7g6YXS']), num(r['7wV3QZ80']), num(r['93fnYUJG']))
            for r in sorted(rows(mst / 'F_VISION_CARD_EXP_PATTERN_MST.ndjson'),
                            key=lambda r: (num(r['0W7g6YXS']), num(r['7wV3QZ80'])))]
    grow = [GROW.pack(num(r['aU3o2D4t']), num(r['7wV3QZ80']), num(r['uk6Wh8mw']), num(r['UjKF93ok']))
            for r in rows(mst / 'F_VISION_CARD_GROW_MST.ndjson')]
    units = []
    for r in sorted(rows(mst / 'F_UNIT_MST.ndjson'), key=lambda r: num(r['3HriTp6B'])):
        roles = 0
        for x in (r.get('27GkYdEu') or '').split(','):
            if x.isdigit() and int(x) < 8:
                roles |= 1 << int(x)
        subs = [num(x) for x in (r.get('GPUkhv72') or '').split(',') if x.isdigit()][:8]
        units.append(UNIT.pack(num(r['3HriTp6B']), num(r.get('taQ69cIx')), num(r.get('woghJa61')),
                               num(r.get('9fW0TePj')), num(r.get('UbSL8C7i')), roles, len(subs),
                               *(subs + [0] * (8 - len(subs)))))
    nv = json.loads((repo / 'nv_vision_cards.json').read_text(encoding='utf-8'))['units']
    card_ids = {num(r['5giCMUd2']) for r in rows(mst / 'F_VISION_CARD_MST.ndjson')}
    pairs = sorted((num(u), num(v['vision_card'])) for u, v in nv.items() if num(v['vision_card']) in card_ids)
    nvb = b''.join(struct.pack('<II', u, c) for u, c in pairs)

    head = struct.pack('<4s8I', b'FVC1', len(cards), len(acqs), len(exps), len(grow), len(units), len(pairs),
                       len(blob), 0)
    data = head + b''.join(cards) + b''.join(acqs) + b''.join(exps) + b''.join(grow) + b''.join(units) + nvb + blob
    Path(out).write_bytes(data)
    print(f'(faltan {len(missing)}) ' f'{out}: {len(cards)} tarjetas, {len(acqs)} pasivas, {len(exps)} EXP, {len(grow)} crecimiento, '
          f'{len(units)} unidades, {len(pairs)} NV ({len(data)} B)')


if __name__ == '__main__':
    if len(sys.argv) != 5:
        print(__doc__)
        sys.exit(2)
    main(*sys.argv[1:5])
