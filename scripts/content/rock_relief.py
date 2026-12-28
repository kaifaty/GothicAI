"""Bake the #2761 rock candidate from the 4K scan and the colour-matched pilot DDS."""
from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, map_coordinates

from landscape_probe import SCAN, WALLS, sibling

SIZE = 4096
TILE = 5.75
RANGE_CM = 24


def write_maps(folder, palettes, colour, arm, height, normal, tile_m, range_cm):
    """Warp all palettes and shared linear maps together from one square scan."""
    write_dds = sibling('test-material.py').write_dds
    pilot = sibling('megascans_pilot.py')
    width = height.shape[0]
    if (height.shape != (width, width) or width < 4 or width & (width - 1)
            or any(image.shape != (width, width, 3) for image in (normal, arm, colour))):
        raise ValueError('Expected registered power-of-two RGB maps and grayscale height')
    mean = colour.mean(axis=(0, 1), dtype=np.float64)
    if np.any(mean <= 0):
        raise ValueError('Missing diffuse channel')
    low, high = np.percentile(height, (1, 99))
    if high <= low:
        raise ValueError('The scan has no height range')
    # A 6 mm Gaussian separates the geometry from the fine tangent-space grain.
    sigma = 0.006 * width / tile_m
    height = gaussian_filter(np.clip((height - low) / (high - low), 0, 1).astype(np.float32), sigma, mode='wrap')
    orm = np.dstack((arm, height))
    normal = normal[:, :, :3] / 127.5 - 1
    normal[:, :, 1] *= -1  # V grows downwards in the material.
    slope = normal[:, :, :2] / np.maximum(normal[:, :, 2:], 0.25)
    slope -= gaussian_filter(slope, (sigma, sigma, 0), mode='wrap')
    # Resolve shades the smooth surface, including beyond the geometry fade.
    # Combine the residual grain with the physical slope of the filtered relief.
    for component, axis in enumerate((1, 0)):
        difference = np.roll(height, 1, axis) - np.roll(height, -1, axis)
        slope[:, :, component] += difference * (range_cm * 0.01 * width / (2 * tile_m))
    del normal, arm, height

    size = 2 * width
    u = (np.arange(size, dtype=np.float32) + 0.5)[None, :] / size
    tau = 2 * np.pi
    # Two periodic shears keep the orientation and area of the strata. Their
    # Jacobian transports fine slopes to the new texture coordinates.
    layers = [(path, 'albedo', colour * (target / mean).astype(np.float32), 3)
              for path, target in palettes.items()]
    layers.extend([(folder / 'normal.dds', 'normal', slope, 3), (folder / 'orm.dds', 'orm', orm, 4)])
    for path, name, source, channels in layers:
        result = np.empty((size, size, channels), dtype=np.float32)
        for row in range(0, size, 128):
            v = u[:, row:row+128].T
            x = u + 0.052 * np.sin(tau*v + 0.6)
            y = v + 0.024 * np.sin(tau*x - 1.1)
            coords = np.stack((y, x)) * size - 0.5
            patch = result[row:row+128]
            for i in range(source.shape[2]):
                patch[:, :, i] = map_coordinates(source[:, :, i], coords, order=1, mode='grid-wrap')
            weather = 0.65 * np.cos(tau*(u+v)) + 0.35 * np.sin(tau*(u-2*v))
            if name == 'albedo':
                patch *= 1 + weather[:, :, None] * np.array([0.11, 0.09, 0.065], dtype=np.float32)
                patch[:] = pilot.encode(patch) / 255
            elif name == 'normal':
                patch[:, :, 0] += patch[:, :, 1] * (0.024*tau * np.cos(tau*x - 1.1))
                patch[:, :, 1] += patch[:, :, 0] * (0.052*tau * np.cos(tau*v + 0.6))
                patch[:, :, 2] = 1
            else:
                patch[:, :, 1] = np.clip(patch[:, :, 1] + 0.045*weather, 0, 1)
        write_dds(path, result, normal=name == 'normal', linear_alpha=name == 'orm')
        del result


def bake(scan: Path, reference: Path, output: Path) -> None:
    pilot = sibling('megascans_pilot.py')

    def load(suffix):
        with Image.open(scan / f'{SCAN}_{suffix}') as image:
            if image.size != (SIZE, SIZE):
                raise ValueError(f'Expected a 4K scan for {suffix}')
            return np.asarray(image, dtype=np.float32)

    folder = output / 'materials/landscape_rock'
    output.mkdir(parents=True, exist_ok=False)
    folder.mkdir(parents=True)
    # Match the existing pilot in linear light without baking its BC1 compression into the new maps.
    with Image.open(reference) as ref:
        target = pilot.linear(np.asarray(ref.convert('RGB'))).mean(axis=(0, 1))
    colour = pilot.linear(load('diff_4k.jpg')).astype(np.float32)
    write_maps(folder, {folder / 'albedo.dds': target}, colour, load('arm_4k.jpg') / 255,
               load('disp_4k.png'), load('nor_gl_4k.png')[:, :, :3], TILE, RANGE_CM)

    entry = dict(albedo='landscape_rock/albedo.dds', normal='landscape_rock/normal.dds',
                 orm='landscape_rock/orm.dds', projection=dict(tile_m=2*TILE),
                 displacement=dict(source='alpha', scale_cm=RANGE_CM, center=0.5, max_subdiv=8))
    records = {f'{name}.TGA': dict(entry, scale=scale) for name, scale in WALLS.items()}
    (folder.parent / 'materials.json').write_text(json.dumps(records, indent=2)+'\n', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('scan', type=Path)
    parser.add_argument('reference', type=Path, help='Colour-matched pilot albedo DDS')
    parser.add_argument('output', type=Path, help='New staging directory')
    args = parser.parse_args()
    bake(args.scan, args.reference, args.output)
