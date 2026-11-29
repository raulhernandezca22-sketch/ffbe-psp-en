"""Convierte un mapa recorrible de FFBE (.cpk de native/common_lang/sd/map*/) a un .fmp para la PSP.

Uso: python3 build_maps.py <mapa.cpk> <salida.fmp> [--npc-dir DIR]

Formato FMP1 (little endian, bloques alineados a 16):
  cabecera 64 B: 'FMP1', versión de map.bin, n.º imágenes, n.º submapas, desplazamientos de
  imágenes, submapas, textos (id → inglés) y nombres de quien habla.
  imagen (16 B): ancho/alto de la textura (potencia de 2), ancho/alto útiles (la mitad del
  original), paleta (256 × RGBA), píxeles T8 con swizzle.
  submapa: cabecera 64 B + 5 capas (base y 0..3) de ancho × alto celdas {u16 baldosa, u8 imagen
  (255 = vacía), u8 0}, hit u8[n], encuentro u8[n], objetos (40 B), eventos (40 B) con sus
  páginas (48 B), condiciones, etiquetas y guiones tal cual (bytes del original).

Todas las coordenadas se guardan en píxeles del original (baldosa de 58): la PSP dibuja a 0.5.
"""
import os
import struct
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cpk import Cpk  # noqa: E402
from convert_units import pow2, quantize_page, swizzle8  # noqa: E402
import mapbin  # noqa: E402

MAGIC = b'FMP2'
IMG_REC = 24   # tw, th, w, h, paleta, píxeles, alto de trozo, siguiente trozo, ancho de trozo | ancho total << 16
OBJ_FMT = '<iihhBBbBhhBBBBhhhhhhi'     # 40 B
EV_FMT = '<iBBBBii7hhII'               # 40 B
PAGE_FMT = '<8Bihh5B3xII'               # 32 B
SCALE = 0.5


def align(blob: bytearray, n: int = 16) -> None:
    blob.extend(b'\0' * (-len(blob) % n))


def half_image(im: Image.Image) -> Image.Image:
    im = im.convert('RGBA')
    w, h = max(1, round(im.width * SCALE)), max(1, round(im.height * SCALE))
    # premultiplicado para que los bordes transparentes no se oscurezcan
    return im.convert('RGBa').resize((w, h), Image.Resampling.LANCZOS).convert('RGBA')


SLICE = 493   # 17 × 29: las imágenes de más de 512 de alto (ya a la mitad) se parten en tiras de 17 baldosas


def page_block(half: Image.Image) -> tuple[int, int, int, int, bytes, bytes]:
    tw, th = pow2(half.width, 16), pow2(half.height, 8)
    if tw > 512 or th > 512:
        raise ValueError(f'imagen de {half.width}x{half.height} no cabe en una textura de 512')
    canvas = Image.new('RGBA', (tw, th), (0, 0, 0, 0))
    canvas.paste(half, (0, 0))
    palette, indices = quantize_page(canvas)
    return tw, th, half.width, half.height, palette, swizzle8(indices, tw, th)


def image_block(im: Image.Image) -> list:
    """Uno o varios trozos (cada uno su textura).  Si la hoja (ya a la mitad) pasa de 512 px de alto o de
    ancho se parte en una rejilla de trozos de SLICE × SLICE, por filas; la PSP elige el trozo según u y v."""
    half = half_image(im)
    if half.height <= 512 and half.width <= 512:
        return [page_block(half)]
    # a lo ancho, trozos de 512 que empiezan cada 256 px (se solapan): así cualquier cuadro de hasta 256 px
    # (baldosas y cuadros de animación de las tiras de NPC) cabe entero en uno
    xs = [0]
    while half.width > 512 and xs[-1] + 512 < half.width:
        xs.append(xs[-1] + 256)
    out = [page_block(half.crop((x, y, min(half.width, x + 512), min(half.height, y + SLICE))))
           for y in range(0, half.height, SLICE) for x in xs]
    step = 256 if half.width > 512 else 0
    for k in range(len(out)):          # marca para la tabla: paso de los trozos y ancho total
        out[k] = out[k] + (step | half.width << 16,)
    return out


