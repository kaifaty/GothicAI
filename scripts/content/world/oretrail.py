"""Cook the Gothic II ore trail and abandoned mine into a regional terrain pair.

Run with Python and NumPy on the original converted base. See regional stage 3
in reports/engine/2026-10-seamless-world. All construction uses global cm.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

import numpy as np

import abandoned_mine
import chunk_canon

# The same float32 subtraction as WorldRegions. GLB positions reflect Gothic X.
VALLEY = np.float32([30696.4355, 5042.47754, -46101.5898]) - np.float32([6660.63916, 6519.19287, 41072.2461])
AXES = np.array([-1., 1., 1.])
# Do not round a Valley vertex twice when converting it back to its own frame.
PROFILE = np.dtype([('pos', '<f8', 3), *chunk_canon.CORNER.descr[1:]])
NORTH = 'NEWWORLD'
SOUTH = 'OLDWORLD'
# Only the rear shells of these original mountains have the measured contours.
SOURCES = {NORTH: 3323416913, SOUTH: 311817101}
ROAD = {NORTH: 'NW_NATURE_KIES_01', SOUTH: 'OW_SURFACE_PATHGREENSTONES_01'}
ROCK = {NORTH: 'NW_NATURE_STEIN_01', SOUTH: 'OW_SURFACE_MOUNTAIN_01'}
CUT = {NORTH: -44900., SOUTH: -46100.}
WEST, EAST = 26900., 34100.


def unit(vector):
    length = np.linalg.norm(vector)
    if length < 1.e-7:
        raise ValueError('Degenerate ore trail face')
    return vector / length


def clip(tri, remove, origin, plane):
    """Keep the original winding and interpolate the two shared edge vertices."""
    keep, edge = [], []
    for i, current in enumerate(tri):
        if remove[i] != remove[i - 1]:
            a, b = (current, tri[i - 1]) if not remove[i] else (tri[i - 1], current)
            p, q = a['pos'] * AXES + origin, b['pos'] * AXES + origin
            # At the flanks slope the cut down under the opposite mountain.
            # The road and overhanging walls keep the full cross-section.
            front = p[2] >= plane if plane == CUT[NORTH] else p[2] <= plane
            axis = 2 if front else 0
            limit = plane if front else WEST if p[0] <= WEST else EAST
            fraction = (limit - p[axis]) / (q[axis] - p[axis])
            xyz = p + fraction * (q - p)
            if not front:
                xyz[0] += 550 if limit == WEST else -550
                xyz[1] *= .2
            v = a.copy()
            v['vid'] = v['fid'] = -1
            v['pos'] = (xyz - origin) * AXES
            for key in ('nrm', 'uv', 'col'):
                v[key] = a[key] * (1 - fraction) + b[key] * fraction
            v['nrm'] = unit(v['nrm'])
            keep.append(v)
            edge.append(v)
        if not remove[i]:
            keep.append(current)
    return [[keep[0], keep[i-1], keep[i]] for i in range(2, len(keep))], edge


def project_flank(tri, origin):
    # The outer edges were lowered by tens of metres. Reusing the old UVs
    # would stretch a few centimetres of texture across an entire cliff.
    p, q, r = tri['pos'].astype(float)
    normal = unit(np.cross(q-p, r-p))
    axes = [i for i in range(3) if i != np.argmax(abs(normal))]
    tri['uv'] = tri['pos'][:, axes] / 900.
    # Preserve the shared rim normals. Only the buried end has changed slope.
    tri['nrm'][tri['pos'][:, 1] + origin[1] < 2000] = normal
    tri['fid'] = -1


def trim(source, target, region, origin):
    """Cut triangles, including those owned by cells outside the cut."""
    plane = CUT[region]
    edges = []
    cells = {}
    manifest = json.loads((source / 'world.json').read_text())
    if manifest['source']['crc32'] != SOURCES[region] or manifest['source']['world'] != region + '.ZEN':
        raise ValueError(f'Unsupported source for {region}')
    (target / 'chunks').mkdir(parents=True)
    for name in manifest['chunks']:
        path = source / name
        doc, primitives = chunk_canon._primitives(path)
        edited = False
        groups = []
        for mat, tris, order, flags, light in primitives:
            x, _, z = (tris['pos'] * AXES + origin).transpose(2, 0, 1)
            remove = (WEST < x) & (x < EAST) & ((z < plane) if region == NORTH else (z > plane))
            intact = ~remove.any(1)
            if intact.any():
                groups.append((mat, tris[intact], order[intact], flags[intact], light[intact]))
            if intact.all():
                continue
            edited = True
            pieces = []
            for i in np.flatnonzero(~intact & ~remove.all(1)):
                part, edge = clip(tris[i], remove[i], origin, plane)
                edges.append((mat['name'], *edge))
                pieces.extend(part)
            if pieces:
                pieces = np.array(pieces, dtype=chunk_canon.CORNER)
                for tri in pieces:
                    if tri['pos'][:, 1].min() + origin[1] < 2000:
                        project_flank(tri, origin)
                groups.append((mat, pieces, None, None, None))
        if edited:
            cells[target / name] = (doc, groups)
        else:
            shutil.copyfile(path, target / name)
    return cells, edges


def profile(edges, origin, road):
    """Follow shared *edges* in order. Sorting by X folds the rock overhangs."""
    links, points, gravel = {}, {}, set()
    for material, a, b in edges:
        x, y = a['pos'].tobytes(), b['pos'].tobytes()
        links.setdefault(x, []).append(y)
        links.setdefault(y, []).append(x)
        points.setdefault(x, a)
        points.setdefault(y, b)
        if material == road:
            points[x], points[y] = a, b
            gravel.update([x, y])
    ends = [k for k in links if len(links[k]) == 1]
    if len(ends) != 2 or any(len(v) > 2 for v in links.values()) or not gravel:
        raise ValueError('Unexpected ore trail boundary')
    current = max(ends, key=lambda k: points[k]['pos'][0])
    path = []
    while current is not None:
        path.append(current)
        current = next((k for k in links[current] if k not in path), None)
    if len(path) != len(links):
        raise ValueError('Detached ore trail boundary')
    # One buried point at each end closes the shoulders below the terrain.
    above = [i for i, k in enumerate(path) if points[k]['pos'][1] + origin[1] > 2001]
    path = path[min(above)-1:max(above)+2]
    road_indices = [i for i, k in enumerate(path) if k in gravel]
    left, right = min(road_indices), max(road_indices)
    if right - left + 1 != len(gravel) or left < 2 or right >= len(path)-2:
        raise ValueError('Unexpected gravel edges')
    vertices = np.array([points[k] for k in path], dtype=PROFILE)
    vertices['pos'] = vertices['pos'] * AXES + origin
    return [vertices[:2], vertices[1:left+1], vertices[left:right+1], vertices[right:-1], vertices[-2:]]


def gravel_uv(pos, edge, region):
    # Extend the original road's mapping at its native density. Follow the
    # actual UVs along the edge, including the raised eastern shoulder.
    x = edge['pos'][:, 0]
    # The road widths differ. Extend the outermost interval past each shoulder
    # instead of clamping several distinct corners to one texture coordinate.
    j = np.searchsorted(x, pos[:, 0]).clip(1, len(x)-1)
    t = ((pos[:, 0] - x[j-1]) / (x[j] - x[j-1]))[:, None]
    uv = edge['uv'][j-1] * (1.-t) + edge['uv'][j] * t
    along = [-.000983, .000186] if region == NORTH else [.000224, .001537]
    return uv + (pos[:, 2:3] - CUT[region]) * along


def join(north, south):
    """Triangulate the two contours up to a shared chain of edge midpoints."""
    added = {NORTH: [], SOUTH: []}
    for section, (a, b) in enumerate(zip(north, south)):
        road = section == 2
        # A monotone strip preserves every boundary segment, even when one
        # side has many more vertices. Pin both sides of the gravel separately.
        def lengths(vertices):
            d = np.linalg.norm(np.diff(vertices['pos'], axis=0), axis=1)
            return np.r_[0., np.cumsum(d)]
        u, v = lengths(a), lengths(b)
        i = j = 0

        def middle():
            m = a[i].copy()
            for field in ('pos', 'nrm', 'col'):
                m[field] = (a[i][field].astype(float) + b[j][field]) * .5
            # Both directions must translate to identical float32 positions.
            local = np.float32(m['pos']) - VALLEY
            m['pos'] = local + VALLEY
            if not np.array_equal(np.float32(m['pos']) - VALLEY, local):
                raise ValueError('Ore trail vertex does not round-trip between regions')
            m['nrm'] = unit(m['nrm'])
            m['vid'] = m['fid'] = -1
            return m

        def add(region, *corners):
            t = np.array(list(corners), dtype=PROFILE)
            pos = t['pos']
            if road:
                t['uv'] = gravel_uv(pos, a if region == NORTH else b, region)
                # Reject collapsed texture charts before publication.
                ab, ac = t['uv'][1:] - t['uv'][0]
                if abs(ab[0]*ac[1] - ab[1]*ac[0]) < 1.e-7:
                    raise ValueError('Degenerate ore trail texture mapping')
            else:
                t['uv'][:, 0] = (pos[:, 2] - CUT[NORTH]) / 800.
            t['pos'] = (pos - (VALLEY if region == SOUTH else 0)) * AXES
            t['fid'] = -1
            added[region].append((ROAD[region] if road else ROCK[region], t.astype(chunk_canon.CORNER)))

        if not road:
            a = a.copy()
            b = b.copy()
            a['uv'][:, 1] = u / 800.
            b['uv'][:, 1] = v / 800.
        mid = middle()
        mid['uv'][1] = 0
        while i+1 < len(a) or j+1 < len(b):
            advance = j+1 == len(b) or (i+1 < len(a) and u[i+1]/u[-1] < v[j+1]/v[-1])
            i += int(advance)
            j += int(not advance)
            nxt = middle()
            nxt['uv'][1] = (u[i] + v[j]) / 1600.
            if advance:
                add(NORTH, a[i-1], mid, a[i])
                add(NORTH, a[i], mid, nxt)
                add(SOUTH, mid, b[j], nxt)
            else:
                add(NORTH, a[i], mid, nxt)
                add(SOUTH, mid, b[j-1], b[j])
                add(SOUTH, mid, b[j], nxt)
            mid = nxt
    return added


def write_cells(target, cells, added, materials):
    additions = {}
    for material, tri in added:
        tile = np.floor((tri['pos'].mean(0) * AXES) / 6400).astype(int)
        stem = f'{tile[0]}_{tile[2]}'
        additions.setdefault((stem, material), []).append(tri)
    for (stem, material), faces in additions.items():
        path = target / 'chunks' / (stem + '.glb')
        if path not in cells:
            cells[path] = chunk_canon._primitives(path)
        doc, groups = cells[path]
        record = {'name': material, 'extras': {'gothic': materials[material]}}
        if record not in doc['materials']:
            doc['materials'].append(record)
        groups.append((record, faces, None, None, None))
    for path, (doc, groups) in cells.items():
        vertices, ids, prims = [], {}, []
        def index(c):
            key = c.tobytes()
            if key not in ids:
                ids[key] = len(vertices)
                vertices.append(c)
            return ids[key]
        for mat, triangles, order, flags, light in groups:
            corners = [[index(c) for c in tri] for tri in triangles]
            prims.append((doc['materials'].index(mat), corners, order, flags, light))
        chunk_canon._write(path, doc, doc, np.array(vertices, chunk_canon.CORNER), prims)


def build(base, content, converter):
    out = content / 'worlds' / 'oretrail'
    out.mkdir(parents=True, exist_ok=False)
    profiles, edits, materials = {}, {}, {}
    for region, origin in [(NORTH, np.zeros(3)), (SOUTH, VALLEY)]:
        source = base / 'content' / 'worlds' / region
        materials[region] = {m['name']: m for m in json.loads((source / 'world.json').read_text())['materials']}
        edits[region], edges = trim(source, out / region, region, origin)
        profiles[region] = profile(edges, origin, ROAD[region])
    additions = join(profiles[NORTH], profiles[SOUTH])
    mine = abandoned_mine.extend(edits, out, NORTH, SOUTH, VALLEY)
    # Both halves use the same iron. Only Khorinis declares it in world.json.
    iron = abandoned_mine.IRON
    materials[SOUTH][iron] = dict(materials[NORTH][iron], index=-1)
    digests = bytearray(b'MINE')
    for region in (NORTH, SOUTH):
        target = out / region
        additions[region].extend(mine[region])
        write_cells(target, edits[region], additions[region], materials[region])
        print(region, len(edits[region]), 'edited cells,', len(additions[region]), 'new faces', flush=True)
        args = [base / 'content' / 'worlds' / region, '--content', target, '--out', target]
        for action in ('cook-world', 'verify-cooked-world', 'build-collision'):
            subprocess.run([converter, action, *args, *(['--same'] if action == 'build-collision' else [])], check=True)
        digests.extend(hashlib.sha256((target / 'chunks.wci').read_bytes()).digest())
    (out / 'pair.sha256').write_bytes(digests)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('converter', type=Path)
    args = parser.parse_args()
    build(args.base, args.content, args.converter)
