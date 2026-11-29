#!/usr/bin/env python3
"""Compara, cuadro por cuadro, lo que dibuja el .fbu contra la fuente original a la misma escala."""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from preview import frames_from_fbu, frames_from_source, render  # noqa: E402

source, fbu_dir, unit_id, scale = Path(sys.argv[1]), Path(sys.argv[2]), int(sys.argv[3]), float(sys.argv[4])
worst = 0.0
for anim in ('idle', 'atk'):
    a, da, ba = frames_from_fbu(fbu_dir / f'{unit_id}.fbu', anim)
    b, db, bb = frames_from_source(source, unit_id, anim, scale)
    assert da == db, 'delays distintos'
    box = (min(ba[0], bb[0]), min(ba[1], bb[1]), max(ba[2], bb[2]), max(ba[3], bb[3]))
    size = (int(box[2] - box[0]) + 80, int(box[3] - box[1]) + 80)
    origin = (40 - box[0], 40 - box[1])
    for i, (x, y) in enumerate(zip(render(a, size, origin, True, 1), render(b, size, origin, True, 1))):
        diff = np.abs(np.asarray(x, np.int16) - np.asarray(y, np.int16))
        mean, peak = diff.mean(), np.percentile(diff, 99.9)
        worst = max(worst, mean)
        print(f'{anim} cuadro {i}: diferencia media {mean:.3f}/255, p99.9 {peak:.0f}')
print('OK' if worst < 1.0 else 'DIFERENCIA ALTA')