IMG_CACHE: dict = {}     # hash del png → bloque convertido (build_scenes lo vacía al cambiar de mapa)


def cached_image_block(raw: bytes) -> list:
    """image_block con memoria: las escenas sobre el mismo mapa convierten las mismas hojas."""
    import hashlib
    from io import BytesIO
    k = hashlib.sha1(raw).digest()
    if k not in IMG_CACHE:
        IMG_CACHE[k] = image_block(Image.open(BytesIO(raw)))
    return IMG_CACHE[k]


def parse_sg(raw: bytes) -> dict:
    """map_text_sg.txt: id^EN^ZH^KO^FR^DE^ES^TH^ID por línea."""
    out = {}
    for line in raw.decode('utf-8', 'replace').splitlines():
        parts = line.split('^')
        if len(parts) >= 2 and parts[0].strip().isdigit():
            out[int(parts[0])] = parts[1]
    return out


def parse_plain(raw: bytes) -> dict:
    """map_text.txt: id,texto (el texto puede tener comas)."""
    out = {}
    for line in raw.decode('utf-8', 'replace').splitlines():
        head, _, text = line.partition(',')
        if head.strip().isdigit():
            out[int(head)] = text
    return out


def english_texts(files: dict, stem: str, cpk_name: str, dialogue: dict | None) -> dict:
    """Prefiere el _sg (lo que lee el cliente Global); si no hay, la traducción del repo."""
    if stem + '_sg.txt' in files:
        return parse_sg(files[stem + '_sg.txt'])
    out = {}
    if stem + '.txt' in files and dialogue:
        plain = parse_plain(files[stem + '.txt'])
        for i, text in plain.items():
            en = dialogue.get((cpk_name, stem + '.txt', str(i)))
            out[i] = en if en is not None else text
    return out


def load_dialogue(path: Path) -> dict:
    import json
    data = json.loads(path.read_text(encoding='utf-8'))['translations']
    out = {}
    for row in data.values():
        binds = row.get('bindings') or [{'package': row.get('scene'), 'member': row.get('member'),
                                         'id': row.get('id')}]
        for b in binds:
            if b.get('package'):
                out[(b['package'], b['member'], str(b['id']))] = row['english']
    return out


PUNCT = {'\u2019': "'", '\u2018': "'", '\u201c': '"', '\u201d': '"', '\u2026': '...', '\u2014': '-',
         '\u2013': '-', '\u00a0': ' ', '\u30fb': '-', '\uff01': '!', '\uff1f': '?'}


def ascii_text(text: str) -> str:
    """La fuente de la PSP es ASCII: comillas tipográficas y acentos a su forma simple."""
    import unicodedata
    for k, v in PUNCT.items():
        text = text.replace(k, v)
    text = unicodedata.normalize('NFKD', text)
    return ''.join(ch for ch in text if ord(ch) < 128 or not unicodedata.combining(ch))


def text_block(texts: dict) -> tuple[bytes, int]:
    ids = sorted(texts)
    table = bytearray()
    pool = bytearray()
    base = len(ids) * 8
    for i in ids:
        s = ascii_text(texts[i]).encode('utf-8') + b'\0'
        table += struct.pack('<II', i, base + len(pool))
        pool += s
    return bytes(table + pool), len(ids)


def load_npc_mst(path: Path) -> dict:
    """F_NPC_MST: Qvb5N1WT id → (archivo pJ56sAEo, ancho y alto del cuadro).
    7DTnc2Lt = "ancho:alto,…" en los sprites que no usan el cuadro normal de 58 × 58."""
    import json
    out = {}
    for line in path.read_text(encoding='utf-8').splitlines():
        r = json.loads(line)
        w = h = 58
        if r.get('7DTnc2Lt'):
            wh = r['7DTnc2Lt'].split(',')[0].split(':')
            if len(wh) == 2 and wh[0].isdigit() and wh[1].isdigit():
                w, h = int(wh[0]), int(wh[1])
        out[int(r['Qvb5N1WT'])] = (r['pJ56sAEo'], w, h)
    return out


