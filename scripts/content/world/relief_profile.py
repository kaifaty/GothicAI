"""Split selected interior edges of a native world draw chunk in game centimetres.

The caller selects the profile and checks global incidence across the world.
This module checks both sides in the chunk and leaves its boundary fixed.
"""
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np

import chunk_canon as canon
import chunk_glb as cg


def _normal(points):
    a, b, c = points.astype(np.float64)
    cross = np.cross(b - a, c - a)
    longest = max(np.dot(v, v) for v in (b - a, c - b, a - c))
    length = np.linalg.norm(cross)
    if not np.isfinite(length) or length <= canon.FLAT * longest:
        raise ValueError('Degenerate profile triangle')
    return cross / length


def _children(face, position, smooth):
    # face is rotated cyclically so the split runs from a to b on this side.
    a, b, c = face
    mid = np.zeros((), canon.CORNER)
    mid['vid'] = mid['fid'] = -1
    mid['pos'] = position
    mid['uv'] = (a['uv'] + b['uv']) * 0.5
    mid['col'] = np.rint((a['col'].astype(float) + b['col']) * 0.5)
    result = face[[[0, 1, 2], [0, 1, 2]]]
    result[0, 1] = result[1, 0] = mid

    source = _normal(face['pos'])
    left, right = (_normal(t['pos']) for t in result)
    if min(source @ left, source @ right) <= 0:
        raise ValueError('Profile reverses a face')
    # Preserve the surrounding corner normals. Keep continuous shading across
    # a UV seam. At a hard edge tilt the new normal with its own side only.
    n = a['nrm'].astype(float) + b['nrm']
    length = np.linalg.norm(n)
    if not np.isfinite(length) or length < 1e-8:
        raise ValueError('Cannot interpolate the source normals')
    n /= length
    if not smooth:
        target = (left + right) / np.linalg.norm(left + right)
        axis = np.cross(source, target)
        delta = np.cross(axis, n)
        n += delta + np.cross(axis, delta) / (1 + source @ target)
    result['nrm'][0, 1] = result['nrm'][1, 0] = n
    return result


def split_edges(src: Path, dst: Path, midpoints: dict) -> int:
    """Write a checked GLB. Return the number of additional triangles.

    Keys are tuple(sorted((p0, p1))) of exact game XYZ tuples. Values are
    displaced midpoints, also in game cm. The input is a base chunks/X_Z.glb
    with its world.json. Each edge must have two oppositely wound faces here.
    """
    if not midpoints or src.resolve() == dst.resolve():
        raise ValueError('Expected selected edges and a separate output path')
    doc, rows = canon._primitives(src)
    if len(doc['nodes']) != 1 or len(doc['meshes']) != 1:
        raise ValueError('Expected a single world chunk mesh')
    node = doc['nodes'][0]
    if node.get('scale') != [0.01] * 3 or any(k in node for k in ('rotation', 'translation', 'matrix')):
        raise ValueError('Expected native world chunk coordinates')

    owners = {key: [] for key in midpoints}
    taken = set()
    for i, (_, tris, order, flags, light) in enumerate(rows):
        if order is None or flags is None or light is None:
            raise ValueError('Expected original triangle metadata')
        for j, tri in enumerate(tris):
            points = [(-float(x), float(y), float(z)) for x, y, z in tri['pos']]
            taken.update(points)
            match = []
            for k, start in enumerate(points):
                end = points[(k + 1) % 3]
                key = tuple(sorted((start, end)))
                if key in owners:
                    match.append(key)
                    # Children have no source polygon metadata. Do not lose
                    # portals, occluders, sector boundaries or ghost occluders.
                    if int(flags[j, 0]) & 0x4f:
                        raise ValueError(f'Protected polygon at {key}')
                    owners[key].append((i, j, start, np.roll(tri, -k)))
            if len(match) > 1:
                raise ValueError(f'Multiple selected edges on face {int(order[j])}')

    edits = [{} for _ in rows]
    for key, sides in owners.items():
        if len(sides) != 2 or sides[0][2] == sides[1][2]:
            raise ValueError(f'Expected two oppositely wound faces at {key}')
        left, right = (side[3] for side in sides)
        if np.array_equal(left['pos'][2], right['pos'][2]):
            raise ValueError(f'Overlapping faces at {key}')
        position = np.array(midpoints[key], dtype=np.float32)
        if position.shape != (3,) or not np.isfinite(position).all() or tuple(position) in taken:
            raise ValueError(f'Invalid or coincident midpoint at {key}')
        taken.add(tuple(position))
        position[0] *= -1
        smooth = np.array_equal(left['nrm'][:2], right['nrm'][1::-1])
        for i, j, _, face in sides:
            edits[i][j] = _children(face, position, smooth)

    # Keep untouched corner bytes, source order, flags and lightmaps. The
    # converter assigns new triangles their own order, as in canon.canonical.
    parts, groups = [], []
    for primitive, row, changed in zip(doc['meshes'][0]['primitives'], rows, edits):
        _, tris, order, flags, light = row
        mi = primitive['material']
        keep = np.ones(len(tris), dtype=bool)
        keep[list(changed)] = False
        if keep.any():
            parts.append(tris[keep].reshape(-1))
            groups.append((mi, order[keep], flags[keep], light[keep]))
        if changed:
            parts.append(np.concatenate(list(changed.values())).reshape(-1))
            groups.append((mi, None, None, None))
    # Deduplicate by bytes so even signed zeros survive the source check.
    corners = np.concatenate(parts)
    _, first, indices = np.unique(corners.view(f'V{canon.CORNER.itemsize}'), return_index=True, return_inverse=True)
    runs = np.split(indices, np.cumsum([len(p) for p in parts])[:-1])
    prims = [(mi, run, *attrs) for (mi, *attrs), run in zip(groups, runs)]
    dst.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=dst.parent) as tmp:
        candidate = Path(tmp) / dst.name
        canon._write(candidate, doc, doc, corners[first], prims)
        report = cg.check(src, candidate)
        if not report.ok:
            raise ValueError(cg.format_report(report))
        before, after = report.summary['triangles']
        if after - before != 2 * len(midpoints) or report.summary['source']['exact'] != before - 2 * len(midpoints):
            raise ValueError('Unexpected number of split or preserved faces')
        candidate.replace(dst)
    return after - before
