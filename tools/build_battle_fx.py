#!/usr/bin/env python3
"""Efectos visuales de las acciones de batalla (BISHAMON) → battlefx.dat + lista de variantes para hornear.

  python3 build_battle_fx.py CARPETA_MST CARPETA_BATALLA_REPO F_EFFECT_GROUP_MST.ndjson F_EFFECT_MST.ndjson SALIDA

(CARPETA_MST también da F_TEXT_BATTLE_SCRIPT.ndjson: los grupos que piden los guiones de batalla con el comando 5.)

Mismas habilidades y claves que build_battle_se.py (EffectFrame 5A8SmwyC de F_MAGIC/ABILITY/LIMITBURST/
BEAST_SKILL/MONSTER_SKILL, ataque normal de F_UNIT_MST y de F_MONSTER_PARTS_MST parte 1).

Cómo lo hace el juego (libgame.so):
  * EffectFrame de la habilidad = "cuadro:grupo:capa:lugar[:duración]" & … — BattleUnit::playBattleEffect
    (0x1ba8560), llamado una vez por acción (BattleUnit::procSkill 0x1bb35f4, procAttack) con a = el que actúa
    y b = el objetivo.  capa 2 → GameLayer 2, z 50; si no capa 3, z 2000.  lugar: 1 rect. del objetivo,
    2 mitad del campo del bando del objetivo, 3/7 rect. del que actúa, 4 campo entero, 5/8 rect. del que actúa
    y se mueve al centro del objetivo en [4] cuadros, 6/9 al revés.  Rect = BattleUnit::getEffectDispRect
    (= getTargetTouchRect).  Voltear = a->isDispFieldLeft() (el que actúa está a la izquierda: los monstruos).
  * Grupo (F_EFFECT_GROUP_MST, EffectFrame 5A8SmwyC) = "cuadro:efecto:alterno:-:modoX:modoY:dx:dy[:dx2:dy2]"
    — GameUtils::playEffectWithGroupID (0x19f3944): modo 1/4 borde izq./sup. del rect., 2/5 centro, 3/6 der./inf.,
    otro 0; los modos ≤ 3 suman getRandom(-8, 8); dx/dy (o dx2/dy2 si no son "none") se suman sin voltear.
    alterno: si se voltea y EffectMst[alterno].tipo == 10 ("frip", 99999999) es el mismo efecto girado 180° en Y;
    si se voltea y es otro efecto, se usa ese.
  * EffectMst (F_EFFECT_MST): tipo 5 = BISHAMON (GameUtils::playEffectBishamon 0x19f3090): archivo
    "nombre.bmb[:gx:gy:gz]" (grados, +180 en Y al voltear), escala avX1k34K / 100.  Tipo 1 (EdgeAnime) no va.

Comando 5 de los guiones de batalla (`BattleScriptCmd::init`, caso 5): `playEffectWithGroupID` con un grupo suelto
→ cuarta tabla (clave = id del grupo; capa y lugar los pone el guion).  También van ahí los grupos que pide el
propio juego (`ENGINE_GROUPS`: 9000170 «Gard» de Defender, `BattleUnit::initAction`).

battlefx.dat ('FBF2', little endian): u32 n.º de habilidades, de unidades, de monstruos, de grupos, de eventos,
de variantes; cuatro tablas de 12 B {u32 clave, u32 primer evento, u16 n.º, u16 0} ordenadas por clave; eventos de 24 B
{u16 cuadro, u16 variante, u16 variante al voltear, u16 escala %, u16 escala % al voltear, u8 capa, u8 lugar,
u8 modoX, u8 modoY, u16 duración del movimiento, s16 dx, s16 dy, u16 0, u16 0} (variante 0xffff = nada;
0xfffe = sacudida de pantalla del ShakeFrame del grupo: escala = veces, escala al voltear = tiempo en cuadros, capa = tipo
1 temblor / 2 empujón con EaseIn/EaseOut, duración = tiempo de vuelta, dx/dy = ancho/alto);
variantes de 48 B: nombre del archivo fx/<nombre>.fbe sin extensión.
También escribe SALIDA/fx_variants.json: [{"file", "bmb", "rot": [gx, gy, gz], "uses"}] de más a menos usada, solo
las que pueden salir (las de unidades sin voltear; las de monstruos, volteadas).
"""
from __future__ import annotations