# Rutas: se pueden cambiar con variables de entorno (las usa build_all.py); por defecto, las de la sesión de trabajo.
REPO = Path(os.environ.get('FFBE_REPO', '/home/claude/elvlin/exvius-offline'))
CONTENT = REPO / 'source' / 'server' / 'content'
COMMON_DIR = Path(os.environ.get('FFBE_MAPCOMMON', '/tmp/mapcommon'))     # Ver58_map_common.cpk + Ver94_map_common_tutorial.cpk


def load_common_images() -> dict:
    p = COMMON_DIR / 'common_image.txt'
    out = {}
    if p.exists():
        for line in p.read_bytes().decode('cp932', 'replace').splitlines():
            f = line.split(',')
            if len(f) >= 2 and f[0].strip().isdigit():
                out[int(f[0])] = f[1].strip()
    return out
MST = Path(os.environ.get('FFBE_MST', '/tmp/mst'))
NPC_DIR = Path(os.environ.get('FFBE_NPC', '/tmp/npc'))


def load_treasures() -> dict:
    """Cofres: field_treasures.json del repo (2,667 filas de FieldTreasureMst) con
    field_treasure_overrides.json encima (el repo dice que esas mandan).  id → (interruptor, premios)."""
    import json
    out = {}
    for name in ('field_treasures.json', 'field_treasure_overrides.json'):
        p = CONTENT / name
        if p.exists():
            for r in json.loads(p.read_text(encoding='utf-8'))['treasures']:
                out[int(r['id'])] = (int(r.get('switch') or 0), r['rewards'])
    return out


def load_item_names() -> dict:
    """(tipo, id) → nombre en inglés: 20 objeto, 21 equipo, 22 materia."""
    from build_items import texts
    out = {}
    for kind, f, pre in ((20, 'F_TEXT_ITEM_NAME', 'MST_ITEM_NAME_'), (21, 'F_TEXT_ITEM_EQUIP_NAME', 'MST_EQUIP_ITEM_NAME_'),
                         (22, 'F_TEXT_MATERIA_NAME', 'MST_MATERIA_NAME_')):
        p = MST / (f + '.ndjson')
        if p.exists():
            for i, n in texts(p, pre).items():
                out[(kind, i)] = n
    return out


def treasure_block(m: dict, treasures: dict, names: dict) -> tuple[bytes, int]:
    """Cofres que piden los guiones del mapa (comandos 0x48 / 0x4d: int id + byte).
    Registro de 64 B: id, interruptor, tipo, objeto, cantidad, nombre (44 B, latin-1)."""
    ids = set()
    for sm in m['maps']:
        for e in sm['events']:
            for p in e['pages']:
                s, i = p['script'], 0
                while i + 3 <= len(s):
                    op, n = s[i], int.from_bytes(s[i + 1:i + 3], 'big')
                    if op in (0x48, 0x4d) and n >= 4:
                        ids.add(int.from_bytes(s[i + 3:i + 7], 'big'))
                    i += 3 + n
    out = bytearray()
    count = 0
    for tid in sorted(ids):
        if tid not in treasures:
            continue
        switch, rewards = treasures[tid]
        for entry in rewards.split(','):
            kind, item, num = (int(x) for x in entry.split(':'))
            name = names.get((kind, item)) or {30: 'Gil', 60: 'Recipe'}.get(kind, '?')
            out += struct.pack('<IIIII44s', tid, switch, kind, item, num,
                               name.encode('latin-1', 'replace')[:43])
            count += 1
    return bytes(out), count


