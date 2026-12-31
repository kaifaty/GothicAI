"""Compare the two mode 4 implementations within each diagnostic frame."""
import csv
from pathlib import Path
import sys

import numpy as np

from radius import CONTACTS, clocks, layer, shots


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
    strips = {k: list(v) for k, v in CONTACTS.items()} if scene == 'game' else {}
    for key, x, y in [('turn2', 567, 442), ('turn3', 593, 446)]:
        if key in strips:
            strips[key].extend([('sole', x, y-8, 20, 4), ('paving', x, y+2, 20, 4)])
    failures = []
    with open(f'cache-{scene}.csv', 'w', newline='') as output:
        writer = csv.writer(output, lineterminator='\n')
        writer.writerow(['scene', 'shot', 'changed_vs_M', 'max_rgb_delta', 'changed_vs_C',
                         'peak_x', 'peak_y', 'strips', 'strip_pixels_changed'])
        active = False
        for index, name in enumerate(names, 1):
            control = layer(run, index, 3, size)
            cached = layer(run, index, 4, size)
            baseline = layer(run, index, 0, size)
            changed = np.any(cached != control, axis=2).sum()
            effect = np.any(control != baseline, axis=2).sum()
            active |= bool(effect)
            delta = np.abs(cached-control).max(axis=2)
            y, x = np.unravel_index(delta.argmax(), size) if changed else ('', '')
            regions = strips.get(name, [])
            mask = np.zeros(size, dtype=bool)
            for _, left, top, width, height in regions:
                mask[top:top+height, left:left+width] = True
            writer.writerow([scene, name, changed, delta.max(), effect, x, y,
                             len(regions), np.count_nonzero(delta[mask])])
            if changed:
                failures.append(name)
        if not active:
            raise ValueError(f'No difference from C in {scene}')
    if failures:
        raise ValueError(f'RGB mismatch in {failures}')


if __name__ == '__main__':
    sizes = {'room': ((600, 800), 11), 'game': ((720, 1280), 9)}
    compare(sys.argv[1], *sizes[sys.argv[1]])
