"""Arma scripts.dat: los guiones de batalla (diálogos dentro de la pelea) que usan las misiones.

Uso:
  python tools/build_scripts.py CARPETA_MST missions.dat scripts.dat

Fuente: F_TEXT_BATTLE_SCRIPT (cada fila trae el guion entero: P_BATTLE_SCRIPT_INFO id, P_SKIP_FLG, P_COND,
P_COND_PARAM, P_COMMAND "c1:c2:..." y P_COMMAND_PARAM_LOCAL "p1|p2|..." con el texto en inglés).

Condiciones (BattleScriptList::get*Event en libgame.so): 10 preparación, 1 inicio, 2 victoria, 3 muerte de un
monstruo ("0,monstruo"), 4 HP en % ("monstruo,%"), 5 HP ("monstruo,valor,..."), 6 derrota, 7 bandera de IA,
8 turno, 9 HP del grupo en %, 12/13 ruptura.
Comandos (BattleScriptCmd::init, tabla de saltos en libgame.so), los que ejecuta la PSP:
   1 mensaje (unidad,"nombre","texto")      2 borrar el mensaje        3 esperar N cuadros
   4 esperar toque                         8 monstruo (id) inmortal   18 deja de ser inmortal
  11 cambiar animación/sprite del monstruo en el puesto N (MonsterUnit::resetAnime)
  13 terminar la pelea (requestForcedTerminate: en misiones normales cuenta como oleada superada)
  14 quitar el modo automático (no hay en la PSP)   15 curar % del HP máx. al monstruo del puesto N
  20 dañar % del HP máx. al monstruo del puesto N   21 restaurar al grupo (HP%, MP%, LB%, revive, quita estados)
  22 piso de HP del monstruo (id, es %, valor; setLimitHp)   23 quitar el piso
   5 efecto visual de un grupo de F_EFFECT_GROUP_MST (battlefx.dat): se guarda como a0 grupo,
     a1 = bando | rect. de unidad << 8 | detrás << 16, a2 unidad (id) o puesto, a3 = dx | dy << 16
  30 efecto de campo (id de BattleFieldEffectMst) en todo el campo, sin fin de turnos   100 fin
  10 tutorial: solo enciende su interruptor (p2) y quita el diálogo.
  31 apoyo condicionado: a0 texto «condiciones\\0textos\\0», a1 = % | puesto << 8 | detrás << 16, a2 grupo,
     a3 = dx | dy << 16.
  28 rect. de toque del monstruo: a0 puesto, a1 1 (0 = «none», volver al de su MonsterPartsMst), a2 = x | y << 16,
     a3 = ancho | alto << 16.
Sin ejecutar todavía: 6/7 sacudir la pantalla, 9 pantalla de tutorial (pushBattleTutoScene), 26 daño al azar al grupo,
29 cambiar raza.

Formato (little endian): "FSC1", u32 guiones, eventos, comandos, bytes de texto; guiones 12 B (id, primer
evento, eventos) ordenados por id; eventos 24 B (u8 condición, u8 se puede saltar, u16 comandos, u32 primer
comando, 4 × i32 parámetros); comandos 20 B (u16 comando, u16 0, 4 × i32 parámetros; en los
mensajes el primero es el desplazamiento del texto "nombre\\0texto\\0"); luego el texto (<br> = salto de línea).
"""
from __future__ import annotations

import json
import re
import struct
import sys
from pathlib import Path

FIELD = re.compile(r'\\?"(P_[A-Z_]+)\\?":\\?"((?:[^"\\]|\\\\.)*?)\\?"(?=,\\?"P_|\}|$)')
# comando 31: condiciones «tipo&id#…», textos «a#b» (con o sin comillas), % del HP máx., puesto, grupo, «dx#dy», detrás
SUPPORT = re.compile(r'^([^,]*),\s*(\\*".*?\\*"|[^,]*),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+),\s*([^,]*),\s*(-?\d+)\s*$', re.S)


def parse_support(param: str):
    m = SUPPORT.match(param.strip())
    if not m:
        return None
    texts = m.group(2).strip().replace('\\"', '').replace('"', '').replace('\\', '')
    off = [int(t) if t.strip().lstrip('-').isdigit() else 0 for t in m.group(6).split('#')] + [0, 0]
    return {'conds': m.group(1).strip(), 'texts': texts, 'pct': int(m.group(3)), 'order': int(m.group(4)),
            'group': int(m.group(5)), 'dx': off[0], 'dy': off[1], 'back': int(m.group(7))}


# unidad, "Nombre", "Texto"; las del tutorial no tienen nombre ni comillas: «0, ,"Texto"»
MESSAGE = re.compile(r'^(\d+),\s*(?:\\*"(.*?)\\*"|([^,"]*)),\s*\\*"(.*?)\\*"$', re.S)


