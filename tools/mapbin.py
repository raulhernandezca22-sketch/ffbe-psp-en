"""Parser de map.bin (mapas recorribles de FFBE).

Formato obtenido del cargador real de libgame.so (función en 0x1faad08,
mal etiquetada como MapDrawManager::loadBattleBgImageList), de
MapEventData::read (0x1fc5290) y del constructor MapEventPage (0x1fc7890).
Todo es big-endian (ByteArray).  Strings: u16 longitud + bytes.
ByteArray anidado (script de evento): u32 longitud + bytes.
"""
import struct
import sys


class BA:
    def __init__(self, data):
        self.d = data
        self.p = 0

    def i(self):
        v = struct.unpack_from('>i', self.d, self.p)[0]
        self.p += 4
        return v

    def h(self):
        v = struct.unpack_from('>h', self.d, self.p)[0]
        self.p += 2
        return v

    def b(self):
        v = self.d[self.p]          # readByte es sin signo (ldrb)
        self.p += 1
        return v

    def s(self):
        n = struct.unpack_from('>H', self.d, self.p)[0]
        self.p += 2
        v = self.d[self.p:self.p + n]
        self.p += n
        return v.decode('utf-8', 'replace')

    def blob(self):
        n = self.i()
        v = self.d[self.p:self.p + n]
        self.p += n
        return v


def read_page(ba, ev_type, ver):
    pg = {}
    pg['gfx'] = ba.b()
    if pg['gfx'] >= 1:
        if ev_type == 1:
            pg['npc'] = ba.i()
        elif ev_type == 0x1f:
            pg['res'] = ba.i()
            pg['res_name'] = ba.s()
            pg['res_b'] = ba.b()
        else:
            pg['img'] = ba.h()
        pg['img_x'] = ba.h()
        pg['img_y'] = ba.h()
        pg['anim'] = [ba.b() for _ in range(5)]   # setting, pattern, frame, layer?, dir?
        pg['flags'] = [ba.b() != 0, ba.b() != 0]
        if ver >= 0x40a:
            pg['flags'].append(ba.b() != 0)
        if ver >= 0x415:
            pg['flags'].append(ba.b() != 0)
    pg['hit'] = ba.b() != 0
    pg['b'] = [ba.b(), ba.b(), ba.b()]            # 0x74 0x78 0x7c (inicio/disparo)
    pg['conds'] = [(ba.i(), ba.b() != 0) for _ in range(ba.b())]
    pg['shorts'] = [ba.h() for _ in range(ba.b())]
    pg['script'] = ba.blob()
    return pg


def read_event(ba, ver):
    ev = {}
    ev['id'] = ba.i() if ver >= 0x400 else ba.h()
    ev['type'] = ba.b()
    ev['x'] = ba.i()
    ev['y'] = ba.i()
    ev['s'] = [ba.h() for _ in range(7)]          # dispW, dispH, ...
    if ver >= 0x416:
        ev['b2'] = [ba.b(), ba.b()]
    ev['pages'] = [read_page(ba, ev['type'], ver) for _ in range(ba.b())]
    return ev


