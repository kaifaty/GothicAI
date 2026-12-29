"""Measure matched ambient, lamp and displayed samples from the response captures."""
import csv
from pathlib import Path
import re
import sys

import numpy as np
from PIL import Image

Y = np.array([.2126, .7152, .0722], dtype='f')
ROOM = dict(gap=(220, 192, 160, 7), back=(300, 110, 100, 35), wall=(163, 120, 23, 42),
            wide=(220, 216, 160, 18))
TAVERN = dict(curtain=(422, 150, 40, 130), barrel=(202, 354, 87, 55),
              crate=(510, 364, 108, 88), stone=(345, 184, 55, 96), beam=(75, 64, 61, 35))
HUT = {f'r{i+1}c{j+1}': (j*80, i*80, 80, 80) for i in range(6) for j in range(8)}


def measure(folder):
    log = (folder/'game.log').read_text(errors='replace')
    bench = (folder/'bench.log').read_text(errors='replace')
    shots = re.findall(r'^shot (\S+)$', bench, re.M)
    frames = re.findall(r'lamp: shot (\d+) frame (\d+) time (\d+)', log)
    sizes = re.findall(r'linear: linear-\d+.rgba16f (\d+)x(\d+)', log)
    if not bench.rstrip().endswith('done') or not shots or len(shots) != len(frames) or len(sizes) != len(shots):
        raise ValueError(f'Incomplete capture in {folder}')
    if set(sizes) != {('800', '600')}:
        raise ValueError(sizes)
    regions = {'start': ROOM, 'noon': HUT, 'sky0': HUT, 'base': TAVERN, 'spell': TAVERN}[shots[0]]
    previous = 0
    for k, (name, (idx, frame, time)) in enumerate(zip(shots, frames), 1):
        if k != int(idx) or int(frame) <= previous:
            raise ValueError((folder, idx, frame))
        previous = int(frame)
        channels = []
        for prefix in ('linear', 'direct'):
            path = folder/'run'/f'{prefix}-{idx}.rgba16f'
            rgb = np.fromfile(path, dtype='<f2').reshape(600, 800, 4)[:, :, :3].astype('f')
            if not np.isfinite(rgb).all():
                raise ValueError(path)
            channels.append(rgb @ Y)
        with Image.open(folder/f'{name}.png') as image:
            if image.size != (800, 600):
                raise ValueError(image.size)
            channels.append(np.asarray(image.convert('RGB')) @ Y)
        for region, rect in regions.items():
            x, y, w, h = [round(v*1.25) for v in rect]
            yield (folder.name, name, frame, time, region,
                   *(f'{a[y:y+h, x:x+w].mean():.8f}' for a in channels))


if __name__ == '__main__':
    writer = csv.writer(sys.stdout, lineterminator='\n')
    writer.writerow(['run', 'shot', 'frame', 'world_ms', 'region', 'ambient', 'lamp', 'display_255'])
    for path in sys.argv[1:]:
        writer.writerows(measure(Path(path)))
