"""Calibrate only the exposed ice wedge, using the original _05 palette."""
import argparse
from pathlib import Path
import json
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image

import relief_inventory
import relief_layout
from landscape_probe import sibling

SOURCE = 'OW_ICEDRAGON_MOUNTAIN_05.TGA'
LOCAL = 'WEDGE_' + SOURCE


def build(base, content):
    world = base / 'worlds/OLDWORLD'
    t, _, material, flags, records = relief_inventory.load(world)
    seed = 17953
    if records[material[seed]]['texture'].upper() != SOURCE:
        raise ValueError('Unexpected ice wedge')
    # Follow the same rock across shared edges near the tip. Exclude caves,
    # soil, snow masks and remote uses of this key on the panorama.
    centre = t[seed].mean(axis=0)
    local = np.flatnonzero((material == material[seed]) & ((flags & 3) == 0)
                           & (np.linalg.norm(t.mean(axis=1)-centre, axis=1) < 1800))
    edges = {}
    for i in local:
        for a, b in zip(t[i], np.roll(t[i], 1, axis=0)):
            edges.setdefault(tuple(sorted((tuple(a), tuple(b)))), []).append(int(i))
    selected = {seed}
    while True:
        old = len(selected)
        for group in edges.values():
            if selected.intersection(group):
                selected.update(group)
        if len(selected) == old:
            break
    expected = set(range(17948, 17963)) | set(range(17982, 17986)) | set(range(18013, 18030))
    if selected != expected:
        raise ValueError('No connected wedge')
    print('Wedge', sorted(selected))
    root = content / 'materials'
    registry = json.loads((root / 'materials.json').read_text())
    if SOURCE in registry or LOCAL in registry:
        raise ValueError('Use the regional-52 control with original snow')
    scan = registry['OW_SURFACE_MOUNTAIN_01.TGA']
    if scan['projection']['tile_m'] != 8.6 or scan['displacement']['scale_cm'] != 18:
        raise ValueError('Unexpected grey scan')
    reference = sibling('megascans_pilot.py')
    with Image.open(base / 'textures/OW_ICEDRAGON_MOUNTAIN_05.dds') as original:
        target = reference.linear(np.asarray(original.convert('RGB'))).mean(axis=(0, 1)) * .75
    with Image.open(root / scan['albedo']) as grey:
        rgb = reference.linear(np.asarray(grey.convert('RGB'))).astype(np.float32)
    rgb *= target / rgb.mean(axis=(0, 1), dtype=np.float64)
    path = 'relief/marble_cliff_01/wedge.dds'
    with TemporaryDirectory(dir=content) as tmp:
        candidate = Path(tmp) / 'wedge.dds'
        sibling('test-material.py').write_dds(candidate, reference.encode(rgb).astype(np.float32)/255)
        print('Linear target', target, 'result', reference.read_dds_mean(candidate))
        relief_layout.apply(world, content, {i: (SOURCE, LOCAL) for i in selected},
                            {LOCAL: dict(scan, albedo=path)}, assets=[(candidate, root/path)])


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('base', type=Path)
    cli.add_argument('content', type=Path)
    build(**vars(cli.parse_args()))