def merge_appends(m: dict, appends: list) -> tuple[dict, dict]:
    """Datos de piso de la misión (`MapDrawManager::loadAppendData`): por submapa, la rejilla de
    EncountFieldIndex sustituye a la del mapa y los eventos se añaden (`MapData::addEvent`).
    appends = [(nombre del paquete, {archivo: bytes})].  Devuelve (textos, nombres)."""
    texts, tellers = {}, {}
    by_id = {sm['id']: sm for sm in m['maps']}
    m.setdefault('start', list(m['hdr'][:4]))
    for pkg, files in appends:
        stem = pkg[:-4] if pkg.endswith('.cpk') else pkg
        stem = stem.split('_', 1)[1] if stem.startswith('Ver') else stem
        binname = stem + '_event.bin'
        if binname not in files:
            continue
        a = mapbin.parse_append(files[binname])
        # imágenes propias del piso o de la escena (p. ej. 31001 = pc100000101.png): se añaden a la lista
        have = {i for i, _ in m['images']}
        for iid, name in a.get('images') or []:
            if iid not in have and name in files:
                m['images'].append((iid, name))
                m.setdefault('_app_files', {})[name] = files[name]
        if len(a.get('hdr') or []) >= 4:
            m['start'] = list(a['hdr'][:4])      # entrada de la misión: submapa, x, y (baldosas), dirección
        for am in a['maps']:
            sm = by_id.get(am['id'])
            if sm is None:
                continue
            if am['encount'] is not None and am.get('enc_w'):
                w = am['enc_w']
                enc = list(sm['encount'])
                for k, v in enumerate(am['encount']):
                    x, y = k % w, k // w
                    if x < sm['w'] and y < sm['h']:
                        enc[y * sm['w'] + x] = v
                sm['encount'] = enc
            sm['events'].extend(am['events'])
        texts.update(english_texts(files, stem + '_event_text', pkg, None))
        tellers.update(english_texts(files, stem + '_event_teller', pkg, None))
    return texts, tellers


def merge_town_ext(m: dict, exts: list) -> tuple[dict, dict]:
    """Eventos de pueblo de F_MAP_EXT_RESOURCE_MST (Lxj5u3WB 2): el cliente añade el paquete (como
    `loadAppendData`) si eval(descarga a3u6d1re) y NO eval(ignorar ECcDwp14) (`""` = falso, `"0"` = verdadero,
    un id = ese interruptor).  En la PSP se añaden todos y cada página de sus eventos lleva delante esas
    condiciones (descarga encendida, ignorar apagado); el evento guarda cuántas son (`gate` & 0xffff) para que la
    búsqueda por id prefiera los de paquetes presentes, y en gate >> 16 el n.º de paquete: sus textos y nombres
    van con la clave (n.º << 24) | id porque los ids se repiten entre paquetes (17 en Mitra).  La entrada del pueblo no cambia.
    exts = [(paquete, {archivo: bytes}, descarga, ignorar)].  Devuelve (textos, nombres)."""
    import copy
    texts, tellers = {}, {}
    by_id = {sm['id']: sm for sm in m['maps']}
    bank = 0
    for pkg, files, dl, ign in exts:
        if dl == '' or ign == '0':
            continue                     # nunca se añade
        gate = ([(int(dl), True)] if dl != '0' else []) + ([(int(ign), False)] if ign else [])
        stem = pkg[:-4] if pkg.endswith('.cpk') else pkg
        stem = stem.split('_', 1)[1] if stem.startswith('Ver') else stem
        binname = stem + '_event.bin'
        if binname not in files:
            continue
        a = mapbin.parse_append(files[binname])
        bank += 1                        # los ids de textos se repiten entre paquetes: (bank << 24) | id
        have = {i for i, _ in m['images']}
        for iid, name in a.get('images') or []:
            if iid not in have and name in files:
                m['images'].append((iid, name))
                m.setdefault('_app_files', {})[name] = files[name]
        for am in a['maps']:
            sm = by_id.get(am['id'])
            if sm is None:
                continue
            for ev in am['events']:
                ev = copy.deepcopy(ev)
                for p in ev['pages']:
                    p['conds'] = gate + list(p['conds'])
                ev['gate'] = len(gate) | bank << 16
                sm['events'].append(ev)
        for dst, kind in ((texts, '_event_text'), (tellers, '_event_teller')):
            for k, v in english_texts(files, stem + kind, pkg, None).items():
                assert 0 <= k < 1 << 24, (pkg, k)
                dst[bank << 24 | k] = v
    return texts, tellers


