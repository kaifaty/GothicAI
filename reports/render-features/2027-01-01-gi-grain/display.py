"""Compare GI captures with the archived survey PT screenshots."""
from pathlib import Path
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / '2027-01-01-gi-scenes'))
from compare import Y, cells, read

base, candidate, pt = map(Path, sys.argv[1:])
names, shots = read(base)
excluded = set()
for root in candidate, pt:
    other, log = read(root)
    if names != other:
        raise ValueError('Different shots')
    for i, (a, b) in enumerate(zip(shots, log)):
        if a[:3] + a[4:] != b[:3] + b[4:]:
            excluded.add(i - i % 2)
            print('Excluded pair', names[i - i % 2], root.name)


def pair(root, i):
    return np.stack([cells(np.asarray(Image.open(root / (name + '.png')).convert('RGB'), dtype='f') @ Y)
                     for name in names[i:i + 2]])


print('view baseMAE newMAE basePeak newPeak baseLarge newLarge maxChange')
for i in range(0, len(names), 2):
    if i in excluded:
        continue
    a, b, p = [pair(root, i) for root in (base, candidate, pt)]
    old, new = [(v - p).mean(axis=0) for v in (a, b)]
    large = []
    for v, diff in ((a, old), (b, new)):
        noise = abs(v[0] - v[1]) + abs(p[0] - p[1])
        large.append(((abs(diff) >= 10) & (abs(diff) > 3 * noise)).sum())
    print(names[i], *(f'{x:.5f}' for x in (abs(old).mean(), abs(new).mean(), old[12, 15], new[12, 15])),
          *large, f'{abs(new - old).max():.5f}')