def parse(data, want=None):
    ba = BA(data)
    out = {}
    ba.i()                                        # tamaño
    ver = out['version'] = ba.i()
    out['hdr'] = [ba.i(), ba.i(), ba.i()]
    if ver >= 0x3fe:
        out['hdr'].append(ba.i())
    out['hdr'].append(ba.i())
    out['images'] = [(ba.h(), ba.s()) for _ in range(ba.i())]
    out['layer_ids'] = []
    if ver > 0x3f6:
        out['layer_ids'] = [ba.i() for _ in range(ba.h())]
    img_ids = [i for i, _ in out['images']]

    def img_index(iid):
        return img_ids.index(iid) if iid in img_ids else -1

    maps = []
    for _ in range(ba.h()):
        if ba.p + 6 > len(data):       # Ver39_112020300 declara 32 submapas y trae 31
            break
        start = ba.p
        size = ba.i()
        mid = ba.h()
        if want is not None and mid != want:
            ba.p = start + size
            continue
        m = {'id': mid}
        m['name_id'] = ba.i()
        w = m['w'] = ba.h()
        h = m['h'] = ba.h()
        m['type'] = ba.b()
        n = w * h
        layers = []
        for _ in range(4):
            on = ba.b()
            if on:
                layers.append([(img_index(ba.h()), ba.h()) for _ in range(n)])
            else:
                layers.append(None)
        m['layers'] = layers
        m['base'] = None
        if ver >= 0x409:
            m['base'] = [(img_index(ba.h()), ba.h()) for _ in range(n)]
        m['hit'] = [ba.b() != 0 for _ in range(n)]
        m['encount'] = [ba.b() for _ in range(n)] if ver >= 0x3f7 else [0] * n
        m['chip_type'] = []
        if ver >= 0x3fb:
            m['chip_type'] = [(ba.i(), ba.i(), ba.b()) for _ in range(ba.i())]
        m['foot'] = []
        if ver >= 0x410:
            m['foot'] = [(ba.i(), ba.i(), ba.b()) for _ in range(ba.i())]
        objs = []
        for _ in range(ba.h()):
            o = {'x': ba.i(), 'y': ba.i(), 'w': ba.h(), 'h': ba.h()}
            o['hit'] = ba.b() != 0
            o['disp'] = ba.b() != 0
            if o['disp']:
                o['img_id'] = ba.h()
                o['img'] = img_index(o['img_id'])
                o['img_x'] = ba.h()
                o['img_y'] = ba.h()
                o['anim_set'] = ba.b()
                o['anim_pat'] = ba.b()
                o['anim_frame'] = ba.b()
                o['layer'] = ba.b()
                o['rev'] = ba.b() != 0
                o['scale'] = ba.h() / 100.0
                if o['hit']:
                    o['hit_rect'] = (ba.h(), ba.h(), ba.h(), ba.h())
            objs.append(o)
        m['objects'] = objs
        m['events'] = [read_event(ba, ver) for _ in range(ba.h())]
        m['end'] = ba.p
        m['block_end'] = start + size
        maps.append(m)
        ba.p = start + size
    out['maps'] = maps
    out['end'] = ba.p
    return out


if __name__ == '__main__':
    d = open(sys.argv[1], 'rb').read()
    r = parse(d)
    print('version', hex(r['version']), 'hdr', r['hdr'], 'fin', r['end'], '/', len(d))
    print('imagenes', r['images'])
    print('capas', r['layer_ids'])
    for m in r['maps']:
        print('mapa', m['id'], 'nombre', m['name_id'], m['w'], 'x', m['h'], 'tipo', m['type'],
              'leido', m['end'], 'bloque', m['block_end'])
        print('  capas activas', [l is not None for l in m['layers']],
              'colision', sum(m['hit']), 'encuentro', sorted(set(m['encount'])))
        print('  chip_type', len(m['chip_type']), 'huellas', len(m['foot']),
              'objetos', len(m['objects']), 'eventos', len(m['events']))
        for e in m['events']:
            print('   ev', e['id'], 'tipo', e['type'], (e['x'], e['y']), e['s'], e.get('b2'),
                  [(p['gfx'], p.get('npc', p.get('img')), len(p['conds']), len(p['script']))
                   for p in e['pages']])


def parse_append(data):
    """Datos de piso de una misión (event/floor/*_event.bin), `MapDrawManager::loadAppendData` (0x1fabb40).

    Cabecera como map.bin; por submapa: int tamaño, short id; si versión ≥ 0x3f7: int ancho, int filas y
    un byte por baldosa = EncountFieldIndex (sustituye al del mapa); short n.º de eventos (`MapEventData::read`,
    se añaden al submapa con `MapData::addEvent`)."""
    ba = BA(data)
    out = {}
    ba.i()
    ver = out['version'] = ba.i()
    if ver >= 0x3f1:
        out['hdr'] = [ba.i(), ba.i(), ba.i()]
        if ver >= 0x3fe:
            out['hdr'].append(ba.i())
    out['images'] = [(ba.h(), ba.s()) for _ in range(ba.i())]
    maps = []
    for _ in range(ba.h()):
        if ba.p + 6 > len(data):
            break
        start = ba.p
        size = ba.i()
        m = {'id': ba.h(), 'encount': None}
        if ver >= 0x3f7:
            w = ba.i()
            rows = ba.i()
            m['enc_w'] = w
            m['encount'] = [ba.b() for _ in range(w * max(rows, 0))]
        m['events'] = [read_event(ba, ver) for _ in range(ba.h())]
        m['end'] = ba.p
        m['block_end'] = start + size
        maps.append(m)
    out['maps'] = maps
    return out
