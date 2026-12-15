"""Compare matched forest/empty frame pairs without modifying the source PNGs."""
import sys
import numpy as np
from PIL import Image
from measure import read_run
from ridge import h, w, y_pred, root, scene

a, b, repeat = sys.argv[1:]
if not a.endswith('-native') or not b.endswith('-game') or not repeat.endswith('-game') or b == repeat:
    raise ValueError('Expected the native and two distinct standalone UE capture tags')
for tag in (a, b):
    for mode in ('empty', 'forest'):
        if read_run(root / 'passes' / f'{tag}-{mode}'):
            raise ValueError('Expected a visual pass')


def read(tag, kind, name):
    path = root / 'passes' / (tag + '-' + kind) / (name + '.png')
    with Image.open(path) as im:
        if im.size != (w, h):
            raise ValueError(f"Unexpected resolution: {path}")
        return np.asarray(im.convert("RGB"), dtype=np.int16)


def luma(data):
    return data @ np.array([.2126, .7152, .0722], dtype=np.float32)


if read_run(root / 'passes' / f'{repeat}-forest'):
    raise ValueError('Expected a repeat visual pass')
medians = [float(np.median(luma(read(tag, 'forest', 'inside')))) for tag in (b, repeat)]
print('First view UE luma medians', *medians)
if abs(medians[0] - medians[1]) > 2:
    raise ValueError('Unstable first UE view after priming')

sky = np.arange(h)[:, None] < y_pred - 3
thresholds = (6, 12, 16, 24, 32)
change = []
for tag in (a, b):
    delta = np.abs(read(tag, 'empty', 'far-100') - read(tag, 'forest', 'far-100')).max(2)
    print(tag, 'maximum background change in upper 280 rows', delta[:280].max())
    if delta[:280].max() >= min(thresholds):
        raise ValueError(f'{tag}: clear sky differs between populated and empty captures')
    change.append(delta)
print('threshold pixels_A pixels_B intersection/union')
for limit in thresholds:
    x, y = [(delta >= limit) & sky for delta in change]
    if not (x.any() and y.any()):
        raise ValueError('Missing canopy mask')
    print(limit, x.sum(), y.sum(), round(float((x & y).sum() / (x | y).sum()), 6))
print('view tag empty_lower_median visible_forest_p10 median p90 below_6_percent')
for name in [v['name'] for v in scene['static_views']] + ['pass0', 'pass60', 'pass']:
    for tag in (a, b):
        floor = luma(read(tag, 'empty', name))[h//2:]
        y = luma(read(tag, 'forest', name))
        print(name, tag, f"{np.median(floor):.2f}", *(f"{p:.2f}" for p in np.percentile(y, [10, 50, 90])),
              f"{100 * (y < 6).mean():.2f}")