import binascii
import json
import struct
from battle_parts import read_parts
import sys
from pathlib import Path

ESPER_SKILL_BASE = 2_000_000_000
MONSTER_SKILL_BASE = 1_000_000_000
NONE = 0xffff
# grupos que pide el propio juego con playEffectWithGroupID (van en la 4.ª tabla, como los de los guiones)
ENGINE_GROUPS = (9000170,)   # «Gard»: BattleUnit::initAction, tipo de acción 1 (Defender)
SHAKE = 0xfffe   # evento de sacudida: escala = veces, escala al voltear = tiempo, capa = tipo, movimiento = tiempo 2


def short(name: str, limit: int = 40) -> str:
    """Nombre de archivo que cabe en 48 B (igual que tools/bishamon/fbe.py): si es largo, recorte + crc32."""
    return name if len(name) <= limit else '%s_%08x' % (name[:limit - 9], binascii.crc32(name.encode()) & 0xffffffff)


def num(x, d=0):
    try:
        return int(float(str(x).strip()))
    except (TypeError, ValueError):
        return d


def ndjson(path: Path):
    return [json.loads(line) for line in path.open(encoding='utf-8') if line.strip()]


def tsv(path: Path) -> list[dict]:
    lines = path.read_text(encoding='utf8').replace('\r\n', '\n').split('\n')
    fields = json.loads(lines[0].lstrip('#').strip())['fields']
    return [dict(zip(fields, line.split('\t'))) for line in lines[1:] if line]


