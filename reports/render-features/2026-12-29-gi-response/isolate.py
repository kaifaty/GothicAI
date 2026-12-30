"""Run in the parent directory of the room captures. See README for the capture order."""
import csv
from pathlib import Path
import re
import sys

import numpy as np

from gap import error, means, read
from scan import ROOM, Y


def clocks(folder):
    log = (folder/'log.txt').read_text(errors='replace')
    return [tuple(map(int, row)) for row in re.findall(r'lamp: shot (\d+) frame (\d+) time (\d+)', log)]


def image(path):
    rgb = np.fromfile(path, dtype='<f2').reshape(600, 800, 4)[:, :, :3]
    if not np.isfinite(rgb).all():
        raise ValueError(path)
    return rgb.astype('f')


def compare(output):
    folder = Path('isoC-room-gi')
    old = [Path(f'resp{v}-room-gi') for v in 'AC']
    frames = clocks(folder)
    if len(frames) != 12 or any(clocks(f)[:11] != frames[:11] for f in old):
        raise ValueError('Check lamp events and frame alignment')
    print(frames[0], frames[10], frames[11], file=sys.stderr)
    read(folder, 11, 'moved9')
    a, c = [means(read(f, 11, 'moved9')) for f in old]
    pt = [means(read(Path('gap-room-pt'), i, f'white{i}')) for i in (1, 2)]
    ref = {r: (pt[0][r]+pt[1][r])/2 for r in ROOM}
    bands = {r: np.maximum(2, np.maximum(*[abs(error(v, pt[0], r)-error(v, pt[1], r))
                                          for v in (a, c)])) for r in ROOM}
    writer = csv.writer(output, lineterminator='\n')
    writer.writerow(['shot', 'mode', 'region', 'r', 'g', 'b', 'y', 'ratio_to_back',
                     'y_error_pct', 'rgb_error_pct', 'contrast_error_pct', 'within_band_vs_A'])
    for shot in (1, 11, 12):
        normal = image(folder/'run'/f'linear-{shot}.rgba16f')
        for mode in range(16):
            img = image(folder/'run'/f'shelf-{shot}-{mode}.rgba16f')
            if mode == 0 and not np.array_equal(img, normal):
                raise ValueError(f'C replay differs at shot {shot}')
            gap = img[240:249, 275:475]
            if mode % 4 == 0:
                control = gap.copy()
            elif mode % 4 in (2, 3):
                changed = np.any(gap != control, axis=2).sum()
                print(f'shot {shot} mode {mode}: {changed} changed gap pixels', file=sys.stderr)
            rgb = means(img)
            for region in ROOM:
                y = rgb[region] @ Y
                values = [*rgb[region], y, y/(rgb['back'] @ Y)]
                passed = ''
                if shot != 1:
                    err = error(rgb, ref, region)
                    values.extend(err)
                    passed = int(np.all(err-error(a, ref, region) <= bands[region]))
                row = [f'{v:.8f}' for v in values]
                writer.writerow([shot, mode, region, *row, *(['']*3 if shot == 1 else []), passed])


if __name__ == '__main__':
    with open('isolate.csv', 'w', newline='') as out:
        compare(out)
