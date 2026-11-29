#!/usr/bin/env python3
"""Rehace los .fmp de los pueblos con sus eventos de F_MAP_EXT_RESOURCE_MST (historia y misiones secundarias).

Uso: python3 build_town_events.py CARPETA_MST CARPETA_NPC SALIDA [pueblo ...]

F_MAP_EXT_RESOURCE_MST (Lxj5u3WB 2 = pueblo, 6uIYE15X = TownMst id): cada fila trae una lista de recursos
(Y4PER0gB → F_RESOURCE_MAP_MST; los de tipo `event` son `event/<carpeta>/<n>.cpk` con `<n>_event.bin`) que el
cliente añade al mapa del pueblo como `MapDrawManager::loadAppendData` si eval(a3u6d1re) y no eval(ECcDwp14)
(`""` = falso, `"0"` = verdadero, si no el interruptor).  P. ej. Mitra (1101): `111020101` (descarga "0",
ignorar 10004003) trae la escena de llegada que al terminar pone 10004003, y `111020111..` las misiones
secundarias de la ciudad.  `build_maps.merge_town_ext` mete todos los eventos con esas dos condiciones
delante de las de cada página, así que la PSP los activa o no según los interruptores guardados.
Los paquetes se bajan del release del repo (build_explorations.fetch) a /tmp/townsrc.
"""
import os
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_maps  # noqa: E402
from build_explorations import fetch, members  # noqa: E402
from cpk import Cpk  # noqa: E402

DIALOGUE = build_maps.CONTENT / 'dialogue_en.json'
CACHE = Path(os.environ.get('FFBE_TOWNSRC', '/tmp/townsrc'))


def ndjson(path: Path):
    return [json.loads(line) for line in path.read_text(encoding='utf-8').splitlines() if line.strip()]


def newest(allm: dict, name: str) -> str | None:
    """El paquete con la Ver más alta que acaba en _<name> (hay paquetes repetidos Ver25_/Ver27_…)."""
    ks = [k.split('/')[-1] for k in allm if k.endswith('_' + name)]
    if not ks:
        return None
    return max(ks, key=lambda n: int(n.split('_', 1)[0][3:]) if n.startswith('Ver') else -1)


def main() -> int:
    mst, npc_dir, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    only = {int(t) for t in sys.argv[4:]}
    out.mkdir(parents=True, exist_ok=True)
    CACHE.mkdir(parents=True, exist_ok=True)
    allm = members()
    res = {r['Nnb20keZ']: r for r in ndjson(mst / 'F_RESOURCE_MAP_MST.ndjson')}
    towns = {}
    for r in ndjson(mst / 'F_TOWN_MST.ndjson'):
        for fid in (r.get('q4f9IdMs') or '').replace(':', ',').split(','):
            name = res.get(fid.strip(), {}).get('pJ56sAEo', '')
            if name.endswith('.cpk') and name[:-4].isdigit():
                towns[int(r['Gh92V3Tx'])] = name
                break
    ext = {}
    for r in ndjson(mst / 'F_MAP_EXT_RESOURCE_MST.ndjson'):
        if r['Lxj5u3WB'] == '2':
            ext.setdefault(int(r['6uIYE15X']), []).append(r)
    dlg = build_maps.load_dialogue(DIALOGUE) if DIALOGUE.exists() else None
    npc = build_maps.load_npc_mst(mst / 'F_NPC_MST.ndjson')
    treasures, names = build_maps.load_treasures(), build_maps.load_item_names()
    total_ev = 0
    for town, mapname in sorted(towns.items()):
        if only and town not in only:
            continue
        pkgname = newest(allm, mapname)
        if not pkgname:
            print(f'{town}: falta {mapname}')
            continue
        exts, missing = [], 0
        for row in ext.get(town, []):
            for rid in row['Y4PER0gB'].split(','):
                x = res.get(rid.strip())
                if not x or x['drE35YcF'] != 'event':
                    continue
                pk = newest(allm, x['pJ56sAEo'])
                if not pk:
                    missing += 1
                    continue
                c = Cpk(fetch(pk, CACHE, allm))
                files = {e.path.split('/')[-1]: c.read(e) for e in c.entries}
                exts.append((pk, files, row['a3u6d1re'], row['ECcDwp14']))
        info = build_maps.build(fetch(pkgname, CACHE, allm), out / mapname.replace('.cpk', '.fmp'), dlg, npc,
                                npc_dir, treasures, names, town_ext=exts)
        total_ev += len(exts)
        print(f'{town} {mapname}: {len(exts)} paquetes de eventos ({missing} sin bajar), {info["bytes"]} B')
    print(f'{total_ev} paquetes en total')
    return 0


if __name__ == '__main__':
    sys.exit(main())
