#!/usr/bin/env python3
"""Arma battle.dat (v5): estadísticas, habilidades, magias, LB y cuadros de golpe para la PSP.

  python build_battle_data.py CARPETA_MST CARPETA_BATALLA_REPO battle.dat [--encuentros CARPETA_PAKS]

--encuentros: añade los monstruos, partes, rupturas y habilidades de los encuentros reconstruidos de
event_encounters.json (encounters.py) de las misiones cuyos sprites están en los .pak de CARPETA_PAKS
(FFBEBATTLE/monsters). build_missions.py tiene que recibir la misma opción.

CARPETA_MST: los .ndjson de los zip de exvius-offline (static/mst_decoded y static/text_decoded):
  F_UNIT_MST, F_UNIT_SERIES_LV_ACQUIRE_MST, F_ABILITY_MST, F_MAGIC_MST, F_LIMITBURST_MST,
  F_LIMITBURST_LV_MST, F_TEXT_UNITS_NAME, F_TEXT_MONSTER_NAME, F_TEXT_ABILITY_NAME,
  F_TEXT_ABILITY_EXPLAIN_SHORT, F_TEXT_MAGIC_NAME, F_TEXT_MAGIC_EXPLAIN_SHORT,
  F_TEXT_LIMIT_BURST_NAME, F_TEXT_LIMIT_BURST_DES, F_ITEM_MST (Beber/Lanzar), F_TEXT_ABILITY_PARAM_MSG (textos de 38)
CARPETA_BATALLA_REPO: exvius-offline/source/server/content/battle (F_MONSTER_*.tsv)

Campos del juego (nombres ofuscados del cliente original):
  unidad:     HP em5hx4FX, MP L0MX7edB, ATK o7Ynu1XP, DEF 6tyb58Kc, MAG Y9H6TWnv, SPR sa8Ewx3H
              ("base,máximo,potenciadores,puerta"), serie woghJa61, LB PR2HIc71
  monstruo:   HP fh31sk7B, MP PC97pWQj, ATK 9NBV1XCS, DEF Pn5w9dfh, MAG 84FJM3PD, SPR T8xMDAZ4,
              resistencias hn42BL3Q, nivel 7wV3QZ80, juego de habilidades A5x02C6a, sprite V9j8wJcC
  habilidad:  costo MP 8cY9hejo, objetivo a4hXTIm0 (1 enemigos, 2/6 aliados, 3 uno mismo),
              área oPD4yL58 (1 uno, 2 todos, 3 al azar, 0 uno mismo), elementos Jn6BbR2P,
              tipo de ataque Isb1GDe2 (1 físico, 2 mágico, 3 híbrido), activa = CommandType KosY4a18 != 1,
              tipos de efecto 2kq0BpnD y parámetros Ha9G5sCS (separados por @), cuadros a9DvZ70c
  aprendizaje: serie woghJa61, rareza 2EusAP6T, nivel 7wV3QZ80, habilidades 1Zsh27mS, magias i6kc1jN0

Efectos que el motor ejecuta (el resto se muestra y no hace nada todavía):
  1 físico (mod = p6) · 15 mágico (p5) · 40 híbrido elemental (p8) · 21 físico que ignora DEF (p2, ign p3)
  70 mágico que ignora SPR (p2, ign p3) · 42 físico a enemigos al azar (golpes p2, mod p4)
  43 físico (p2) · 72 / 103 según tipo de ataque (p2) · 81 físico pagando HP (p6) · 2 curar (base p2, mod p3)
  Los modificadores vienen en % (180 = x1.8).

Formato (little endian): "FBD7", u32 unidades, monstruos, habilidades, efectos, curvas, tablas EXP, partes; luego
  registros de actor de 256 B (unidades por id, luego monstruos por id de monstruo — el de
  F_BATTLE_GROUP_MST xqartN26 — con su id de sprite V9j8wJcC en el campo `sprite`) y
  registros de habilidad de 160 B ordenados por id (las de monstruo llevan id + 1 000 000 000) y
  efectos secundarios de 24 B (tipo EF_*, objetivo, área, turnos, 10 valores), crecimiento de cada unidad
  (32 B, mismo orden: stats en nivel 1, rareza 9fW0TePj, curva uk6Wh8mw, patrón EXP 0W7g6YXS, nivel máx.
  aU3o2D4t), curvas F_UNIT_GROW_MST (136 B: nivel máx., curva, % por nivel 0..130) y tablas
  F_UNIT_EXP_PATTERN_MST (528 B: patrón, EXP acumulada por nivel 0..130), y al final la tabla de partes
  (20 B: monstruo, parte, núcleo, 0, id del registro de esa parte, TouchRect x, y, ancho, alto). La parte 1
  es el registro normal del monstruo; las partes 2.. tienen registro propio con id 3 000 000 000 + n,
  sprite 0, y sus HP, stats, IA, habilidades y acciones. Después, u32 + tabla de ruptura (72 B, por id de
  registro: BP, aumento tras romperse, tipo 1 = suma, turnos rota, ATK DEF MAG SPR rotos, 8 resistencias
  elementales rotas, RHe5r72C × 16 por tipo de arma).
  Las estadísticas del registro de unidad son las de nivel máximo + potenciadores; en el nivel L la PSP usa
  nivel1 + (máximo − nivel1) × curva(L) / 100. En los monstruos, el campo del costo de LB guarda su EXP
  (B6H34Mea), el último u32 del registro su gil (7UR4J2SE), el campo del LB su IA (8a6gAwN9, ver ai.dat), los
  dos bytes tras el nivel sus acciones por turno mín./máx. (4Y2DGP7m) y sus habilidades van en el orden del
  juego de habilidades (0 = hueco sin datos) porque la IA las pide por número.

Efectos secundarios (además del daño o curación principal):
  3 mejora / 24 baja de ATK-DEF-MAG-SPR · 33 resistencias elementales · 6 estados (veneno, ceguera, sueño,
  silencio, parálisis, confusión, enfermedad, petrificación) · 88 paro · 5 curar estados · 4 revivir ·
  8 regeneración · 17 MP (fijo) · 16 curar cantidad fija · 18/19/101 reducir daño · 59 disipar · 111 quitar bajas · 125 llenar LB ·
  95 añadir elemento · 25 drenar HP · 64 recuperar % de HP y MP · 80 invocación de esper (mod p6; las
  habilidades de esper van con id + 2 000 000 000). Costo de LB: 7LIoPpG9 del nivel máximo (centésimas de cristal).
  Resistencias a estados: D9Nb7jgd (unidades y monstruos).
"""
from __future__ import annotations

import json
import re
import math
import struct
import sys
from pathlib import Path

# monstruos de varias partes (F_MONSTER_PARTS_MST con PartsNum 2..): una fila por parte. Nombres reales de los
# campos sacados de libgame.so (tools/token_names.py): 0dQ4JPAp = CoreFlg (el objetivo automático prefiere el
# núcleo, PlayerParty::getActiveTarget), 7KYufEd5 = TouchRect "x:y:ancho:alto" (zona de la parte en el sprite).
PART = struct.Struct('<IBBHIhhhh')   # 20: monstruo, parte, núcleo, 0, id del registro, TouchRect
EXTRA_PART_BASE = 3_000_000_000
# ruptura (break): registro de monstruo, barra (BP), aumento tras la primera ruptura, turnos rota, ATK DEF MAG
# SPR rotos, resistencias elementales rotas (8) y RHe5r72C (16: denominador por tipo de arma, Dagger..Fist).
BREAK = struct.Struct('<IIIHH4I8b16H')   # 72      # ids de registro de las partes 2.. (no chocan con los monstruos)
PART_WORDS = (('触手', 'Tentacle'), ('しょくしゅ', 'Tentacle'), ('蔦', 'Vine'), ('根', 'Root'), ('葉', 'Leaf'),
              ('花', 'Flower'), ('レーザーほう', 'Laser Cannon'), ('ミサイルポット', 'Missile Pod'),
              ('オクトリーチ', 'Octoreach'))
ACTOR = struct.Struct('<I24s6IBBBB16H16s8bII8s30III8s8s')   # 272: …, estados, bajas, SpResist
SKILL = struct.Struct('<I32s48sBBBBHHIIIBBBB16H16sI')    # 160: …, elementos, golpes al azar, banderas, n.º efectos, …, primer efecto
EFFECT = struct.Struct('<BBBB10h')                       # 24: tipo, objetivo, área, turnos, 10 valores
GROWTH = struct.Struct('<6IBBBBHH')                      # 32: stats en nivel 1, rareza, curva, patrón EXP, -, nivel máx.
MAX_LEVEL = 130
assert ACTOR.size == 272 and SKILL.size == 160 and EFFECT.size == 24
MONSTER_SKILL_BASE = 1_000_000_000
KIND_NONE, KIND_PHYS, KIND_MAG, KIND_HYBRID, KIND_HEAL, KIND_SUPPORT, KIND_ESPER = range(7)
ESPER_SKILL_BASE = 2_000_000_000
FLAG_MAGIC, FLAG_LB, FLAG_ITEM = 1, 2, 4
# efectos secundarios que el motor aplica (EF_*)
(EF_BUFF, EF_ELEM, EF_AILMENT, EF_CURE, EF_REVIVE, EF_REGEN, EF_MP, EF_REDUCE, EF_DISPEL, EF_CLEANSE,
 EF_LB, EF_IMBUE, EF_DRAIN, EF_RESTORE, EF_COOLDOWN, EF_LIMITED, EF_TBUFF, EF_ENABLE, EF_STEAL, EF_RANDOM, EF_HIDE, EF_MULTI, EF_BOOST, EF_JUMP, EF_CRYSTAL, EF_CONSUME, EF_FIELD, EF_BRANCH, EF_BRANCH_IDS, EF_BREAK_UP, EF_KO, EF_SONG, EF_ENTRUST, EF_RAND_AIL, EF_STORE, EF_DELAY, EF_CONVERT, EF_TRIBE_MOD, EF_ESCAPE, EF_SACRIFICE, EF_BERSERK, EF_REFLECT, EF_BLOWN, EF_CALL, EF_DOT, EF_ERASE, EF_COVER_ONE, EF_SEAL, EF_LIBRA, EF_COPY_BUFF, EF_SALVE, EF_EVO, EF_CHANCE, EF_MSG, EF_STEAL_GIL, EF_TRANSFUSE, EF_TRANSFER,
 EF_MP_STAT, EF_REPLENISH, EF_ZOMBIE, EF_TAGTEAM, EF_SETHP, EF_MORALE, EF_MSCALE, EF_PROC) = range(1, 66)
