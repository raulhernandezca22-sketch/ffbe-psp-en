#!/usr/bin/env python3
"""Premio diario por entrar (DailyLoginScene) -> login.dat (FLB1).

El calendario de 28 días lo mandaban los servidores originales y no viene en los datos del juego; el repo lo
arma con la tabla de la comunidad `source/server/login_calendar.json` (61 meses, 2017-Jan .. 2022-Jan; cada id
es uno de los datos del juego) y sirve por defecto LOGIN_MONTH = «2021-Jun» (ffbe_config.py). Reglas
(player_state.advance_login_bonus): el primer día que se entra en un mes del calendario es el día 1; cada fecha
nueva suma 1 hasta 28; dos entradas el mismo día no cuentan doble; el premio del día llega una vez
(deliver_login_mail: al buzón).

Premio por días entrados en total (TotalLoginBonusScene): F_LOGIN_BONUS_TOTAL_REWARD_MST del juego (29 filas:
7oUX6QZK días, dX6cor8j premio, M1nFiTG2 orden, QLfe23bu bit), tal como lo trae el repo ya leído en
`source/server/catchup_bonus.json` (total_ladder.tiers, con sus nombres). Reglas (player_state.advance_catchup /
pay_catchup_ladder): cada fecha nueva suma un día al total (la primera entrada es el día 1); cada fila con días ≤
total y bit mayor que el último pagado se da una vez.

FLB2: char 'FLB2', char mes[8], 28 × día, u32 n, n × (u32 días, u32 bit, día).
día = (u8 tipo, u8 0, u16 0, u32 id, u32 cantidad, char nombre[36]).

Uso: build_login.py login_calendar.json login.dat [MES] [catchup_bonus.json]
"""
import json
import struct
import sys

REC = struct.Struct('<BBHII36s')


def name36(text):
    return (text or '').replace('★', '*').encode('ascii', 'replace')[:35]


def main(src, out, month='2021-Jun', ladder=None):
    data = json.load(open(src, encoding='utf-8'))['months']
    days = data[month]['days']
    blob = struct.pack('<4s8s', b'FLB2', month.encode()[:8])
    for d in range(1, 29):
        it = days.get(str(d)) or {'type': 0, 'id': 0, 'count': 0, 'name': ''}
        blob += REC.pack(int(it['type']), 0, 0, int(it['id']), int(it['count']), name36(it.get('name')))
    tiers = json.load(open(ladder, encoding='utf-8'))['total_ladder']['tiers'] if ladder else []
    blob += struct.pack('<I', len(tiers))
    for t in tiers:
        it = t['items'][0]   # todas las filas traen un solo premio
        name = t.get('label') or ''
        if name.endswith(' x1'):
            name = name[:-3]
        blob += struct.pack('<II', int(t['days']), int(t['bit'])) + REC.pack(int(it['kind']), 0, 0, int(it['id']),
                                                                                int(it['count']), name36(name))
    open(out, 'wb').write(blob)
    lapis = sum(int(v['count']) for v in days.values() if int(v['type']) == 50)
    print(f'{out}: {month}, 28 días, {lapis} lapis en el mes, {len(tiers)} premios por días en total, {len(blob)} B')


if __name__ == '__main__':
    main(*sys.argv[1:5])
