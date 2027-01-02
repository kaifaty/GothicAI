"""Group the cm capture by signed camera-ray error in centimetres."""
import re
import sys
from pathlib import Path

import numpy as np

root = Path(sys.argv[1])
log = (root.parent / 'log.txt').read_text(errors='replace')
crop = [int(x) for x in re.findall(r'grain texture (\d+) NW_NATURE_PLANT_03\.TGA ', log)]
if not crop:
    raise ValueError('Missing crop mapping')
weights = np.array([.2126, .7152, .0722], dtype='f')
y, x = np.indices((192, 1280))
peak = (y >= 32) & (y < 64) & (x >= 480) & (x < 512)
edges = [-2, -1, -.5, -.1, 0, .1, .5, 1, 2]
print('shot area from to n half pt cm1 cm4 nearPT within2')
for shot in range(43, 49):
    def read(mode):
        data = np.fromfile(root / f'indirect-{shot}-{mode}.rgba16f', dtype='<f2')
        return data.reshape(720, 1280, 4)[352:544, :, :3].astype('f')

    low, delta, bits = read(10).transpose(2, 0, 1)
    ids = low.astype(int) + (bits.astype(int) // 16) * 2048
    grain = (read(12)[:, :, 0].round() == 68) & (bits % 16 == 8) & np.isin(ids, crop)
    values = [read(i) @ weights for i in (1, 6, 7, 9, 19)] + [read(11)[:, :, 1]]
    for name, mask in [('band', grain), ('tile', grain & peak)]:
        for a, b in zip(edges, edges[1:]):
            m = mask & (delta >= a) & (delta < b) & (abs(delta) < 2)
            if m.any():
                print(shot, name, a, b, m.sum(), *(f'{v[m].mean():.6f}' for v in values))