# EF_TBUFF: v0 = clase (TB_*), v1..v8 = hasta 4 pares (sub, valor); turnos en el registro
(TB_KILLER_P, TB_KILLER_M, TB_LB_RATE, TB_LB_DMG, TB_BARRIER, TB_RERAISE, TB_AIL_RES, TB_TRIBE_RED_P,
 TB_TRIBE_RED_M, TB_MP_REGEN, TB_MIRAGE, TB_DRAW, TB_ELEM_SKILL, TB_ELEM_MAGIC, TB_COVER_P, TB_COVER_M,
 TB_DEBUFF_RES, TB_PHYS_RES, TB_MAG_RES, TB_AIL_NEG, TB_ACC_P, TB_ACC_M, TB_COUNTER_SELF, TB_COUNTER_ALLY,
 TB_EQUIP_DMG) = range(1, 26)
ITEM_USE: dict[int, list[int]] = {48: [], 50: []}   # 48 beber / 50 lanzar: objetos con UseWayFlg [5] / [2]
PARAM_MSG: dict[str, str] = {}                      # F_TEXT_ABILITY_PARAM_MSG (clave MST_ABILITY_PARAM_MSG_n)
CUR_SID = [0]                                       # id de la habilidad que se está leyendo (tipo 97)
MAGIC_CLASS = {0: 0b1110, 1: 0b100, 2: 0b10, 3: 0b1000, 4: 0b10000}   # 97/52: 0 blanca+negra+verde, 1 negra,
# 2 blanca, 3 verde, 4 azul -> bits de MagicType (1 blanca, 2 negra, 3 verde, 4 azul)
KIND_FIXED, KIND_GRAVITY, KIND_MP_DAMAGE, KIND_EVOKE, KIND_SACRIFICE = 7, 8, 9, 10, 11
EFFECTS: list[bytes] = []


def ndjson(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.read_text(encoding='utf8').splitlines() if line.strip()]


def tsv(path: Path) -> list[dict]:
    lines = path.read_text(encoding='utf8').replace('\r\n', '\n').split('\n')
    fields = json.loads(lines[0].lstrip('#').strip())['fields']
    return [dict(zip(fields, line.split('\t'))) for line in lines[1:] if line]


def num(text, default: int = 0) -> int:
    try:
        return int(float(text))
    except (TypeError, ValueError):
        return default


def texts(path: Path, prefix: str) -> dict[int, str]:
    out = {}
    if path.exists():
        for row in ndjson(path):
            key = row.get('key', '')
            if key.startswith(prefix) and key[len(prefix):].isdigit():
                out[int(key[len(prefix):])] = (row.get('v') or [''])[0]
    return out


def latin(text: str, size: int) -> bytes:
    text = (text or '').replace('<br>', ' ')
    return text.encode('latin-1', 'replace')[:size - 1]


def frames(text: str) -> tuple[list[int], list[int]]:
    hits = []
    for chunk in (text or '').split('-'):
        values = chunk.split(':')
        if len(values) >= 2 and values[0].strip().isdigit():
            hits.append((num(values[0]), num(values[1])))
    hits = hits[:16]
    if not hits:
        return [], []
    total = sum(p for _, p in hits) or 100
    return [min(65535, f) for f, _ in hits], [max(1, min(255, round(p * 100 / total))) for _, p in hits]


def unit_stat(text: str) -> int:
    parts = [num(x) for x in (text or '').split(',')]
    return (parts[1] if len(parts) > 1 else parts[0] if parts else 0) + (parts[2] if len(parts) > 2 else 0)


def unit_base(text: str) -> int:
    parts = [num(x) for x in (text or '').split(',')]
    return parts[0] if parts else 0


# ---------------------------------------------------------------- habilidades
def tbuff(kind: int, turns: int, pairs: list[tuple[int, int]]) -> list[tuple[int, int, list[int]]]:
    """Efecto temporal de varios valores (por raza, estado...) en registros de 4 pares."""
    pairs = [(a, max(-32768, min(32767, b))) for a, b in pairs
             if b or kind in (TB_MP_REGEN, TB_COVER_P, TB_COVER_M, TB_COUNTER_SELF, TB_COUNTER_ALLY)]
    out = []
    for i in range(0, len(pairs), 4):
        values = [kind]
        for a, b in pairs[i:i + 4]:
            values += [a, b]
        out.append((EF_TBUFF, turns, values))
    return out


def tribe_pairs(raw: list[str]) -> list[tuple[int, int]]:
    """"raza&%" de los tipos 92/93/153/154 (-1 = hueco)."""
    out = []
    for item in raw:
        if '&' in item:
            a, b = item.split('&', 1)
            if num(a) > 0:
                out.append((num(a), num(b)))
    return out