def parse_row(line: str) -> dict | None:
    row = json.loads(line)
    key = row['key']
    out = {}
    for name in ('P_BATTLE_SCRIPT_INFO', 'P_SKIP_FLG', 'P_COND', 'P_COND_PARAM', 'P_COMMAND'):
        m = re.search(r'"%s":"([^"]*)"' % name, key)
        if not m:
            return None
        out[name] = m.group(1)
    params = row['v'][0]
    if params.endswith('"}'):
        params = params[:-2]
    out['params'] = params.split('|')
    return out


def ints(text: str) -> list[int]:
    vals = []
    for x in (text or '').split(','):
        x = x.strip()
        try:
            vals.append(int(x))
        except ValueError:
            vals.append(0)
    return (vals + [0, 0, 0, 0])[:4]


def wanted_scripts(missions: Path) -> set[int]:
    b = missions.read_bytes()
    assert b[:4] == b'FMS2'
    c = struct.unpack_from('<8I', b, 4)
    off = 48 + (c[0] + c[1] + c[2]) * 64 + c[3] * 64
    return {struct.unpack_from('<I', b, off + i * 16 + 12)[0] for i in range(c[4])} - {0}


# comandos que ejecuta la PSP (el resto se guarda): ver la tabla del docstring
RUNS = {1, 2, 3, 4, 5, 8, 10, 31, 11, 12, 16, 19, 24, 25, 27, 28, 13, 14, 15, 18, 20, 21, 22, 23, 30, 100}


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    mst, missions, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    want = wanted_scripts(missions)
    scripts: dict[int, list[tuple]] = {}
    seen = set()
    bad = 0
    for line in open(mst / 'F_TEXT_BATTLE_SCRIPT.ndjson', encoding='utf8'):
        row = parse_row(line)
        if row is None:
            bad += 1
            continue
        sid = int(row['P_BATTLE_SCRIPT_INFO'])
        if sid not in want:
            continue
        sig = (sid, row['P_COND'], row['P_COND_PARAM'], row['P_COMMAND'], '|'.join(row['params']))
        if sig in seen:   # el texto viene repetido (una fila por idioma)
            continue
        seen.add(sig)
        scripts.setdefault(sid, []).append(row)

    script_bin, event_bin, cmd_bin, text = [], [], [], bytearray()
    unknown = {}
    for sid in sorted(scripts):
        first_event = len(event_bin)
        for row in scripts[sid]:
            cmds = row['P_COMMAND'].split(':')
            params = row['params'] + ['none'] * len(cmds)
            first_cmd = len(cmd_bin)
            for cmd, param in zip(cmds, params):
                cid = int(cmd) if cmd.isdigit() else 0
                args = ints(param)
                if cid == 1:
                    m = MESSAGE.match(param.strip())
                    name, body = ((m.group(2) if m.group(2) is not None else m.group(3).strip()), m.group(4)) if m else ('', param)
                    if not m and '"' not in param:
                        name, body = '', ''   # fila sin texto en este idioma («100025200,,1»): ventana vacía
                    body = body.replace('<br>', '\n').replace('\\"', '"').replace('\\', '')
                    args = [len(text), 0, 0, 0]
                    text += name.encode('latin-1', 'replace') + b'\0' + body.encode('latin-1', 'replace') + b'\0'
                elif cid == 5:
                    # efecto (BattleScriptCmd::init caso 5): p0 grupo, p1 bando (0 grupo / 1 monstruos / 2 campo),
                    # p2 = 1 rect. de la unidad, p3 unidad (id) o puesto, p4/p5 desplazamiento, p6 ≠ 0 detrás
                    v = [int(x) if x.strip().lstrip('-').isdigit() else 0 for x in param.split(',')] + [0] * 7
                    args = [v[0], (v[1] & 255) | (v[2] & 255) << 8 | (v[6] & 255) << 16, v[3],
                            (v[4] & 0xffff) | (v[5] & 0xffff) << 16]
                    args[3] = args[3] - (1 << 32) if args[3] >= 1 << 31 else args[3]
                elif cid == 10:
                    # tutorial (caso 10, 0x1b5ac64): p0 tipo y p1 = BattleScene::startPlayTutorial (si p0 ≥ 0),
                    # quita la ventana de diálogo y, si p2 es un interruptor de SwitchMstList, lo enciende
                    v = [int(t) if t.strip().lstrip('-').isdigit() else 0 for t in param.split(',')] + [0, 0, 0]
                    args = [v[0], v[1], v[2], 0]
                elif cid == 31:
                    # apoyo condicionado (caso 31, 0x1b5b588): si alguna unidad del grupo cumple una condición
                    # («1&unidad», «2&materia puesta», «3&equipo puesto»), su texto, daño fijo del % del HP máx. al
                    # monstruo del puesto y el grupo de efecto en el campo + (dx, dy)
                    sp = parse_support(param)
                    if sp:
                        args = [len(text), (sp['pct'] & 255) | (sp['order'] & 255) << 8 | (1 if sp['back'] else 0) << 16,
                                sp['group'], (sp['dx'] & 0xffff) | (sp['dy'] & 0xffff) << 16]
                        args[3] = args[3] - (1 << 32) if args[3] >= 1 << 31 else args[3]
                        text += sp['conds'].encode('latin-1', 'replace') + b'\0' + \
                            sp['texts'].encode('latin-1', 'replace') + b'\0'
                    else:
                        unknown[cid] = unknown.get(cid, 0) + 1
                        cid = 0
                elif cid == 12:
                    # música (caso 12): p0 nombre del .acb → BattleState+0x88 y SoundRequestList; p1 cuadros de fundido
                    v = param.split(',')
                    args = [len(text), int(v[1]) if len(v) > 1 and v[1].strip().isdigit() else 0, 0, 0]
                    text += v[0].strip().encode('latin-1', 'replace') + b'\0'
                elif cid == 19:
                    # caso 19: BattleScene::changeBattleEndBgm(p0): la música de la victoria de esta pelea
                    args = [len(text), 0, 0, 0]
                    text += param.split(',')[0].strip().encode('latin-1', 'replace') + b'\0'
                elif cid == 16:
                    # sonido (caso 16): p0 0 → LapisSoundPlayer::playCommonSe (SE.acb), 1 → System.acb; p1 cue
                    v = [int(t) if t.strip().isdigit() else 0 for t in param.split(',')] + [0, 0]
                    args = [v[0], v[1], 0, 0]
                elif cid == 25:
                    # fondo (caso 25): BattleState+0x6c = p0 (BattleBgMst) y MissionBattleManager::setBackGround(p1 ≠ 0)
                    v = [int(t) if t.strip().isdigit() else 0 for t in param.split(',')] + [0, 0]
                    args = [v[0], v[1], 0, 0]
                elif cid == 24:
                    # mover monstruo (caso 24 → BattleUnit::startMoveForScript): p0 puesto, p1 = 1 relativo a su
                    # posición, p2 x, p3 y, p4 cuadros (MoveTo de p4 / 60 s)
                    v = [int(t) if t.strip().lstrip('-').isdigit() else 0 for t in param.split(',')] + [0] * 5
                    args = [v[0], (v[1] & 255) | (v[4] & 0xffffff) << 8, v[2], v[3]]
                elif cid == 27:
                    # posición de los estados del monstruo (caso 27 → MonsterUnit::setStateIconPos):
                    # p0 puesto, p1 "x%y" (o "none" / vacío = removeStateIconPos)
                    v = param.split(',')
                    xy = [int(t) for t in v[1].split('%')] if len(v) > 1 and '%' in v[1] else []
                    args = [int(v[0]) if v[0].strip().isdigit() else 0, 1 if len(xy) >= 2 else 0,
                            xy[0] if len(xy) >= 2 else 0, xy[1] if len(xy) >= 2 else 0]
                elif cid == 28:
                    # rect. de toque (caso 28 → MonsterUnit::setTargetTouchRect): p0 puesto, p1 "x%y%ancho%alto"
                    # (parseIntList con '%'; con menos de 4 valores no cambia nada); "none" → resetTouchRect
                    v = param.split(',')
                    r = [int(t) for t in v[1].split('%') if t.strip().lstrip('-').isdigit()] if len(v) > 1 else []
                    slot = int(v[0]) if v[0].strip().isdigit() else 0
                    if len(v) > 1 and v[1].strip().startswith('none'):
                        args = [slot, 0, 0, 0]
                    elif len(r) >= 4:
                        args = [slot, 1, (r[0] & 0xffff) | (r[1] & 0xffff) << 16, (r[2] & 0xffff) | (r[3] & 0xffff) << 16]
                    else:
                        args = [-1, 0, 0, 0]
                    args = [a - (1 << 32) if a >= 1 << 31 else a for a in args]
                elif cid not in RUNS:
                    unknown[cid] = unknown.get(cid, 0) + 1
                cmd_bin.append(struct.pack('<HH4i', cid, 0, *args))
            event_bin.append(struct.pack('<BBHI4i', int(row['P_COND'] or 0), int(row['P_SKIP_FLG'] or 0),
                                         len(cmd_bin) - first_cmd, first_cmd, *ints(row['P_COND_PARAM'])))
        script_bin.append(struct.pack('<III', sid, first_event, len(event_bin) - first_event))
    out.write_bytes(struct.pack('<4sIIII', b'FSC1', len(script_bin), len(event_bin), len(cmd_bin), len(text))
                    + b''.join(script_bin) + b''.join(event_bin) + b''.join(cmd_bin) + bytes(text))
    missing = len(want - set(scripts))
    print(f'{len(script_bin)} guiones ({missing} de las misiones sin texto), {len(event_bin)} eventos, '
          f'{len(cmd_bin)} comandos, {len(text) // 1024} KB de texto, {bad} filas ilegibles -> {out}')
    print('comandos guardados sin ejecutar:', dict(sorted(unknown.items())))
    return 0


if __name__ == '__main__':
    sys.exit(main())
