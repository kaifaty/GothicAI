"""Estimate visible terrain from fixed views. No props, vegetation alpha or engine culling.

Run after relief_inventory.py with the same OUTDIR and WORLD. Requires numpy,
trimesh, embreex, scipy and Pillow. Local diagnostic images are not game frames.
"""
import argparse
import csv
import json
from pathlib import Path

import numpy as np
from PIL import Image
from trimesh import Trimesh
from trimesh.ray.ray_pyembree import RayMeshIntersector


WIDTH, HEIGHT = 640, 360
FOCAL = HEIGHT / (2 * np.tan(np.radians(30)))
ROCK = ('rock', 'cave', 'arch', 'boulder')


def frame(intersector, view, triangles):
    eye = np.array(view['eye'], float)
    forward = np.subtract(view['target'], eye)
    forward /= np.linalg.norm(forward)
    right = np.cross([0, 1, 0], forward)
    right /= np.linalg.norm(right)
    up = np.cross(forward, right)
    y, x = np.indices((HEIGHT, WIDTH))
    rays = (forward * FOCAL + (x[..., None] + .5 - WIDTH/2) * right
            - (y[..., None] + .5 - HEIGHT/2) * up)
    rays = rays.reshape(-1, 3)
    ids = intersector.intersects_first(np.broadcast_to(eye, rays.shape).copy(), rays)
    hit = ids >= 0
    a, b, c = triangles[ids[hit]].transpose(1, 0, 2)
    normals = np.cross(b - a, c - a)
    depth = np.full(ids.size, np.inf)
    depth[hit] = FOCAL * np.sum(normals * (a - eye), axis=1) / np.sum(normals * rays[hit], axis=1)
    return ids.reshape(HEIGHT, WIDTH), depth.reshape(HEIGHT, WIDTH)


def contours(ids, depth):
    # Mark the near side of a step against sky or a surface at least 2 m behind it.
    edge = np.zeros_like(ids, bool)
    for axis in (0, 1):
        for delta in (-1, 1):
            other = np.roll(depth, delta, axis=axis)
            near = depth + 200 < other
            if axis == 0:
                near[0 if delta == 1 else -1, :] = False
            else:
                near[:, 0 if delta == 1 else -1] = False
            edge |= near
    return edge & (ids >= 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('outdir', type=Path)
    parser.add_argument('world')
    args = parser.parse_args()
    views = json.loads((Path(__file__).parents[1] / 'relief_views.json').read_text())
    with np.load(args.outdir / f'{args.world}.npz') as mesh:
        visible = (mesh['flags'] & 3) == 0
        faces = np.flatnonzero(visible)
        triangles = mesh['triangles'][visible].astype(float)
        keys = mesh['keys'][visible]
        families = mesh['families'][visible]
    model = Trimesh(triangles.reshape(-1, 3), np.arange(len(faces)*3).reshape(-1, 3), process=False)
    intersector = RayMeshIntersector(model)
    rock = np.isin(families, ROCK)
    with (args.outdir / f'{args.world}_views.csv').open('w', newline='') as out:
        writer = csv.writer(out)
        writer.writerow(['view', 'holdout', 'key', 'family', 'pixels', 'contour_pixels',
                         'peak_face', 'peak_contour_pixels', 'median_contour_z_m'])
        for view in views:
            if view['world'] != args.world:
                continue
            ids, depth = frame(intersector, view, triangles)
            hit = ids >= 0
            edges = contours(ids, depth)
            palette = np.zeros((*ids.shape, 3), dtype=np.uint8)
            shade = np.clip(220 - 32*np.log1p(depth[hit] / 100), 32, 220)
            palette[hit] = shade[:, None]
            palette[rock[ids] & hit, 2] = 50
            palette[edges] = [255, 75, 35]
            Image.fromarray(palette).save(args.outdir / (view['name'] + '.png'))
            counts = np.bincount(ids[hit], minlength=len(faces))
            breaks = np.bincount(ids[edges], minlength=len(faces))
            groups = {}
            for i in np.flatnonzero(counts):
                groups.setdefault((keys[i], families[i]), []).append(i)
            for (key, family), group in groups.items():
                peak = group[np.argmax(breaks[group])]
                z = depth[edges & (ids == peak)]
                writer.writerow([view['name'], int(view['holdout']), key, family, counts[group].sum(),
                                 breaks[group].sum(), faces[peak] if z.size else '', breaks[peak],
                                 round(float(np.median(z))/100, 2) if z.size else ''])


if __name__ == '__main__':
    main()
