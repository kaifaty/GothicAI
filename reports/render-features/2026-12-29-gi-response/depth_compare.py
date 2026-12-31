"""Measure four depth and surface-class combinations in the same game frames."""
import csv
from pathlib import Path

import numpy as np

from radius import clocks, layer, shots


def compare(output):
    run = Path('depthD-game-gi')
    old = Path('cacheD-game-gi')
    names = shots(run)
    if len(names) != 9 or names != shots(old) or clocks(run) != clocks(old):
        raise ValueError('Check camera and clocks against the cache study')
    writer = csv.writer(output, lineterminator='\n')
    writer.writerow(['shot', 'M_K', 'M_K_previous', 'same_locations', 'M_K_peak',
                     'M_2', 'K_1', 'M_1', 'K_2', '1_2', 'M_C'])
    for idx, name in enumerate(names, 1):
        def read(mode, folder=run):
            return layer(folder, idx, mode, (720, 1280))

        def changed(a, b):
            return np.any(a != b, axis=2)

        c, one, two, m, k = (read(i) for i in range(5))
        now = changed(m, k)
        before = changed(read(3, old), read(4, old))
        writer.writerow([name, now.sum(), before.sum(), (now & before).sum(),
                         np.abs(m-k).max(), changed(m, two).sum(), changed(k, one).sum(),
                         changed(m, one).sum(), changed(k, two).sum(),
                         changed(one, two).sum(), changed(m, c).sum()])


if __name__ == '__main__':
    with open('depth-game.csv', 'w', newline='') as stream:
        compare(stream)