def exploration_block(info: dict) -> bytes:
    """Exploración (misión de campo): u32 misión, u32 n.º campos, u32 n.º encuentros, u32 n.º peleas de
    guion; campos 8 B (EncountFieldMst: id YzGa63QM, u16 EncountRate qw8kK9Pc (de 10 000),
    u16 NotEncountSteps xHZj7Va5) en el orden de la lista del mapa (EncountFieldIndexList);
    encuentros 8 B (EncountInfo: u32 campo, u16 oleada relativa a la misión en missions.dat,
    u16 contador h4Sjf96p); peleas de guion 8 B (u32 ScenarioBattleId, u16 oleada, u16 0)."""
    out = struct.pack('<IIII', info['mission'], len(info['fields']), len(info['encounters']), len(info['scenarios']))
    out += b''.join(struct.pack('<IHH', f, r, s) for f, r, s in info['fields'])
    out += b''.join(struct.pack('<IHH', f, w, c) for f, w, c in info['encounters'])
    out += b''.join(struct.pack('<IHH', sid, w, 0) for sid, w in info['scenarios'])
    return out


def build(cpk_path: Path, out_path: Path, dialogue: dict | None = None, npc_mst: dict | None = None,
          npc_dir: Path | None = None, treasures: dict | None = None, names: dict | None = None,
          appends: list | None = None, exploration: dict | None = None, town_ext: list | None = None) -> dict:
    c = Cpk(cpk_path)
    files = {e.path.split('/')[-1]: c.read(e) for e in c.entries}
    m = mapbin.parse(files['map.bin'])
    app_texts, app_tellers = merge_appends(m, appends or [])
    ext_texts, ext_tellers = merge_town_ext(m, town_ext or [])
    app_texts.update(ext_texts)
    app_tellers.update(ext_tellers)
    files.update(m.pop('_app_files', {}))
    # NPC (eventos de tipo 1): la página trae el id de F_NPC_MST; su png viene de npc1/npc2_common
    npc_files = {}
    if npc_mst and npc_dir:
        for sm in m['maps']:
            for e in sm['events']:
                if e['type'] != 1:
                    continue
                for p in e['pages']:
                    info = npc_mst.get(p.get('npc', 0)) if p['gfx'] else None
                    if info and info[0] not in files and (npc_dir / info[0]).exists():
                        npc_files[info[0]] = (npc_dir / info[0]).read_bytes()
    extra = sorted(npc_files)
    files.update(npc_files)
    m['images'] = m['images'] + [(-1, n) for n in extra]
    # imágenes comunes (common_image.txt de map_common: p. ej. 10000 = map_obj_basic.png, los cofres)
    common = load_common_images()
    have = {i for i, _ in m['images']}
    want = set()
    for sm in m['maps']:
        for o in sm['objects']:
            if o.get('disp') and o.get('img_id') is not None and o['img_id'] not in have:
                want.add(o['img_id'])
        for e in sm['events']:
            if e['type'] not in (1, 31):
                for p in e['pages']:
                    if p['gfx'] and p.get('img') is not None and p['img'] not in have:
                        want.add(p['img'])
    for iid in sorted(want):
        name = common.get(iid)
        if name and (COMMON_DIR / name).exists():
            files[name] = (COMMON_DIR / name).read_bytes()
            m['images'].append((iid, name))
    if want:
        ids = [i for i, _ in m['images']]
        for sm in m['maps']:
            for o in sm['objects']:
                if o.get('disp') and o.get('img_id') in ids:
                    o['img'] = ids.index(o['img_id'])
    cpk_name = cpk_path.name.split('_', 1)[1] if cpk_path.name.startswith('Ver') else cpk_path.name

    # imágenes en el orden de map.bin (los índices de capas y objetos apuntan aquí)
    images = []
    for _iid, name in m['images']:
        if name in files:
            images.append(cached_image_block(files[name]))
        else:
            images.append(None)          # p. ej. sprites de NPC que vienen de otro paquete
    img_ids = [i for i, _ in m['images']]

    # tabla de imágenes (24 B): las tiras de más van al final, encadenadas con «next»
    entries = [(im[0] if im else None) for im in images]
    nexts = [0xffff] * len(images)
    slice_h = [0] * len(images)
    for k, im in enumerate(images):
        if im and len(im) > 1:
            slice_h[k] = SLICE
            prev = k
            for extra in im[1:]:
                entries.append(extra)
                nexts.append(0xffff)
                slice_h.append(SLICE)
                nexts[prev] = len(entries) - 1
                prev = len(entries) - 1
    blob = bytearray(64)
    img_table_off = len(blob)
    blob += b'\0' * (IMG_REC * len(entries))
    align(blob)
    for k, im in enumerate(entries):
        if im is None:
            struct.pack_into('<HHHHIIHHI', blob, img_table_off + IMG_REC * k, 0, 0, 0, 0, 0, 0, 0, 0xffff, 0)
            continue
        tw, th, w, h, pal, pix = im[:6]
        grid = im[6] if len(im) > 6 else 0     # ancho de trozo | ancho total << 16
        align(blob)
        pal_off = len(blob)
        blob += pal
        align(blob)
        pix_off = len(blob)
        blob += pix
        struct.pack_into('<HHHHIIHHI', blob, img_table_off + IMG_REC * k, tw, th, w, h, pal_off, pix_off,
                         slice_h[k], nexts[k], grid)

    align(blob)
    sub_table_off = len(blob)
    blob += b'\0' * (4 * len(m['maps']))
    for k, sm in enumerate(m['maps']):
        align(blob)
        struct.pack_into('<I', blob, sub_table_off + 4 * k, len(blob))
        blob += build_submap(sm, img_ids, m["version"], m["images"], npc_mst)

    texts = english_texts(files, 'map_text', cpk_name, dialogue)
    texts.update(app_texts)
    tellers = {}
    if (COMMON_DIR / 'common_teller_sg.txt').exists():
        tellers.update(parse_sg((COMMON_DIR / 'common_teller_sg.txt').read_bytes()))
    tellers.update(english_texts(files, 'map_teller', cpk_name, dialogue))
    tellers.update(app_tellers)
    align(blob)
    text_off = len(blob)
    tb, ntext = text_block(texts)
    blob += tb
    align(blob)
    teller_off = len(blob)
    tl, nteller = text_block(tellers)
    blob += tl
    align(blob)
    tre_off = len(blob)
    tb, ntre = treasure_block(m, treasures or {}, names or {})
    blob += tb
    exp_off = 0
    if exploration:
        align(blob)
        exp_off = len(blob)
        exploration = dict(exploration)
        fields = exploration.get('field_mst', {})
        exploration['fields'] = [(fid, *fields.get(fid, (0, 0))) for fid in m['layer_ids']]
        blob += exploration_block(exploration)
    start = m.get('start') or list(m['hdr'][:4])
    struct.pack_into('<4sIIIIIIIIIIIIIIi', blob, 0, MAGIC, m['version'], len(entries), len(m['maps']),
                     img_table_off, sub_table_off, text_off, ntext, teller_off, nteller, exp_off, tre_off, ntre,
                     start[0] & 0xffffffff, (start[1] & 0xffff) | (start[2] & 0xffff) << 16, start[3])
    out_path.write_bytes(blob)
    return {'images': len(images), 'submaps': len(m['maps']), 'texts': ntext, 'tellers': nteller,
            'treasures': ntre, 'bytes': len(blob)}


