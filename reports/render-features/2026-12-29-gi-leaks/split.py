"""Split the shelf and wheel masks of the game views into objects, walls and their neighbours (#3366)."""
import csv
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

W, H = 1920, 1080
LUMA = np.array([.2126, .7152, .0722], 'f')


def box(x, y, w, h):
    m = np.zeros((H, W), bool)
    m[y:y+h, x:x+w] = True
    return m


def outline(*points):
    img = Image.new('1', (W, H))
    ImageDraw.Draw(img).polygon(points, fill=1)
    return np.asarray(img)


def load(method, target, shot):
    path = Path(f'leak-game-{method}')/'run'/f'{target}-{shot}.rgba16f'
    rgb = np.fromfile(path, '<f2').reshape(H, W, 4)[:, :, :3].astype('f')
    if not np.isfinite(rgb).all():
        raise ValueError(path)
    return rgb @ LUMA


SHELF = box(1680, 270, 240, 270)
WHEEL = box(1680, 270, 240, 270)
# Outlined by hand on the GI frame. The rays do not see either object.
FLASK = outline((1713, 353), (1744, 353), (1744, 362), (1737, 366), (1737, 376), (1748, 392), (1748, 415),
                (1738, 429), (1680, 429), (1680, 378), (1713, 374))
BOWL = outline((1680, 484), (1710, 490), (1710, 502), (1698, 522), (1680, 524))
TOP = box(1680, 270, 240, 14) & ~FLASK

VIEWS = (
    # first shot of the pair, the issue's mask, its parts, neighbours outside or inside it
    ('shelf', 1, SHELF, {'flask': FLASK, 'bowl': BOWL, 'above top board': TOP, 'rest': SHELF & ~(FLASK | BOWL | TOP)}, {
        'wall, open bay': box(1770, 310, 90, 90),
        'wall, lower left': box(1700, 460, 60, 60),
        'wall, lower right': box(1840, 480, 70, 55),
        'board, front face': box(1760, 430, 150, 14),
        'wall above top board': box(1700, 225, 200, 50),
        'wall, second bay': box(1450, 330, 60, 60)}),
    ('wheel', 3, WHEEL, {}, {
        'detail of the issue': box(1766, 380, 23, 40),
        'wall inside the rim': box(1850, 290, 60, 40),
        'wall under the rim': box(1860, 480, 50, 50),
        'wall beside the wheel': box(1690, 300, 40, 40),
        'open wall': box(1500, 300, 120, 120)}))

if __name__ == '__main__':
    out = csv.writer(sys.stdout, lineterminator='\n')
    out.writerow(['view', 'region', 'sample', 'pixels', 'gi', 'pt', 'error_pct', 'excess_share_pct', 'of_direct_and_pt_pct'])
    for view, first, mask, parts, near in VIEWS:
        for sample in (1, 2):
            shot = first+sample-1
            gi, pt, direct = load('gi', 'linear', shot), load('pt', 'linear', shot), load('gi', 'direct', shot)
            total = (gi-pt)[mask].sum(dtype='d')
            for name, m in {'mask': mask, **parts, **near}.items():
                g, p, d = (a[m].mean(dtype='d') for a in (gi, pt, direct))
                share = f'{100*(gi-pt)[m].sum(dtype="d")/total:.1f}' if name=='mask' or name in parts else ''
                out.writerow([view, name, sample, m.sum(), f'{g:.6f}', f'{p:.6f}', f'{100*(g/p-1):.1f}', share,
                              f'{100*(g-p)/(d+p):.1f}'])
