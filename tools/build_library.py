#!/usr/bin/env python3
"""Arma library.dat: las guías de la Library (LibraryTopScene, «Guides» en el menú) y las imágenes de la galería.

  python3 build_library.py CARPETA_MST CARPETA_CPK_GALERIA SALIDA_FFBEBATTLE

CARPETA_MST: las tablas F_* (ndjson) del repo. CARPETA_CPK_GALERIA: donde está Ver2_gallery1_common.cpk
(native/common_lang/sd/gallery; se busca en toda la carpeta). Escribe SALIDA/library.dat y
SALIDA/library/gallery<N>.fmv.

Qué sale en cada guía (libgame.so):
  LibraryTopScene::setLayout   los botones, en este orden: Item, Material, Equipment, Ability, Recipe, Unit,
                               Monster, Esper (si FUNCTION_REEL_BEAST está abierta), Gallery, Vision Card
  LibraryItemScene             F_ITEM_MST con tipo H27Vr9UD 1 o 4 (cmp #4 / ccmp #1)
  LibraryMaterialScene         F_ITEM_MST con GameUtils::isMaterialFrameItem: tipo 2, 3 o 5
  LibraryEquipScene            F_EQUIP_ITEM_MST;  LibraryAbilityScene: F_MATERIA_MST
  LibraryUnitScene             F_UNIT_MST (UnitMstList::getLibraryNoOverUnitIdList; una fila por rareza)
  LibraryRecipeScene           F_RECIPE_BOOK_MST (número gJf3zp8a, el de UserRecipeBookInfo)
  LibraryMonsterScene          F_MONSTER_DICTIONARY_MST (V9j8wJcC: el mismo id que el sprite del monstruo)
  LibraryBeastScene            F_BEAST_MST;  LibraryGalleryScene: F_GALLERY_MST (10 fondos de 640 × 960)
  LibraryVisionCardScene       F_VISION_CARD_MST (VisionCardMstList::getListAtLibraryNoOverId)
Cada lista toma las filas con A86KwrGh = 1 (TradableItem::getDispDict) en el orden de su número QLfe23bu. Las
que no tienen nombre en inglés (contenido que Global nunca sacó) no van: el cliente las enseñaría sin nombre.

Formato (little endian): "FLB1", u32 secciones (10), u32 desplazamiento y tamaño de los textos; 10 × (u32
cuántas, u32 desplazamiento); entradas de 24 B: u32 id, u32 número, u32 nombre, u32 descripción, u32 datos
(desplazamientos en los textos, 0 = nada), u16 icono (20 objeto, 21 equipo, 22 materia, 60 receta, 10 unidad,
11 monstruo, 12 esper, 13 fondo, 27 Vision Card), u8 rareza, u8 0; las de cada sección van por número.
Textos: latin-1 terminados en 0, «\\n» de salto de línea (de <br>), sin las marcas <color> etc.

Galería: cada fondo como un FMV1 de un solo cuadro sin sonido (el formato de build_summon_movies.py): el
JPEG de 480 × 272 con la imagen girada 90° (arriba → izquierda) a 408 × 272 y bandas negras.
"""
from __future__ import annotations

import io
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

ENTRY = struct.Struct('<IIIIIHBB')
assert ENTRY.size == 24
GUIDES = ['Item Guide', 'Material Guide', 'Equipment Guide', 'Ability Guide', 'Recipe Guide', 'Unit Guide',
          'Monster Guide', 'Esper Guide', 'Gallery', 'Vision Card Guide']
EQUIP_TYPE = {1: 'Dagger', 2: 'Sword', 3: 'Great Sword', 4: 'Katana', 5: 'Staff', 6: 'Rod', 7: 'Bow', 8: 'Axe',
              9: 'Hammer', 10: 'Spear', 11: 'Harp', 12: 'Whip', 13: 'Throwing', 14: 'Gun', 15: 'Mace', 16: 'Fist',
              30: 'Light Shield', 31: 'Heavy Shield', 40: 'Hat', 41: 'Helm', 50: 'Clothes', 51: 'Light Armor',
              52: 'Heavy Armor', 53: 'Robe', 60: 'Accessory'}
