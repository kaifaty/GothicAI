"""Summarize paired receiver/probe shots on the survey band."""
import re
import sys
from pathlib import Path

import numpy as np

root = Path(sys.argv[1])
if sys.argv[2:] not in (['fraction'], ['cm'], ['align']):
    raise ValueError('Specify fraction, cm or align')
aligned = sys.argv[2] == 'align'
fixed = sys.argv[2] == 'cm'
log = (root.parent / 'log.txt').read_text(errors='replace')
crop = [int(x) for x in re.findall(r'grain texture (\d+) NW_NATURE_PLANT_03\.TGA ', log)]
if 'gi ambient half res = on' not in log:
    raise ValueError('Half-resolution GI required')
if not crop:
    raise ValueError('Missing crop mapping')
y, x = np.indices((192, 1280))
peak = (y >= 32) & (y < 64) & (x >= 480) & (x < 512)
weights = np.array([.2126, .7152, .0722], dtype='f')
if aligned:
    print('shot region total supported half pt aligned largerOffset probe nearPT nearAligned')
    print('samples shot region origin valid sameNear planeNear triangle plane within2')
elif fixed:
    print('shot region total supported pt cm1 cm2 cm4 nearPT nearProbe')
    print('samples shot region origin within0.5 within2 within5 foliage opaque classChange')
else:
    print('shot region total supported half full fullNoAO pt quarter halfWay probe first firstProbe '
          'ceiling ceilingNoAO near tangent corners bad step above excess')
    print('rays shot region percent bucket distance sun lost gained miss')
print('missing shot region half full fullNoAO pt')
for shot in (1, 2, 43, 44, 45, 46, 47, 48):
    def read(mode):
        raw = np.fromfile(root / f'indirect-{shot}-{mode}.rgba16f', dtype='<f2')
        band = raw.reshape(720, 1280, 4)[352:544, :, :3].astype('f')
        if not np.isfinite(band).all():
            raise ValueError((shot, mode))
        return band

    low, delta, bits = read(10).transpose(2, 0, 1)
    ids = low.astype(int) + (bits.astype(int) // 16) * 2048
    flags = bits.astype(int) % 16
    tag = read(12)[:, :, 0].round()
    corners, bad, step = read(24).transpose(2, 0, 1)
    selected = (read(4)[:, :, 0] < 20000) & (corners > 0)
    match = (ids >= 0) & (abs(delta) < 2)
    grain = (tag == 68) & (flags == 8) & np.isin(ids, crop)
    soil = (flags == 9) & (tag == 10) & match
    values = [read(i) @ weights for i in (1, 3, 5, 6, 7, 8, 9, 19, 20, 18, 23, 21, 22)]
    pt, cap = values[3], values[9]
    metrics = [*values, corners, bad, step, pt > cap, np.maximum(pt - cap, 0)]
    changes = [np.dstack((read(a), read(b))) for a, b in ((11, 15), (13, 16), (14, 17))]
    for stats in changes:
        counts = stats[selected] * 32
        if not np.array_equal(counts, counts.round()):
            raise ValueError((shot, 'Invalid ray counts'))
    regions = {'peak': peak, 'band': tag == 68, 'soil': soil, 'grain': grain & match,
               'tile': peak & grain & match, 'loose': (tag == 68) & ~(grain & match)}
    if shot <= 2:
        regions = {'interior': tag > 0}
    for name, region in regions.items():
        m = region & selected
        if not m.any():
            continue
        columns = values[3:9] if fixed else metrics
        if aligned:
            columns = [values[0], *values[3:9]]
        print(shot, name, region.sum(), m.sum(), *(f'{a[m].mean():.6f}' for a in columns))
        locations = ('receiver', 'cm4', 'probe') if fixed else (25, 50, 100)
        if aligned:
            locations = ('receiver', 'aligned', 'probe')
        for location, stats in zip(locations, changes):
            print('samples' if fixed or aligned else 'rays', shot, name, location,
                  *(f'{v:.6f}' for v in stats[m].mean(axis=0, dtype='d')))
        if (region & ~selected).any():
            print('missing', shot, name, *(f'{a[region & ~selected].mean():.6f}' for a in values[:4]))
