#!/usr/bin/env python3
"""Invocaciones (GachaTopScene / GachaDetailScene) -> gacha.dat (FGA1) + gachapool.dat (FGP1) + keyitems.dat (FKI1).

Los estandartes, sus costos, tasas y garantías no vienen en los datos del juego: los mandaba el servidor. El repo
los arma en `source/server/` (ffbe_gacha.all_banners: catálogo, calendario de la comunidad, estandartes con nombre,
los suyos, los de raid y, con GACHA_STANDARD=1, las familias estándar como «NV EXVIUS Summon», la única que acepta
los NV EX Ticket) y los tira con `player_state.roll_gacha`. Esta herramienta importa ese mismo código del repo
(no copia sus reglas) y guarda lo que la PSP necesita para tirar igual:

  * cada estandarte con sus ofertas: la principal, la segunda (las 11 por 5,000 lapis), la de ticket si tiene grupo
    de tickets (F_TICKET_MST zF6QIY2r) y, en los step-up, una por paso;
  * cada oferta: costo (lapis, objeto, objeto clave, gratis), cuántas unidades da, el bote (pool) ya expandido
    con `player_state.expand_pool` (o el `reward_pool` de objetos), la garantía (rareza, cuántas, bote propio,
    unidad fija), los huecos garantizados aparte (`guarantee_slots`) y los premios extra (`bonus_rewards`);
  * los límites (por día, por semana, de compra, de vueltas del step-up) y el premio cada N tiradas;
  * los grupos del archivo de invocaciones del repo (gacha_archive.catalogue: Permanent, Season 1..4, Collab).

Los botes se repiten mucho (el estándar de 3★/4★/5★), así que van una vez cada uno en gachapool.dat y la PSP los
lee del disco al tirar.

FGA1: cabecera, grupos, estandartes de 128 B, ofertas de 80 B, tickets de 16 B.  FGP1: por bote u32 n + n × 12 B
(u8 tipo, u8 rareza, u16 cantidad, u32 id, u32 peso = tasa × 1e9).  FKI1: objetos clave (F_IMPORTANT_ITEM_MST)
con icono, nombre y descripción corta en inglés.

Uso: build_gacha.py REPO MST_DIR TEXT_DIR SALIDA
     (TEXT_DIR con F_TEXT_UNITS_NAME, F_TEXT_GACHA, F_TEXT_ITEM_NAME, F_TEXT_IMPORTANT_ITEM_NAME y
      F_TEXT_IMPORTANT_ITEM_EXPLAIN_SHORT; MST_DIR con F_UNIT_MST, F_TICKET_MST, F_IMPORTANT_ITEM_MST,
      F_GACHA_EFFECT_PATTERN_MST)
"""
import json
import os
import struct
import sys

KIND = {'free': 0, 'lapis': 1, 'item': 2, 'important': 3, 'friend_point': 4}
BTYPE = {'normal': 0, 'step': 1, 'box': 2, 'select': 3, 'friend': 4, 'limited': 5, 'free': 6}
# banderas del estandarte
F_SINGLE_ONLY, F_STEPS, F_UNSUPPORTED, F_REWARD_POOL, F_PERMANENT, F_BOX, F_SELECT = 1, 2, 4, 8, 16, 32, 64
# banderas de la oferta
O_SECOND, O_TICKET, O_SLOTS, O_COIN = 1, 2, 4, 8

BANNER = struct.Struct('<IBBHHBBHHHHIII72s16s')     # 108 B + relleno a 128
OFFER = struct.Struct('<BBHIIHBBIIIBBHIIIBB2s' + 'BBHI' * 4)
REC = struct.Struct('<BBHII')


def text_map(path, prefix):
    out = {}
    if not os.path.exists(path):
        return out
    for ln in open(path, encoding='utf-8'):
        r = json.loads(ln)
        k = r.get('key', '')
        if k.startswith(prefix):
            v = r.get('v')
            out[k[len(prefix):]] = (v[0] if isinstance(v, list) and v else str(v or ''))
    return out


def ascii(s, n):
    s = (s or '').replace('★', '*').replace('☆', '*').replace('’', "'").replace('–', '-').replace('—', '-')
    return s.encode('ascii', 'replace')[:n - 1]


