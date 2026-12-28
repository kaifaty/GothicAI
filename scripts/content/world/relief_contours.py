"""Pair original L0 terrain with a relief_shape overlay at 2560x1440.

Usage: relief_contours.py INVENTORY OVERLAY OUTDIR
PNG panels: original | edited, constant matte material, geometric normals.
Orange marks silhouettes on edited faces (sky or >2 m view-depth step).
No displacement, material maps, game LOD, props, alpha tests or shadows.

CSV lengths are measured in full-resolution pixels. Trace connected chains
of near-side contour pixels on affected faces. Fit chords within 2 px. Count
bends of at least 10 degrees between chords of at least 12 px. Distances
compare changed silhouette pixels to the entire opposing contour, so a
change in the visible face at a fixed edge is harmless. Report unmatched
samples beyond 32 px separately. A blank distance means no matched samples.
"""
import argparse
import csv
import json
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

import chunk_canon
import relief_visibility as vis


def scenes(inventory, overlay, world):
    with np.load(inventory / f'{world}.npz') as data:
        keep = (data['flags'] & 3) == 0
        base = data['triangles'][keep].astype(float)
        materials = data['materials'][keep]
    # split_edges emits adjacent child pairs (A,M,C), (M,B,C). Recover
    # their parents without depending on the order of the other GLB records.
    tree = cKDTree(base.mean(axis=1))
    changed = np.zeros(len(base), bool)
    children = []
    for path in sorted((overlay / 'worlds' / world).rglob('*.glb')):
        _, rows = chunk_canon._primitives(path)
        for material, tris, order, _, _ in rows:
            if order is not None:
                continue
            key = material['extras']['gothic']['index']
            for pair in tris['pos'].astype(float).reshape(-1, 2, 3, 3):
                pair[:, :, 0] *= -1
                if not np.array_equal(pair[0, 1:], pair[1, [0, 2]]):
                    raise ValueError(f'{path}: expected paired profile faces')
                parent = np.array([pair[0, 0], pair[1, 1], pair[0, 2]])
                matches = [i for i in tree.query_ball_point(parent.mean(axis=0), 1e-5)
                           if materials[i] == key and any(np.array_equal(base[i], np.roll(parent, j, axis=0))
                                                          for j in range(3))]
                if len(matches) != 1 or changed[matches[0]]:
                    raise ValueError(f'{path}: no unique original face for {parent}')
                changed[matches[0]] = True
                children.extend(pair)
    if not children:
        raise ValueError(f'No profile faces in {overlay} for {world}')
    # Keep unaffected geometry identical in both scenes.
    common = base[~changed]
    for patch in (base[changed], np.asarray(children)):
        t = np.concatenate((common, patch))
        mesh = vis.Trimesh(t.reshape(-1, 3), np.arange(t.size // 3).reshape(-1, 3), process=False)
        normals = mesh.face_normals
        shade = 55 + 163 * np.abs(normals @ np.array([.36, .8, -.48]))
        yield vis.RayMeshIntersector(mesh), t, len(common), shade.astype(np.uint8)


def chains(mask):
    # Do not shortcut a right angle when the two pixels already connect
    # through a horizontal/vertical neighbour. Stop at branches.
    points = set(zip(*np.nonzero(mask)))
    graph = {}
    for y, x in sorted(points):
        graph[y, x] = {(y+dy, x+dx) for dy in (-1, 0, 1) for dx in (-1, 0, 1)
                       if (dy or dx) and (y+dy, x+dx) in points
                       and not (dy and dx and ((y+dy, x) in points or (y, x+dx) in points))}
    ends = {p for p, links in graph.items() if len(links) != 2}
    for p in sorted(ends) + list(graph):
        while graph[p]:
            line = [p]
            while graph[line[-1]]:
                a = line[-1]
                b = min(graph[a])
                graph[a].remove(b)
                graph[b].remove(a)
                line.append(b)
                if b in ends:
                    break
            yield np.array(line, float)


def chords(points):
    # Douglas-Peucker with point-to-segment distance, including closed chains.
    stack = [(0, len(points)-1)]
    while stack:
        i, j = stack.pop()
        v = points[j] - points[i]
        diff = points[i:j+1] - points[i]
        t = np.clip((diff @ v) / max(v @ v, 1), 0, 1)
        error = np.linalg.norm(diff - t[:, None] * v, axis=1)
        k = i + int(error.argmax())
        if error[k-i] > 2:
            stack.extend(((k, j), (i, k)))
        else:
            yield v


def metrics(mask):
    longest = 0.
    bends = 0
    for line in chains(mask):
        segments = np.array(list(chords(line)))
        lengths = np.linalg.norm(segments, axis=1)
        longest = max(longest, lengths.max())
        if np.array_equal(line[0], line[-1]):
            segments = np.vstack((segments, segments[0]))
            lengths = np.append(lengths, lengths[0])
        dot = np.sum(segments[1:] * segments[:-1], axis=1)
        bends += np.count_nonzero((lengths[1:] >= 12) & (lengths[:-1] >= 12) &
                                  (dot <= lengths[1:] * lengths[:-1] * np.cos(np.radians(10))))
    return int(mask.sum()), round(longest, 2), bends


def distances(a, b):
    parts = []
    for src, dst in ((a, b), (b, a)):
        changed = np.argwhere(src & ~dst)
        if len(changed):
            parts.append(cKDTree(np.argwhere(dst)).query(changed)[0])
    if not parts:
        return 0., 0., 0
    d = np.concatenate(parts)
    matched = d[d <= 32]
    stats = np.percentile(matched, [95, 100]).round(2) if matched.size else ('', '')
    return *stats, len(d) - len(matched)


def render(scene, view):
    tracer, triangles, start, shade = scene
    ids, depth = vis.frame(tracer, view, triangles)
    affected = ids >= start
    silhouette = vis.contours(ids, depth)
    edge = silhouette & affected
    gray = np.where(ids >= 0, shade[ids], np.uint8(245))
    image = np.repeat(gray[..., None], 3, axis=2)
    image[edge] = (255, 75, 35)
    z = round(float(np.median(depth[edge])) / 100, 3) if edge.any() else ''
    return image, silhouette, [int(affected.sum()), z, *metrics(edge)]


def poses(view):
    yield 'source', view
    target = np.array(view['target'], float)
    backward = view['eye'] - target
    backward /= np.linalg.norm(backward)
    if view["name"] != "bandit-arch":
        return
    # Move towards the actual arch, which lies beyond the original target.
    for m in (8, 12, 16):
        shift = backward * (100 * m - 1889)
        yield f'arch-{m:02d}m', dict(view, eye=view['eye'] + shift, target=target + shift)
    for m in (5, 8, 12, 16, 18):
        yield f'{m:02d}m', dict(view, eye=target + 100*m*backward)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inventory', type=Path)
    parser.add_argument('overlay', type=Path)
    parser.add_argument('outdir', type=Path)
    world = 'NEWWORLD'
    args = parser.parse_args()
    vis.WIDTH, vis.HEIGHT = 2560, 1440
    vis.FOCAL = vis.HEIGHT / (2 * np.tan(np.radians(30)))
    before, after = scenes(args.inventory, args.overlay, world)
    views = json.loads((Path(__file__).parents[1] / 'relief_views.json').read_text())
    out = args.outdir / world
    out.mkdir(parents=True, exist_ok=True)
    fields = ['face_pixels', 'edge_z_m', 'edge_pixels', 'longest_px', 'bends']
    with (out / 'contours.csv').open('w', newline='', encoding='utf-8') as file:
        writer = csv.writer(file)
        writer.writerow(['view', 'holdout', 'pose', 'eye_x_cm', 'eye_y_cm', 'eye_z_cm',
                         *(f'{side}_{key}' for side in ('base', 'edit') for key in fields),
                         'xor_pixels', 'p95_px', 'max_px', 'unmatched'])
        for view in views:
            if view['world'] != world or view['name'] not in ('bandit-arch', 'akil-ledge-near', 'xardas-valley'):
                continue
            for pose, camera in poses(view):
                a, x, old = render(before, camera)
                b, y, new = render(after, camera)
                name = view['name']
                Image.fromarray(np.hstack((a, b))).save(out / f'{name}-{pose}.png', compress_level=1)
                writer.writerow([name, int(view['holdout']), pose, *camera['eye'], *old, *new,
                                 int((x ^ y).sum()), *distances(x, y)])
                file.flush()


if __name__ == '__main__':
    main()
