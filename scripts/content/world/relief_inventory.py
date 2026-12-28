"""Inventory original L0 draw chunks: relief_inventory.py BASE WORLD OUTDIR.

One row per source material and portal status. Families are search hints, not a
decision to replace a texture. Edge rows count each geometric edge once, across
all chunks. UV seams and face angles >= 45 degrees can coincide. A one-owner
edge can be an intentional boundary or part of a T-junction.
"""
from __future__ import annotations

import argparse
import csv
import json
import re
from collections import defaultdict
from pathlib import Path

import numpy as np

import chunk_glb as cg
import world_classes as wc
import world_manifest
from relief_objects import write_objects


def family(name, key, group):
    name = name.upper()
    if not key:
        return 'untextured'
    label = key
    kind = wc.material_class(label, group)
    if kind in ('water', 'vegetation'):
        return kind
    if re.search(r'OLDWOOD|WOODBEAM|WOODFENCE|WOODWALL|HOUSEWALL|GRASSDAWOOD', label):
        return 'other'
    if re.search(r'TRANS_|OWODWATRGRASS|MOUNTAINCLOSEGRASS|OWODWAGRASS', label):
        return 'transition'
    if re.search(r'OWODFLGRASS|GROUNDSTONES|VOLCANO_GROUND', label):
        return 'ground'
    if re.search(r'OLDSTONEPATH|PFLASTER|COBBLE|PAVING|FLAGSTONE|DUNGEONFLOOR|HAFENKAI_BODEN|SHRINEFLOOR', label):
        return 'paving'
    if re.search(r'PATH|_WEG|_ROAD', label):
        return 'road'
    if re.search(r'STONEWALL|MAUER|BROKENSTONE|BRICK|DUNGEONWALL|MAYA_WALL|OLDCAMP_WALL|TOWERWALL|STONEDRAGON_WALL', label):
        return 'masonry'
    if re.search(r'STONE_BIG|BOULDER', label):
        return 'boulder'
    if re.search(r'CAVEWALL|ICECAVE', label) or (wc.is_cave_room(name) and kind == 'rock'):
        return 'cave'
    if re.search(r'ROCKARCH|STONEARCH|FELSBOGEN', label):
        return 'arch'
    if re.search(r'DIRTYGROUND|OW_SURFACE_(WASTELAND|GRASSSTONES)', label):
        return 'ground'
    if kind in wc.NATURAL:
        return kind
    return 'other'


def load(world):
    positions, uvs, materials, flags = [], [], [], []
    records = {}
    for cell in world_manifest.cells(world):
        doc, blob = cg.read_glb(world / cell.draw)
        # Native world chunks have a single 0.01 scale node. Read raw centimetres.
        if len(doc['nodes']) != 1 or doc['nodes'][0].get('scale') != [0.01] * 3:
            raise ValueError(f'{cell.draw}: expected an original centimetre chunk')
        for mesh in doc['meshes']:
            for prim in mesh['primitives']:
                if prim.get('mode', 4) != 4:
                    raise ValueError(f'{cell.draw}: expected triangle lists')
                rec = cg.material_record(doc, prim['material'])
                index = rec['index']
                if records.setdefault(index, rec) != rec:
                    raise ValueError(f'{cell.draw}: conflicting material {index}')
                attr = prim['attributes']
                ids = cg.accessor(doc, blob, prim['indices']).reshape(-1, 3)
                positions.append(cg.accessor(doc, blob, attr['POSITION'])[ids])
                uvs.append(cg.accessor(doc, blob, attr['TEXCOORD_0'])[ids])
                materials.append(np.full(len(ids), index, np.int32))
                bits = cg.accessor(doc, blob, prim['extras']['gothic']['flags'])
                if len(bits) != len(ids):
                    raise ValueError(f'{cell.draw}: missing polygon flags')
                flags.append(bits[:, 0])
    triangles = np.concatenate(positions)
    triangles[:, :, 0] *= -1
    return triangles, np.concatenate(uvs), np.concatenate(materials), np.concatenate(flags), records


def write_materials(path, triangles, uv, area, materials, flags, records, sectors):
    # A portal may share a source index with visible triangles.
    codes, inverse, counts = np.unique(materials * 2 + ((flags & 3) != 0), return_inverse=True, return_counts=True)
    order = np.argsort(inverse, kind='stable')
    keys, families = [], []
    with path.open('w', newline='', encoding='utf-8') as file:
        writer = csv.writer(file)
        writer.writerow(['material', 'name', 'key', 'family', 'group', 'collision', 'triangles', 'area_m2',
                         'min_x_cm', 'min_y_cm', 'min_z_cm', 'max_x_cm', 'max_y_cm', 'max_z_cm',
                         'm_per_uv_p10', 'm_per_uv_p50', 'm_per_uv_p90', 'room_with_portal'])
        for code, ids in zip(codes, np.split(order, counts.cumsum()[:-1])):
            index = int(code // 2)
            rec = records[index]
            key = rec['texture'].upper()
            kind = 'portal' if code & 1 else family(rec['name'], key, rec['group'])
            keys.append(key)
            families.append(kind)
            p = triangles[ids].reshape(-1, 3)
            # Equivalent isotropic repeat from the UV Jacobian, per nondegenerate face.
            a, b = (uv[ids, 1:].astype(np.float64) - uv[ids, :1]).transpose(1, 0, 2)
            uv_area = np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]) / 2
            valid = (uv_area > 0) & (area[ids] > 0)
            scale = np.sqrt(area[ids][valid] / uv_area[valid])
            stats = np.percentile(scale, [10, 50, 90]) if scale.size else ['', '', '']
            room = rec['name'].upper().removeprefix('S:').removesuffix('_' + Path(key).stem)
            writer.writerow([index, rec['name'], key, kind, rec['group'], int(not rec['disable_collision']),
                             len(ids), area[ids].sum(), *p.min(axis=0), *p.max(axis=0), *stats, room if room in sectors else ''])
    return np.asarray(keys)[inverse], np.asarray(families)[inverse]