def build_submap(sm: dict, img_ids: list, version: int, m_images: list, npc_mst: dict | None = None) -> bytes:
    w, h = sm['w'], sm['h']
    n = w * h
    out = bytearray(64)
    layers_off = len(out)
    for layer in [sm['base']] + sm['layers']:
        for k in range(n):
            if layer is None or layer[k][0] < 0 or layer[k][1] < 0:
                out += struct.pack('<HBB', 0, 255, 0)
            else:
                out += struct.pack('<HBB', layer[k][1], layer[k][0], 0)
    hit_off = len(out)
    out += bytes(1 if x else 0 for x in sm['hit'])
    enc_off = len(out)
    out += bytes(sm['encount'])
    align(out, 4)
    ctype_off = len(out)
    for x, y, t in sm['chip_type']:
        out += struct.pack('<HHI', x, y, t)
    foot_off = len(out)
    for x, y, t in sm['foot']:
        out += struct.pack('<HHI', x, y, t)
    obj_off = len(out)
    for o in sm['objects']:
        out += struct.pack(OBJ_FMT,
                           o['x'], o['y'], o['w'], o['h'], int(o['hit']), int(o['disp']),
                           o.get('img', -1) if o['disp'] else -1, o.get('layer', 0),
                           o.get('img_x', 0), o.get('img_y', 0),
                           o.get('anim_set', 0), o.get('anim_pat', 0), o.get('anim_frame', 0),
                           int(o.get('rev', False)), int(round(o.get('scale', 1) * 100)),
                           *(o.get('hit_rect') or (0, 0, 0, 0)), 0, 0)
    ev_off = len(out)
    out += b'\0' * (40 * len(sm['events']))
    pages_blob = bytearray()
    for k, e in enumerate(sm['events']):
        page_rel = len(pages_blob)
        for p in e['pages']:
            gfx = p['gfx']
            img_x, img_y = p.get('img_x', 0), p.get('img_y', 0)
            if not gfx:
                g = 0
            elif e['type'] == 1:
                # en la PSP: índice de la imagen del NPC y tamaño del cuadro en img_x / img_y
                info = (npc_mst or {}).get(p['npc'])
                names = [n for _, n in m_images]
                g = names.index(info[0]) if info and info[0] in names else -1
                img_x, img_y = (info[1], info[2]) if info else (58, 58)
            elif e['type'] == 31:
                g = p['res']
            else:
                g = img_ids.index(p['img']) if p['img'] in img_ids else -1
            script = p['script']
            labels = p['shorts']
            conds = p['conds']
            flags = 0
            for b, f in enumerate(p.get('flags', [])):
                flags |= int(f) << b
            anim = p.get('anim', [0] * 5)
            pages_blob += struct.pack(PAGE_FMT, gfx, int(p['hit']), *p['b'], flags, len(conds),
                                      len(labels), g, img_x, img_y, *anim,
                                      len(script), 0)
            # condiciones, etiquetas y guion detrás de la página (48 B de cabecera)
            pages_blob += b''.join(struct.pack('<iI', sw, int(on)) for sw, on in conds)
            pages_blob += b''.join(struct.pack('<H', lb & 0xffff) for lb in labels)
            pages_blob += script
            align(pages_blob, 4)
        s = e['s']
        b2 = e.get('b2', [0, 0])
        struct.pack_into(EV_FMT, out, ev_off + 40 * k, e['id'], e['type'], len(e['pages']),
                         b2[0], b2[1], e['x'], e['y'], *s, 0, page_rel, e.get('gate', 0))
    align(out, 4)
    pages_off = len(out)
    out += pages_blob
    struct.pack_into('<IIHHBBHIIIIIIIIIIII', out, 0, sm['id'], sm['name_id'] & 0xffffffff, w, h,
                     sm['type'], 0, 0, layers_off, hit_off, enc_off, ctype_off, len(sm['chip_type']),
                     foot_off, len(sm['foot']), obj_off, len(sm['objects']), ev_off,
                     len(sm['events']), pages_off)
    return bytes(out)


