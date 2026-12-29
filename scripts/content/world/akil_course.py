"""Rephase the upper Akil ledge in an uncooked regional-52 staging copy."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

import relief_inventory
import relief_layout


def check_views(t, flags, selected):
    """Trace the central cracks in the two 640x480 views of akil-layout.bench."""
    # The rays point down +Z. Cull outside a box enclosing their first 40 m.
    lo, hi = t.min(axis=1), t.max(axis=1)
    ids = np.flatnonzero(((flags & 3) == 0) & (hi >= [34200, 2700, -500]).all(axis=1)
                         & (lo <= [35400, 5600, 4200]).all(axis=1))
    forward = np.array([0., 50., 490.])
    forward /= np.linalg.norm(forward)
    right = np.array([1., 0., 0.])
    up = np.cross(forward, right)
    focal = 240 / np.tan(np.radians(67.5 / 2))
    for name, z, top, bottom in [('fade', 200, 165, 295), ('far', -500, 207, 302)]:
        a, b, c = (t[ids] - np.array([34800., 3990., z])).transpose(1, 0, 2)
        # Inverse of the matrix with columns a,b,c. Nonnegative coefficients
        # put the ray inside the triangle cone. Their sum is inverse depth.
        adj = np.stack((np.cross(b, c), np.cross(c, a), np.cross(a, b)), axis=1)
        det = (a * adj[:, 0]).sum(axis=1)
        keep = np.abs(det) > 1e-6
        inv = adj[keep] / det[keep, None, None]
        for label, y in [('upper', top), ('lower', bottom)]:
            v, u = np.mgrid[y-5:y+6, 300:321]
            rays = forward + ((u.ravel()[:, None] - 319.5)*right
                              + (239.5 - v.ravel()[:, None])*up) / focal
            weights = inv @ rays.T
            score = np.where((weights >= 0).all(axis=1), weights.sum(axis=1), 0)
            if np.any(score.max(axis=0) < 1/4000):
                raise ValueError(f'No nearby surface in {name} {label}')
            hits = ids[keep][score.argmax(axis=0)]
            faces, counts = np.unique(hits, return_counts=True)
            print(name, label, dict(zip(faces.tolist(), counts.tolist())))
            coverage = np.isin(hits, list(selected)).mean()
            if (label == 'upper' and coverage < .9) or (label == 'lower' and coverage > 0):
                raise ValueError(f'Unexpected upper shelf coverage in {name} {label}: {coverage}')


def build(base, content):
    world = base / 'worlds/NEWWORLD'
    t, _, material, flags, records = relief_inventory.load(world)
    if hashlib.sha256(t[226352].astype('<f4').tobytes()).hexdigest() != (
            '208d186ca7b9364ef4146be7b6d56fb12403ec92d88a2211d1614e7718614c3b'):
        raise ValueError('Unexpected Akil lip')
    key = 'NW_NATURE_STEIN_02.TGA'
    slot = material[226352]
    if records[slot]['texture'].upper() != key:
        raise ValueError('Unexpected lip texture')
    protected = {226357, 226612}
    # Extend the change only through complete shared edges in the upper course.
    x, y, z = t.mean(axis=1).T
    pool = np.flatnonzero((material == slot) & ((flags & 3) == 0)
                          & (x > 33100) & (x < 37100) & (z > 1400) & (z < 3000)
                          & (y > 4200) & (y < 4800))
    edges = {}
    for i in pool:
        if i not in protected:
            for a, b in zip(t[i], np.roll(t[i], 1, axis=0)):
                edges.setdefault(tuple(sorted((tuple(a), tuple(b)))), set()).add(int(i))
    selected = {226352}
    while True:
        before = len(selected)
        for group in edges.values():
            if group & selected:
                selected.update(group)
        if len(selected) == before:
            break
    expected = {226226, 226228, 226336, 226337, 226338, 226340, 226341, 226342, 226345,
                226346, 226347, 226348, 226350, 226351, 226352, 226353, 226354, 226355,
                226356, 226361, 226378, 226380, 226381, 226384, 226386, 226387, 226391,
                226392, 226400, 226403, 226404, 226405, 226406}
    if selected != expected:
        raise ValueError('Unexpected upper shelf connectivity')
    check_views(t, flags, selected)
    original = json.loads((content/'materials/materials.json').read_text())[key]
    if original['projection'] != {'tile_m': 11.5} or original['fringe']['tile_m'] != 4:
        raise ValueError('Expected regional-52 STEIN_02')
    alias = 'AKIL_' + key
    print('Upper course', sorted(selected), 'protected', sorted(protected))
    relief_layout.apply(world, content, {i: (key, alias) for i in selected},
                        {alias: dict(original, projection={'tile_m': 12.0})})


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('base', type=Path)
    cli.add_argument('content', type=Path)
    build(**vars(cli.parse_args()))
