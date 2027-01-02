"""Measure the same strips as the probe contact experiment."""
import re
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / '2026-12-29-gi-response'))
from radius import CONTACTS, Y

base, plant = map(Path, sys.argv[1:])


def frames(folder, bits):
    log = (folder / 'log.txt').read_text(errors='replace')
    bench = (folder / 'bench.log').read_text(errors='replace')
    names = re.findall(r'^shot (\S+)$', bench, re.M)
    pairs = re.findall(r'^pair .*$', log, re.M)
    if (f'ssao: study bits = {bits} ' not in log or 'gi ambient half res = on' not in log
            or len(names) != 9 or len(pairs) != 9 or not bench.rstrip().endswith('done')):
        raise ValueError(folder)
    return names, pairs


names, pairs = frames(base, 0)
if frames(plant, 4) != (names, pairs):
    raise ValueError('Different shots or camera states')

strips = {k: list(v) for k, v in CONTACTS.items()}
for key, x, y in [('turn2', 567, 442), ('turn3', 593, 446)]:
    strips[key].extend([('sole', x, y-8, 20, 4), ('paving', x, y+2, 20, 4)])

print('shot strip basePercent plantPercent retainedPercent offDriftPercent maxFactorChange')
for name, areas in strips.items():
    def read(folder, mode):
        file = folder / 'run' / f'indirect-{names.index(name)+1}-{mode}.rgba16f'
        return np.fromfile(file, dtype='<f2').reshape(720, 1280, 4)[:, :, :3].astype('f')

    a, b = read(base, 12), read(plant, 12)
    if not np.array_equal(a[:, :, 0], b[:, :, 0]):
        raise ValueError((name, 'Different receivers'))
    delta = abs(a[:, :, 1] - b[:, :, 1])
    images = [read(folder, mode) @ Y for folder in (base, plant) for mode in (1, 2)]
    for label, x, y, w, h in areas:
        strip = np.s_[y:y+h, x:x+w]
        lum = np.array([image[strip].mean(dtype='d') for image in images])
        if not np.isfinite(lum).all() or min(lum[1::2]) <= 0:
            raise ValueError((name, label))
        old, new = 100 * (1 - lum[::2] / lum[1::2])
        keep = '-' if label == 'open' else f'{100*new/old:.4f}'
        drift = 100 * (lum[3] / lum[1] - 1)
        print(name, label, f'{old:.4f}', f'{new:.4f}', keep, f'{drift:.5f}', f'{delta[strip].max():.6f}')
