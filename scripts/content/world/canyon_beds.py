"""Break repeated strata on two canyon walls in a regional-52 staging copy."""
import argparse
import json
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image
from scipy.ndimage import map_coordinates

from landscape_probe import sibling
import relief_inventory
import relief_layout


def vary(path, dst, kind):
    """Apply the same two periodic shears to all maps at unchanged texel density."""
    with Image.open(path) as image:
        if image.size != (2048, 2048):
            raise ValueError(f'Unexpected canyon tile {path}')
        data = np.asarray(image.convert('RGB' if kind == 'albedo' else 'RGBA'), np.float32) / 255
    if kind == 'normal':
        xy = data[:, :, [3, 1]] * 2 - 1
        z = np.sqrt(np.maximum(1 - (xy*xy).sum(axis=2), .0625))
        data = xy / z[:, :, None]
    size = 4096
    out = np.ones((size, size, 4 if kind == 'orm' else 3), np.float32)
    u = (np.arange(size, dtype=np.float32)[None, :] + .5) / size
    tau = 2*np.pi
    for start in range(0, size, 128):
        v = u[:, start:start+128].T
        x = u + .092*np.sin(tau*v + .7)
        y = v + .036*np.sin(tau*x - .2)
        coords = np.stack((y, x))*size - .5
        patch = out[start:start+128]
        for c in range(data.shape[2]):
            patch[:, :, c] = map_coordinates(data[:, :, c], coords, order=1, mode='grid-wrap')
        if kind == 'normal':
            # Chain rule for the two shears, in reverse order.
            patch[:, :, 0] += patch[:, :, 1] * (.036*tau*np.cos(tau*x - .2))
            patch[:, :, 1] += patch[:, :, 0] * (.092*tau*np.cos(tau*v + .7))
    sibling('test-material.py').write_dds(dst, out, normal=kind == 'normal', linear_alpha=kind == 'orm')


def build(base, content):
    world = base / 'worlds/ADDONWORLD'
    t, _, material, flags, records = relief_inventory.load(world)
    centres = t.mean(axis=1)
    root = content / 'materials'
    registry = json.loads((root / 'materials.json').read_text())
    variants, choices, maps = {}, {}, {}
    # Inventory peaks from canyon-wide and both sides of canyon-6895.
    for suffix, seeds, radius in [('10', [10734], 2000), ('06', [142842, 142874], 900),
                                  ('05', [143897, 143921], 900)]:
        key = f'NW_SEQ_CANYONWALL_{suffix}.TGA'
        alias = 'BEDS_' + key
        slots = [i for i, row in records.items() if (row.get('texture') or '').upper() == key]
        if not np.isin(material[seeds], slots).all():
            raise ValueError(f'Unexpected canyon faces for {key}')
        indices = np.flatnonzero(np.isin(material, slots) & ((flags & 3) == 0))
        near = np.zeros(len(indices), bool)
        for seed in seeds:
            near |= np.linalg.norm(centres[indices] - centres[seed], axis=1) < radius
        if not near.any() or near.all():
            raise ValueError(f'Expected a local subset of {key}')
        choices.update((int(i), (key, alias)) for i in indices[near])
        print(key, int(near.sum()), 'of', len(indices), 'faces')
        entry = registry[key]
        if entry['projection'] != {'tile_m': 3.66} or entry['displacement']['scale_cm'] != 10:
            raise ValueError(f'Unexpected layer scale for {key}')
        variant = dict(entry, projection={'tile_m': 7.32})
        for kind in ('normal', 'orm', 'albedo'):
            src = Path(entry[kind])
            if src.parent != Path('relief/cliff_side'):
                raise ValueError(f'Unexpected map {src}')
            dst = src.with_name('beds_' + src.name)
            variant[kind] = str(dst)
            maps[dst] = (src, kind)
        variants[alias] = variant
    with TemporaryDirectory(dir=content) as tmp:
        assets = []
        for dst, (src, kind) in maps.items():
            candidate = Path(tmp) / dst.name
            vary(root/src, candidate, kind)
            assets.append((candidate, root/dst))
        relief_layout.apply(world, content, choices, variants, assets=assets)


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('base', type=Path)
    cli.add_argument('content', type=Path)
    build(**vars(cli.parse_args()))
