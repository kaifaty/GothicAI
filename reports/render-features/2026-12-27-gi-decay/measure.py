"""Measure linear room lighting in the diagnostic screenshot directories."""
import csv
from pathlib import Path
import re
import sys

import numpy as np


REGIONS = {
    'short': (220, 192, 160, 7),
    'wide': (220, 216, 160, 18),
    'back': (300, 110, 100, 35),
    'seam': (355, 84, 20, 6),
    'near': (388, 84, 18, 6),
    'above': (220, 173, 160, 5),
    'underside': (220, 187, 120, 2),
    'top': (220, 261, 120, 2),
    'wall': (163, 120, 23, 42),
}
Y = np.array([.2126, .7152, .0722])


def read(path):
    frame = np.fromfile(path, dtype='<f2').reshape(480, 640, 4)[:, :, :3]
    if not np.isfinite(frame).all():
        raise ValueError(path)
    return frame


def process(folder):
    log = (folder/'game.log').read_text(errors='replace')
    assert '[bench] done' in log and '[bench] drawable 640x480' in log
    frames = [int(f) for f in re.findall(r'lamp: shot \d+ frame (\d+)', log)]
    shots = sorted(folder.glob('linear-*.rgba16f'), key=lambda p: int(p.stem.split('-')[1]))
    assert shots and (not frames or len(frames) == len(shots))
    for index, file in enumerate(shots, 1):
        ambient = read(file)
        direct = read(folder/f'direct-{index}.rgba16f') if frames else None
        for region, (x, y, w, h) in REGIONS.items():
            rect = np.s_[y:y+h, x:x+w]
            rgb = ambient[rect].astype(float).mean((0, 1))
            lamp = direct[rect].astype(float).mean((0, 1)) @ Y if frames else None
            yield [folder.name, index, frames[index-1] if frames else '', region,
                   *(f'{c:.8f}' for c in (*rgb, rgb @ Y)), f'{lamp:.8f}' if frames else '']


if __name__ == '__main__':
    writer = csv.writer(sys.stdout, lineterminator='\n')
    writer.writerow(['run', 'shot', 'gi_frame', 'region', 'r', 'g', 'b', 'Y', 'direct_Y'])
    for name in sys.argv[1:]:
        writer.writerows(process(Path(name)))