if __name__ == '__main__':
    dlg = None
    dlg_path = CONTENT / 'dialogue_en.json'
    if dlg_path.exists():
        dlg = load_dialogue(dlg_path)
    npc = None
    npc_path = MST / 'F_NPC_MST.ndjson'
    if npc_path.exists():
        npc = load_npc_mst(npc_path)
    npc_dir = Path(sys.argv[3]) if len(sys.argv) > 3 else None
    print(build(Path(sys.argv[1]), Path(sys.argv[2]), dlg, npc, npc_dir, load_treasures(), load_item_names()))


def build_chara(png: Path, out_path: Path, frame: int = 64) -> dict:
    """Sprite de campo de un personaje (map_characterN.png, CharacterMst: cuadros de 64 × 64).
    Filas 0..7 quieto y 8..15 caminando, en las 8 direcciones (abajo, arriba, izquierda, derecha,
    abajo-izq., abajo-der., arriba-izq., arriba-der.); columnas 0..6.  En la PSP va como un .fmp
    sin submapas con una imagen por cada 8 filas (la mitad de 640 × 1280 no cabe en 512)."""
    im = Image.open(png).convert('RGBA')
    halves = [im.crop((0, k * 8 * frame, im.width, (k + 1) * 8 * frame)) for k in range(2)]
    blocks = [image_block(h)[0] for h in halves]
    blob = bytearray(64)
    table = len(blob)
    blob += b'\0' * (IMG_REC * len(blocks))
    for k, (tw, th, w, h, pal, pix) in enumerate(blocks):
        align(blob)
        pal_off = len(blob)
        blob += pal
        align(blob)
        pix_off = len(blob)
        blob += pix
        struct.pack_into('<HHHHIIHHI', blob, table + IMG_REC * k, tw, th, w, h, pal_off, pix_off, 0, 0xffff, 0)
    align(blob)
    end = len(blob)
    struct.pack_into('<4sIIIIIIIIII', blob, 0, MAGIC, 0, len(blocks), 0, table, end, end, 0, end, 0, frame)
    out_path.write_bytes(blob)
    return {'images': len(blocks), 'bytes': len(blob)}