ELEMENTS = ['Fire', 'Ice', 'Lightning', 'Water', 'Wind', 'Earth', 'Light', 'Dark']
STATS = ['HP', 'MP', 'ATK', 'DEF', 'MAG', 'SPR']


def ndjson(path: Path) -> list[dict]:
    if not path.exists():
        return []
    return [json.loads(line) for line in path.read_text(encoding='utf8').splitlines() if line.strip()]


def num(text, default: int = 0) -> int:
    try:
        return int(float(text))
    except (TypeError, ValueError):
        return default


def texts(path: Path, prefix: str) -> dict[int, str]:
    out = {}
    for row in ndjson(path):
        key = row.get('key', '')
        if key.startswith(prefix) and key[len(prefix):].isdigit():
            out[int(key[len(prefix):])] = (row.get('v') or [''])[0]
    return out


def clean(text: str) -> str:
    """<br> → salto de línea; fuera <color=…>, <blank> y demás marcas; latin-1."""
    if not text or text == '<blank>':
        return ''
    text = re.sub(r'<br\s*/?>', '\n', text)
    text = re.sub(r'<[^>]*>', '', text)
    for a, b in (('\u2014', '-'), ('\u2013', '-'), ('\u2018', "'"), ('\u2019', "'"), ('\u201c', '"'),
                 ('\u201d', '"'), ('\u2026', '...'), ('\u2605', '*'), ('\u2606', '*'), ('\u3000', ' '),
                 ('\u00a0', ' '), ('\u2192', '->'), ('\u00d7', 'x')):
        text = text.replace(a, b)
    return text.replace('\r', '').strip()


def english(text: str) -> bool:
    try:
        return bool(text) and text.encode('latin-1') is not None and not re.search(r'[　-鿿]', text)
    except UnicodeEncodeError:
        return False


class Pool:
    def __init__(self):
        self.blob = bytearray(b'\0')
        self.seen: dict[str, int] = {}

    def add(self, text: str) -> int:
        if not text:
            return 0
        if text not in self.seen:
            self.seen[text] = len(self.blob)
            self.blob += text.encode('latin-1', 'replace') + b'\0'
        return self.seen[text]


def stat_line(values: list[int]) -> str:
    return '  '.join(f'{STATS[i]} +{v}' for i, v in enumerate(values) if v)