def side_effect(t: int, p: list[int], raw: list[str] | None = None):
    """Tipo del juego + parámetros -> (EF_*, turnos, valores), una lista de ellos, o None si el motor no lo maneja."""
    get = lambda i: p[i] if i < len(p) else 0
    turns = lambda v: 99 if v < 0 else max(1, min(99, v or 3))
    raw = raw or []
    if t in (130, 157) and len(p) >= 3:
        # 130 enfriamiento (BattleUnit::setInitSkillIntervalData: p3 "a:b", al usarla espera a turnos;
        # al empezar, a − b) · 157 Grandis (p3 usos por batalla de p4; p8 = 0: una vez por turno)
        sid = get(0)
        lo, hi = sid & 0x7FFF, sid >> 15
        if t == 130:
            ab = (raw[2] if len(raw) > 2 else '0').split(':')
            a = num(ab[0])
            b = num(ab[1]) if len(ab) > 1 else a
            return EF_COOLDOWN, 1, [lo, hi, a, b, get(1)]
        return EF_LIMITED, 1, [lo, hi, get(2), get(3), 1 if get(7) == 0 else 0]
    if t in (115, 116) and len(p) >= 3:                   # resistencia al daño físico (buff 205) / mágico (206):
        # setBuff(205/206, p1 %, p3 turnos); p2 = setRemoveDispelFlg (sub 1: se puede disipar)
        return tbuff(TB_PHYS_RES if t == 115 else TB_MAG_RES, turns(get(2)), [(1 if get(1) else 0, get(0))])
    if t in (92, 93) and len(p) >= 9:                     # killers temporales (p1..p8 "raza&%", p9 turnos)
        return tbuff(TB_KILLER_P if t == 92 else TB_KILLER_M, turns(get(8)), tribe_pairs(raw[:8]))
    if t in (153, 154) and len(p) >= 8:                   # menos daño de ciertas razas (p1..p6, p8 turnos)
        return tbuff(TB_TRIBE_RED_P if t == 153 else TB_TRIBE_RED_M, turns(get(7)), tribe_pairs(raw[:6]))
    if t in (63, 120, 127, 27, 61, 54) and len(p) >= 2 and get(0):
        kind = {63: TB_LB_RATE, 120: TB_LB_DMG, 127: TB_BARRIER, 27: TB_RERAISE, 61: TB_DRAW, 54: TB_MIRAGE}[t]
        value = 32767 if (t == 54 and get(0) < 0) else get(0)      # espejismo -1 = sin límite de veces
        return tbuff(kind, turns(get(1)), [(0, value)])
    if t == 149 and len(p) >= 4:                          # más daño elemental (p1 0 habilidades/LB, 1 magia;
        pct = [num(x) for x in (raw[1] if len(raw) > 1 else '').split('&')]   # p2 "fuego&hielo&…", p4 turnos)
        return tbuff(TB_ELEM_MAGIC if get(0) == 1 else TB_ELEM_SKILL, turns(get(3)),
                     [(i, v) for i, v in enumerate(pct[:8])])
    if t == 100 and len(p) >= 4:                          # habilitar habilidades: p2 "id&id", p3 usos, p4 turnos
        out = []
        for sid in (num(x) for x in (raw[1] if len(raw) > 1 else '').split('&')):
            if sid > 0:
                uses = get(2) if 0 < get(2) < 9999 else 0          # 0 = sin límite de usos
                out.append((EF_ENABLE, turns(get(3)), [sid & 0x7FFF, sid >> 15, uses]))
        return out or None
    if t in (29, 82) and any('&' in x for x in raw):     # efecto al azar: "habilidad&%" (se lanza una); 82
        # (Recall, BattleUnit::callSkillFromSkill): getRandom(1, 100) cae en el tramo "magia&peso" acumulado
        pairs = [(num(a), num(b)) for a, b in (x.split('&', 1) for x in raw if '&' in x) if num(a) > 0]
        out = []
        for i in range(0, len(pairs), 3):
            values = []
            for sid, pct in pairs[i:i + 3]:
                values += [sid & 0x7FFF, sid >> 15, pct]
            out.append((EF_RANDOM, 1, values))
        return out or None
    if t == 53 and len(p) >= 1:                          # esconderse p1..p2 turnos
        return EF_HIDE, 1, [get(0), max(get(0), get(1) if 0 < get(1) < 100 else get(0))]
    if t == 28 and raw:                                   # Salve: los objetos p1..p8 (si se tienen) a todos los aliados
        ids = [num(x) for x in raw if num(x) > 0][:8]
        out = []
        for i in range(0, len(ids), 4):
            values = []
            for iid in ids[i:i + 4]:
                values += [iid & 0x7FFF, (iid >> 15) & 0x7FFF]
            out.append((EF_SALVE, 1, values))
        return out or None
    if t == 45:                                           # Dualcast: magia blanca, negra y verde dos veces en el turno
        return EF_MULTI, 1, [2, 0, -1, 0b1110]             # (como 98, lista = tipos de magia 1..3 en v3)
    if t == 44:                                           # magia negra dos veces (W黒魔法; "none" = 2)
        return EF_MULTI, 1, [get(0) if get(0) > 1 else 2, 0, -1, MAGIC_CLASS[1]]
    if t == 52 and len(p) == 3:                           # el comando de lanzamiento doble (W白魔法 "2,2,id propio"):
        return EF_MULTI, 1, [max(2, get(1)), 0, -1, MAGIC_CLASS.get(get(0), 0b1110)]   # p1 clase, p2 veces
    if t == 97 and len(p) >= 5:                           # p3 == la propia: lanzamiento múltiple (p1 clase, p2 veces,
        if get(2) == CUR_SID[0]:                          # p6 = 1 sin repetir); si no, habilita p3 p4 turnos (p8 usos)
            return EF_MULTI, 1, [max(2, get(1)), 1 if get(5) == 1 else 0, -1, MAGIC_CLASS.get(get(0), 0b1110)]
        sid = get(2)
        uses = get(7) if 0 < get(7) < 100 else 0
        return (EF_ENABLE, turns(get(3)), [sid & 0x7FFF, sid >> 15, uses]) if sid > 0 else None
    if t == 1006 and len(raw) >= 2:                       # habilita la lista p2 "id&id" durante p1 turnos
        out = []
        for sid in (num(x) for x in raw[1].split('&')):
            if sid > 0:
                out.append((EF_ENABLE, turns(get(0)), [sid & 0x7FFF, sid >> 15, 0]))
        return out or None
    if t == 32 and len(p) >= 1:                           # barra de invocación + getRandom(p1, p2) (BattleParty::incSummonp,
        return EF_EVO, 1, [get(0), max(get(0), get(1))]   # tope 10, solo si se tiene algún esper)
    if t in (48, 50):                                     # Beber / Lanzar: abre la lista de esos objetos (ItemMst
        ids = ITEM_USE[t]                                 # UseWayFlg [5] isDrinkItem / [2] isThrowItem); el objeto se usa
        out = []                                          # normal y la habilidad gasta su MP (v8 = 1)
        for i in range(0, len(ids), 4):
            values = []
            for iid in ids[i:i + 4]:
                values += [iid & 0x7FFF, (iid >> 15) & 0x7FFF]
            out.append((EF_SALVE, 1, (values + [0] * 8)[:8] + [1]))
        return out or None
    if t == 57 and len(p) >= 4:                           # canto de MP: calcMagicTurnRecover(coef p1, base p3, p4 turnos)
        return EF_SONG, turns(get(3)), [0, 0, 0, 0, get(0), min(32767, get(2)), 3, 1 if get(3) == -1 else 0]   # buff 22
    if t == 76 and len(p) >= 1:                           # robar gil: MonsterUnit::stealGil(lanzador, getRandom(p1, p2)):
        return EF_STEAL_GIL, 1, [get(0), max(get(0), get(1))]   # calcPercent(ATM35pjf, %) hasta lo que queda
    if t == 11 and len(p) >= 1:                           # transfusión: el lanzador cae (setDamage 8 con su HP) y el objetivo
        return EF_TRANSFUSE, 1, [get(0), get(1)]          # recupera p1 % de su HP máx. y p2 % de su MP máx.
    if t in (119, 123) and len(p) >= 4:                   # contraataque físico (buff 208, a uno mismo) / cuando golpean a
        # otro aliado (209): Per p1, RefStatus p2, Coefficient p3, p4 turnos; 209: MaxActCnt p6 (o 1); 208 sin tope
        top = 0 if t == 119 else (get(5) if len(p) >= 6 and get(5) > 0 else 1)
        return tbuff(TB_COUNTER_SELF if t == 119 else TB_COUNTER_ALLY, turns(get(3)),
                     [(0, abs(get(0))), (1, get(1) if 1 <= get(1) <= 4 else 1), (2, get(2)), (3, top)])
    if t == 133 and len(p) >= 4:                          # pasar las bajas del objetivo al lanzador (transmitBuff):
        mask = sum(1 << i for i in range(4) if get(i))    # p1..p4 ATK/DEF/MAG/SPR, p8 resistencias elementales
        mask |= 16 if get(7) else 0
        return (EF_TRANSFER, 1, [mask]) if mask else None
    if t == 148 and raw:                                  # curar estados (ValidateCmdBadStateRecoverExt): p1 "a&b&…" de
        flags = [num(x) for x in raw[0].split('&')][:8]   # veneno..petrificación, p2 zombi (bit 10 = AIL_ZOMBIE)
        mask = sum(1 << i for i, f in enumerate(flags) if f) | (1 << 10 if len(raw) > 1 and num(raw[1]) else 0)
        return (EF_CURE, 1, [mask]) if mask else None
    if t == 83 and len(p) >= 1:                           # «Change current HP to p1» (procCommand 0x1b967d0): daño fijo
        return EF_SETHP, 1, [get(0)]                      # = HP actual (vtable 0xf28) − p1, setDamage 2
    if t == 165 and len(raw) >= 2:                        # Tag-Team Attack (procCommand 0x1b9fb78): buff 382 al lanzador
        ids = [num(x) for x in raw[0].split('&') if num(x) > 0][:4]   # "lista,+cuenta,…"; p1 habilidades, p2 + cuenta,
        if not ids:                                       # p3 turnos (≥ 100 hasta caer); decHp deja que su mismo lanzador
            return None                                   # siga la cadena con esas habilidades
        values = [get(1)]
        for sid in ids:
            values += [sid & 0x7FFF, sid >> 15]
        return EF_TAGTEAM, turns(get(2)), values
    if t == 144 and raw:                                  # estados (AbstractValidateBadStateExt::init): p1 "a&b&…" los 8
        flags = ([num(x) for x in raw[0].split('&')] + [0] * 8)[:8]   # de siempre, p2 % de zombi (el resto no lo lee)
        out = [(EF_AILMENT, 3, flags + [0])] if any(flags) else []
        if len(raw) > 1 and num(raw[1]) > 0:
            out.append((EF_ZOMBIE, 1, [num(raw[1])]))
        return out or None
    if t == 163 and len(raw) >= 5:                        # resistencia a tipos de arma: p1 "tipo&tipo", getRandom(p2, p3) %,
        # p5 turnos, p6 = 1 disipable; buff 344 + tipo (> 0) o 360 + tipo; BattleUnit::getEquipDamageChangePer: el
        # daño de quien lleva esas armas × (1 + media de los % / 100). sub = tipo | 32 si es disipable
        v = get(1)
        pairs = [(num(x) | (32 if get(5) == 1 else 0), v) for x in raw[0].split('&') if 1 <= num(x) <= 16]
        return tbuff(TB_EQUIP_DMG, turns(get(4)), pairs) or None
    if t == 1020 and len(p) >= 3:                         # recargar usos (sgLimitedSkillInfo::replenishAllSkills):
        ids = [num(x) for x in raw[0].split('&') if num(x) > 0]   # p1 lista (0 = todas), getBattleRandom(p2, p3)
        out = []
        for i in range(0, max(1, len(ids)), 3):
            values = [get(1), max(get(1), get(2))]
            for sid in ids[i:i + 3]:
                values += [sid & 0x7FFF, sid >> 15]
            out.append((EF_REPLENISH, 1, values))
        return out
    if t == 98 and len(p) >= 4 and get(2) == -1:         # lanzamiento múltiple: p1 veces, p4 "id&id…"
        ids = [num(x) for x in (raw[3] if len(raw) > 3 else '').split('&') if num(x) > 0]
        out = []
        for i in range(0, len(ids), 3):
            values = [get(0), 1 if get(7) == 1 else 0]          # p8 = 1: no repetir la misma
            for sid in ids[i:i + 3]:
                values += [sid & 0x7FFF, sid >> 15]
            out.append((EF_MULTI, 1, values))
        return out or None
    if t == 136 and len(p) >= 5 and get(2) == 0:          # habilidades reforzadas: p1 lista, p2 clase, p4 +mod, p5 turnos
        ids = [num(x) for x in (raw[0] if raw else '').split('&') if num(x) > 0] if get(1) == 0 else [0]
        out = []
        for i in range(0, len(ids), 3):
            values = [get(1), get(3)]                      # clase (0 lista, 1 físicas, 2 mágicas, 3 híbridas, 4 otras), +mod
            for sid in ids[i:i + 3]:
                values += [sid & 0x7FFF, sid >> 15]
            out.append((EF_BOOST, turns(get(4)), values))
        return out or None
    if t == 96 and len(p) >= 9:                           # cubrir con habilidad: p2 sexo, p3..p4 reducción, p5 %, p6 HP%,
        sexes = {0: 1, 1: 2, 2: 4}.get(get(1), 1)         # p7 turnos, p9 0 ambos / 1 físico / 2 mágico
        pairs = [(0, get(2)), (1, get(3)), (2, get(4)), (3, sexes), (4, get(5))]
        out = []
        for kind in ((TB_COVER_P,) if get(8) == 1 else (TB_COVER_M,) if get(8) == 2 else (TB_COVER_P, TB_COVER_M)):
            out += tbuff(kind, turns(get(6)), pairs)
        return out
    if t == 37:                                           # robar (p1 = % que multiplica la probabilidad del objeto)
        return EF_STEAL, 1, [get(0) or 100]
    if t == 58 and len(p) >= 5:                           # canto: + p1..p4 % ATK/DEF/MAG/SPR (buff de tipo 5) p5 turnos
        return EF_SONG, turns(get(4)), [get(0), get(1), get(2), get(3), 0, 0, 1]
    if t == 56 and len(p) >= 4:                           # canto de curación: calcMagicTurnRecover(mod p1, base p3, p4 turnos)
        return EF_SONG, turns(get(3)), [0, 0, 0, 0, get(0), min(32767, get(2)), 2, 1 if get(3) == -1 else 0]
    if t == 118 and len(p) >= 4:                          # cubrir a un aliado (el objetivo): p1..p2 reducción, p3 %,
        # p4 turnos, p6 0 ambos / 1 físico / 2 mágico (buff "0,0,p1,p2,p3,100,..." con la unidad del objetivo)
        return EF_COVER_ONE, turns(get(3)), [get(0), max(get(0), get(1)), get(2), get(5)]
    if t == 84 and len(p) >= 1:                           # sello de magia (Sealing Blade): +0x55c turnos p1, +0x568 % del
        # MP de la magia que recupera p2, +0x564 veces p3 (< 1 = sin límite) + buff 59
        return EF_SEAL, 1, [max(1, min(99, get(0))), get(1), get(2)]
    if t == 47:                                           # Libra: setBattleEvent(objetivo, 1, p1) → requestLibraScene
        return EF_LIBRA, 1, [get(0)]
    if t == 1005 and len(raw) >= 4:                       # copiar efectos del objetivo: p1 0 al lanzador / 1 aliados
        # menos él / 2 todos, p2 turnos, p3 %, p4 "id;id..." de buffs (los de subida, tipo != 7, que tenga)
        words = [0] * 7
        for item in raw[3].split(';'):
            b = num(item)
            if 1 <= b <= 105:
                words[(b - 1) // 15] |= 1 << ((b - 1) % 15)
        return EF_COPY_BUFF, max(1, min(99, get(1))), [get(0), get(2)] + words
    if t == 162 and len(p) >= 3:                          # precisión: p1 física (buff 343 si > 0, 344 si no), p2 mágica
        # (377 / 378), p3 turnos, p5 == 1 disipable; sub = 1 si baja | 2 si disipable
        out = []
        for kind, v in ((TB_ACC_P, get(0)), (TB_ACC_M, get(1))):
            if v:
                out += tbuff(kind, turns(get(2)), [((1 if v < 0 else 0) | (2 if get(4) == 1 else 0), v)])
        return out or None
    if t == 140 and len(p) >= 10:                         # ValidateCmdBNegateUnitBadStateResist: por cada estado p1..p8
        # != 0, setBuff(convBuffResistDown(estado) = 223..230, p10 turnos), no disipable; getTotalStatusResist → 0
        return tbuff(TB_AIL_NEG, turns(get(9)), [(i, 1) for i in range(8) if get(i)])
    if t == 139 and len(p) >= 5:                          # daño cada turno (setSingDamageBuff, buff 218): p1 estadística
        # del lanzador (1 ATK, 2 DEF físico; 3 MAG, 4 SPR mágico) guardada al lanzar, p2 modificador, p3 fijo,
        # p4 disipable, p5 turnos (-1 / >= 100: hasta caer), p7 id del buff (-1: el primero libre)
        flat = max(-0x7FFFFFFF, min(0x7FFFFFFF, get(2)))
        return EF_DOT, turns(get(4)), [get(0), get(1), flat & 0xFFFF, (flat >> 16) & 0xFFFF, 1 if get(3) else 0,
                                       get(6) if len(p) >= 7 else -1]
    if t == 131 and len(p) >= 4:                          # canto destructor: setSingDamageBuff como 139 (p1 estadística,
        # p2 mod, p5 disipable, p6 id) mientras canta p4 turnos (buff 48 al que canta; setSingDamageData lo ata a él)
        return EF_DOT, turns(get(3)), [get(0), get(1), 0, 0, 1 if get(4) else 0, get(5) if len(p) >= 6 else -1, 1]
    if t == 141 and raw:                                  # quitar efectos: p1 "id&id..." (convCmdBuffIdListToBuffIdList,
        # 1..37), p2 cuántos (removeByBuffIdList: > 0 = al azar hasta ese número; <= 0 = todos)
        mask = 0
        for item in raw[0].split('&'):
            m = re.match(r'-?\d+', item.strip())
            if m and 1 <= int(m.group()) <= 37:
                mask |= 1 << (int(m.group()) - 1)
        if not mask:
            return None
        return EF_ERASE, 1, [mask & 0x7FFF, (mask >> 15) & 0x7FFF, (mask >> 30) & 0x7FFF, max(-32768, min(32767, get(1)))]
    if t == 60 and len(p) >= 2:                           # encanto: p2 % (− resistencia 5 de getDebuffResistPer), p1 turnos
        return EF_AILMENT, turns(get(0)), [0] * 9 + [get(1)]
    if t == 31:                                           # confiar: el objetivo recibe el % de LB del lanzador
        return EF_ENTRUST, 1, []
    if t == 34 and len(p) >= 10:                          # estados al azar: p1..p8 %, hasta |p10| estados
        return EF_RAND_AIL, 1, [get(i) for i in range(8)] + [abs(get(9))]
    if t in (20, 90) and len(p) >= 3:                     # acumular ATK (20) / MAG (90): + p1 % por uso hasta p2 %,
        return EF_STORE, 1, [0 if t == 20 else 1, get(0), get(1), -abs(get(2))]   # − p3 % DEF / SPR
    if t == 35 and len(p) >= 1:                           # muerte instantánea: p1 % (getRandom(1, 100) <= p1)
        return EF_KO, 1, [get(0), 100, 0]
    if t == 89 and len(p) >= 8:                           # resistencia a bajas: p1..p4 ATK/DEF/MAG/SPR, p5 paro,
        # p6 encanto (buffs 95..100, BattleUnit::getDebuffResistPer), p7 turnos
        return tbuff(TB_DEBUFF_RES, turns(get(6)), [(i, get(i)) for i in range(6)])
    if t == 7 and len(p) >= 10:                           # resistencia a estados (p1..p8 %, p10 turnos)
        return tbuff(TB_AIL_RES, turns(get(9)), [(i, get(i)) for i in range(8)])
    if t == 30 and len(p) >= 4:                           # MP por turno: (base p3 + variación p1) / turnos p4
        div = get(3) if get(3) > 0 else 1
        return tbuff(TB_MP_REGEN, turns(get(3)), [(0, get(2)), (1, get(0)), (2, div)])
    if t == 3 and len(p) >= 5:                           # mejora ATK/DEF/MAG/SPR %
        return EF_BUFF, turns(get(4)), p[:4]
    if t == 24 and len(p) >= 5:                          # baja ATK/DEF/MAG/SPR %
        return EF_BUFF, turns(get(4)), [-abs(v) for v in p[:4]]
    if t == 33 and len(p) >= 10:                         # resistencias elementales (+ aliados / − imperil)
        return EF_ELEM, turns(get(9)), p[:8]
    if t == 6 and len(p) >= 8:                           # estados: veneno, ceguera, sueño, silencio, parálisis,
        return EF_AILMENT, 3, p[:8] + [0]                # confusión, enfermedad, petrificación (+ paro)
    if t == 88 and len(p) >= 1:                          # paro
        return EF_AILMENT, turns(get(1)), [0] * 8 + [get(0)]
    if t == 5:                                           # curar estados (lista de ids 1..8; 9 = zombi, BadState 9)
        mask = 0
        for v in p:
            if 1 <= v <= 8:
                mask |= 1 << (v - 1)
            elif v == 9:
                mask |= 1 << 10                           # AIL_ZOMBIE
        return (EF_CURE, 1, [mask]) if mask else None
    if t == 4 and len(p) == 1:                           # revivir con % de HP
        return EF_REVIVE, 1, [get(0)]
    if t == 8 and len(p) == 4:                           # regeneración
        return EF_REGEN, turns(get(3)), [get(0), get(2)]
    if t == 17 and len(p) == 1:                          # recuperar MP (cantidad fija)
        return EF_MP, 1, [get(0)]
    if t in (18, 19, 101) and len(p) >= 2:               # reducir daño físico / mágico / ambos
        phys = get(0) if t in (18, 101) else 0
        mag = get(0) if t in (19, 101) else 0
        return EF_REDUCE, turns(get(1)), [phys, mag]
    if t == 64 and len(p) >= 2:                          # recuperar % de HP y MP (Elixir)
        return EF_RESTORE, 1, [get(0), get(1)]
    if t == 26 and len(p) >= 1:                          # curar p1..p2 % del HP máximo, éxito p3 %
        if not get(0) and not get(1):
            return None
        return EF_RESTORE, 1, [get(0), 0, max(get(0), get(1)), get(2) if len(p) >= 3 else 100]
    if t == 160 and len(p) >= 1 and get(0) > 0:          # efecto de campo (BattleFieldEffectMst p1)
        fid = get(0)
        return EF_FIELD, 1, [fid & 0x7FFF, fid >> 15]
    if t == 59:
        return EF_DISPEL, 1, []
    if t == 111:
        return EF_CLEANSE, 1, []
    if t == 125 and len(p) >= 2:                         # llenar LB (centésimas de cristal)
        return EF_LB, 1, [get(0), get(1)]
    if t == 95 and len(p) >= 9:                          # añadir elemento a los ataques
        return EF_IMBUE, turns(get(8)), [sum(1 << i for i, v in enumerate(p[:8]) if v)]
    return None


MORALE_PROC = set()   # los tipos de efecto de las reglas de moral de tipo 1 (F_MORALE_IN_BATTLE_RULE_MST)


def parse_skill(row: dict, params_override: str | None = None) -> dict:
    """Primer efecto de daño o curación + la lista de efectos secundarios que el motor sabe aplicar."""
    types = (row.get('2kq0BpnD') or '').split('@')
    params = (params_override if params_override is not None else row.get('Ha9G5sCS') or '').split('@')
    targets = (row.get('a4hXTIm0') or '').split('@')
    areas = (row.get('oPD4yL58') or '').split('@')
    hit_text = (row.get('a9DvZ70c') or '').split('@')
    atk_type = num(row.get('Isb1GDe2'))
    by_atk = {1: KIND_PHYS, 2: KIND_MAG, 3: KIND_HYBRID}.get(atk_type, KIND_PHYS)
    result = {'kind': KIND_NONE, 'mod': 0, 'ignore': 0, 'heal_base': 0, 'heal_mod': 0,
              'random_hits': 0, 'target': 0, 'area': 1, 'frames': [], 'pct': [], 'effects': []}
    noop = None   # índice de un efecto que en este cliente no hace nada (la habilidad se puede usar igual)
    CUR_SID[0] = num(row.get('Ga5V42LZ') or row.get('tL6G9egd') or 0)

    def where(index: int) -> tuple[int, int]:
        target = num(targets[index] if index < len(targets) else targets[0])
        area = num(areas[index] if index < len(areas) else areas[0])
        return (0 if target == 1 else 2 if target == 3 else 1), (area if area in (0, 1, 2, 3) else 1)

    for index, effect in enumerate(types):
        raw = (params[index] if index < len(params) else '').split(',')
        p = [num(x) for x in raw]
        get = lambda i: p[i] if i < len(p) else 0
        t = num(effect, -1)
        kind, mod, drain = KIND_NONE, 0, 0
        esper, evoke, sacrifice = None, None, None
        stat, grow, grow_max = 0, 0, 0
        if t == 1:
            kind, mod = by_atk if atk_type != 2 else KIND_PHYS, get(6)
            if (get(3) or get(4)) and get(6) > 0:   # BattleActionStatus::setReviseLbCrystal / SummonCrystal (+% de soltar cristales)
                result['effects'].append((EF_CRYSTAL, 0, 0, 1, [get(3), get(4)]))
        elif t == 15:
            kind, mod = KIND_MAG, get(5)
        elif t == 40:
            kind, mod = KIND_HYBRID, get(8)
        elif t in (21, 70):
            kind, mod = (KIND_PHYS if t == 21 else KIND_MAG), get(2)
        elif t == 42:
            kind, mod = KIND_PHYS, get(4)
        elif t == 43:                                     # ATK: daño físico (p3)
            kind, mod, stat = by_atk, get(2), 1
        elif t == 72:                                     # MAG: daño mágico p3, + p4 por uso (hasta p6 − 1 veces)
            kind, mod, stat, grow, grow_max = KIND_MAG, get(2), 3, get(3), max(0, get(5) - 1)
        elif t == 102:                                    # DEF: daño físico (p3)
            kind, mod, stat = KIND_PHYS, get(2), 2
        elif t == 103:                                    # SPR: daño mágico (p3)
            kind, mod, stat = KIND_MAG, get(2), 4
        elif t == 126 and len(p) >= 7:                    # p1 estadística: daño físico p4, + p5 por uso (hasta p7 − 1)
            kind, mod, stat, grow, grow_max = KIND_PHYS, get(3), get(0), get(4), max(0, get(6) - 1)
        elif t == 1016 and len(p) >= 7:                   # daño según la moral: p2 tipo (1 físico, 2 mágico,
            kind = {1: KIND_PHYS, 2: KIND_MAG, 3: KIND_HYBRID}.get(get(1), KIND_PHYS)   # 3 híbrido), p3 estadística
            mod, stat = get(0), get(2) if 1 <= get(2) <= 4 else 0   # (0 la normal), p1 modificador
            # + p4 × MoraleBarManager::calcProcessTypeScaleMultiplier(del grupo, paso p5, tope p6, modo p7)
            result['effects'].append((EF_MSCALE, 0, 0, 1, [min(32767, get(3)), get(4), get(5), get(6), 0]))
        elif t == 1015 and len(p) >= 1:
            # recuperar moral (procCommand → sgMoraleNGaugeCondChecker → DamageData proc 101 → addPlayerMorale /
            # addEnemyMorale según el lado del lanzador): p1 base, + p2 por monstruo vivo que cumpla p3 rol / p4 serie /
            # p5 raza (todos 0 = cualquiera)
            result['effects'].append((EF_MORALE, 2, 0, 1, [min(32767, get(i)) for i in range(7)]))
            continue
        elif t == 1014 and len(p) < 9:
            # 1014 con menos de 9 parámetros (cargas "Magnus") no lo usa procCommand ni isLimitBulletSkill (solo 157)
            if noop is None:
                noop = index
            continue
        elif t == 99 and len(p) >= 6:                     # combo (BattleBranchSkill): p1 tipos "2&2…" (2 = habilidad),
            # (validateBranchSkill: tipo 1 = magia (cmd 2), 2 = habilidad (cmd 3)); la magia va con el bit 30
            kinds = [num(k) for k in (raw[0] if raw else '').split('&')]
            ids = []
            for n_, x in enumerate((raw[1] if len(raw) > 1 else '').split('&')):
                kind_ = kinds[n_] if n_ < len(kinds) else 2
                if num(x) > 0 and kind_ in (1, 2):
                    ids.append(num(x) | (1 << 30 if kind_ == 1 else 0))
            enh, dflt = get(3), get(5)                              # p4 la reforzada, p6 la normal
            s16 = lambda v: v - 65536 if v > 32767 else v
            pair = lambda x: [x & 0x7FFF, s16(x >> 15)]
            vals = pair(enh) + pair(dflt)
            for x in ids[:3]:
                vals += pair(x)
            result['effects'].append((EF_BRANCH, 0, 0, 1, vals))
            for k in range(3, len(ids), 5):
                more = []
                for x in ids[k:k + 5]:
                    more += pair(x)
                result['effects'].append((EF_BRANCH_IDS, 0, 0, 1, more))
            if noop is None:
                noop = index
            continue
        elif t in (52, 134) and len(p) >= 5:              # salto: desaparece p3..p4 turnos y cae con daño físico p5;
            # 134 = setSkillJump(…, true): pasados los turnos espera a que el jugador lo active (isWaitDown)
            result['effects'].append((EF_JUMP, *where(index), 1,
                                      [get(2), max(get(2), get(3)), min(32767, get(4)), 1 if t == 134 else 0]))
            continue
        elif t == 81:
            kind, mod = KIND_PHYS, get(6)
        elif t == 25:                                     # drenar HP: daño mágico y cura al lanzador
            kind, mod, drain = (by_atk if atk_type else KIND_MAG), get(1), get(2)
        elif t in (79, 80) and len(p) >= (8 if t == 79 else 7):
            # invocación: BattleCalc::calcBeastAttack (79, contra DEF) / calcBeastMagic (80, contra SPR) con
            # f0 = p7 / p6 (peso de las stats del esper) y f1 = p8 / p7 (modificador)
            kind, mod = KIND_ESPER, get(7 if t == 79 else 6)
            esper = (1 if t == 79 else 2, get(6 if t == 79 else 5))
        elif t in (112, 113) and len(p) >= 3:             # muerte instantánea (p2 %, quita p3 % del HP) o, si
            # falla, daño físico de ATK (112, calcAttack) o mágico de MAG (113, calcMagic) con modificador p1
            # (ignora p4 % de la DEF / SPR: setIgnoreMdefPer)
            kind, mod = (KIND_PHYS if t == 112 else KIND_MAG), get(0)
            result['effects'].append((EF_KO, 0, 0, 1, [get(1), get(2), 1]))
        elif t == 159 and len(p) >= 4:                    # daño físico (calcAttack) con la estadística p3, mod p4;
            # + p2 % de daño de ruptura con cada tipo de arma de p1 "t&t" (BattleActionStatus::setReviseBreakDmgPer)
            kind, mod, stat = KIND_PHYS, get(3), get(2) if get(2) in (1, 2, 3, 4) else 0
            mask = 0
            for x in (raw[0] if raw else '').split('&'):
                if 1 <= num(x) <= 16:
                    mask |= 1 << (num(x) - 1)
            if mask and get(1) > 0:
                result['effects'].append((EF_BREAK_UP, 0, 0, 1, [mask & 0xFF, mask >> 8, min(32767, get(1))]))
        elif t == 124 and len(p) >= 9:                    # evocación: daño mágico p8 (MAG) y p9 (SPR) repartido a:b (p10)
            ab = [num(x) for x in (raw[9] if len(raw) > 9 else '').split(':') if x.strip()]
            if len(ab) < 2:
                ab = [50, 50]
            evoke = (max(0, get(8)), min(100, max(0, ab[0])) | min(100, max(0, ab[1])) << 16)
            kind, mod = KIND_EVOKE, max(0, get(7))
            if get(4) or get(5):                          # setReviseLbCrystal / SummonCrystal
                result['effects'].append((EF_CRYSTAL, 0, 0, 1, [get(4), get(5)]))
        elif t == 1024 and len(p) >= 3:                   # evocación según la moral: procCommand(124, ...) con MAG p1, SPR
            ab = [num(x) for x in raw[2].split(':') if x.strip()]   # p2 y reparto p3 "a:b"; sin barra de moral
            if len(ab) < 2:                                          # (calcProcessTypeScaleMultiplier) no se suma nada
                ab = [50, 50]
            evoke = (max(0, get(1)), min(100, max(0, ab[0])) | min(100, max(0, ab[1])) << 16)
            kind, mod = KIND_EVOKE, max(0, get(0))
            up = [num(x) for x in (raw[3] if len(raw) > 3 else '').split(':') if x.strip()] + [0, 0]
            # + p4 «MAG:SPR» × calcProcessTypeScaleMultiplier(paso p5, tope p6, modo p7)
            result['effects'].append((EF_MSCALE, 0, 0, 1, [min(32767, up[0]), get(4), get(5), get(6), min(32767, up[1])]))
        elif t == 41 and len(p) >= 1:                     # daño fijo (p1)
            kind, mod = KIND_FIXED, get(0)
        elif t == 9 and len(p) >= 1:                      # % del HP actual del objetivo (p1..p2)
            kind, mod = KIND_GRAVITY, get(0)
        elif t == 10 and len(p) >= 2:                     # daño al MP (mod p2, absorbe p1 %)
            kind, mod = KIND_MP_DAMAGE, get(1)
        elif t == 2:
            kind = KIND_HEAL
        elif t == 65 and len(p) >= 2:                     # curar p1 HP y p2 MP fijos (BattleCalc::calcRecover)
            if get(1) > 0:
                result['effects'].append((EF_MP, *where(index), 1, [min(32767, get(1))]))
            if get(0) <= 0:
                continue
            kind = KIND_HEAL
            p = [0, 0, get(0), 0]
            get = lambda i: p[i] if i < len(p) else 0
        elif t == 132 and len(p) >= 3:                    # al empezar el turno tras p3 turnos (TURN_WAIT_PARAMS, tipo 132)
            # lanza la habilidad p1 con probabilidad p4 (100 si no hay)
            sid = get(0)
            result['effects'].append((EF_DELAY, *where(index), 1, [max(1, get(2)), 0, 0, 1, sid & 0x7FFF, sid >> 15,
                                                                   get(3) if len(p) >= 4 else 100]))
            if noop is None:
                noop = index
            continue
        elif t == 13 and len(p) >= 6:                     # ataque a los p1 turnos (TURN_WAIT_PARAMS), mod p6
            result['effects'].append((EF_DELAY, *where(index), 1, [max(1, get(0)), min(32767, get(5)), by_atk]))
            if noop is None:
                noop = index
            continue
        elif t == 169 and len(p) >= 4 and get(2) in (1, 2, 3):   # convertir HP (1) / MP (2) / LB (3) en daño:
            # mod = p2 × lo gastado (HP: p4 % del actual; MP: el MP actual; LB: getUseLbPoint), estadística p1
            # (1 ATK, 2 DEF: calcAttack; 3 MAG, 4 SPR: calcMagic)
            stat = get(0) if get(0) in (1, 2, 3, 4) else 0
            kind, mod = (KIND_PHYS if stat in (1, 2) else KIND_MAG), 1
            if get(2) == 3:
                cost = (row.get('Q9uV5zqc') or '').split(':')
                mod = get(1) * (num(cost[1]) if len(cost) == 2 and num(cost[0]) == 2 else 0)
            else:
                result['effects'].append((EF_CONVERT, 0, 0, 1, [get(2), min(32767, get(1)), get(3)]))
        elif t == 39 and len(p) >= 6:                     # autodestrucción: el lanzador pierde p2 % de su HP (p1 = 0:
            # HP actual, 1 máx., 2/3 los del objetivo; p5 = puede morir) y el objetivo recibe p4 % de la base p3
            # (mismas 4 opciones; p6 = puede matarlo); daño fijo (DamageParam directo, sin defensa ni elementos)
            kind, mod = KIND_SACRIFICE, max(0, get(3))
            sacrifice = (min(3, max(0, get(2))), 1 if get(5) else 0)
            if get(1) > 0:
                result['effects'].append((EF_SACRIFICE, 2, 0, 1, [min(3, max(0, get(0))), min(32767, get(1)),
                                                                  1 if get(4) else 0]))
        elif t == 87 and len(p) >= 4:                     # llamar refuerzos: random(1,100) <= p4 -> por cada DispOrder
            # de p2 ("a:b", parseIntList) MonsterParty::callReinforceMonster; p3 texto si no vino nadie, p5 efecto
            orders = [num(x) for x in str(p[1]).split(':') if x.strip()][:8]
            result['effects'].append((EF_CALL, 2, 0, 1, [max(0, get(3)), len(orders)] + orders))
            if noop is None:
                noop = index
            continue
        elif t == 85 and len(p) >= 2:                     # soplar/lanzar fuera: random(1,100) <= p1 -> +0x570 = p2 turnos,
            # +0x576 / +0x577 = 1 (fuera del campo; BattleUnit::initTurn baja los turnos; con 0 no vuelve)
            result['effects'].append((EF_BLOWN, *where(index), 1, [max(0, get(0)), max(0, get(1))]))
            if noop is None:
                noop = index
            continue
        elif t == 86 and len(p) >= 3:                     # reflejo: removeById(60) + setBuff(60, "p1,p2", p3 turnos)
            result["effects"].append((EF_REFLECT, *where(index), 99 if get(2) < 0 else max(1, min(99, get(2) or 3)), [max(0, get(0)), max(-1, get(1))]))
            if noop is None:
                noop = index
            continue
        elif t == 68 and len(p) >= 1:                     # berserk: 100 - calcPercent(100, getDebuffResistPer(6)) %,
            # setBuff(53, p2 % ATK, p1 turnos)
            result['effects'].append((EF_BERSERK, *where(index), 1, [get(0) if get(0) > 0 else -1, min(32767, get(1))]))
            if noop is None:
                noop = index
            continue
        elif t == 22 and len(p) >= 4:                     # ataque físico: contra la raza p1 (BattleUnit::isTribe) mod p4
            # (+ setReviseAtkPer p2 / setReviseAtkAdd p3, a 0 en todas); a las demás, getDefaultAttackCoefficient (100)
            kind, mod = KIND_PHYS, 100
            if get(0) > 0:
                result['effects'].append((EF_TRIBE_MOD, 0, 0, 1, [get(0), min(32767, get(3))]))
        elif t == 23 and len(p) >= 4:                     # como 22 con calcMagic: contra la raza p1 mod p4 (setReviseIntlPer
            kind, mod = KIND_MAG, 100                     # p2 / setReviseIntlAdd p3), a las demás getDefaultMagicCoefficient
            if get(0) > 0:
                result['effects'].append((EF_TRIBE_MOD, 0, 0, 1, [get(0), min(32767, get(3))]))
        elif t == 105 and len(p) >= 3:                    # setReplaceIntl(mín(p2, calcPercent(MP actual, p1))) + calcMagic
            kind, mod = KIND_MAG, get(2)                  # con mod p3
            result['effects'].append((EF_MP_STAT, 0, 0, 1, [get(0), min(32767, get(1))]))
        elif t == 38 and len(p) >= 5:                     # rezar: getRandom(1, 100) <= p5 -> calcMagicRecover (base p3,
            kind = KIND_HEAL                              # variación p4) a todos; si no, sale el texto p7
            result['effects'].append((EF_CHANCE, 0, 0, 1, [get(4)]))
            msg = PARAM_MSG.get(raw[6] if len(raw) > 6 else '', '')
            data = latin(msg, 200)
            for i in range(0, len(data), 20):
                chunk = data[i:i + 20].ljust(20, b'\0')
                result['effects'].append((EF_MSG, 0, 0, 1, list(struct.unpack('<10h', chunk))))
        elif t == 51 and len(p) >= 1:                     # huir: random(1, 100) <= p1 -> readyEscape / el enemigo se va
            result['effects'].append((EF_ESCAPE, *where(index), 1, [max(0, get(0))]))
            if noop is None:
                noop = index
            continue
        elif t == 16 and len(p) >= 1:                     # curar una cantidad fija (pociones)
            kind = KIND_HEAL
            p = [0, 0, get(0), 0]
            get = lambda i: p[i] if i < len(p) else 0
        if kind != KIND_NONE and (kind == KIND_HEAL or mod > 0 or grow > 0 or (evoke and evoke[0] > 0)):
            if result['kind'] != KIND_NONE:
                continue                                  # un solo daño/curación principal
            result['kind'] = kind
            result['mod'] = max(0, mod)
            if kind == KIND_HEAL:
                result['heal_base'], result['heal_mod'] = max(0, get(2)), max(0, get(3))
            if t in (21, 70, 112, 113):
                result['ignore'] = min(100, abs(get(3)))
            if t == 42:
                result['random_hits'] = max(1, get(2))
            if stat in (1, 2, 3, 4):   # estadística del atacante (1 ATK, 2 DEF, 3 MAG, 4 SPR); aumento por uso
                result['heal_base'] = stat
                result['heal_mod'] = min(0xFFFF, max(0, grow)) | min(0xFFFF, grow_max) << 16
            if esper:     # heal_base = 1 física (79) / 2 mágica (80), heal_mod = f0
                result['heal_base'], result['heal_mod'] = esper
            if evoke:     # heal_base = modificador con SPR (p9), heal_mod = a | b << 16
                result['heal_base'], result['heal_mod'] = evoke
            if sacrifice:  # heal_base = base del daño (0..3), heal_mod = 1 si puede matar
                result['heal_base'], result['heal_mod'] = sacrifice
            if t == 9:
                result['heal_base'] = max(get(0), get(1) if len(p) >= 2 else get(0))   # % máximo
            if t == 10:   # heal_base = fórmula (1 ATK, 2 MAG, 3 ambos; 4 = MAG), heal_mod = % que absorbe
                result['heal_base'] = {1: KIND_PHYS, 2: KIND_MAG, 3: KIND_HYBRID, 4: KIND_MAG}.get(atk_type, KIND_MAG)
                result['heal_mod'] = max(0, get(0))
            result['target'], result['area'] = where(index)
            if result['random_hits']:
                result['area'] = 3
            f, pct = frames(hit_text[index] if index < len(hit_text) else hit_text[0])
            result['frames'], result['pct'] = f, pct
            if drain:
                result['effects'].append((EF_DRAIN, 0, 1, 1, [drain]))
            continue
        side = side_effect(t, p, raw)
        for ef, turns, values in (side if isinstance(side, list) else [side] if side else []):
            target, area = where(index)
            result['effects'].append((ef, target, area, turns, values))
    if result['kind'] == KIND_NONE and result['effects']:
        result['kind'] = KIND_SUPPORT
        result['target'], result['area'] = result['effects'][0][1], result['effects'][0][2]
        f, pct = frames(hit_text[0])
        result['frames'], result['pct'] = f, pct
    elif result['kind'] == KIND_NONE and noop is not None:
        result['kind'] = KIND_SUPPORT
        result['target'], result['area'] = where(noop)
        f, pct = frames(hit_text[0])
        result['frames'], result['pct'] = f, pct
    # tipos de efecto que mira la barra de moral (reglas de tipo 1, MoraleBarManager::checkProcessType desde
    # procCommand): se apuntan para que la PSP los pueda contar
    proc = [x for x in dict.fromkeys(num(e, -1) for e in types) if x in MORALE_PROC][:10]
    if proc and result['kind'] != KIND_NONE:
        result['effects'].append((EF_PROC, 0, 0, 1, proc))
    return result


def reflectable(row: dict) -> bool:
    """SpFunctionInfo (7irj9hAb, SkillMstBase::setSpFunctionInfo): [1] != 0 -> el reflejo la devuelve
    (BattleUnit::procSkill: BattleUnitSkill::isSpFunctionValid(1))."""
    sp = [num(x) for x in str(row.get('7irj9hAb') or '').split(',')]
    return len(sp) > 1 and sp[1] != 0


def sealable(row: dict) -> bool:
    """SpFunctionInfo [0] != 0 -> la anula el sello de magia (84; BattleUnit::procSkill: isSpFunctionValid(0))."""
    sp = [num(x) for x in str(row.get('7irj9hAb') or '').split(',')]
    return len(sp) > 0 and sp[0] != 0


def skill_record(sid: int, name: str, desc: str, row: dict, info: dict, flags: int = 0) -> bytes:
    elements = 0
    for i, flag in enumerate((row.get('Jn6BbR2P') or '').split(',')[:8]):
        if num(flag):
            elements |= 1 << i
    f = (info['frames'] + [0] * 16)[:16]
    pct = bytes((info['pct'] + [0] * 16)[:16])
    first = len(EFFECTS)
    effects = list(info['effects'][:39])
    cost = (row.get('Q9uV5zqc') or '').split(':')     # ConsuingElem "1:N" barra de invocación, "2:N" puntos de LB
    if len(cost) == 2 and num(cost[0]) in (1, 2) and num(cost[1]) > 0:
        effects.append((EF_CONSUME, 0, 0, 1, [num(cost[0]), min(32767, num(cost[1]))]))
    for ef, target, area, turns, values in effects:
        values = [max(-32768, min(32767, v)) for v in (values + [0] * 10)[:10]]
        EFFECTS.append(EFFECT.pack(ef, target, area, turns, *values))
    return SKILL.pack(sid, latin(name, 32), latin(desc, 48), info['kind'], info['area'], info['target'],
                      len(info['frames']), min(65535, num(row.get('8cY9hejo'))),
                      min(100, info['ignore']) | (0x8000 if reflectable(row) else 0) | (0x4000 if sealable(row) else 0)
                      | (min(7, num(row.get('6X0fxsdw'))) << 8),   # MagicType (1 blanca, 2 negra, 3 verde, 4 azul)
                      min(0xFFFFFFFF, info['mod']), min(0xFFFFFFFF, info['heal_base']),
                      min(0xFFFFFFFF, info['heal_mod']), elements, min(255, info['random_hits']),
                      flags | (min(7, max(0, num(row.get('J35nicFV')))) << 4)    # ExecuteType (bits 4..6)
                      | {1: 0x08, 2: 0x80, 3: 0x88}.get(num(row.get('Isb1GDe2')), 0),   # tipo de ataque (físico / mágico)
                      len(EFFECTS) - first, *f, pct, first)


def actor_record(rid, name, stats, level, hit_frames, pct, resist, skills, lb, sprite=0, lb_cost=0,
                 ailments=None, gil=0, actions=(1, 1), debuff_resist=None, sp_resist=None, phys_resist=0,
                 mag_resist=0) -> bytes:
    debuff_resist = ((debuff_resist or []) + [0] * 8)[:7] + [phys_resist]
    sp_resist = [mag_resist] + ((sp_resist or []) + [0] * 8)[1:8]
    stats = [max(0, min(0xFFFFFFFF, s)) for s in stats]
    if not hit_frames:
        hit_frames, pct = [30], [100]
    fr = (hit_frames + [0] * 16)[:16]
    skills = (skills + [0] * 30)[:30]
    resist = [max(-128, min(127, r)) for r in (resist + [0] * 8)[:8]]
    ailment = bytes(max(0, min(100, v)) for v in ((ailments or []) + [0] * 8)[:8])
    return ACTOR.pack(rid, latin(name, 24), *stats, len(hit_frames[:16]), min(255, level),
                      max(1, min(15, actions[0])), max(1, min(15, actions[1])), *fr,
                      bytes((pct + [0] * 16)[:16]), *resist, sprite, max(0, min(0xFFFFFFFF, lb_cost)), ailment, *skills, lb,
                      max(0, min(0xFFFFFFFF, gil)),
                      bytes(max(0, min(255, v)) for v in ((debuff_resist or []) + [0] * 8)[:8]),
                      bytes(max(0, min(255, v)) for v in ((sp_resist or []) + [0] * 8)[:8]))


def sp_resist(text: str) -> list[int]:
    """SpResist (zPu2iUK8) "tipo[:%],…" -> % por ExecuteType 0..7 (sin % = 100; BattleUnit::checkSpecialResist)."""
    out = [0] * 8
    for item in (text or '').split(','):
        parts = item.split(':')
        if parts[0].strip() and 0 <= num(parts[0]) < 8:
            out[num(parts[0])] += num(parts[1]) if len(parts) > 1 else 100
    return out


def main() -> int:
    args = sys.argv[1:]
    enc = paks = None
    if '--encuentros' in args:
        i = args.index('--encuentros')
        paks = Path(args[i + 1])
        del args[i:i + 2]
    if len(args) != 3:
        print(__doc__)
        return 2
    mst, repo, out = Path(args[0]), Path(args[1]), Path(args[2])
    if (mst / 'F_MORALE_IN_BATTLE_RULE_MST.ndjson').exists():
        for r in ndjson(mst / 'F_MORALE_IN_BATTLE_RULE_MST.ndjson'):
            if num(r.get('sx4kyW0i')) == 1:
                MORALE_PROC.update(num(x) for x in str(r.get('xHZj7Va5') or '').split(',') if x.strip())
    if paks:
        from encounters import Encounters, pak_sprites
        enc = Encounters(repo.parent.parent, mst, pak_sprites(paks))
    skills: dict[int, bytes] = {}

    # habilidades activas, magias y LB de unidades
    ability_name = texts(mst / 'F_TEXT_ABILITY_NAME.ndjson', 'MST_ABILITY_NAME_')
    ability_desc = texts(mst / 'F_TEXT_ABILITY_EXPLAIN_SHORT.ndjson', 'MST_ABILITY_SHORTDESCRIPTION_')
    magic_name = texts(mst / 'F_TEXT_MAGIC_NAME.ndjson', 'MST_MAGIC_NAME_')
    magic_desc = texts(mst / 'F_TEXT_MAGIC_EXPLAIN_SHORT.ndjson', 'MST_MAGIC_SHORTDESCRIPTION_')
    lb_name = texts(mst / 'F_TEXT_LIMIT_BURST_NAME.ndjson', 'MST_LIMITBURST_NAME_')
    lb_desc = texts(mst / 'F_TEXT_LIMIT_BURST_DES.ndjson', 'MST_LIMITBURST_DESCRIPTION_')
    active = set()
    for row in ndjson(mst / 'F_MAGIC_MST.ndjson'):
        sid = num(row['QV1HE7Wq'])
        skills[sid] = skill_record(sid, magic_name.get(sid, ''), magic_desc.get(sid, ''), row, parse_skill(row), FLAG_MAGIC)
        active.add(sid)
    # habilidades que usan los objetos consumibles (F_ITEM_MST: efecto 71 -> habilidad p0)
    item_skills = set()
    if (mst / 'F_ITEM_MST.ndjson').exists():
        for row in ndjson(mst / 'F_ITEM_MST.ndjson'):
            if row.get('2kq0BpnD') == '71':
                item_skills.add(num((row.get('Ha9G5sCS') or '0').split(',')[0]))
                flags = [num(x) for x in (row.get('pv9q8khF') or '').split(',')]   # UseWayFlg
                for t, i in ((48, 5), (50, 2)):
                    if len(flags) > i and flags[i]:
                        ITEM_USE[t].append(num(row['tL6G9egd']))
    if (mst / 'F_TEXT_ABILITY_PARAM_MSG.ndjson').exists():
        for row in ndjson(mst / 'F_TEXT_ABILITY_PARAM_MSG.ndjson'):
            PARAM_MSG[row['key']] = (row.get('v') or [''])[0]
    ability_rows = {num(r['Ga5V42LZ']): r for r in ndjson(mst / 'F_ABILITY_MST.ndjson')}
    for row in ndjson(mst / 'F_ABILITY_MST.ndjson'):
        sid = num(row['Ga5V42LZ'])
        # activas = CommandType (KosY4a18) distinto de 1 (1 = pasiva). Af2Pc0Jz es MoveType, no "activa":
        # filtrar por él dejaba fuera la mayoría de las habilidades de las unidades.
        if row.get('KosY4a18') == '1' and sid not in item_skills:
            continue
        flags = FLAG_ITEM if sid in item_skills else 0
        if row.get('2kq0BpnD') == '71':   # 71 "<ability index=1>": hace lo de la habilidad p1 (como los objetos)
            ref = ability_rows.get(num((row.get('Ha9G5sCS') or '0').split(',')[0]))
            if ref:
                row = dict(row, **{'2kq0BpnD': ref.get('2kq0BpnD'), 'Ha9G5sCS': ref.get('Ha9G5sCS')})
        skills[sid] = skill_record(sid, ability_name.get(sid, ''), ability_desc.get(sid, ''), row, parse_skill(row), flags)
        if not flags:
            active.add(sid)
    lb_max: dict[int, dict] = {}
    for row in ndjson(mst / 'F_LIMITBURST_LV_MST.ndjson'):
        lid = num(row.get('PR2HIc71'))
        if lid and num(row.get('7wV3QZ80')) >= num(lb_max.get(lid, {}).get('7wV3QZ80')):
            lb_max[lid] = row
    lb_ids = set()
    lb_cost: dict[int, int] = {}
    for row in ndjson(mst / 'F_LIMITBURST_MST.ndjson'):
        lid = num(row['PR2HIc71'])
        top = lb_max.get(lid)
        info = parse_skill(row, top.get('Ha9G5sCS') if top else None)
        if info['kind'] == KIND_NONE and top:
            info = parse_skill(row)
        skills[lid] = skill_record(lid, lb_name.get(lid, ''), lb_desc.get(lid, ''), row, info, FLAG_LB)
        lb_ids.add(lid)
        lb_cost[lid] = num(top.get('7LIoPpG9')) if top else 0

    # ataques de invocación de los espers (F_BEAST_SKILL_MST), con id + 2 000 000 000
    beast_name = texts(mst / 'F_TEXT_BEAST_SKILL_NAME.ndjson', 'MST_BEASTSKILL_NAME_')
    beast_desc = texts(mst / 'F_TEXT_BEAST_SKILL_DES.ndjson', 'MST_BEASTSKILL_DESCRIPTION_')
    if (mst / 'F_BEAST_SKILL_MST.ndjson').exists():
        for row in ndjson(mst / 'F_BEAST_SKILL_MST.ndjson'):
            sid = num(row['76LymtEu'])
            key = ESPER_SKILL_BASE + sid
            skills[key] = skill_record(key, beast_name.get(sid, ''), beast_desc.get(sid, ''), row, parse_skill(row))

    # qué aprende cada serie de unidad (las 30 más altas por rareza y nivel)
    learned: dict[int, list[tuple[int, int, int]]] = {}
    for row in ndjson(mst / 'F_UNIT_SERIES_LV_ACQUIRE_MST.ndjson'):
        # 1Zsh27mS = habilidades, i6kc1jN0 = magias (ambas pueden traer varias separadas por comas)
        for field in ('1Zsh27mS', 'i6kc1jN0'):
            for sid in (num(x) for x in (row.get(field) or '').split(',') if x.strip()):
                if sid in active:
                    learned.setdefault(num(row['woghJa61']), []).append(
                        (num(row.get('2EusAP6T')), num(row.get('7wV3QZ80')), sid))

    unit_name = texts(mst / 'F_TEXT_UNITS_NAME.ndjson', 'MST_UNIT_NAME_')
    units = []
    growth: dict[int, bytes] = {}
    for row in ndjson(mst / 'F_UNIT_MST.ndjson'):
        uid = num(row.get('3HriTp6B'))
        if not uid:
            continue
        stats = [unit_stat(row.get(k, '')) for k in ('em5hx4FX', 'L0MX7edB', 'o7Ynu1XP', '6tyb58Kc', 'Y9H6TWnv', 'sa8Ewx3H')]
        series = sorted(set(learned.get(num(row.get('woghJa61')), [])))
        skill_ids = []
        for _, _, sid in reversed(series):
            if sid not in skill_ids:
                skill_ids.append(sid)
        skill_ids = list(reversed(skill_ids[:30]))
        lb = num(row.get('PR2HIc71'))
        hit_frames, pct = frames(row.get('a9DvZ70c', ''))
        resist = [num(x) for x in (row.get('hn42BL3Q') or '').split(',')][:8]
        ailments = [num(x) for x in (row.get('D9Nb7jgd') or '').split(',')][:8]
        base = [unit_base(row.get(k, '')) for k in ('em5hx4FX', 'L0MX7edB', 'o7Ynu1XP', '6tyb58Kc', 'Y9H6TWnv', 'sa8Ewx3H')]
        growth[uid] = GROWTH.pack(*[max(0, min(0xFFFFFFFF, v)) for v in base], num(row.get('9fW0TePj')),
                                  num(row.get('uk6Wh8mw'), 1), num(row.get('0W7g6YXS'), 10), 0,
                                  max(1, min(MAX_LEVEL, num(row.get('aU3o2D4t'), 1))), 0)
        units.append((uid, actor_record(uid, unit_name.get(uid, ''), stats, num(row.get('aU3o2D4t'), 1),
                                        hit_frames, pct, resist, skill_ids, lb if lb in lb_ids else 0,
                                        lb_cost=lb_cost.get(lb, 0), ailments=ailments)))

    # monstruos
    skill_sets = {num(r['A5x02C6a']): [num(x) for x in r['7qxLC5hP'].split(',') if x.strip()]
                  for r in tsv(repo / 'F_MONSTER_SKILL_SET_MST.tsv')}
    monster_skill_rows = {num(r['6E5u1xrs']): r for r in tsv(repo / 'F_MONSTER_SKILL_MST.tsv')}
    graphic = {num(r['xqartN26']): num(r['V9j8wJcC']) for r in tsv(repo / 'F_MONSTER_MST.tsv')}
    monster_name = texts(mst / 'F_TEXT_MONSTER_NAME.ndjson', 'MST_MONSTER_NAME_')
    if enc:
        monster_skill_rows.update(enc.skill_rows)
        for new, m in enc.monsters.items():
            graphic[new] = m['sprite']
            name = monster_name.get(m['source'], '')
            monster_name[new] = m['name'] if (m['name'] or '').isascii() or not name else name
    rows_by_sprite: dict[int, list[dict]] = {}
    parts = []
    extra_parts: dict[int, list[dict]] = {}   # monstruos de varias partes: las partes 2.. (PartsNum)
    for part in tsv(repo / 'F_MONSTER_PARTS_MST.tsv'):
        mid = num(part.get('xqartN26'))
        if mid not in graphic or num(part.get('fh31sk7B')) <= 0:
            continue
        if num(part.get('6Yc4RkdM'), 1) == 1:
            parts.append(part)
            rows_by_sprite.setdefault(graphic[mid], []).append(part)
        else:
            extra_parts.setdefault(mid, []).append(part)

    def english_name(mid: int) -> str:
        name = monster_name.get(mid, '')
        if name and name.isascii():
            return name
        for row in rows_by_sprite.get(graphic[mid], []):   # otra variante del mismo sprite
            name = monster_name.get(num(row['xqartN26']), '')
            if name and name.isascii():
                return name
        return ''

    def part_name(mid: int, part: dict) -> str:
        """Las partes solo tienen nombre en japonés (G4L0YIB2): «<monstruo> <parte>» traducido."""
        jp = (part.get('G4L0YIB2') or '').replace('\u3000', ' ')
        suffix = ''
        for key, word in PART_WORDS:
            if key in jp:
                suffix = word
                break
        tail = jp[-1:] if jp[-1:] in 'ABCD' and jp[-2:-1] in 'ゅ' else ''
        level = ' Lv. 99' if 'Lv99' in jp else ''
        base = english_name(mid)
        if not suffix:
            return base
        if suffix in ('Tentacle', 'Laser Cannon', 'Missile Pod', 'Octoreach'):
            return f'{suffix}{" " + tail if tail else ""}{level}'
        return f'{base} {suffix}'.strip()

    break_data = {}
    break_path = repo / 'break_status.json'
    if break_path.exists():
        break_data = json.loads(break_path.read_text(encoding='utf8')).get('parts', {})
    if enc:
        for bid, b in enc.breaks.items():
            break_data.setdefault(bid, b)
    break_table = []
    steal_gil = {}   # registro -> gil que se puede robar (MonsterPartsMst ATM35pjf, MonsterUnit::getMaxStealGil)

    def add_break(rid: int, mid: int, part: dict) -> None:
        """La parte rompe si su MonsterBreakID (e56NZY42) no es 0; los datos los trae el repo en
        content/battle/break_status.json (el mismo que sirve su servidor)."""
        bid = str(part.get('e56NZY42') or '0')
        if bid == '0':
            return
        b = break_data.get(bid) or break_data.get(str(mid))
        if not b:
            return
        broken = b.get('broken') or {}
        stats = [num(broken.get(k)) for k in ('atk', 'def', 'mag', 'spr')]
        res = [num(x) for x in str((b.get('resists') or {}).get('hn42BL3Q') or '').split(',') if x.strip()]
        res = [max(-128, min(127, v)) for v in (res + [0] * 8)[:8]]
        rhe = [max(0, min(65535, num(x))) for x in str(b.get('RHe5r72C') or '').split(',')]
        rhe = (rhe + [100] * 16)[:16]
        break_table.append(BREAK.pack(rid, num(b.get('break_hp')), num(b.get('break_delta_after_first')), 1,
                                      max(1, num(b.get('turns'), 1)), *stats, *res, *rhe))

    monsters = {}
    part_table = []   # (monstruo, número de parte, núcleo, id del registro, TouchRect x, y, ancho, alto)
    touch = {}        # registro -> TouchRect (MonsterUnit::resetTouchRect → setTargetTouchRect), de todos los monstruos
    extra_id = EXTRA_PART_BASE

    def touch_rect(part: dict) -> list[int]:
        return ([num(x) for x in (part.get('7KYufEd5') or '').split(':')] + [0, 0, 0, 0])[:4]

    def build(rid: int, mid: int, part: dict, name: str, sprite: int) -> bytes:
        if sprite:
            # MonsterPartsMst UnitID (3HriTp6B): MonsterUnit::initialize guarda UnitMstList::objectForKey(+0xc8) y
            # getAnimeImgFile dibuja entonces la animación de esa unidad (bit 31 = sprite de unidad);
            # FlipFlg (kSL0M69n) = espejo (bit 30)
            if num(part.get('3HriTp6B')):
                sprite = 0x80000000 | num(part.get('3HriTp6B'))
            if num(part.get('kSL0M69n')):
                sprite |= 0x40000000
        stats = [num(part.get(k)) for k in ('fh31sk7B', 'PC97pWQj', '9NBV1XCS', 'Pn5w9dfh', '84FJM3PD', 'T8xMDAZ4')]
        resist = [num(x) for x in (part.get('hn42BL3Q') or '').split(',')][:8]
        # en el orden del juego de habilidades: la IA las pide por número (skill:N = la N-ésima)
        monster_skills = []
        ids = part.get('_skills')
        for sid in (ids if ids is not None else skill_sets.get(num(part.get('A5x02C6a')), [])):
            row = monster_skill_rows.get(sid)
            key = MONSTER_SKILL_BASE + sid if row else 0
            if row and key not in skills:
                skills[key] = skill_record(key, row.get('G4L0YIB2', ''), '', row, parse_skill(row))
            monster_skills.append(key)
        hit_frames, pct = frames(part.get('a9DvZ70c', ''))
        act = [num(x, 1) for x in (part.get('4Y2DGP7m') or '1,1').split(',')] + [1, 1]
        return actor_record(rid, name, stats, num(part.get('7wV3QZ80'), 1), hit_frames,
                            pct, resist, monster_skills[:30], num(part.get('8a6gAwN9')), sprite,
                            actions=(act[0], max(act[0], act[1])),
                            lb_cost=num(part.get('B6H34Mea')),   # monstruos: EXP que dan
                            gil=num(part.get('7UR4J2SE')),
                            ailments=[num(x) for x in (part.get('D9Nb7jgd') or '').split(',')][:8],
                            # DebuffResists (Rcqa1Zt7): ATK, DEF, MAG, SPR, paro, encanto, berserk
                            debuff_resist=[num(x) for x in (part.get('Rcqa1Zt7') or '').split(',')][:7],
                            # [7] / sp_resist[0]: resistencia al daño físico (f67khsQZ) / mágico (Q1qLbx93)
                            # (MonsterPartsMst +0x1e4 / +0x1e8, MonsterUnit::getTotalPhysicsResist / MagicResist)
                            phys_resist=num(part.get('f67khsQZ')), mag_resist=num(part.get('Q1qLbx93')),
                            sp_resist=sp_resist(part.get('zPu2iUK8')))

    if enc:   # encuentros reconstruidos: detrás de los del repo (no cambian los ids de sus partes 2..)
        for new, m in sorted(enc.monsters.items()):
            first = [r for r in m['parts'] if num(r.get('6Yc4RkdM'), 1) == 1 and num(r.get('fh31sk7B')) > 0]
            if not first:
                continue
            parts.append(first[0])
            rows_by_sprite.setdefault(m['sprite'], []).append(first[0])
            rest = [r for r in m['parts'] if num(r.get('6Yc4RkdM'), 1) != 1 and num(r.get('fh31sk7B')) > 0]
            if rest:
                extra_parts[new] = rest
    for part in parts:
        mid = num(part['xqartN26'])
        monsters[mid] = build(mid, mid, part, english_name(mid), graphic[mid])
        touch[mid] = touch_rect(part)
        if num(part.get('ATM35pjf')) > 0:
            steal_gil[mid] = num(part.get('ATM35pjf'))
        add_break(mid, mid, part)
        if mid in extra_parts:
            part_table.append(PART.pack(mid, 1, num(part.get('0dQ4JPAp')), 0, mid, *touch_rect(part)))
            for extra in sorted(extra_parts[mid], key=lambda r: num(r['6Yc4RkdM'])):
                # la parte no tiene sprite propio (sprite 0): se dibuja el del monstruo
                monsters[extra_id] = build(extra_id, mid, extra, part_name(mid, extra), 0)
                touch[extra_id] = touch_rect(extra)
                if num(extra.get('ATM35pjf')) > 0:
                    steal_gil[extra_id] = num(extra.get('ATM35pjf'))
                add_break(extra_id, mid, extra)
                part_table.append(PART.pack(mid, num(extra['6Yc4RkdM']), num(extra.get('0dQ4JPAp')), 0, extra_id,
                                            *touch_rect(extra)))
                extra_id += 1
    monsters = [monsters[k] for k in sorted(monsters)]

    units.sort()
    skill_blob = b''.join(skills[k] for k in sorted(skills))
    # curvas de crecimiento (% del camino entre nivel 1 y nivel máximo) y EXP acumulada por nivel
    curves = {}
    for row in ndjson(mst / 'F_UNIT_GROW_MST.ndjson'):
        key = (num(row['aU3o2D4t']), num(row['uk6Wh8mw']))
        curves.setdefault(key, [0] * (MAX_LEVEL + 1))[min(MAX_LEVEL, num(row['7wV3QZ80']))] = min(255, num(row['UjKF93ok']))
    exp_tables = {}
    for row in ndjson(mst / 'F_UNIT_EXP_PATTERN_MST.ndjson'):
        exp_tables.setdefault(num(row['0W7g6YXS']), [0] * (MAX_LEVEL + 1))[min(MAX_LEVEL, num(row['7wV3QZ80']))] = num(row['93fnYUJG'])
    curve_blob = b''.join(struct.pack('<HH', lv, kind) + bytes(pct) + b'\0' * (136 - 4 - len(pct))
                          for (lv, kind), pct in sorted(curves.items()))
    exp_blob = b''.join(struct.pack('<HH', pattern, 0) + struct.pack(f'<{MAX_LEVEL + 1}I', *table)
                        for pattern, table in sorted(exp_tables.items()))
    out.write_bytes(struct.pack('<4sIIIIIII', b'FBD7', len(units), len(monsters), len(skills), len(EFFECTS),
                                len(curves), len(exp_tables), len(part_table))
                    + b''.join(b for _, b in units) + b''.join(monsters) + skill_blob + b''.join(EFFECTS)
                    + b''.join(growth[uid] for uid, _ in units) + curve_blob + exp_blob + b''.join(part_table)
                    + struct.pack('<I', len(break_table)) + b''.join(sorted(break_table))
                    + struct.pack('<I', len(steal_gil))
                    + b''.join(struct.pack('<II', k, v) for k, v in sorted(steal_gil.items()))
                    # TouchRect de cada registro: u32 registro, 4 × s16 (x, y, ancho, alto en px del juego)
                    + struct.pack('<I', len(touch))
                    + b''.join(struct.pack('<I4h', k, *[max(-32768, min(32767, x)) for x in v])
                               for k, v in sorted(touch.items())))
    print(f'{len({struct.unpack_from("<I", p)[0] for p in part_table})} monstruos de varias partes, '
          f'{len(part_table)} partes, {len(break_table)} con ruptura')
    usable = sum(1 for k in skills if skills[k][84] != KIND_NONE)
    print(f'{len(units)} unidades, {len(monsters)} monstruos, {len(skills)} habilidades '
          f'({usable} con algún efecto ejecutable), {len(EFFECTS)} efectos secundarios '
          f'-> {out} ({out.stat().st_size / 1e6:.1f} MB)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
