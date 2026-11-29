#!/usr/bin/env python3
"""morale.dat: la barra de moral de las misiones que la tienen (MoraleBarManager del original).

Uso: python3 build_morale.py CARPETA_MST morale.dat
     (CARPETA_MST con F_MORALE_MISSION_MST, F_MORALE_BEFORE_BATTLE_RULE_MST, F_MORALE_IN_BATTLE_RULE_MST y
      F_MORALE_BONUS_RULE_MST de los datos del juego)

Reglas (libgame.so):
  * MoraleMissionMst (MoraleMissionMstList::parseObject): qo3PECw6 misión (+0x24), 0fada448 regla de bonos
    (+0x28), b597a0ec reglas antes de la pelea (+0x30), 9fa643ed reglas durante la pelea (+0x48), 545813a0
    habilidades del grupo (+0x60), 57f09e93 habilidades del enemigo (+0x78), 4131e5fc máximo (+0x90).
  * MoraleBarManager::initMission: moral = máximo / 2 + MoraleBeforeBattleRuleMstList::getBonus, tope el máximo.
    getBonus suma el valor de cada regla «activa» (MoraleBeforeBattleRuleMst::isEnabled): las de tipo 3 siempre; las
    demás comparan una cuenta del grupo (tipo 4 «NV»: niveles EX; en la PSP no hay EX, así que la cuenta es 0) con
    «categoría,op,valor» (op > >= = != < <=).
  * Habilidades «id:enfriamiento:umbral» (CommonUtils::splitInt con ':', hasta 6 por lado): MoraleSkillInfo de 48 B
    con +0 id, +4 enfriamiento, +8 turnos que faltan (= enfriamiento al empezar), +0xc umbral, +0x10 del grupo. Las del
    enemigo van primero y su umbral es máximo − valor.
  * MoraleInBattleRuleMst: bab41cb1 id, sx4kyW0i tipo (+0x28; 1 tipo de efecto, 2 buff, 3 estado alterado,
    4 debilidad, 5 caído, 6 esper, 7 refuerzos), xHZj7Va5 lista (+0x30), ad9fc4be valor (+0x48), a4hXTIm0 lado
    (+0x4c: 0 cualquiera, 1 la unidad no está en su turno, 2 sí lo está).
  * MoraleBonusRuleMst: b9d71f4c «a:b» por ATK, DEF, MAG, SPR (subida), d2c7d1c6 lo mismo para la bajada,
    a9fb0d46 umbral, 3808b32c / f247809b solo grupo (1) / solo enemigo (2) (getBuffPer).

Formato (little endian): 'FMR1', u32 misiones, u32 reglas; misiones de 128 B ordenadas por id: u32 id, i32 máximo,
i32 bono inicial, u16 primera regla, u16 reglas, 8 × s16 subida (a, b por estadística), 8 × s16 bajada, i32 umbral,
u8 lado de la subida, u8 lado de la bajada, u8 habilidades, u8 0, 6 × (u32 id, u16 enfriamiento, u8 del grupo, u8 0,
i32 umbral); reglas de 48 B: u8 tipo, u8 lado, u8 valores, u8 lista = «0», i32 valor, 10 × i32 lista.
"""
import json
import struct
import sys
from pathlib import Path


def ndjson(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.read_text(encoding='utf8').splitlines() if line.strip()]


def num(v, default=0) -> int:
    try:
        return int(str(v).strip())
    except ValueError:
        return default


def enabled(cond: str, count: int) -> bool:
    """MoraleBeforeBattleRuleMst::isEnabled con la cuenta de la categoría: «cat,op,valor»."""
    parts = [p.strip() for p in str(cond).split(',')]
    if len(parts) < 3:
        return False
    op, value = parts[1], num(parts[2])
    return {'>': count > value, '>=': count >= value, '=': count == value, '!=': count != value,
            '<': count < value, '<=': count <= value}.get(op, False)


def rates(text: str) -> list[int]:
    out = []
    for item in (str(text or '').split(',') + ['0'] * 4)[:4]:
        a, _, b = item.partition(':')
        out += [max(-32768, min(32767, num(a))), max(-32768, min(32767, num(b)))]
    return out


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    mst, out = Path(sys.argv[1]), Path(sys.argv[2])
    before = {r['fdbe5c9b']: r for r in ndjson(mst / 'F_MORALE_BEFORE_BATTLE_RULE_MST.ndjson')}
    inbattle = {r['bab41cb1']: r for r in ndjson(mst / 'F_MORALE_IN_BATTLE_RULE_MST.ndjson')}
    bonus = {r['0fada448']: r for r in ndjson(mst / 'F_MORALE_BONUS_RULE_MST.ndjson')}
    missions, rules = [], []
    for row in sorted(ndjson(mst / 'F_MORALE_MISSION_MST.ndjson'), key=lambda r: num(r['qo3PECw6'])):
        top = num(row.get('4131e5fc'))
        start = 0
        for rid in filter(None, str(row.get('b597a0ec') or '').split(',')):
            r = before.get(rid.strip())
            if not r:
                continue
            if num(r.get('sx4kyW0i')) == 3 or enabled(r.get('xHZj7Va5', ''), 0):
                start += num(r.get('ad9fc4be'))
        first = len(rules)
        for rid in filter(None, str(row.get('9fa643ed') or '').split(',')):
            r = inbattle.get(rid.strip())
            if not r:
                continue
            raw = str(r.get('xHZj7Va5') or '').strip()
            values = [num(x) for x in raw.split(',') if x.strip()][:10]
            rules.append(struct.pack('<BBBBi10i', num(r.get('sx4kyW0i')), num(r.get('a4hXTIm0')), len(values),
                                     1 if raw == '0' else 0, num(r.get('ad9fc4be')), *(values + [0] * 10)[:10]))
        skills = []
        for text, player in ((row.get('57f09e93'), 0), (row.get('545813a0'), 1)):   # las del enemigo primero
            for item in list(filter(None, str(text or '').split(',')))[:6]:
                v = [num(x) for x in item.split(':')]
                if len(v) < 3:
                    continue
                skills.append((v[0], v[1], player, v[2] if player else top - v[2]))
        skills = skills[:6]
        b = bonus.get(str(row.get('0fada448')), {})
        blob = struct.pack('<IiiHH8h8hiBBBB', num(row['qo3PECw6']), top, start, first, len(rules) - first,
                           *rates(b.get('b9d71f4c')), *rates(b.get('d2c7d1c6')), num(b.get('a9fb0d46')),
                           num(b.get('3808b32c')), num(b.get('f247809b')), len(skills), 0)
        for sid, cd, player, thr in skills + [(0, 0, 0, 0)] * (6 - len(skills)):
            blob += struct.pack('<IHBBi', sid, cd, player, 0, thr)
        assert len(blob) == 128, len(blob)
        missions.append(blob)
    out.write_bytes(struct.pack('<4sII', b'FMR1', len(missions), len(rules)) + b''.join(missions) + b''.join(rules))
    print(len(missions), 'misiones con barra de moral,', len(rules), 'reglas ->', out)
    return 0


if __name__ == '__main__':
    sys.exit(main())
