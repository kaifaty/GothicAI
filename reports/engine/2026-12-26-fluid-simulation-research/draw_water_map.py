#!/usr/bin/env python3
"""Draw the bed grid of a world's derived water map (<cache>/derived/<base>/<WORLD>.water, WaterMap version 4).

draw_water_map.py FILE OUT.png --box X0 X1 Z0 Z1 [--level Y] [--view depth|body|shore] [--scale 4]

Metres, Z grows upwards. --level picks the sheet nearest to that height where sheets overlap. Brown is ground (darker is
higher above the water), white is unknown, black arrows in the shore view point to the shoreline.
"""
import argparse
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

TILE, NONE, STEP = 64, -32768, 0.25
CELL = np.dtype([('level', '<i2'), ('bed', '<i2'), ('body', '<u2'), ('shore', '<i2'), ('dx', 'i1'), ('dz', 'i1')])
SHEET = np.dtype([('cell', '<f4'), ('area', '<f4'), ('tile', '<u4'), ('tiles', '<u4'), ('body', '<u4'), ('bodies', '<u4'), ('look', '<u4')])
BODY = np.dtype([('lowest', '<f4'), ('highest', '<f4'), ('area', '<f4'), ('depth', '<f4'), ('open_sea', '<f4'), ('sheet', '<u4')])
BED_TILE = np.dtype([('x', '<i4'), ('z', '<i4'), ('base', '<f4'), ('block', '<u4')])
# Bytes per record: triangles, shore tiles and blocks, flow tiles and blocks. Then the bed and the materials.
FIXED = (40, 12, TILE * TILE * 8, 12, TILE * TILE * 8)
LOOK = 68


def read(path):
    raw = Path(path).read_bytes()
    if not raw.startswith(b'GOTHIC-WATERMAP-4\n'):
        raise SystemExit(f'{path}: not a version 4 water map')
    sizes = struct.unpack_from('<10Q', raw, 96)
    at = 96 + 80 + sum(n * size for n, size in zip(sizes, FIXED))
    out = []
    for n, kind in zip(sizes[5:9], (SHEET, BODY, BED_TILE, np.dtype((CELL, (TILE, TILE))))):
        out.append(np.frombuffer(raw, kind, int(n), at))
        at += int(n) * kind.itemsize
    at += int(sizes[9]) * LOOK
    if at != len(raw):
        raise SystemExit(f'{path}: {len(raw) - at} bytes left over')
    return out


def window(water, box, level, pixel):
    """Level, bed (cm, nan where unknown), body, shore and direction on a grid of pixel cm."""
    sheets, _, tiles, blocks = water
    xs = np.arange(box[0] * 100 + pixel / 2, box[1] * 100, pixel)
    zs = np.arange(box[2] * 100 + pixel / 2, box[3] * 100, pixel)
    shape = (len(zs), len(xs))
    out = {k: np.full(shape, np.nan) for k in ('level', 'bed', 'shore', 'dx', 'dz')}
    out['body'], off = np.zeros(shape, int), np.full(shape, np.inf)
    for sheet in sheets:
        cx, cz = np.floor(xs / sheet['cell']).astype(int), np.floor(zs / sheet['cell']).astype(int)
        for t in tiles[sheet['tile']:sheet['tile'] + sheet['tiles']]:
            i, j = np.nonzero(cz // TILE == t['z'])[0], np.nonzero(cx // TILE == t['x'])[0]
            if not len(i) or not len(j):
                continue
            at = np.ix_(i, j)
            c = blocks[t['block']][np.ix_(cz[i] % TILE, cx[j] % TILE)]
            height = {k: np.where(c[k] == NONE, np.nan, t['base'] + c[k] * STEP) for k in ('level', 'bed')}
            far = np.abs(height['level'] - level * 100)
            take = (c['body'] > 0) & (far < off[at])
            off[at] = np.where(take, far, off[at])
            for k in ('level', 'bed'):
                out[k][at] = np.where(take, height[k], out[k][at])
            for k in ('shore', 'dx', 'dz'):
                out[k][at] = np.where(take, c[k], out[k][at])
            out['body'][at] = np.where(take, sheet['body'] + c['body'], out['body'][at])
    return out


def paint(w, view, deep):
    image = np.full((*w['body'].shape, 3), 255.)
    known, wet = w['body'] > 0, w['shore'] > 0
    rise = np.nan_to_num(np.abs(w['bed'] - w['level']), nan=300.)
    image[known & ~wet] = (np.array([205, 180, 140]) * (1 - .5 * np.clip(rise / 800, 0, 1))[..., None])[known & ~wet]
    depth = np.where(np.isnan(w['bed']), np.inf, w['level'] - w['bed'])
    if view == 'depth':
        t = np.clip(depth / (deep * 100), 0, 1)[..., None]
        image[wet] = ((1 - t) * [165, 225, 240] + t * [10, 35, 120])[wet]
        image[wet & np.isnan(w['bed'])] = [40, 0, 70]
    elif view == 'body':
        hue = np.random.default_rng(3).integers(40, 230, (w['body'].max() + 1, 3))
        image[known] = np.where(wet[..., None], hue[w['body']], hue[w['body']] * .3 + 170)[known]
    else:
        band = (np.floor(w['shore'] / 200) % 2)[..., None]
        image[wet] = (band * [120, 190, 225] + (1 - band) * [60, 130, 190])[wet]
    return image.clip(0, 255).astype(np.uint8)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('file')
    p.add_argument('out')
    p.add_argument('--box', nargs=4, type=float, required=True)
    p.add_argument('--level', type=float, default=0.)
    p.add_argument('--view', choices=('depth', 'body', 'shore'), default='depth')
    p.add_argument('--deep', type=float, default=4., help='depth of the darkest blue, m')
    p.add_argument('--scale', type=int, default=4, help='pixels per 50 cm')
    a = p.parse_args()
    w = window(read(a.file), a.box, a.level, 50.)
    image = Image.fromarray(paint(w, a.view, a.deep)[::-1]).resize([s * a.scale for s in w['body'].shape[::-1]], Image.NEAREST)
    if a.view == 'shore':
        draw, step = ImageDraw.Draw(image), max(1, 24 // a.scale)
        for i in range(step // 2, w['body'].shape[0], step):
            for j in range(step // 2, w['body'].shape[1], step):
                if w['shore'][i, j] > 0 and (w['dx'][i, j] or w['dz'][i, j]):
                    x, y = (j + .5) * a.scale, (w['body'].shape[0] - i - .5) * a.scale
                    draw.line((x, y, x + w['dx'][i, j] / 127 * 16, y - w['dz'][i, j] / 127 * 16), (0, 0, 0))
                    draw.ellipse((x - 1.5, y - 1.5, x + 1.5, y + 1.5), (0, 0, 0))
    image.save(a.out)


if __name__ == '__main__':
    main()
