"""Check the packed surface class against the original signed-zero captures."""
import csv
from pathlib import Path

import numpy as np

from radius import Y, clocks, layer, shots


def compare(out):
    writer = csv.writer(out, lineterminator='\n')
    writer.writerow(['scene', 'shot', 'mode', 'rgb_pixels_changed', 'max_rgb_delta',
                     'previous_mean_abs_y_delta'])
    for scene, size in [('room', (600, 800)), ('game', (720, 1280))]:
        folder = Path(f'maskD-{scene}-gi')
        old = Path(f'pairC-{scene}-gi')
        names = shots(folder)
        if names != shots(old) or clocks(folder) != clocks(old):
            raise ValueError(f'Check {scene} camera and clocks')
        for idx, name in enumerate(names, 1):
            for mode, control in [(1, 2), (4, 3)]:
                current = layer(folder, idx, mode, size)
                original = layer(folder, idx, control, size)
                previous = layer(old, idx, mode, size)
                delta = np.abs(current-original)
                mae = np.abs((current-previous) @ Y).mean(dtype='d')
                writer.writerow([scene, name, mode, int(np.any(delta != 0, axis=2).sum()),
                                 f'{delta.max():.8f}', f'{mae:.9f}'])


if __name__ == '__main__':
    with open('mask.csv', 'w', newline='') as output:
        compare(output)
