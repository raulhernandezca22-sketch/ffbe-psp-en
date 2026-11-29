"""Recortes de un atlas de cocos2d (.plist formato 2/3): frame, rotated, offset, sourceSize -> imagen con su tamaño
original (sourceSize), la parte recortada colocada según offset/sourceColorRect."""
import re

from PIL import Image


def _nums(s):
    return [int(float(v)) for v in re.findall(r'-?\d+(?:\.\d+)?', s)]


def frames(plist_text):
    out = {}
    for m in re.finditer(r'<key>([^<]+\.png)</key>\s*<dict>(.*?)</dict>', plist_text, re.S):
        body = m.group(2)
        kv = dict(re.findall(r'<key>(\w+)</key>\s*<(?:string>([^<]*)</string|(true|false)/)>', body) and
                  [(k, v or b) for k, v, b in re.findall(r'<key>(\w+)</key>\s*(?:<string>([^<]*)</string>|<(true|false)/>)', body)])
        out[m.group(1)] = kv
    return out


def sprite(atlas, kv):
    x, y, w, h = _nums(kv.get('frame') or kv.get('textureRect'))
    rot = (kv.get('rotated') or kv.get('textureRotated')) == 'true'
    if rot:
        img = atlas.crop((x, y, x + h, y + w)).rotate(90, expand=True)
    else:
        img = atlas.crop((x, y, x + w, y + h))
    sw, sh = _nums(kv.get('sourceSize') or kv.get('spriteSourceSize'))
    scr = kv.get('sourceColorRect')
    if scr:
        ox, oy = _nums(scr)[:2]
    else:
        offx, offy = _nums(kv.get('offset') or kv.get('spriteOffset') or '{0,0}')
        ox, oy = (sw - w) // 2 + offx, (sh - h) // 2 - offy
    full = Image.new('RGBA', (sw, sh), (0, 0, 0, 0))
    full.paste(img, (ox, oy))
    return full
