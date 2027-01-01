"""Check packed nearest depth against layer 2 and M within the same frame."""
import csv
from pathlib import Path
import sys

import numpy as np

from radius import clocks, layer, shots


def compare(scene, size, count):
    run = Path(f'packedD-{scene}-gi')
    old = Path(f'cacheD-{scene}-gi')
    names = shots(run)
    if len(names) != count or names != shots(old) or clocks(run) != clocks(old):
        raise ValueError(f'Check {scene} captures and clocks')
    if scene == 'room':
        log = (run/'log.txt').read_text(errors='replace')
        if not any('world standalone:' in line and '132 triangles, 4 chunks,' in line
                   for line in log.splitlines()):
            raise ValueError('Check the red-side room geometry')
    failures = []
    with open(f'packed-{scene}.csv', 'w', newline='') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(['shot', 'packed_2', 'packed_M', '2_M', 'M_K', 'old_M_K',
                         'same_locations', 'peak_vs_M', 'M_C'])
        for idx, name in enumerate(names, 1):
            c, packed, two, m, k = (layer(run, idx, i, size) for i in range(5))
            previous = np.any(layer(old, idx, 3, size) != layer(old, idx, 4, size), axis=2)
            current = np.any(m != k, axis=2)
            pairs = [np.any(a != b, axis=2).sum() for a, b in ((packed, two), (packed, m), (two, m))]
            effect = np.any(m != c, axis=2).sum()
            writer.writerow([name, *pairs, current.sum(), previous.sum(),
                             (current & previous).sum(), np.abs(packed-m).max(), effect])
            if any(pairs) or not effect or not np.array_equal(previous, current):
                failures.append(name)
    if failures:
        raise ValueError(f'Check parity and controls in {failures}')


if __name__ == '__main__':
    sizes = {'room': ((600, 800), 11), 'game': ((720, 1280), 9)}
    compare(sys.argv[1], *sizes[sys.argv[1]])
