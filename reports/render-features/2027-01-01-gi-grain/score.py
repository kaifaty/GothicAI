"""Read the paired diagnostic outputs in the capture working directory."""
import re
import sys
from pathlib import Path
import numpy as np

weights = np.array([.2126, .7152, .0722], dtype='f')
y, x = np.indices((720, 1280))
peak = (384 <= y) & (y < 416) & (480 <= x) & (x < 512)
band = (352 <= y) & (y < 544)
root = Path(sys.argv[1])

origin = sys.argv[2] == 'origin'
if sys.argv[2] not in ('origin', 'grain'):
    raise ValueError('Specify grain or origin')
log = (root.parent / 'log.txt').read_text(errors='replace')
grain = [int(x) for x in re.findall(r'grain texture (\d+) NW_NATURE_PLANT_03.TGA ', log)]
if not grain:
    raise ValueError('Missing grain texture mapping')
print('shot region count Q noAO full', 'fullNoAO PT probePT first probeFirst probeSky' if origin else
      'noPlanes fullNoAO PT mip0 flip bias sky', 'AO normalY')
for shot in (1, 2, 43, 44, 45, 46, 47, 48):
    def read(mode):
        path = root / f'indirect-{shot}-{mode}.rgba16f'
        data = np.fromfile(path, dtype='<f2').reshape(720, 1280, 4)
        return data[:, :, :3].astype('f')

    values = [read(i) @ weights for i in (*range(1, 10), 11)]
    low, delta, bits = read(10).transpose(2, 0, 1)
    mat, ao, normal = read(12).transpose(2, 0, 1)
    ids = low.astype(int) + (bits.astype(int) // 16) * 2048
    flags = bits.astype(int) % 16
    valid = (ao > 0) | (values[5] > 0)
    if origin:
        valid &= read(4)[:, :, 0] < 20000
        del values[3]
    match = valid & (ids >= 0) & (abs(delta) < 2)
    for label, region in [('peak', peak), ('band', band)]:
        crop = np.isin(ids, grain) & (flags == 8) & (mat.round() == 68)
        for name, mask in [('all', valid), ('grain', match & crop), ('soil', match & (flags == 9) & (mat.round() == 10)),
                           ('foliage', valid & (mat.round() == 68)), ('other', valid & ~match)]:
            m = region & mask
            if m.any():
                print(shot, label+'-'+name, m.sum(), *(f'{a[m].mean():.6f}' for a in (*values,ao,normal)))