def build(mst: Path) -> tuple[list[list[tuple]], Pool]:
    pool = Pool()
    secs: list[list[tuple]] = [[] for _ in GUIDES]

    def add(sec: int, ident: int, no: int, name: str, desc: str, info: str, icon: int, rarity: int):
        secs[sec].append((no, ident, pool.add(clean(name)), pool.add(clean(desc)), pool.add(info), icon, rarity))

    # objetos y materiales
    iname = texts(mst / 'F_TEXT_ITEM_NAME.ndjson', 'MST_ITEM_NAME_')
    ilong = texts(mst / 'F_TEXT_ITEM_EXPLAIN_LONG.ndjson', 'MST_ITEM_LONGDESCRIPTION_')
    ishort = texts(mst / 'F_TEXT_ITEM_EXPLAIN_SHORT.ndjson', 'MST_ITEM_SHORTDESCRIPTION_')
    for r in ndjson(mst / 'F_ITEM_MST.ndjson'):
        iid, kind = num(r['tL6G9egd']), num(r.get('H27Vr9UD'))
        if r.get('A86KwrGh') != '1' or not english(iname.get(iid, '')):
            continue
        sec = 0 if kind in (1, 4) else 1 if kind in (2, 3, 5) else -1
        if sec < 0:
            continue
        info = f'Sell: {num(r.get("bz6RS3pI"))} gil' if num(r.get('bz6RS3pI')) else ''
        add(sec, iid, num(r['QLfe23bu']), iname[iid], ilong.get(iid) or ishort.get(iid, ''), info, 20,
            num(r.get('52KBR9qV')))

    # equipo
    ename = texts(mst / 'F_TEXT_ITEM_EQUIP_NAME.ndjson', 'MST_EQUIP_ITEM_NAME_')
    elong = texts(mst / 'F_TEXT_ITEM_EQUIP_LONG.ndjson', 'MST_EQUIP_ITEM_LONGDESCRIPTION_')
    eshort = texts(mst / 'F_TEXT_ITEM_EQUIP_SHORT.ndjson', 'MST_EQUIP_ITEM_SHORTDESCRIPTION_')
    for r in ndjson(mst / 'F_EQUIP_ITEM_MST.ndjson'):
        eid = num(r['J1YX9kmM'])
        if r.get('A86KwrGh') != '1' or not english(ename.get(eid, '')):
            continue
        stats = [num(r.get(k)) for k in ('fh31sk7B', 'PC97pWQj', '9NBV1XCS', 'Pn5w9dfh', '84FJM3PD', 'T8xMDAZ4')]
        lines = [EQUIP_TYPE.get(num(r.get('8DZGF4Nn')), 'Equipment') + (' (two-handed)' if r.get('fUnkv59o') == '1' else '')]
        if any(stats):
            lines.append(stat_line(stats))
        elem = [ELEMENTS[i] for i, v in enumerate((r.get('Jn6BbR2P') or '').split(',')[:8]) if num(v)]
        if elem:
            lines.append('Element: ' + ', '.join(elem))
        add(2, eid, num(r['QLfe23bu']), ename[eid], elong.get(eid) or eshort.get(eid, ''), '\n'.join(lines), 21,
            num(r.get('52KBR9qV')))

    # materia (Ability Guide)
    mname = texts(mst / 'F_TEXT_MATERIA_NAME.ndjson', 'MST_MATERIA_NAME_')
    mlong = texts(mst / 'F_TEXT_MATERIA_EXPLAIN_LONG.ndjson', 'MST_MATERIA_LONGDESCRIPTION_')
    mshort = texts(mst / 'F_TEXT_MATERIA_EXPLAIN_SHORT.ndjson', 'MST_MATERIA_SHORTDESCRIPTION_')
    for r in ndjson(mst / 'F_MATERIA_MST.ndjson'):
        mid = num(r['H5jBL0Vf'])
        if r.get('A86KwrGh') != '1' or not english(mname.get(mid, '')):
            continue
        add(3, mid, num(r['QLfe23bu']), mname[mid], mlong.get(mid) or mshort.get(mid, ''), '', 22, 0)

    # recetas: el libro (staFu8U1) → receta 8Qt4Ccew (F_RECIPE_MST MpNE6gB5) → lo que sale (gak9Gb3N:6uIYE15X)
    rname = texts(mst / 'F_TEXT_RECIPE_BOOK_NAME.ndjson', 'MST_RECIPEBOOK_NAME_')
    rwhere = texts(mst / 'F_TEXT_RECIPE_EXPLAIN_LONG.ndjson', 'MST_RECIPE_EXPLAINLONG_')
    recipe = {num(r['MpNE6gB5']): r for r in ndjson(mst / 'F_RECIPE_MST.ndjson')}

    def product(kind: int, pid: int) -> str:
        return {20: iname, 21: ename, 22: mname}.get(kind, {}).get(pid, '')

    for r in ndjson(mst / 'F_RECIPE_BOOK_MST.ndjson'):
        bid = num(r['staFu8U1'])
        if r.get('A86KwrGh') != '1' or not english(rname.get(bid, '')):
            continue
        rec = recipe.get(num(r.get('8Qt4Ccew')), {})
        lines = []
        made = product(num(rec.get('gak9Gb3N')), num(rec.get('6uIYE15X')))
        if made:
            lines.append(f'Creates: {made}' + (f' x{num(rec.get("Qy5EvcK1"))}' if num(rec.get('Qy5EvcK1')) > 1 else ''))
        mats = []
        for part in (rec.get('HS7V6Ww1') or '').split(','):
            bits = part.split(':')
            if len(bits) == 3 and product(num(bits[0]), num(bits[1])):
                mats.append(f'{product(num(bits[0]), num(bits[1]))} x{num(bits[2])}')
        if mats:
            lines.append('Materials: ' + ', '.join(mats))
        if num(rec.get('M5VLKe2F')):
            lines.append(f'Cost: {num(rec.get("M5VLKe2F"))} gil')
        where = clean(rwhere.get(num(rec.get('MpNE6gB5')), '') or rwhere.get(bid, ''))
        add(4, bid, num(r['gJf3zp8a']), rname[bid], ('Found at: ' + where.replace('\n', ' - ')) if where else '',
            '\n'.join(lines), 60, 0)

    # unidades: una fila por rareza; estadísticas a nivel máximo con los potenciales (createMaxStatusUnitInfo)
    uname = texts(mst / 'F_TEXT_UNITS_NAME.ndjson', 'MST_UNIT_NAME_')
    udesc = texts(mst / 'F_TEXT_UNIT_DESCRIPTION.ndjson', 'MST_UNIT_EXPLAIN_DESCRIPTION_')
    sex = {1: 'Male', 2: 'Female'}
    for r in ndjson(mst / 'F_UNIT_MST.ndjson'):
        uid = num(r['3HriTp6B'])
        if r.get('A86KwrGh') != '1' or not english(uname.get(uid, '')):
            continue
        stats = []
        for k in ('em5hx4FX', 'L0MX7edB', 'o7Ynu1XP', '6tyb58Kc', 'Y9H6TWnv', 'sa8Ewx3H'):
            p = [num(x) for x in (r.get(k) or '').split(',')] + [0, 0, 0]
            stats.append(p[1] + p[2])
        rar = num(r.get('9fW0TePj'))
        info = (f'Rarity {rar}*   Max Lv {num(r.get("aU3o2D4t"))}   {sex.get(num(r.get("UbSL8C7i")), "Other")}\n'
                f'HP {stats[0]}  MP {stats[1]}\nATK {stats[2]}  DEF {stats[3]}  MAG {stats[4]}  SPR {stats[5]}')
        add(5, uid, num(r['QLfe23bu']), uname[uid], udesc.get(uid, ''), info, 10, rar)

    # monstruos
    dname = texts(mst / 'F_TEXT_MONSTER_DICTIONARY_NAME.ndjson', 'MST_MONSTERDICTIONARY_NAME_')
    dlong = texts(mst / 'F_TEXT_MONSTER_DIC_EXPLAIN_LONG.ndjson', 'MST_MONSTERDICTIONARY_LONGDESCRIPTION_')
    dshort = texts(mst / 'F_TEXT_MONSTER_DIC_EXPLAIN_SHORT.ndjson', 'MST_MONSTERDICTIONARY_SHORTDESCRIPTION_')
    tribe = texts(mst / 'F_TEXT_TRIBE.ndjson', 'MST_TRIBE_NAME_')
    for r in ndjson(mst / 'F_MONSTER_DICTIONARY_MST.ndjson'):
        did = num(r['V9j8wJcC'])
        if r.get('A86KwrGh') != '1' or not english(dname.get(did, '')):
            continue
        info = f'Race: {tribe[num(r.get("a9qg8vnP"))]}' if num(r.get('a9qg8vnP')) in tribe else ''
        add(6, did, num(r['QLfe23bu']), dname[did], dlong.get(did) or dshort.get(did, ''), info, 11, 0)

    # espers: nombre y lo que hace su invocación en cada rango (F_BEAST_SKILL_MST por esper)
    bname = texts(mst / 'F_TEXT_BEAST_NAME.ndjson', 'MST_BEAST_NAME_')
    sname = texts(mst / 'F_TEXT_BEAST_SKILL_NAME.ndjson', 'MST_BEASTSKILL_NAME_')
    sdesc = texts(mst / 'F_TEXT_BEAST_SKILL_DES.ndjson', 'MST_BEASTSKILL_DESCRIPTION_')
    for r in ndjson(mst / 'F_BEAST_MST.ndjson'):
        bid = num(r['Iwfx42Wo'])
        if not english(bname.get(bid, '')):
            continue
        skills = sorted(s for s in sname if (s - 10000) // 100 == bid)   # 1EERR: esper EE, rango RR
        lines = [f'Rank {s % 100} - {sname[s]}: {clean(sdesc.get(s, ""))}' for s in skills]
        add(7, bid, num(r.get('Z0EN6jSh'), bid), bname[bid], '', '\n'.join(lines), 12, 0)

    # galería
    for r in ndjson(mst / 'F_GALLERY_MST.ndjson'):
        gid = num(r['TS2naE4c'])
        add(8, gid, num(r.get('Z0EN6jSh'), gid), f'Wallpaper {gid}', '', r.get('ucg7t6B0', ''), 13, 0)

    # Vision Cards
    vname = texts(mst / 'F_TEXT_VISION_CARD_NAME.ndjson', 'MST_VISION_CARD_NAME_')
    vdict = texts(mst / 'F_TEXT_VISION_CARD_DICTIONARY.ndjson', 'MST_VISION_CARD_DICTIONARY_')
    vlong = texts(mst / 'F_TEXT_VISION_CARD_EXPLAIN_LONG.ndjson', 'MST_VISION_CARD_EXPLAIN_LONG_')
    vbgm = texts(mst / 'F_TEXT_VISION_CARD_BGM.ndjson', 'MST_VISION_CARD_BGM_NAME_')
    for r in ndjson(mst / 'F_VISION_CARD_MST.ndjson'):
        vid = num(r['5giCMUd2'])
        if r.get('A86KwrGh') != '1' or not english(vname.get(vid, '')):
            continue
        rar = num(r.get('9fW0TePj'))
        info = f'Rarity {rar}*   Max Lv {num(r.get("aU3o2D4t"))}'
        if vbgm.get(vid):
            info += f'\nMusic: {clean(vbgm[vid])}'
        add(9, vid, num(r['QLfe23bu']), vname[vid], vdict.get(vid) or vlong.get(vid, ''), info, 27, rar)

    for s in secs:
        s.sort()
    return secs, pool


def gallery(cpk_dir: Path, out: Path) -> int:
    from PIL import Image
    from cpk import Cpk
    out.mkdir(parents=True, exist_ok=True)
    packs = sorted(cpk_dir.rglob('*gallery*.cpk'))
    files = {}
    for pack in packs:
        c = Cpk(pack)
        for e in c.entries:
            files[e.path.rsplit('/', 1)[-1]] = c.read(e)
    return files


def still(png: bytes) -> bytes:
    """Un FMV1 de un cuadro: el fondo girado (arriba → izquierda) en 480 × 272 con bandas negras."""
    from PIL import Image
    img = Image.open(io.BytesIO(png)).convert('RGB')
    img = img.rotate(90, expand=True)                 # 960 × 640, arriba a la izquierda
    w = round(img.width * 272 / img.height)           # 408
    img = img.resize((w, 272), Image.LANCZOS)
    frame = Image.new('RGB', (480, 272))
    frame.paste(img, ((480 - w) // 2, 0))
    buf = io.BytesIO()
    frame.save(buf, 'JPEG', quality=92)
    jpg = buf.getvalue() + b'\0' * (-len(buf.getvalue()) % 4)
    head = struct.pack('<4sIIIIIII16x', b'FMV1', 1, 29970, 0, 0, 0, 0, 0)
    return head + struct.pack('<IIII', 48 + 16, len(buf.getvalue()), 0, 255 << 24) + jpg


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    mst, cpk_dir, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    secs, pool = build(mst)
    files = gallery(cpk_dir, out / 'library')
    kept = []
    for no, gid, name, desc, info, icon, rar in secs[8]:
        fname = pool.blob[info:pool.blob.index(b'\0', info)].decode('latin-1')
        if fname in files:
            (out / 'library' / f'gallery{gid}.fmv').write_bytes(still(files[fname]))
            kept.append((no, gid, name, desc, info, icon, rar))
        else:
            print('falta el fondo', fname)
    secs[8] = kept
    head_size = 16 + 8 * len(secs)
    body = bytearray()
    table = []
    for s in secs:
        table.append((len(s), head_size + len(body)))
        for no, ident, name, desc, info, icon, rar in s:
            body += ENTRY.pack(ident, no, name, desc, info, icon, rar, 0)
    strings_off = head_size + len(body)
    data = struct.pack('<4sIII', b'FLB1', len(secs), strings_off, len(pool.blob))
    data += b''.join(struct.pack('<II', *t) for t in table) + body + pool.blob
    (out / 'library.dat').write_bytes(bytes(data))
    for title, s in zip(GUIDES, secs):
        print(f'{title}: {len(s)}')
    print(f'library.dat: {len(data)} B')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
