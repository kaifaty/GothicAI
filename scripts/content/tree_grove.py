"""Pack the reference trees or a layered grove as a standalone NEWWORLD content overlay."""
import argparse
from collections import Counter
from copy import deepcopy
import json
import subprocess
import sys
from pathlib import Path

import numpy as np

import fir_set

sys.path.insert(0, str(fir_set.BLENDER))
import fir_tree
import heartwood
import tree_check
import tree_glb


# Height, branch reach, stem radius (m), seed and retained shares at the two lower LODs.
# Keep a wood branch with wind weights even in the smallest distant sapling.
YOUNG = {'pole': (13., 3.35, .19, 53, (.48, .16)), 'young': (7., 2.15, .105, 117, (.48, .28)),
         'sapling': (2.8, 1.05, .045, 32, (.7, .48))}
SHRUB = 'NW_NATURE_BUSH_56P.3DS'

# Footprint, spacing, crown envelope over all LODs, height and ground offset (cm).
PROFILES = {
    'oak': ('OWN_TREE_HEARTWOOD', 450, 1050, 1850, 2950, -18),
    'fir': (fir_set.VISUAL, 210, 475, 540, 1850, -15),
    'pole': ('OWN_TREE_FIR_POLE', 145, 260, 415, 1350, -12),
    'young': ('OWN_TREE_FIR_YOUNG', 95, 160, 275, 740, -10),
    'sapling': ('OWN_TREE_FIR_SAPLING', 55, 85, 170, 380, -6),
    'shrub': (SHRUB, 65, 110, 255, 170, 40),
}


def younger(config, stage):
    height, reach, radius, seed, shares = YOUNG[stage]
    c = deepcopy(config)
    c.update(height=height, seed=seed, leader=min(.7, height*.14))
    c['trunk'].update(radius=radius, flare_radius=radius*1.7, sides=9)
    c['whorl'].update(first=max(.36, height*.09), skirt_reach=reach, branches=[5., 4.],
                      between=[0, 1, .7], step=[.42, .69], skirt=2)
    c['branch'].update(length=[reach, min(.42, reach*.25)], pitch_low=[4, -10, 23])
    c['stubs']['count'] = 0
    return c, shares


def crown_profile(config, form):
    c = deepcopy(config)
    w, b = c['whorl'], c['branch']
    if form == 'SPIRE':
        c['seed'] += 101
        w.update(first=c['height']*.245, skirt=1, missing=.09, weak=.08)
        b.update(profile=.84, pitch_low=[7, -4, 33], asymmetry=.08)
        reach = .69
    elif form == 'OPEN':
        c['seed'] += 212
        w.update(first=c['height']*.14, skirt=0, missing=.21, weak=.29)
        b.update(profile=.77, pitch_low=[-12, -32, 17], asymmetry=.36)
        reach = .86
    else:
        raise ValueError(f'Unknown crown form {form}')
    c['inner']['from'] = w['first']*.9
    w['skirt_reach'] *= reach
    b['length'][0] *= reach
    return c


def distribute_crowns(rows, families, recipe):
    """Choose after placement so changing a silhouette never moves a trunk."""
    pinned = {'grove-' + pin['id'] for pin in recipe['pinned']}
    for base, variants in families.items():
        trees = [row for row in rows if row['visual'] == base]
        assigned = []
        for row in sorted(trees, key=lambda r: (r['key'] not in pinned, r['key'])):
            point = np.array(row['position'][::2])
            if row['key'] not in pinned:
                nearest = sorted(assigned, key=lambda item: np.linalg.norm(point-item[0]))
                rng = np.random.default_rng([recipe['seed'], *row['key'].encode()])
                order = rng.permutation(variants).tolist()
                used = {name for _, name in nearest[:2]}
                row['visual'] = next(v for v in order if v not in used)
            assigned.append((point, row['visual']))


def spruce(config, shares=(.48, .16)):
    tree = fir_tree.build(config)
    yield tree.parts
    for share in shares:
        yield fir_tree.thin(tree, share, seed=config['seed']).parts