def build_emote(png: Path, out_path: Path) -> dict:
    """Globos de emoción (map_common `emotion_icon.png`, 128 × 768): 12 filas (tipos 1..12 del comando
    0x46: ¡!, nota, maraña, enfado, silencio, ?, corazón, sudor, idea, dinero, pulgar, sudores) × 2
    cuadros de 64 × 64.  Un .fmp sin submapas con una sola imagen."""
    im = Image.open(png).convert('RGBA')
    tw, th, w, h, pal, pix = image_block(im)[0][:6]
    blob = bytearray(64)
    table = len(blob)
    blob += b'\0' * IMG_REC
    align(blob)
    pal_off = len(blob)
    blob += pal
    align(blob)
    pix_off = len(blob)
    blob += pix
    struct.pack_into('<HHHHIIHHI', blob, table, tw, th, w, h, pal_off, pix_off, 0, 0xffff, 0)
    align(blob)
    end = len(blob)
    struct.pack_into('<4sIIIIIIIIII', blob, 0, MAGIC, 0, 1, 0, table, end, end, 0, end, 0, 64)
    out_path.write_bytes(blob)
    return {'bytes': len(blob)}


def build_towns(out_path: Path, mst: Path = MST) -> dict:
    """maps/towns.dat: pueblo (F_TOWN_MST Gh92V3Tx) → mapa (q4f9IdMs FileInfo → F_RESOURCE_MAP_MST
    pJ56sAEo «111020100.cpk»).  u32 n + n × (u32 pueblo, u32 mapa)."""
    import json
    res = {}
    for line in (mst / 'F_RESOURCE_MAP_MST.ndjson').read_text(encoding='utf-8').splitlines():
        r = json.loads(line)
        res[r['Nnb20keZ']] = r['pJ56sAEo']
    pairs = []
    for line in (mst / 'F_TOWN_MST.ndjson').read_text(encoding='utf-8').splitlines():
        r = json.loads(line)
        for fid in (r.get('q4f9IdMs') or '').replace(':', ',').split(','):
            name = res.get(fid.strip(), '')
            stem = name[:-4] if name.endswith('.cpk') else ''
            if stem.isdigit():
                pairs.append((int(r['Gh92V3Tx']), int(stem)))
                break
    out_path.write_bytes(struct.pack('<I', len(pairs)) + b''.join(struct.pack('<II', a, b) for a, b in pairs))
    return {'towns': len(pairs)}
