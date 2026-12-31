"""Measure both sides of world/instance contacts. Run alongside radius.py."""
import csv
from pathlib import Path

import numpy as np

from radius import CONTACTS, Y, clocks, layer, read, room, shots

GAME = Path('pairC-game-gi')
ROOM = Path('pairC-room-gi')


def edges(out):
    writer = csv.writer(out, lineterminator='\n')
    writer.writerow(['shot', 'gap', 'edge', 'mode', 'y', 'pt_y', 'signed_error_pct',
                     'edge_center_ratio_error_pct'])
    for idx, folder, label in [(1, 'redAO-room-pt', 'red'), (11, 'gap-room-pt', 'white')]:
        pt = sum(read(Path(folder), i, f'{label}{i}') for i in (1, 2)) * .5 @ Y
        for mode in range(5):
            img = layer(ROOM, idx, mode) @ Y
            for name, top, bottom in [('narrow', 240, 249), ('wide', 270, 292)]:
                center = np.s_[top+2:bottom-2, 275:475]
                for edge, start in [('top', top), ('bottom', bottom-2)]:
                    strip = np.s_[start:start+2, 275:475]
                    a, b = img[strip].mean(dtype='d'), pt[strip].mean(dtype='d')
                    ratio = a/b * pt[center].mean(dtype='d') / img[center].mean(dtype='d')
                    values = a, b, 100*(a/b-1), 100*abs(ratio-1)
                    writer.writerow([idx, name, edge, mode, *(f'{x:.6f}' for x in values)])


def contacts(out):
    names = shots(GAME)
    old = Path('aoC-game-gi')
    if names != shots(old) or clocks(GAME) != clocks(old):
        raise ValueError('Check game frames before reusing support strips')
    writer = csv.writer(out, lineterminator='\n')
    writer.writerow(['shot', 'strip', 'C_pct', 'pair6_pct', 'world6_pct', 'instances_pct',
                     'pair_skip_pct', 'pair6_retained_pct', 'pair_skip_retained_pct'])
    strips = {k: list(v) for k, v in CONTACTS.items()}
    for key, x, y in [('turn2', 567, 442), ('turn3', 593, 446)]:
        strips[key].extend([('sole', x, y-8, 20, 4), ('paving', x, y+2, 20, 4)])
    for name, regions in strips.items():
        images = [layer(GAME, names.index(name)+1, m, (720, 1280)) @ Y for m in range(6)]
        for label, x, y, w, h in regions:
            lum = np.array([a[y:y+h, x:x+w].mean(dtype='d') for a in images])
            if lum[-1] <= 0:
                raise ValueError((name, label))
            shade = 100*(1-lum[:-1]/lum[-1])
            keep = ['']*2 if label == 'open' else [f'{100*shade[m]/shade[0]:.4f}' for m in (1, 4)]
            writer.writerow([name, label, *(f'{x:.4f}' for x in shade), *keep])


if __name__ == '__main__':
    with open('pair-room.csv', 'w', newline='') as output:
        room(output, ROOM)
    with open('pair-edges.csv', 'w', newline='') as output:
        edges(output)
    with open('pair-game.csv', 'w', newline='') as output:
        contacts(output)