def verify(path, source):
    parts = tree_glb.read(path)
    if len(parts) != 2:
        raise ValueError(f'{path}: expected wood and foliage')
    for part, original in zip(parts, source):
        index = part['index']
        pos = part['position']
        if (index.min() < 0 or index.max() >= len(pos)
                or not np.isfinite(pos).all() or not np.isfinite(part['uv']).all()
                or not np.allclose(np.linalg.norm(part['normal'], axis=1), 1., atol=.001)
                or not np.array_equal(part['colour'], original['colour'])
                or part['name'] != original['name']):
            raise ValueError(f'{path}: invalid geometry or attribute mismatch')
    bark, leaves = parts
    root = bark['position'][:, 2] <= 0
    if (not root.any() or bark['colour'][root, :3].any() or bark['colour'][:, 2].any()
            or not bark['colour'][:, 0].any() or not leaves['colour'][:, 2].any()):
        raise ValueError(f'{path}: invalid branch or flutter weights')
    if bark['name'] == heartwood.BARK:
        points, inverse = np.unique(bark['position'], axis=0, return_inverse=True)
        labels = tree_check.components(inverse.ravel()[bark['index']], len(points))
        if len(set(labels)) != 13:
            raise ValueError(f'{path}: expected one scaffold and twelve root fans, got {len(set(labels))}')


def export(folder, visual, levels, stage=None):
    record = dict(levels=[])
    for level, parts in enumerate(levels):
        path = folder / f'{visual}_{level}.glb'
        # gltfmesh.cpp shares the 16-bit MRM position pool across materials.
        if sum(len(part['position']) for part in parts) > 65535:
            raise ValueError(f'{path}: combined MRM position limit exceeded')
        if stage is not None:
            radius, height = PROFILES[stage][3:5]
            xyz = np.concatenate([part['position'] for part in parts]) * 100
            if np.linalg.norm(xyz[:, :2], axis=1).max() > radius or xyz[:, 2].max() > height:
                raise ValueError(f'{path}: crown exceeds {stage} placement bounds')
        counts = tree_glb.write(path, parts, visual)
        verify(path, parts)
        print(path.name, counts, flush=True)
        relative = f'{folder.name}/{path.name}'
        if level == 0:
            record['glb'] = relative
        else:
            record['levels'].append(dict(glb=relative, px=(350, 130)[level-1]))
    return record


def cook_spruce(textures, converter, work):
    """Build the wide adult spruce for Forest59. Keep the shared source outside runtime content."""
    import fir_needles
    import fir_thinning

    config = json.loads((fir_set.BLENDER / 'fir.json').read_text())
    tree = fir_tree.build(config)
    src = work / 'source'
    content = work / 'content'
    folder = content / 'meshes/grove'
    work.mkdir()
    folder.mkdir(parents=True)
    entry = export(folder, fir_set.VISUAL, [tree.parts], 'fir')
    target = content / 'meshes' / entry['glb']
    # Twig pixels occupy an unused strip in the original atlas. Never modify the input DDS.
    (work / 'cards/materials').mkdir(parents=True)
    fir_set.add_materials(work / 'cards', config, textures)
    albedo = work / 'cards/materials' / fir_set.FOLDER / 'boughs-albedo.dds'
    fir_needles.export_tree(tree, config, albedo, src, dynamic=True)
    (src / 'materials').rename(content / 'materials')
    coarse = src / 'coarse.firg'
    fir_thinning.write_crown(src, coarse)
    subprocess.run([converter, 'cook-tree-clod', coarse, content / 'materials/materials.json', target,
                    src / 'geometry-rig.json', '--voxel-cm', '4', '--transition-error-mult', '0.35,0.65',
                    '--shoots', src / 'instances.txt', '--voxel-source', src / 'full/instances.txt',
                    '--crown-motion', 'adaptive'], check=True)
    companion = target.with_suffix('.shoots')
    companion.write_bytes(fir_thinning.build(src, companion))
    fir_set.rewrite(content / 'meshes/meshes.json', {fir_set.VISUAL: {'glb': entry['glb']}})


