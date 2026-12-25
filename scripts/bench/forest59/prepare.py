"""Prepare a portable copy of the forest probe from the V4.5 pilot assets."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys

import numpy as np
from PIL import Image
from scipy.interpolate import LinearNDInterpolator
from scipy.spatial import Delaunay
from scipy.spatial.transform import Rotation

# OpenGothic centimetres to UE centimetres, X forward, Y right, Z up.
B = np.array([[1., 0, 0], [0, 0, -1], [0, 1, 0]])
VIEWS = [
    ('inside', [54140, 1760, -10780], [60000, 2060, -10780]),
    ('near-30', [48765, 6679, -3156], [54140, 2190, -10780]),
    ('far-100', [42364, 1808, -8973], [54140, 2490, -10780]),
    ('far-300', [23216, 11160, -8618], [54140, 2490, -10780]),
    ('close', [51888, 1698, -10754], [51888, 1698, -11054]),
]


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fit(src, templates, names, matrices):
    """Remove shear for both cookers, preserving the attachment point of each shoot."""
    # Minimise mean vertex displacement using one second moment matrix per template.
    # Alternate weighted orthogonal Procrustes with a diagonal least squares solve.
    moments = {}
    for name, (vertices, _) in templates.items():
        xyz = vertices['position'].astype(float)
        moments[name] = xyz.T @ xyz / len(xyz)
    cov = np.array([moments[name] for name in names])
    linear = matrices[:, :, :3]
    u, _, v = np.linalg.svd(linear)
    rotation = u @ v
    scale = (rotation * linear).sum(1)
    for _ in range(36):
        u, _, v = np.linalg.svd((linear @ cov) * scale[:, None, :])
        rotation = u @ v
        scale = (rotation * (linear @ cov)).sum(1) / np.diagonal(cov, axis1=1, axis2=2)
        scale = np.maximum(scale, 1.e-6)
    if np.min(scale) <= .05 or np.min(np.linalg.det(rotation)) < .9999999:
        raise ValueError('Degenerate transform')
    fitted = matrices.copy()
    fitted[:, :, :3] = rotation * scale[:, None, :]
    quats = Rotation.from_matrix(B @ rotation @ B.T).as_quat()
    positions = matrices[:, :, 3] @ B.T
    parts = {Path(name).stem: [] for name in templates}
    rows = []
    raw = (src / 'instances.txt').read_bytes()
    if raw != (src / 'full/instances.txt').read_bytes():
        raise ValueError('Different near and full placements')
    for i, line in enumerate(raw.decode().splitlines()):
        name = names[i]
        skin = list(map(int, line.split()[13:]))
        rows.append(' '.join([name, *(format(x, '.17g') for x in fitted[i].ravel()), *map(str, skin)]))
        parts[Path(name).stem].append([i, positions[i].tolist(), quats[i].tolist(),
                                       scale[i, [0, 2, 1]].tolist(), *skin])
    for folder in (src, src / 'full'):
        (folder / 'instances.txt').write_bytes(('\n'.join(rows) + '\n').encode())
    return fitted, parts


def cook(converter, src, native, glb, thinning):
    content = native / 'content'
    target = content / 'meshes/trees_fir/OWN_TREE_FIR_A.glb'
    target.parent.mkdir(parents=True)
    shutil.copyfile(glb, target)
    (content / 'meshes/meshes.json').write_text('{"OWN_TREE_FIR_A": {"glb": "trees_fir/OWN_TREE_FIR_A.glb"}}\n')
    shutil.copytree(src / 'materials', content / 'materials')
    coarse = src / 'coarse.firg'
    thinning.write_crown(src, coarse)
    subprocess.run([converter, 'cook-tree-clod', coarse, src / 'materials/materials.json', target,
                    src / 'geometry-rig.json', '--voxel-cm', '4', '--transition-error-mult', '0.35,0.65',
                    '--shoots', src / 'instances.txt', '--voxel-source', src / 'full/instances.txt',
                    '--crown-motion', 'adaptive'], check=True)
    shoots = target.with_suffix('.shoots')
    # The v1 companion must stay next to its .clod until both CRCs have been checked.
    shoots.write_bytes(thinning.build(src, shoots))
    return shoots


def check_geometry(shoots, parts, templates, fitted, original):
    packed = np.fromfile(shoots, dtype='<u4')
    records = packed[packed[5]:packed[5]+28*7175].reshape(-1, 28)
    if not np.array_equal(records[:, :12].copy().view('<f4'), fitted.reshape(-1, 12).astype('<f4')):
        raise ValueError('OpenGothic placements do not match fitted transforms')
    between = np.zeros(len(fitted))
    errors = np.zeros(len(fitted))
    total = 0
    count = 0
    for name, rows in parts.items():
        rotation = Rotation.from_quat([x[2] for x in rows]).as_matrix()
        idx = np.array([x[0] for x in rows])
        linear = B.T @ (rotation * np.array([x[3] for x in rows])[:, None, :]) @ B
        if not np.array_equal(np.array([x[1] for x in rows]) @ B, fitted[idx, :, 3]):
            raise ValueError('Shoot root moved')
        xyz = templates[name+'.firg'][0]['position'].astype(float)
        packed_matrix = fitted[idx].astype('f')
        between[idx] = (np.linalg.norm(xyz, axis=1).max() *
                        np.linalg.norm(linear - packed_matrix[:, :, :3], axis=(1, 2))
                        + np.linalg.norm(fitted[idx, :, 3] - packed_matrix[:, :, 3], axis=1))
        for group in np.array_split(idx, max(1, len(idx)//5)):
            delta = xyz @ (fitted[group, :, :3] - original[group, :, :3]).transpose((0, 2, 1))
            squared = np.einsum('...j,...j->...', delta, delta)
            errors[group] = np.sqrt(squared.max(1))
            total += squared.sum()
            count += squared.size
    print('Packed OpenGothic vs UE upper bound (mm)', 10*between.max())
    print('Refit vs original RMS, max (mm), placements above 50 mm',
          10*np.sqrt(total/count), 10*errors.max(), np.count_nonzero(errors > 5))
    if between.max() >= .001:
        raise ValueError('Geometry mismatch between engines')


def terrain(write_mesh, trees):
    # One vertex under every trunk. Leave the approach from the west unobstructed.
    extras = ([[x, y, 1300.] for x in (15000, 78000) for y in (-15000, 24000)] +
              [[x, y, 1300.] for x in range(48000, 78000, 1300) for y in (-7100, 18100)] +
              [[x, y, 1300.] for y in range(-6300, 18400, 1200) for x in (49500, 75100)] +
              [[x, y, 500.] for x in (-100000, 200000) for y in (-150000, 150000)])
    pts = np.vstack((trees, extras))
    tri = Delaunay(pts[:, :2])
    floor = LinearNDInterpolator(tri, pts[:, 2])
    if not np.allclose(floor(trees[:, :2]), trees[:, 2], rtol=0, atol=1.e-6):
        raise ValueError('Ground does not meet trunk bases')
    a, b, c = pts[tri.simplices].transpose(1, 0, 2)
    up = np.cross(b-a, c-a)
    if not np.all(up[:, 2] > 0):
        raise ValueError('Unexpected terrain winding')
    normals = np.zeros_like(pts)
    for ids in tri.simplices.T:
        np.add.at(normals, ids, up)
    normals /= np.linalg.norm(normals, axis=1)[:, None]
    write_mesh('Ground', pts, normals, pts[:, :2]/200, tri.simplices[:, ::-1])
    views = []
    for name, eye, target in VIEWS:
        p = B @ eye
        if not p[2] - floor(*p[:2]) > 90:
            raise ValueError(f'Insufficient ground clearance at {name}')
        views.append(dict(name=name, eye=p.tolist(), target=(B @ target).tolist()))

    # Select the straight 19.2 m path furthest from the nearest trunk.
    ys = np.linspace(12700, 10780, 121)

    def clearance(x):
        dy = trees[:, 1] - np.clip(trees[:, 1], ys.min(), ys.max())
        return np.hypot(trees[:, 0]-x, dy).min()

    x = max(range(52100, 55200, 5), key=clearance)
    heights = floor(np.full(121, x), ys) + 180.
    if clearance(x) <= 240 or not np.isfinite(heights).all():
        raise ValueError('Invalid flythrough')
    track = [dict(frame=i, eye=[x, y, z], target=[x, y-1800, z+35])
             for i, (y, z) in enumerate(zip(ys, heights))]
    return views, track, len(tri.simplices)


def textures(src, dst):
    for mat in ('bark', 'boughs'):
        for kind, suffix in [('albedo', ''), ('orm', '_ORM')]:
            with Image.open(src / f'{mat}-{kind}.dds') as pixels:
                pixels.convert('RGB').save(dst / f'{mat}{suffix}.png')
        with Image.open(src / f'{mat}-normal.dds') as pixels:
            # DXT5nm tangent X is in alpha, Y in green. Both use the same UV orientation.
            xy = np.asarray(pixels)[:, :, [3, 1]]
            unit = xy.astype(np.float32)*(2/255)-1
            z = np.sqrt(np.maximum(0., 1.-(unit*unit).sum(axis=2)))
            normal = np.dstack((xy, np.rint((z+1)*127.5).astype(np.uint8)))
            Image.fromarray(normal).save(dst / f'{mat}_N.png')


def stage(project, src, layout, bark, wood, templates, names, parts):
    dst = project / 'SourceData'
    dst.mkdir()
    bounds = {}

    def write_mesh(name, xyz, normals, uv, ids):
        if not all(np.isfinite(a).all() for a in (xyz, normals, uv)) or ids.max() >= len(xyz):
            raise ValueError(f'Invalid mesh: {name}')
        with (dst / (name+'.bin')).open('wb') as f:
            f.write(struct.pack('<II', len(xyz), len(ids)))
            np.column_stack((xyz, normals, uv)).astype('<f4').tofile(f)
            ids.astype('<u4').tofile(f)
        bounds[name] = [xyz.min(0).tolist(), xyz.max(0).tolist()]

    for name, (vv, ft) in [('Trunk', (bark, wood)), *templates.items()]:
        write_mesh(Path(name).stem, vv['position'] @ B.T, vv['normal'] @ B.T, vv['uv'], ft)
    # Two bones and the share of the first one per trunk vertex, for the swaying tree in UE.
    skin = np.empty(len(bark), [('first', '<u2'), ('second', '<u2'), ('weight', '<f4')])
    skin['first'], skin['second'] = bark['bones'].T
    skin['weight'] = bark['weight'] / 255.
    skin.tofile(dst / 'Trunk.skin')
    trees = [[t['key'], (B @ t['position']).tolist(), t['yaw_deg']] for t in layout]
    views, track, faces = terrain(write_mesh, np.array([t[1] for t in trees]))
    scene = dict(trees=trees, parts=parts, static_views=views, run=track, run_hz=30,
                 axes='X forward, Y right, Z up, cm. Part quaternion order XYZW.',
                 vertical_fov=67.5, horizontal_fov=99.8159224115398, frame_pixels=[2560, 1440],
                 triangles={name: len(v[1]) for name, v in templates.items()},
                 wood_triangles=len(wood), source_triangles=sum(len(templates[n][1]) for n in names),
                 instance_sha256=sha(src / 'instances.txt'), ground_triangles=faces, bounds=bounds)
    textures(src / 'materials/trees_fir', dst)
    shutil.copyfile(src / 'geometry-rig.json', dst / 'geometry-rig.json')
    raw = json.dumps(scene, separators=(',', ':'), allow_nan=False) + '\n'
    (dst / 'forest.json').write_bytes(raw.encode())
    runtime = project / 'Content/Bench'
    runtime.mkdir(parents=True)
    shutil.copyfile(dst / 'forest.json', runtime / 'forest.json')
    files = {p.name: sha(p) for p in sorted(dst.iterdir())}
    (dst / 'sha256.json').write_text(json.dumps(files, indent=2)+'\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('renderer', 'base', 'converter', 'out'):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    sys.path.insert(0, str(args.renderer.resolve() / 'scripts/content/mesh3d/blender'))
    import fir_thinning
    import fir_reference
    import fir_needles

    base = args.base.resolve()
    layout = base / 'worlds/NEWWORLD/vobs.d/tree-cost.json'
    glb = base / 'meshes/trees_fir/OWN_TREE_FIR_A.glb'
    albedo = base / 'materials/trees_fir/boughs-albedo.dds'
    for path, digest in [
        (layout, '355d05139b08a51968a5d58aa6578857c903fec8ac3ec93d2f82ecb108134e6c'),
        (glb, 'e513a1f00b8251ecf5eee6dddb6d51ff28eb22b81ca314ea97d52e17d0f4b27b'),
        (albedo, 'c2660be4cb430cb32265dba4cdaf1e653773a86d6506d565f2fbfcbfde2bd8e2'),
    ]:
        if sha(path) != digest:
            raise ValueError(f'Expected V4.5 pilot input: {path}')
    root = args.out.resolve()
    root.mkdir(parents=True)
    bench = root / 'bench'
    src = root / 'tree'
    fir_needles.export(albedo, src, dynamic=True)
    bark, wood, templates, names, matrices, _, bones = fir_reference.read_tree(src / 'full')
    if (len(names), len(templates), len(wood), bones) != (7175, 15, 6422, 274):
        raise ValueError('Unexpected spruce')
    fitted, parts = fit(src, templates, names, matrices)
    source = Path(__file__).resolve().parent
    for name in ('ForestPass.ps1', 'viewer.html', 'compare.py', 'ridge.py', 'measure.py', 'series.py',
                 'Native/Build.ps1', 'Native/Forest.cpp', 'Native/Forest.cmake', 'Forest59/Forest59.uproject',
                 'Forest59/BuildForest.ps1', 'Forest59/BuildForest.py', 'Forest59/BuildWind.py',
                 'Forest59/Config/DefaultEngine.ini', 'Forest59/Config/DefaultGame.ini'):
        target = bench / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source / name, target)
    shutil.copyfile(source.parents[1] / 'windows/ryzen-storage.ps1', bench / 'Native/ryzen-storage.ps1')
    shutil.copytree(source / 'Forest59/Source', bench / 'Forest59/Source')
    shoots = cook(args.converter.resolve(), src, bench / 'Native', glb, fir_thinning)
    check_geometry(shoots, parts, templates, fitted, matrices)
    stage(bench / 'Forest59', src, json.loads(layout.read_bytes())['add'],
          bark, wood, templates, names, parts)
    sys.path.insert(0, str(bench / 'Forest59'))
    import BuildForest
    BuildForest.verify()
    inputs = [bench / 'Forest59/SourceData/forest.json', bench / 'Forest59/Content/Bench/forest.json',
              bench / 'Forest59/SourceData/Ground.bin', *(bench / 'Native/content').rglob('*')]
    hashes = {p.relative_to(bench).as_posix(): sha(p) for p in sorted(inputs) if p.is_file()}
    (bench / 'inputs.json').write_text(json.dumps(hashes, indent=2)+'\n')
    print('Verified both inputs in', bench)


if __name__ == '__main__':
    main()
