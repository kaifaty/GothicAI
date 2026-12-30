"""Read the paired AO diagnostics in the parent directory of the captures."""
import csv
from pathlib import Path
import re

import numpy as np

from gap import error, means, read
from isolate import clocks
from scan import ROOM, Y


def shots(folder):
    bench = (folder/'bench.log').read_text(errors='replace')
    names = re.findall(r'^shot (\S+)$', bench, re.M)
    if not bench.rstrip().endswith('done') or len(names) != len(clocks(folder)):
        raise ValueError(folder)
    return names


def layer(folder, index, mode, size=(600, 800)):
    name = f'ao-{index}-{mode}' if mode else f'linear-{index}'
    rgb = np.fromfile(folder/'run'/(name+'.rgba16f'), dtype='<f2').reshape(*size, 4)[:, :, :3]
    if not np.isfinite(rgb).all():
        raise ValueError((folder, name))
    return rgb.astype('f')


def room(out):
    folder = Path('aoC-room-gi')
    old = [Path(f'resp{v}-room-gi') for v in 'AC']
    if shots(folder) != shots(old[0])[:11] or any(clocks(folder) != clocks(f)[:11] for f in old):
        raise ValueError('Check clock and events')
    writer = csv.writer(out, lineterminator='\n')
    writer.writerow(['shot', 'mode', 'region', 'y', 'pt_y', 'y_error_pct', 'rgb_error_pct',
                     'contrast_error_pct', 'within_band_vs_A'])
    for idx, pt_folder, label in [(1, 'redAO-room-pt', 'red'), (11, 'gap-room-pt', 'white')]:
        log = (Path(pt_folder)/'log.txt').read_text(errors='replace')
        if re.findall(r'PT frames (\d+)', log) != ['451', '450'] or log.count('partition event') != 2:
            raise ValueError(f'Expected two separate indirect PT accumulations in {pt_folder}')
        pt = [means(read(Path(pt_folder), i, f'{label}{i}')) for i in (1, 2)]
        ref = {r: (pt[0][r]+pt[1][r])/2 for r in ROOM}
        a, c = [means(layer(f, idx, 0)) for f in old]
        variants = [means(layer(folder, idx, m)) for m in range(6)]
        for r in ROOM:
            band = np.maximum(2, np.maximum(*[abs(error(v, pt[0], r)-error(v, pt[1], r))
                                             for v in (a, c)]))
            for mode, rgb in zip(['A', 'C', *range(6)], [a, c, *variants]):
                err = error(rgb, ref, r)
                values = [rgb[r] @ Y, ref[r] @ Y, *err]
                passed = np.all(err-error(a, ref, r) <= band)
                writer.writerow([idx, mode, r, *(f'{x:.7f}' for x in values), int(passed)])


# Strips on the receiving surface just below the silhouette, selected on the displayed frames.
CONTACTS = {
    'shade-feet': [('left', 540, 423, 38, 12), ('right', 658, 447, 50, 12),
                   ('open', 460, 530, 80, 20)],
    'turn1': [('right', 655, 447, 55, 12)],
    'turn2': [('left', 558, 445, 53, 12), ('boot', 563, 412, 40, 16)],
    'turn3': [('left', 574, 448, 57, 12), ('boot', 570, 405, 59, 20)],
    'turn4': [('left', 567, 448, 53, 12)],
    'table-day': [('mug', 610, 473, 59, 12), ('candle', 235, 350, 60, 10)],
    'cup-day': [('cup', 617, 545, 45, 10), ('candle', 390, 418, 58, 10)],
    'tower-feet': [('left', 535, 448, 52, 12), ('right', 701, 425, 37, 12)],
}


def contacts(out):
    folder = Path('aoC-game-gi')
    names = shots(folder)
    writer = csv.writer(out, lineterminator='\n')
    writer.writerow(['shot', 'strip', 'C_pct', 'world12_pct', 'world6_pct', 'instances_pct',
                     'global12_pct', 'world12_retained_pct', 'world6_retained_pct', 'global12_retained_pct'])
    for name, strips in CONTACTS.items():
        layers = [layer(folder, names.index(name)+1, m, (720, 1280)) @ Y for m in range(6)]
        for label, x, y, w, h in strips:
            lum = np.array([a[y:y+h, x:x+w].mean(dtype='d') for a in layers])
            if lum[-1] <= 0:
                raise ValueError((name, label))
            shade = 100*(1-lum[:-1]/lum[-1])
            keep = ['']*3 if label == 'open' else [f'{100*shade[m]/shade[0]:.4f}' for m in (1, 2, 4)]
            writer.writerow([name, label, *(f'{x:.4f}' for x in shade), *keep])


if __name__ == '__main__':
    with open('radius.csv', 'w', newline='') as output:
        room(output)
    with open('contacts.csv', 'w', newline='') as output:
        contacts(output)