def root_slope(world, x, z, *, pilot=False):
    # Fit the rise per world centimetre over the footprint, independently of mesh yaw.
    grid = np.mgrid[-450:451:50, -450:451:50].reshape(2, -1).T
    grid = grid[np.linalg.norm(grid, axis=1) <= 450]
    heights = fir_set.ground_heights(world, [x, z]+grid, reach=0)
    if not np.isfinite(heights).all():
        if pilot:
            return None
        raise ValueError(f'Missing terrain under tree at {x}, {z}')
    origin = heights[len(grid)//2]
    slope = np.linalg.lstsq(grid, heights-origin, rcond=None)[0]
    if pilot and (np.linalg.norm(slope) > .55 or np.abs(heights-origin-grid@slope).max() > 65):
        return None
    if np.linalg.norm(slope) > 1:
        raise ValueError(f'Unsupported slope at {x}, {z}')
    return float(origin), slope.round(5).tolist()


def replace_trees(world, bounds, out):
    """Select whole standing trees by stem, retaining outside crowns and fallen logs."""
    from world_classes import object_class

    lo, hi = bounds
    placements = json.loads((world / 'scene.json').read_text())['placements']
    models = [obj.get('model', {}) for obj in placements]
    names = {m['object_id']: m['name'] for m in models if 'object_id' in m and 'name' in m}
    removed, crowns = [], []
    for obj, model in zip(placements, models):
        name = names.get(model.get('ref'), model.get('name', ''))
        if obj['role'] != 'Model' or 'STUMPF' in name or object_class(name) != 'trees':
            continue
        point = np.array(obj['position'])[::2]
        if np.all(point >= lo) and np.all(point < hi):
            removed.append(obj['key'])
        else:
            crowns.append([np.array(obj['bounds'][k])[::2] for k in ('min', 'max')])
    crowns.extend(replace_woodland(world, bounds, out))
    print('Removed tree placements:', len(removed))
    return removed, np.asarray(crowns).reshape(-1, 2, 2)


def replace_woodland(world, bounds, out):
    """Match detached Gothic canopy and branch islands to stems across chunk seams."""
    import chunk_canon
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    from scipy.spatial import cKDTree

    lo, hi = bounds
    chunks, faces, materials = {}, [], []
    # Only the two forest meshes at NW_FARM2. Keep ground, ground decals and stumps.
    kinds = {'BARK_04', 'TREE_04', 'BRANCH_01', 'BRANCH_02', 'BRANCH_03',
             'BARK_02', 'TREE_NEEDLE_03'}
    for x in range(int(lo[0]//6400)-1, int(hi[0]//6400)+2):
        for z in range(int(lo[1]//6400)-1, int(hi[1]//6400)+2):
            path = world / 'chunks' / f'{x}_{z}.glb'
            if not path.exists():
                continue
            _, rows = chunk_canon._primitives(path)
            for i, (mat, tri, *_) in enumerate(rows):
                kind = mat['name'].removeprefix('NW_NATURE_')
                if kind in kinds:
                    chunks.setdefault(path, {})[i] = len(faces)
                    faces.append(tri['pos'])
                    materials.append(np.repeat(kind, len(tri)))
    if not faces:
        raise ValueError('Missing NW_FARM2 forest geometry')
    points = np.concatenate(faces) * [-1., 1., 1.]
    vertices = np.unique(points.reshape(-1, 3), axis=0, return_inverse=True)[1].reshape(-1, 3)
    edges = coo_matrix((np.ones(vertices.size), (vertices.ravel(), np.roll(vertices, 1, axis=1).ravel())))
    count, labels = connected_components(edges, directed=False)
    island = labels[vertices[:, 0]]
    first = np.unique(island, return_index=True)[1]
    kind = np.concatenate(materials)[first]
    low = np.full((count, 3), np.inf)
    high = -low
    np.minimum.at(low, island, points.min(axis=1))
    np.maximum.at(high, island, points.max(axis=1))
    center = (low[:, ::2]+high[:, ::2])*.5
    drop = np.zeros(count, dtype=bool)
    crowns = []
    # The broadleaf trunk has 53 faces, distinct from its 18/28/39-face limbs.
    pine = np.isin(kind, ('BARK_02', 'TREE_NEEDLE_03'))
    for group, stem in ((pine, kind == 'BARK_02'),
                        (~pine, (kind == 'BARK_04') & (np.bincount(island) == 53))):
        if not group.any():
            continue
        if not stem.any():
            raise ValueError('Unrecognised NW_FARM2 trunks')
        roots = center[stem]
        distance, owner = cKDTree(roots).query(center[group])
        owned = ((roots >= lo) & (roots < hi)).all(axis=1)
        drop[group] = owned[owner]
        if np.any(distance[owned[owner]] > 1800):
            raise ValueError('Unmatched forest geometry in grove')
        print('Landscape stems:', int(owned.sum()))
    for i in np.flatnonzero(~drop & np.isin(kind, ('TREE_04', 'TREE_NEEDLE_03'))):
        crowns.append([low[i, ::2], high[i, ::2]])
    masks = np.split(drop[island], np.cumsum([len(f) for f in faces])[:-1])
    out.mkdir(parents=True)
    for path, groups in chunks.items():
        cuts = {i: masks[k] for i, k in groups.items() if masks[k].any()}
        if not cuts:
            continue
        doc, rows = chunk_canon._primitives(path)
        parts, groups_out = [], []
        for i, (mat, tri, *attrs) in enumerate(rows):
            keep = ~cuts[i] if i in cuts else slice(None)
            if len(tri[keep]):
                parts.append(tri[keep].reshape(-1))
                groups_out.append((doc['materials'].index(mat), *(a[keep] if a is not None else None for a in attrs)))
        corners, indices = np.unique(np.concatenate(parts), return_inverse=True)
        runs = np.split(indices, np.cumsum([len(part) for part in parts])[:-1])
        chunk_canon._write(out / path.name, doc, doc, corners,
                           [(mi, run, *attrs) for (mi, *attrs), run in zip(groups_out, runs)])
    return crowns


def exclusion_boxes(world, bounds, removed):
    """Conservative XZ bounds of roads, fields, water, structures and solid objects."""
    from world.landscape_tuft_spots import chunk, material_class

    lo, hi = bounds
    boxes = []
    for cx in range(int(lo[0]//6400)-1, int(hi[0]//6400)+2):
        for cz in range(int(lo[1]//6400)-1, int(hi[1]//6400)+2):
            path = world / 'chunks' / f'{cx}_{cz}.glb'
            if not path.exists():
                if np.all((np.array([cx, cz])+1)*6400 > lo) and np.all(np.array([cx, cz])*6400 < hi):
                    raise ValueError(f'Missing landscape chunk {path}')
                continue
            for name, group, triangles, _, _ in chunk(path):
                if (material_class(name, group) in ('water', 'man-made')
                        or any(tag in name.upper() for tag in ('PATH', 'ACKER', 'SEEBODEN'))):
                    xz = triangles[:, :, [0, 2]]
                    boxes.extend(zip(xz.min(axis=1), xz.max(axis=1)))
    for obj in json.loads((world / 'scene.json').read_text())['placements']:
        if obj['key'] not in removed and (obj['collision'] or obj['role'] in ('Door', 'Use', 'Container')):
            boxes.append([np.asarray(obj['bounds'][k])[[0, 2]] for k in ('min', 'max')])
    boxes = np.asarray(boxes).reshape(-1, 2, 2)
    return boxes[((boxes[:, 1] >= lo-500) & (boxes[:, 0] <= hi+500)).all(axis=1)]


def candidates(recipe):
    for pin in recipe['pinned']:
        if pin['species'] not in ('oak', 'spruce'):
            raise ValueError(f"Unknown species for {pin['id']}")
        yield pin['id'], np.array(pin['xz_cm'], dtype=float), pin['species'] == 'oak', pin['yaw_deg'], True
    seen = set()
    for stand in recipe['stands']:
        name = stand['id']
        if not name or name in seen or not 0 <= stand['oak_share'] <= 1 or stand['radius_cm'] <= 0:
            raise ValueError(f'Invalid stand {name}')
        seen.add(name)
        rng = np.random.default_rng([recipe['seed'], *name.encode()])
        for i, (angle, distance, species, yaw) in enumerate(rng.random((192, 4))):
            direction = np.array([np.cos(angle*2*np.pi), np.sin(angle*2*np.pi)])
            point = (stand['center_cm'] + direction * stand['radius_cm'] * np.sqrt(distance)).round(1)
            yield f'{name}-{i}', point, species < stand['oak_share'], round(yaw*360, 1), False


def mixed_grove(world, recipe, out):
    sys.path.insert(0, str(fir_set.HERE / "world"))
    if recipe['format'] != 1 or recipe['world'] != world.name or world.name != fir_set.WORLD:
        raise ValueError('Expected NEWWORLD grove format 1')
    bounds = np.asarray(recipe['bounds_cm']).reshape(2, 2)
    if not np.isfinite(bounds).all() or np.any(bounds[0] >= bounds[1]):
        raise ValueError('Invalid grove extent')
    removed, crowns = [], np.empty((0, 2, 2))
    replace = recipe.get('replace_existing', False)
    if type(replace) is not bool:
        raise ValueError('replace_existing must be boolean')
    if replace:
        if np.any(bounds[0] < [15000, 6500]) or np.any(bounds[1] > [35000, 26500]):
            raise ValueError('Landscape replacement is limited to the NW_FARM2 pilot')
        removed, crowns = replace_trees(world, bounds, out / 'chunks')
    boxes = exclusion_boxes(world, bounds, set(removed))
    net = json.loads((world / 'waynet.json').read_text())['waynet']
    points = np.array([p['position'][::2] for p in net['points']])
    a, b = points[np.asarray(net['edges'])].transpose(1, 0, 2)
    ab = b-a
    length2 = np.maximum(1., (ab*ab).sum(axis=1))
    circles = np.asarray(recipe['clearings_cm'] + recipe['protected_cm'], dtype=float)
    if not circles.size:
        circles = np.empty((0, 3))
    if circles.ndim != 2 or circles.shape[1] != 3:
        raise ValueError('Expected X, Z and radius for each exclusion circle')
    if not np.isfinite(circles).all() or np.any(circles[:, 2] <= 0):
        raise ValueError('Invalid exclusion radius')
    openings = circles[:len(recipe['clearings_cm'])]
    floors = []
    if replace:
        for x, z, radius in openings:
            # Use the lowest receiver on the slope, including a sample at the centre.
            steps = int(np.ceil(radius/100))
            offsets = np.mgrid[-steps:steps+1, -steps:steps+1].reshape(2, -1).T * (radius/steps)
            probes = offsets[np.linalg.norm(offsets, axis=1) <= radius] + [x, z]
            heights = fir_set.ground_heights(world, probes, 0)
            if not np.isfinite(heights).any():
                raise ValueError('Missing terrain in light window')
            floors.append(np.nanmin(heights))
    floors = np.array(floors)
    placed, taken, skipped, keys = [], [], Counter(), set()

    def place(key, point, stage, yaw):
        visual, radius, spacing, crown, height, offset = PROFILES[stage]
        oak = stage == 'oak'
        if (np.any(point-radius < bounds[0]) or np.any(point+radius > bounds[1])
                or np.any(np.linalg.norm(circles[:, :2]-point, axis=1) < circles[:, 2]+radius)):
            return 'reserve'
        if replace:
            nearest = np.clip(point, crowns[:, 0], crowns[:, 1])
            if np.any(np.linalg.norm(nearest-point, axis=1) < crown):
                return 'existing canopy'
        if any(np.linalg.norm(point-other) < spacing+r for other, r in taken):
            return 'spacing'
        t = np.clip(((point-a)*ab).sum(axis=1)/length2, 0, 1)
        if np.any(np.linalg.norm(point-a-t[:, None]*ab, axis=1) < radius+175):
            return 'route'
        if np.any(((boxes[:, 1] >= point-radius) & (boxes[:, 0] <= point+radius)).all(axis=1)):
            return 'obstacle'
        x, z = point.tolist()
        probes = point + np.array([[0, 0], [radius, 0], [-radius, 0], [0, radius], [0, -radius]])
        y = fir_set.ground_heights(world, probes, 0)
        if not np.isfinite(y).all() or np.ptp(y) > (450 if oak else min(110, radius*.9)):
            return 'terrain'
        if replace:
            # At noon Sky::updateLight points toward -X. Project the crown down
            # to each clearing, using game minutes since midnight.
            noon_slope = .56 * (789-285)/(720-285)
            top = y[0] + height
            shadow = np.maximum(0, top-floors) * noon_slope
            delta = openings[:, :2]-point
            delta[:, 0] -= np.clip(delta[:, 0], 0, shadow)
            if np.any(np.linalg.norm(delta, axis=1) < openings[:, 2]+crown):
                return 'light window'
        row = dict(key=f'grove-{key}', kind='mesh', visual=visual, yaw_deg=yaw, collision='none')
        ground = float(y[0])
        if oak:
            fit = root_slope(world, x, z, pilot=True)
            if fit is None:
                return 'footprint'
            ground, row['root_slope'] = fit
        row['position'] = [x, round(ground+offset, 1), z]
        placed.append(row)
        taken.append((point, spacing))

    for key, point, oak, yaw, pinned in candidates(recipe):
        if (key in keys or not key or point.shape != (2,) or not np.isfinite(point).all()
                or not np.isfinite(yaw)):
            raise ValueError(f'Invalid placement {key}')
        keys.add(key)
        reason = place(key, point, 'oak' if oak else 'fir', yaw)
        if reason:
            if pinned:
                raise ValueError(f'Pinned tree {key} rejected: {reason}')
            skipped[reason] += 1
    if len({p['visual'] for p in placed}) != 2:
        raise ValueError('Mixed grove requires both oak and spruce')
    # One generation from the original stand. Smaller strata cannot displace
    # a parent or alter the random stream for the next group.
    adults = placed.copy()
    layers = recipe.get('understory', {})
    if not isinstance(layers, dict) or set(layers).difference(YOUNG, {'shrub'}):
        raise ValueError('Expected understory counts for pole, young, sapling or shrub')
    for stage in (*YOUNG, 'shrub'):
        if stage not in layers:
            continue
        limit = layers[stage]
        if type(limit) is not int or not 1 <= limit <= 18:
            raise ValueError(f'Invalid understory count for {stage}')
        for parent in adults:
            key = parent['key'].removeprefix('grove-') + '-' + stage
            rng = np.random.default_rng([recipe['seed'], *key.encode()])
            center = np.array(parent['position'][::2])
            bearing = rng.uniform(0, 2*np.pi)
            placed_here = 0
            for i, (angle, distance, yaw) in enumerate(rng.random((18, 3))):
                angle = bearing + angle*3.7
                point = center + (600 + distance*1150)*np.array([np.cos(angle), np.sin(angle)])
                candidate = f'{key}-{i}'
                if candidate in keys:
                    raise ValueError(f'Duplicate placement {candidate}')
                keys.add(candidate)
                reason = place(candidate, point.round(1), stage, round(yaw*360, 1))
                if reason:
                    skipped[reason] += 1
                else:
                    placed_here += 1
                    if placed_here == limit:
                        break
    print('Rejected:', dict(skipped), flush=True)
    return placed, removed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('oak', type=Path)
    parser.add_argument('fir', type=Path)
    parser.add_argument('world', type=Path, help='NEWWORLD directory with landscape chunks')
    parser.add_argument('out', type=Path)
    parser.add_argument('--layout', type=Path, help='Mixed grove recipe instead of the four reference trees')
    args = parser.parse_args()
    config = json.loads((fir_set.BLENDER / 'fir.json').read_text())
    recipe = json.loads(args.layout.read_text()) if args.layout else None
    out = args.out
    out.mkdir()
    folder = out / 'meshes/grove'
    folder.mkdir(parents=True)
    oak = 'OWN_TREE_HEARTWOOD'
    fir = fir_set.VISUAL
    meshes = {oak: export(folder, oak, heartwood.build(args.oak))}
    families = {}
    vary = recipe.get('vary_crowns', False) if recipe is not None else False
    if type(vary) is not bool:
        raise ValueError('vary_crowns must be boolean')
    for stage in ('fir', *YOUNG):
        if stage != 'fir' and (recipe is None or stage not in recipe.get('understory', {})):
            continue
        visual = PROFILES[stage][0]
        profile, shares = (config, (.48, .16)) if stage == 'fir' else younger(config, stage)
        meshes[visual] = export(folder, visual, spruce(profile, shares), stage)
        if vary:
            families[visual] = [visual]
            # Retain wind-bearing limbs and stay within the original height envelope.
            far = {'pole': .22, 'young': .40}.get(stage, shares[1])
            for form in ('SPIRE', 'OPEN'):
                name = f'{visual}_{form}'
                levels = spruce(crown_profile(profile, form), (shares[0], far))
                meshes[name] = export(folder, name, levels, stage)
                families[visual].append(name)
    fir_set.rewrite(out / 'meshes/meshes.json', meshes)
    textures = out / 'materials/grove'
    textures.mkdir(parents=True)
    fir_set.add_materials(out, config, args.fir)
    heartwood.textures(args.oak, textures, fir_set.sibling('test-material.py'),
                       fir_set.sibling('glb_cards.py'), fir_set.sibling('megascans_pilot.py'))
    materials = {}
    for key, name, role in (('bark', heartwood.BARK, 'bark'), ('leaves', heartwood.LEAVES, 'boughs')):
        maps = {kind: f'grove/{key}-{kind}.dds' for kind in ('albedo', 'normal', 'orm')}
        materials[name+'.TGA'] = dict(maps, scale=1., antitile='off', antitile_cell=1.,
                                      foliage=fir_set.FOLIAGE[role])
    leaves = materials[heartwood.LEAVES+'.TGA']
    leaves['two_sided'] = 'same'
    leaves['foliage'] = dict(leaves['foliage'], translucency=.52)
    fir_set.rewrite(out / 'materials/materials.json', materials)
    layer = out / 'worlds/NEWWORLD/vobs.d/grove.json'
    layer.parent.mkdir(parents=True)
    removed = []
    if args.layout:
        added, removed = mixed_grove(args.world, recipe, layer.parent.parent)
    else:
        added = [dict(key=f'grove-{fir}', kind='mesh', visual=fir, position=fir_set.EYE_ROW[3],
                      yaw_deg=0., collision='none')]
        for key, x, z in (('west', 47701.2, -294.6), ('crest', 49400., -1700.), ('east', 50900., -1000.)):
            height, slope = root_slope(args.world, x, z)
            added.append(dict(key=f'grove-{oak}-{key}', kind='mesh', visual=oak,
                              position=[x, round(height-18, 1), z], root_slope=slope,
                              yaw_deg=0., collision='none'))
    if families:
        distribute_crowns(added, families, recipe)
    print('Placed:', dict(Counter(row['visual'] for row in added)), flush=True)
    payload = dict(format=1, add=added)
    if removed:
        payload['remove'] = removed
    layer.write_text(json.dumps(payload, indent=2)+'\n')
    if (layer.parent.parent / 'chunks').exists():
        import world_cook
        publication = world_cook.Publication(args.world, layer.parent.parent, world_cook.converter(None),
                                             'Re-export with a matching content-convert')
        if publication.finish():
            raise ValueError('Could not verify grove landscape')


if __name__ == '__main__':
    main()