def main(repo, mst, txt, out):
    srv = os.path.join(repo, 'source', 'server')
    os.environ.update(MST_DIR=mst, TEXT_DIR=txt, GACHA_CAMPAIGN='all', GACHA_ONLY='off', GACHA_STANDARD='1',
                      GACHA_CATALOGUE='1', GACHA_COMMUNITY='1', GACHA_NAMED='1')
    sys.path.insert(0, srv)
    import ffbe_gacha as g
    import gacha_archive as ga
    import player_state as ps

    banners = g.all_banners()
    by_id = {str(b['id']): b for b in banners}
    groups = ga.catalogue(banners)

    pools, pool_index = [], {}

    def pool_of(rows):
        """bote ya expandido -> índice (deduplicado)"""
        recs = []
        for r in rows:
            if 'unit_id' in r:
                kind, iid, cnt = 10, int(r['unit_id']), int(r.get('count', 1))
            else:
                kind, iid, cnt = int(r['kind']), int(r['id']), int(r.get('count', 1))
            w = max(0.0, float(r.get('rate', 0)))
            if w <= 0:
                continue
            recs.append((kind, int(r.get('rarity') or (ps.unit_mst(iid) or {}).get('9fW0TePj') or 0)
                         if kind == 10 else 0, min(cnt, 65535), iid, max(1, round(w * 1e9))))
        if not recs:
            return 0xFFFFFFFF
        key = tuple(recs)
        if key not in pool_index:
            pool_index[key] = len(pools)
            pools.append(recs)
        return pool_index[key]

    def expanded(definition):
        if definition.get('reward_pool'):
            return [dict(r) for r in definition['reward_pool']]
        return ps.expand_pool(definition)

    offers, brecs = [], []
    stats = {'ok': 0, 'unsupported': 0}

    def add_offer(banner, cost, draws, guarantee, pool_def, bonus, flags, step):
        cost = cost or {}
        if isinstance(cost, list):
            cost = cost[0] if cost else {}
        kind = KIND.get(str(cost.get('kind') or 'free'), 0)
        if cost.get('is_coin'):
            flags |= O_COIN
        item_id = int(cost.get('item_id') or 0)
        amount = int(cost.get('amount') or 0)
        definition = dict(banner)
        if pool_def is not None:
            definition['pool'] = pool_def
        pool = pool_of(expanded(definition))
        guarantee = guarantee or {}
        g_rar = int(guarantee.get('rarity') or 0)
        g_cnt = int(guarantee.get('count', 1)) if guarantee else 0
        has_slots = 'count' in guarantee or guarantee.get('pool') is not None
        if has_slots:
            flags |= O_SLOTS
        g_pool = 0xFFFFFFFF
        if guarantee.get('pool') is not None:
            g_pool = pool_of([e for e in ps.expand_pool({'pool': guarantee['pool']})
                              if int(e.get('rarity') or 0) >= g_rar])
        g_unit = int(guarantee.get('unit_id') or 0)
        slots = []
        for sl in (banner.get('guarantee_slots') if step is None else None) or []:
            slots.append((int(sl.get('count', 1)), pool_of(ps.expand_pool({'pool': sl['pool']}))))
        rew = [(int(r['kind']), int(r['id']), int(r['count'])) for r in (bonus or [])][:4]
        rew += [(0, 0, 0)] * (4 - len(rew))
        slots += [(0, 0xFFFFFFFF)] * (2 - len(slots))
        offers.append(OFFER.pack(kind, flags, draws, item_id, amount, 0xFF if step is None else step,
                                 g_rar, g_cnt, g_unit, pool, g_pool, slots[0][0], slots[1][0], 0,
                                 slots[0][1], slots[1][1], 0, len([r for r in rew if r[0]]), 0, b'',
                                 *[x for r in rew for x in (r[0] & 0xFF, 0, min(r[2], 65535), r[1])]))

    order = []
    for grp in groups:
        for bid in grp['ids']:
            if bid not in order:
                order.append(bid)
    for b in banners:          # los que el archivo no agrupa (alias) no se enseñan pero quedan por id
        if str(b['id']) not in order:
            order.append(str(b['id']))

    index_of = {}
    box_rows = []
    for bid in order:
        b = by_id[bid]
        btype = BTYPE.get(str(b.get('type')), 0)
        flags = 0
        if b.get('single_only'):
            flags |= F_SINGLE_ONLY
        if b.get('reward_pool'):
            flags |= F_REWARD_POOL
        if ga.permanent(b):
            flags |= F_PERMANENT
        first = len(offers)
        cost = b.get('cost')
        if b.get('boxes') and b.get('activation_ready') is not False:
            flags |= F_BOX          # cajas de raid (gacha_box.py): ver box.dat; la oferta es la de tras la última caja
            box_rows.append(b)
        if b.get('selection'):
            flags |= F_SELECT       # 5★ Select (exvius_gacha_select.py): sin oferta; ver select.dat
        # Standard Summon+ (puntos de amigo): en la PSP los puntos salen de cada misión superada (ver battle_main.c)
        unsupported = bool(b.get('boxes') and b.get('activation_ready') is False)
        try:
            if unsupported:
                pass
            elif b.get('steps'):
                flags |= F_STEPS
                for i, st in enumerate(b['steps']):
                    add_offer(b, st.get('cost', b.get('cost')), int(st.get('draws', b.get('draws', 1))),
                              st.get('guarantee') or b.get('guarantee'), st.get('pool'),
                              st.get('bonus_rewards', b.get('bonus_rewards', [])), 0, i)
            else:
                if isinstance(cost, list):
                    for c in cost:
                        add_offer(b, c, int(c.get('draws', b.get('draws', 1))), b.get('guarantee'), None,
                                  b.get('bonus_rewards', []), O_SECOND if int(c.get('draws', 1)) > 1 else 0, None)
                elif cost is not None or not b.get('ticket_group_id'):
                    add_offer(b, cost, int(b.get('draws', 1)), b.get('guarantee'), None,
                              b.get('bonus_rewards', []), 0, None)
                sec = b.get('secondary_offer')
                if isinstance(sec, dict) and not b.get('single_only'):
                    add_offer(b, sec.get('cost'), int(sec.get('draws', 11)),
                              sec.get('guarantee') or b.get('guarantee'), sec.get('pool'),
                              sec.get('bonus_rewards', b.get('bonus_rewards', [])), O_SECOND, None)
                if b.get('ticket_group_id'):
                    # roll_gacha: el ticket paga una ejecución de la oferta principal; su rareza es un piso
                    add_offer(b, {'kind': 'free'}, int(b.get('draws', 1)), b.get('guarantee'), None,
                              b.get('bonus_rewards', []), O_TICKET, None)
        except Exception as exc:  # noqa: BLE001 - un estandarte roto no para los demás
            print('  saltado', bid, exc)
            del offers[first:]
        n = len(offers) - first
        if not n and not (flags & F_SELECT):
            flags |= F_UNSUPPORTED
            stats['unsupported'] += 1
        else:
            stats['ok'] += 1
        ms = b.get('milestone_bonus') or {}
        ms_rew = (ms.get('rewards') or [{}])[0]
        ms_rew2 = ((ms.get('rewards') or [])[1:2] or [{}])[0]   # el 2.º premio (Rewards Wheel: 75 VIP Coins)
        art = str((b.get('art') or {}).get('banner') or '')
        index_of[bid] = len(brecs)
        brecs.append((BANNER.pack(int(bid), btype, flags, first, n,
                                 int(b.get('weekly_limit') and 1 or 0), int(b.get('daily_limit') or 0),
                                 int(b.get('purchase_limit') or 0), int(b.get('lap_limit') or 0),
                                 int(ms.get('every') or 0), int(ms_rew.get('count') or 0),
                                 int(b.get('ticket_group_id') or 0), int(ms_rew.get('kind') or 0),
                                 int(ms_rew.get('id') or 0),
                                 ascii(b.get('name') or 'Summon', 72), ascii(art[:15], 16))
                     + struct.pack('<BHI', int(ms_rew2.get('kind') or 0), min(int(ms_rew2.get('count') or 0), 65535),
                                   int(ms_rew2.get('id') or 0))).ljust(128, b'\0'))

    # grupos del archivo
    grp_blob = b''
    grp_ids = b''
    for grp in groups:
        ids = [index_of[i] for i in grp['ids'] if i in index_of]
        grp_blob += struct.pack('<16sHH', ascii(grp['label'], 16), len(grp_ids) // 2, len(ids))
        grp_ids += b''.join(struct.pack('<H', i) for i in ids)

    tickets = b''
    nt = 0
    for ln in open(os.path.join(mst, 'F_TICKET_MST.ndjson'), encoding='utf-8'):
        r = json.loads(ln)
        rar = str(r.get('9fW0TePj') or '0')
        tickets += struct.pack('<IIIBBH', int(r['zJ1A6HXm']), int(r['zF6QIY2r']), int(r['tL6G9egd']),
                               int(r.get('89EvGKHx') or 23), int(rar) if rar.isdigit() else 0, 0)
        nt += 1

    head = struct.pack('<4sIIII', b'FGA1', len(groups), len(brecs), len(offers), nt)
    with open(os.path.join(out, 'gacha.dat'), 'wb') as f:
        f.write(head + grp_blob + grp_ids + b''.join(brecs) + b''.join(offers) + tickets)

    # botes: tabla de desplazamientos y luego cada bote
    offs, body = [], b''
    base = 8 + 4 * len(pools)
    for recs in pools:
        offs.append(base + len(body))
        body += struct.pack('<I', len(recs)) + b''.join(REC.pack(*r) for r in recs)
    with open(os.path.join(out, 'gachapool.dat'), 'wb') as f:
        f.write(struct.pack('<4sI', b'FGP1', len(pools)) + b''.join(struct.pack('<I', o) for o in offs) + body)

    # objetos clave
    names = text_map(os.path.join(txt, 'F_TEXT_IMPORTANT_ITEM_NAME.ndjson'), 'MST_IMPORTANT_ITEM_NAME_')
    desc = text_map(os.path.join(txt, 'F_TEXT_IMPORTANT_ITEM_EXPLAIN_SHORT.ndjson'),
                    'MST_IMPORTANT_ITEM_SHORTDESCRIPTION_')
    kis = []
    for ln in open(os.path.join(mst, 'F_IMPORTANT_ITEM_MST.ndjson'), encoding='utf-8'):
        r = json.loads(ln)
        iid = str(r['2dfixko3'])
        kis.append(struct.pack('<IIH2x48s96s', int(iid), int(r.get('0HUPxDf1') or 0), int(r.get('9J6uRe8f') or 99),
                               ascii(names.get(iid) or 'Key Item', 48), ascii(desc.get(iid, ''), 96)))
    with open(os.path.join(out, 'keyitems.dat'), 'wb') as f:
        f.write(struct.pack('<4sI', b'FKI1', len(kis)) + b''.join(kis))
    # box.dat (FBX1): las cajas de raid (gacha_box.py del repo): sin reponer; se pasa a la siguiente cuando ya
    # salieron todos los destacados; tras la última, la oferta normal del estandarte (reward_pool).
    #   u32 n; n × (u32 estandarte, u32 moneda, u32 precio, u8 cajas, 3 relleno, cajas × (u16 n, u16 0,
    #   n × (u8 tipo, u8 destacado, u16 copias, u32 id, u32 cantidad, char nombre[40])))
    bx = struct.pack('<4sI', b'FBX1', len(box_rows))
    for bb in box_rows:
        bx += struct.pack('<IIIB3x', int(bb['id']), int(bb['cost']['item_id']), int(bb['cost']['amount']),
                          len(bb['boxes']))
        for box in bb['boxes']:
            bx += struct.pack('<HH', len(box), 0)
            for e in box:
                r = e['reward']
                bx += struct.pack('<BBHII40s', int(r['kind']), 1 if e.get('featured') else 0, int(e['copies']),
                                  int(r['id']), int(r['count']), ascii(e.get('label') or '', 40))
    with open(os.path.join(out, 'box.dat'), 'wb') as f:
        f.write(bx)
    print(f'box.dat: {len(box_rows)} estandartes de cajas, {len(bx) // 1024} KB')
    # select.dat (FSL1): 5★ Select (exvius_gacha_select.py): F_GACHA_SELECT_UNIT_MST (unidad 3HriTp6B, precio en
    # tickets e4mG8jTc, de VjJQ51uG a m8ivD4NX) y F_GACHA_SELECT_PRISM_MST (prisma tL6G9egd de la unidad 3HriTp6B,
    # precio, de Tx6MGkJ1 a 2CL6pZmE); se paga con el objeto clave 260 (5★ Select Summon Ticket).
    #   u32 unidades, u32 prismas; unidades × (u32 unidad, u32 precio, u32 desde AAAAMMDD, u32 hasta);
    #   prismas × (u32 prisma, u32 unidad, u32 precio, u32 desde, u32 hasta)
    def ymd(t):
        return int(str(t)[:10].replace('-', '') or 0)
    su = [json.loads(l) for l in open(os.path.join(mst, 'F_GACHA_SELECT_UNIT_MST.ndjson'), encoding='utf-8')]
    sp = [json.loads(l) for l in open(os.path.join(mst, 'F_GACHA_SELECT_PRISM_MST.ndjson'), encoding='utf-8')]
    sel = struct.pack('<4sII', b'FSL1', len(su), len(sp))
    sel += b''.join(struct.pack('<IIII', int(r['3HriTp6B']), int(r['e4mG8jTc']), ymd(r['VjJQ51uG']),
                                ymd(r['m8ivD4NX'])) for r in su)
    sel += b''.join(struct.pack('<IIIII', int(r['tL6G9egd']), int(r['3HriTp6B']), int(r['e4mG8jTc']),
                                ymd(r['Tx6MGkJ1']), ymd(r['2CL6pZmE'])) for r in sp)
    with open(os.path.join(out, 'select.dat'), 'wb') as f:
        f.write(sel)
    print(f'select.dat: {len(su)} unidades, {len(sp)} prismas')
    # gachafx.dat (FGE1): la animación de invocación (GachaEffectScene). F_GACHA_EFFECT_PATTERN_MST (zoU5J3Kq id,
    # X1IuZnj2 gacha, 9fW0TePj rareza, wpoLx6h8 bloques) y F_GACHA_EFFECT_BLOCK_MST (F9Jf1aQ0 id, Dc5w1Yda .bmb,
    # eNid0sA3 tipo 1 = dura 3hr5ziJf cuadros / 2 = hasta tocar, L0UsP48Q se puede saltar). El patrón lo elige
    # player_state.effect_pattern_for del repo: el de ese gacha y esa rareza, si no el de id más bajo de la rareza.
    #   u32 patrones, u32 bloques; patrones × (u32 id, u32 gacha, u8 rareza, u8 n, u16 0, u32 bloques[10]);
    #   bloques × (u32 id, u8 tipo, u8 saltable, u16 cuadros, char archivo[40])
    pats = [json.loads(l) for l in open(os.path.join(mst, 'F_GACHA_EFFECT_PATTERN_MST.ndjson'), encoding='utf-8')]
    blks = [json.loads(l) for l in open(os.path.join(mst, 'F_GACHA_EFFECT_BLOCK_MST.ndjson'), encoding='utf-8')]
    ge = b''
    np_ = 0
    for r in pats:
        ids = [int(x) for x in str(r.get('wpoLx6h8') or '').split(',') if x.strip().isdigit()]
        if not ids or not str(r.get('zoU5J3Kq', '')).isdigit():
            continue
        ids = ids[:10]
        ge += struct.pack('<IIBBH10I', int(r['zoU5J3Kq']), int(r.get('X1IuZnj2') or 0), int(r.get('9fW0TePj') or 0),
                          len(ids), 0, *(ids + [0] * (10 - len(ids))))
        np_ += 1
    for r in blks:
        ge += struct.pack('<IBBH40s', int(r['F9Jf1aQ0']), int(r.get('eNid0sA3') or 1), int(r.get('L0UsP48Q') or 0),
                          int(r.get('3hr5ziJf') or 0), ascii(r['Dc5w1Yda'], 40))
    with open(os.path.join(out, 'gachafx.dat'), 'wb') as f:
        f.write(struct.pack('<4sII', b'FGE1', np_, len(blks)) + ge)
    print(f'gachafx.dat: {np_} patrones, {len(blks)} bloques')

    print(f"gacha.dat: {len(brecs)} estandartes ({stats['ok']} se pueden tirar, {stats['unsupported']} no), "
          f"{len(offers)} ofertas, {len(groups)} grupos, {nt} tickets; gachapool.dat: {len(pools)} botes, "
          f"{len(body) // 1024} KB; keyitems.dat: {len(kis)}")


if __name__ == '__main__':
    main(*sys.argv[1:5])