def write_edges(path, triangles, uv, normals, materials, keys):
    # Each directed side is addressed by 3 * triangle + local start corner.
    # Weld before classifying. UV splits and chunk boundaries duplicate vertices.
    _, ids = np.unique(cg.position_keys(triangles), axis=0, return_inverse=True)
    start = ids.reshape(-1)
    end = np.roll(ids.reshape(-1, 3), -1, axis=1).ravel()
    reverse = start > end
    lo = np.minimum(start, end)
    hi = np.maximum(start, end)
    order = np.lexsort((hi, lo))
    first = np.r_[0, 1 + np.flatnonzero((np.diff(lo[order]) != 0) | (np.diff(hi[order]) != 0))]
    count = np.diff(np.r_[first, len(order)])
    sides = order[first]
    owner, corner = np.divmod(sides, 3)
    delta = triangles[owner, corner].astype(np.float64) - triangles[owner, (corner + 1) % 3]
    lengths = np.linalg.norm(delta, axis=1) / 100

    def endpoints(side):
        face, k = np.divmod(side, 3)
        return uv[face[:, None], (k[:, None] + np.stack((reverse[side], ~reverse[side]), axis=1)) % 3]

    paired = count == 2
    left, right = sides[paired], order[first[paired] + 1]
    a, b = left // 3, right // 3
    # Ignore a common integer translation of both UV endpoints on repeating maps.
    shift = endpoints(left).astype(np.float64) - endpoints(right)
    split = np.any(np.abs(shift - np.rint(shift[:, :1])) > 1e-5, axis=(1, 2))
    same = (keys[a] == keys[b]) & (keys[a] != '')
    crease = np.einsum('ij,ij->i', normals[a], normals[b]) <= np.cos(np.pi / 4)
    rows = defaultdict(lambda: [0, 0.0])
    for i, n in enumerate(count):
        if n == 1:
            row = (str(materials[owner[i]]), '', 'open', '', '')
        elif n > 2:
            owners = materials[order[first[i]:first[i] + n] // 3]
            row = ('|'.join(map(str, sorted(owners))), '', 'nonmanifold', '', '')
        else:
            continue
        rows[row][0] += 1
        rows[row][1] += lengths[i]
    for m, k, is_same, seam, hard, length in zip(materials[a], materials[b], same, split, crease, lengths[paired]):
        row = (str(min(m, k)), str(max(m, k)), 'adjacent', str(int(seam)) if is_same else '', str(int(hard)))
        rows[row][0] += 1
        rows[row][1] += length
    with path.open('w', newline='', encoding='utf-8') as file:
        writer = csv.writer(file)
        writer.writerow(['material_a', 'material_b', 'type', 'uv_seam', 'hard', 'edges', 'length_m'])
        for row, totals in sorted(rows.items()):
            writer.writerow([*row, *totals])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base', type=Path)
    parser.add_argument('world', choices=['NEWWORLD', 'OLDWORLD', 'ADDONWORLD'])
    parser.add_argument('outdir', type=Path)
    args = parser.parse_args()
    base = args.base if (args.base / 'worlds').is_dir() else args.base / 'content'
    triangles, uv, materials, flags, records = load(base / 'worlds' / args.world)
    a, b, c = triangles.astype(np.float64).transpose(1, 0, 2)
    cross = np.cross(b - a, c - a)
    norm = np.linalg.norm(cross, axis=1)
    valid = norm > 0
    args.outdir.mkdir(parents=True, exist_ok=True)
    prefix = args.outdir / args.world
    # Original portal polygons need not be present in the draw mesh.
    sectors = json.loads((base / 'worlds' / args.world / 'sectors.json').read_text())['sectors']
    rooms = {s['name'].upper() for s in sectors if s['portal_polygon_indices']}
    keys, families = write_materials(args.outdir / f'{args.world}_materials.csv', triangles, uv, norm / 20000,
                                     materials, flags, records, rooms)
    write_objects(base, args.world, args.outdir, set(keys[(flags & 3) == 0]) - {""})
    np.savez(prefix.with_suffix('.npz'), triangles=triangles, uvs=uv, keys=keys, families=families,
             flags=flags, materials=materials)
    write_edges(args.outdir / f'{args.world}_edges.csv', triangles[valid], uv[valid],
                cross[valid] / norm[valid, None], materials[valid], keys[valid])


if __name__ == '__main__':
    main()
