#!/usr/bin/env python3
"""Tiendas de cambio de la pantalla de invocación (GachaExchangeItemListScene) -> exchange.dat (FXC1).

Las filas de las tiendas las mandaba el servidor y no vienen en los datos del juego; el repo las arma en
`source/server/exvius_shop_catalogue.py` (`catalogue()`), y esta herramienta **importa ese código** (no copia sus
reglas):
  * los cambios de fragmentos de F_MEDAL_EXCHANGE_MST del juego (ak2dhKm3 moneda, 7iJpH5zZ premio, Qy5EvcK1
    precio, kR4n5DxP = 1 con límite x0NDnEC9): 179 tiendas de «Summon Coin», «Certificate», tickets…;
  * la VIP Shop (precios y existencias de la wiki, se repone cada mes) y las 25 tiendas de
    `content/permanent_shops.json` (EX Coin Shop, Daily Coin Shop, los Obnixus Drop, Xenostone Shard, los cambios
    especiales de colaboraciones…). Las de categoría 6 se pagan con lapis (así lo hace el repo).
`purchase` del repo: comprar pide no pasar del límite (por producto; las que se reponen cuentan por periodo de
`reset_months` meses del reloj), cobra la moneda (lapis o el objeto) y da el premio.

FXC1: '<4sII' (n tiendas, n productos);
  tienda  '<IBBBxIHH48s40s'  id, tipo de moneda (20 objeto, 50 lapis), categoría, meses de reposición, id de la
                          moneda, primer producto, cuántos, nombre, nombre de la moneda
  (en orden: categoría 6 —las de lapis: VIP, EX Coin, Daily Coin—, luego 4 —Obnixus, Xenostone— y luego 5)
  producto '<IBxxxIIIIB3x52s'  id, tipo del premio, id, cantidad, precio, límite (0xFFFFFFFF sin límite), meses de
                          reposición, nombre

Uso: build_exchange.py REPO MST_DIR TEXT_DIR exchange.dat
     (MST_DIR con F_MEDAL_EXCHANGE_MST; TEXT_DIR con F_TEXT_{ITEM,IMPORTANT_ITEM,UNITS,VISION_CARD,ITEM_EQUIP,
      MATERIA,RECIPE_BOOK}_NAME)
"""
import os
import struct
import sys

SHOP = struct.Struct('<IBBBxIHH48s40s')
PROD = struct.Struct('<IBxxxIIIIB3x52s')


def ascii(text, size):
    return (text or '').replace('★', '*').replace('–', '-').encode('ascii', 'replace')[:size - 1]


def main(repo, mst, txt, out):
    os.environ.update(MST_DIR=mst, TEXT_DIR=txt)
    sys.path.insert(0, os.path.join(repo, 'source', 'server'))
    import exvius_shop_catalogue as cat   # noqa: E402
    details, products, offers = cat.catalogue()
    labels = cat.labels()
    import json
    item_names = {}
    for line in open(os.path.join(txt, 'F_TEXT_ITEM_NAME.ndjson'), encoding='utf-8'):
        r = json.loads(line)
        item_names[r['key'].rsplit('_', 1)[-1]] = r['v'][0]
    order = {'6': 0, '4': 1, '5': 2}
    details = sorted(details, key=lambda d: order.get(d['JV8AIH3n'], 3))   # sorted es estable
    shops, prods = [], []
    by_shop = {}
    for row in products:
        by_shop.setdefault(row['3X1gLufw'], []).append(row)
    for d in details:
        did = d['3X1gLufw']
        kind, cur = d['0GgK6ytT'].split(':')
        rows = by_shop.get(did, [])
        first = len(prods)
        months = 0
        for row in rows:
            pid = row['jPV7Xc4N']
            of = offers[pid]
            r = of['rewards'][0]   # todas traen un solo premio
            months = int(of['monthly'] or 0)
            lim = of['limit']
            prods.append(PROD.pack(int(pid), int(r['kind']), int(r['id']), int(r['count']), int(of['price']),
                                   0xFFFFFFFF if lim >= 2147483647 else int(lim), months,
                                   ascii(labels[pid]['name'], 52)))
        shops.append(SHOP.pack(int(did), int(kind), int(d['JV8AIH3n']), months, int(cur), first, len(rows),
                               ascii(d['6uvHX2JG'], 48),
                               ascii('Lapis' if kind == '50' else item_names.get(cur, 'Coin'), 40)))
    blob = struct.pack('<4sII', b'FXC1', len(shops), len(prods)) + b''.join(shops) + b''.join(prods)
    open(out, 'wb').write(blob)
    print(f'{out}: {len(shops)} tiendas, {len(prods)} productos, {len(blob) // 1024} KB')


if __name__ == '__main__':
    main(*sys.argv[1:5])
