#!/usr/bin/env python3
"""recipes.dat: libros de recetas y recetas para fabricar (Craft), como el servidor del repo.

Uso: python3 build_recipes.py CARPETA_MST recipes.dat
     (CARPETA_MST con F_RECIPE_MST, F_RECIPE_BOOK_MST y F_TEXT_RECIPE_BOOK_NAME de static/mst_decoded y
      static/text_decoded)

Tablas (nombres de token_names.json):
  RecipeBookMst: staFu8U1 id, 8Qt4Ccew recetas (siempre una), 7UR4J2SE precio en la tienda (GameUtils::getItemBuyGil
                 con tipo 60), Z0EN6jSh orden, gJf3zp8a índice del diccionario (bit de UserRecipeBookInfo).
  RecipeMst:     MpNE6gB5 id, gak9Gb3N CraftId (20 objeto, 21 equipo, 22 materia = tipo del resultado),
                 6uIYE15X TargetId, Qy5EvcK1 Possession (cantidad que sale), HS7V6Ww1 Material «tipo:id:cantidad,…»,
                 7UR4J2SE Gil, MHNbK26X subproducto «%,tipo:id:cantidad,…», Z0EN6jSh orden, M5VLKe2F Time (segundos,
                 solo para las ranuras con tiempo), s7AwUk10 SwitchOpen, bJ2nKT7A IsAwake, SKz5q4NQ BaseMaterial.
  Servidor (exvius_actions_shops.craft_exe): por cada fabricación cobra los materiales × cantidad y Gil × cantidad,
  da el resultado (tipo, id, Possession × cantidad) y, por cada una, el subproducto si % = 100 o random(100) < %.

Formato (little endian): 'FRC1', u32 n.º libros
  libro 132 B (ordenado por id): u32 id, u32 receta, u32 precio, u32 orden (bit 31: IsAwake bJ2nKT7A = 1,
    despertar de un equipo: CraftUtil::getMaxCraftPossible da como mucho 1), u32 resultado, u32 cantidad, u32 gil,
    u8 tipo del resultado, u8 n.º materiales, u8 % subproducto, u8 n.º subproductos,
    7 materiales × (u32 id, u16 cantidad, u8 tipo, u8 0), 3 subproductos igual, char nombre[20]
"""
import json
import struct
import sys
from pathlib import Path


def ndjson(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.read_text(encoding='utf-8').splitlines() if line.strip()]


def triples(text: str) -> list[tuple[int, int, int]]:
    out = []
    for t in (text or '').split(','):
        f = t.strip().split(':')
        if len(f) >= 3 and all(x.strip().lstrip('-').isdigit() for x in f[:3]):
            out.append((int(f[0]), int(f[1]), int(f[2])))
    return out


def main() -> int:
    mst, out = Path(sys.argv[1]), Path(sys.argv[2])
    recipes = {r['MpNE6gB5']: r for r in ndjson(mst / 'F_RECIPE_MST.ndjson')}
    names = {}
    for r in ndjson(mst / 'F_TEXT_RECIPE_BOOK_NAME.ndjson'):
        key = r['key'].rsplit('_', 1)[-1]
        names[key] = (r.get('v') or [''])[0]
    rows = []
    for b in ndjson(mst / 'F_RECIPE_BOOK_MST.ndjson'):
        rid = b['8Qt4Ccew'].split(',')[0]
        r = recipes.get(rid)
        if not r:
            continue
        mats = triples(r['HS7V6Ww1'])[:7]
        byp_text = (r.get('MHNbK26X') or '').strip()
        rate, _, rest = byp_text.partition(',')
        byp = triples(rest)[:3] if rate.strip().isdigit() and int(rate) > 0 else []
        name = ''.join(c for c in (names.get(b['staFu8U1']) or '') if ord(c) < 128)
        rec = struct.pack('<IIIIIIIBBBB', int(b['staFu8U1']), int(rid), int(b.get('7UR4J2SE') or 0),
                          (int(r.get('Z0EN6jSh') or 0) & 0x7fffffff) | (0x80000000 if str(r.get('bJ2nKT7A')) == '1' else 0),
                          int(r['6uIYE15X']), int(r.get('Qy5EvcK1') or 1),
                          int(r.get('7UR4J2SE') or 0), int(r['gak9Gb3N']), len(mats),
                          int(rate) if byp else 0, len(byp))
        for k, i, c in mats + [(0, 0, 0)] * (7 - len(mats)):
            rec += struct.pack('<IHBB', i, c, k, 0)
        for k, i, c in byp + [(0, 0, 0)] * (3 - len(byp)):
            rec += struct.pack('<IHBB', i, c, k, 0)
        rec += name.encode('ascii', 'replace')[:19].ljust(20, b'\0')
        assert len(rec) == 132
        rows.append((int(b['staFu8U1']), rec))
    rows.sort()
    out.write_bytes(struct.pack('<4sI', b'FRC1', len(rows)) + b''.join(r for _, r in rows))
    print(len(rows), 'libros de recetas ->', out)
    return 0


if __name__ == '__main__':
    sys.exit(main())