def main() -> int:
    enc = None
    if '--encuentros' in sys.argv:   # monstruos y habilidades de event_encounters.json (encounters.py)
        i = sys.argv.index('--encuentros')
        paks = Path(sys.argv[i + 1])
        del sys.argv[i:i + 2]
        from encounters import Encounters, pak_sprites
        enc = (Encounters, pak_sprites, paks)
    mst, repo, groups_path, effects_path, out = (Path(a) for a in sys.argv[1:6])
    effects = {num(r['h5t4yBm2']): r for r in ndjson(effects_path)}
    variants: dict[tuple, int] = {}
    vlist: list[dict] = []

    def variant(eid: int, flip: bool):
        """(índice de variante, escala %) del efecto, o (NONE, 0) si no es BISHAMON."""
        e = effects.get(eid)
        if not e or num(e.get('I1B7wNWc')) != 5:
            return NONE, 0
        parts = (e.get('2HjxCGo6') or '').strip().split(':')
        bmb = parts[0].strip()
        if not bmb.endswith('.bmb'):
            return NONE, 0
        rot = [num(parts[i]) if len(parts) > i else 0 for i in (1, 2, 3)]
        if flip:
            rot[1] += 180
        rot = [r % 360 for r in rot]
        key = (bmb, *rot)
        if key not in variants:
            stem = bmb[:-4]
            name = short(stem if rot == [0, 0, 0] else f'{stem}@{rot[0]}_{rot[1]}_{rot[2]}')
            variants[key] = len(vlist)
            vlist.append({'file': name, 'bmb': stem, 'rot': rot, 'uses': 0})
        return variants[key], num(e.get('avX1k34K'), 100)

    groups = {}
    for g in ndjson(groups_path):
        rows = []
        for ent in filter(None, (g.get('5A8SmwyC') or '').split('&')):
            p = [s.strip() for s in ent.split(':')]
            if len(p) < 8 or not p[0] or not p[1]:
                continue
            dx, dy = num(p[6]), num(p[7])
            if len(p) >= 10 and p[8] and p[8] != 'none':
                dx = num(p[8])
            if len(p) >= 10 and p[9] and p[9] != 'none':
                dy = num(p[9])
            eid, alt = num(p[1]), num(p[2])
            v, sc = variant(eid, False)
            alt_e = effects.get(alt)
            if alt_e and num(alt_e.get('I1B7wNWc')) == 10:
                vf, scf = variant(eid, True)
            elif alt_e:
                vf, scf = variant(alt, False)
            else:
                vf, scf = v, sc
            if v == NONE and vf == NONE:
                continue
            rows.append((num(p[0]), v, vf, sc, scf, num(p[4]), num(p[5]), dx, dy))
        # ShakeFrame rPHs9p8F "cuadro:tipo:ancho:alto:veces:tiempo[:tiempo2]" (playEffectWithGroupID → BattleShakeEffect)
        for ent in filter(None, (g.get('rPHs9p8F') or '').split(',')):
            p = [x.strip() for x in ent.split(':')]
            if len(p) >= 6 and num(p[1]) in (1, 2):
                rows.append((num(p[0]), SHAKE, SHAKE, num(p[4]), num(p[5]), (num(p[1]), num(p[6]) if len(p) > 6 else 0),
                             0, num(p[2]), num(p[3])))
        groups[num(g['qIy86WvJ'])] = rows

    def events(effect_frame: str, left: bool = False):
        """left: lo usa alguien del lado izquierdo (monstruo) → solo hace falta la variante volteada."""
        out_ = []
        for ent in filter(None, (effect_frame or '').split('&')):
            p = ent.split(':')
            if len(p) < 2:
                continue
            base, kind, place = num(p[0]), num(p[2]) if len(p) > 2 else 3, num(p[3]) if len(p) > 3 else 1
            dur = num(p[4]) if len(p) > 4 else 0
            for f, v, vf, sc, scf, mx, my, dx, dy in groups.get(num(p[1]), []):
                if base + f < 0:
                    continue
                if v == SHAKE:
                    out_.append((base + f, v, vf, sc, scf, mx[0], 0, 0, 0, mx[1], dx, dy))
                    continue
                if (vf if left else v) != NONE:
                    vlist[vf if left else v]['uses'] += 1
                out_.append((base + f, v, vf, sc, scf, kind, place, mx, my, dur, dx, dy))
        return sorted(out_, key=lambda e: e[0])

    skills, units, monsters, script_groups = {}, {}, {}, {}
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import build_scripts
    def add_group(gid: int) -> None:
        if gid in groups and gid not in script_groups:
            script_groups[gid] = [(f, v, vf, sc, scf, mx[0], 0, 0, 0, mx[1], dx, dy) if v == SHAKE else
                                  (f, v, vf, sc, scf, 0, 0, mx, my, 0, dx, dy)
                                  for f, v, vf, sc, scf, mx, my, dx, dy in sorted(groups[gid], key=lambda r: r[0]) if f >= 0]
            for e in script_groups[gid]:
                if e[1] not in (NONE, SHAKE):
                    vlist[e[1]]['uses'] += 1

    for line in (mst / 'F_TEXT_BATTLE_SCRIPT.ndjson').open(encoding='utf-8'):
        row = build_scripts.parse_row(line)
        if not row:
            continue
        for cmd, param in zip(row['P_COMMAND'].split(':'), row['params'] + ['none'] * 99):
            if cmd == '5' and param.split(',')[0].strip().isdigit():
                add_group(int(param.split(',')[0]))
            elif cmd == '31':   # apoyo condicionado: su grupo de efecto (p4)
                sp = build_scripts.parse_support(param)
                if sp:
                    add_group(sp['group'])
    for gid in ENGINE_GROUPS:
        add_group(gid)
    for row in ndjson(mst / 'F_MAGIC_MST.ndjson'):
        skills[num(row['QV1HE7Wq'])] = events(row.get('5A8SmwyC'))
    for row in ndjson(mst / 'F_ABILITY_MST.ndjson'):
        skills[num(row['Ga5V42LZ'])] = events(row.get('5A8SmwyC'))
    for row in ndjson(mst / 'F_LIMITBURST_MST.ndjson'):
        skills[num(row['PR2HIc71'])] = events(row.get('5A8SmwyC'))
    if (mst / 'F_BEAST_SKILL_MST.ndjson').exists():
        for row in ndjson(mst / 'F_BEAST_SKILL_MST.ndjson'):
            skills[ESPER_SKILL_BASE + num(row['76LymtEu'])] = events(row.get('5A8SmwyC'))
    for row in tsv(repo / 'F_MONSTER_SKILL_MST.tsv'):
        skills[MONSTER_SKILL_BASE + num(row['6E5u1xrs'])] = events(row.get('5A8SmwyC'), True)
    for row in ndjson(mst / 'F_UNIT_MST.ndjson'):
        units[num(row['3HriTp6B'])] = events(row.get('5A8SmwyC'))
    # partes 2.. de los monstruos de varias partes: con su id de registro de battle.dat (3 000 000 000 + n)
    part_ids = read_parts(Path(sys.argv[6])) if len(sys.argv) > 6 else {}
    for row in tsv(repo / 'F_MONSTER_PARTS_MST.tsv'):
        part = num(row.get('6Yc4RkdM'), 1)
        if part == 1:
            monsters[num(row['xqartN26'])] = events(row.get('5A8SmwyC'), True)
        elif (num(row['xqartN26']), part) in part_ids:
            monsters[part_ids[(num(row['xqartN26']), part)]] = events(row.get('5A8SmwyC'), True)
    if enc:
        e = enc[0](repo.parent.parent, mst, enc[1](enc[2]))
        for sid, row in e.skill_rows.items():
            skills[MONSTER_SKILL_BASE + sid] = events(row.get('5A8SmwyC'), True)
        for new, m in e.monsters.items():
            for row in m['parts']:
                part = num(row.get('6Yc4RkdM'), 1)
                if part == 1:
                    monsters[new] = events(row.get('5A8SmwyC'), True)
                elif (new, part) in part_ids:
                    monsters[part_ids[(new, part)]] = events(row.get('5A8SmwyC'), True)

    evb = bytearray()
    tables = []
    nev = 0
    for table in (skills, units, monsters, script_groups):
        rows = bytearray()
        for key in sorted(k for k, v in table.items() if v):
            ev = sorted(table[key], key=lambda e: e[0])[:65535]
            rows += struct.pack('<IIHH', key, nev, len(ev), 0)
            for f, v, vf, sc, scf, kind, place, mx, my, dur, dx, dy in ev:
                evb += struct.pack('<HHHHHBBBBHhhHH', min(f, 65535), v, vf, min(sc, 65535), min(scf, 65535),
                                   kind & 255, place & 255, mx & 255, my & 255, min(max(dur, 0), 65535),
                                   max(-32768, min(32767, dx)), max(-32768, min(32767, dy)), 0, 0)
            nev += len(ev)
        tables.append((len(rows) // 12, rows))
    blob = struct.pack('<4sIIIIII', b'FBF2', tables[0][0], tables[1][0], tables[2][0], tables[3][0], nev, len(vlist))
    for _, rows in tables:
        blob += rows
    blob += evb
    for v in vlist:
        blob += v['file'].encode('ascii', 'replace').ljust(48, b'\0')
    out.mkdir(parents=True, exist_ok=True)
    (out / 'battlefx.dat').write_bytes(blob)
    order = sorted(range(len(vlist)), key=lambda i: -vlist[i]['uses'])
    (out / 'fx_variants.json').write_text(json.dumps([vlist[i] for i in order if vlist[i]['uses']]))
    print(f'habilidades {tables[0][0]}, unidades {tables[1][0]}, monstruos {tables[2][0]}, grupos {tables[3][0]}, eventos {nev}, '
          f'variantes {len(vlist)}, {len(blob)} B')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
