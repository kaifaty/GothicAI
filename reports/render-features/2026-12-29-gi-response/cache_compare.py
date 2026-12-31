"""Compare the two mode 4 implementations within each diagnostic frame."""
import csv
from pathlib import Path
import sys

import numpy as np

from radius import clocks, layer, shots


def compare(scene, size, count):
    run = Path(f'cacheD-{scene}-gi')
    reference = Path(f'maskD-{scene}-gi')
    if scene == "room":
        log = (run/"log.txt").read_text(errors="replace")
        if not any("world standalone:" in line and "132 triangles, 4 chunks," in line
                   for line in log.splitlines()):
            raise ValueError("Check the red-side room geometry")
    names = shots(run)
    if len(names) != count or names != shots(reference) or clocks(run) != clocks(reference):
        raise ValueError(f'Check {scene} captures and clocks')
    with open(f'cache-{scene}.csv', 'w', newline='') as output:
        writer = csv.writer(output, lineterminator='\n')
        writer.writerow(['scene', 'shot', 'changed_vs_M', 'max_rgb_delta', 'changed_vs_C'])
        active = False
        for index, name in enumerate(names, 1):
            control = layer(run, index, 3, size)
            cached = layer(run, index, 4, size)
            baseline = layer(run, index, 0, size)
            changed = np.any(cached != control, axis=2).sum()
            effect = np.any(control != baseline, axis=2).sum()
            active |= bool(effect)
            writer.writerow([scene, name, changed, np.abs(cached-control).max(), effect])
            if changed:
                raise ValueError((scene, name, changed))
        if not active:
            raise ValueError(f'No difference from C in {scene}')


if __name__ == '__main__':
    sizes = {'room': ((600, 800), 11), 'game': ((720, 1280), 9)}
    compare(sys.argv[1], *sizes[sys.argv[1]])
