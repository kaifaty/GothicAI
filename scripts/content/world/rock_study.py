"""Offline rock comparison. Run without --base for the independent rock only."""
import argparse
import hashlib
from importlib.metadata import version
import json
from multiprocessing import get_context
from pathlib import Path
import resource
from time import perf_counter
import traceback

import numpy as np
from PIL import Image, ImageDraw

from rock_audit import audit
from rock_model import patch, standalone
from rock_preview import render

METHODS = ['base', *'ABCDE']


def digest(t):
    return hashlib.sha256(t.astype('<f8').tobytes()).hexdigest()


def terrain(base, ridge):
    import relief_inventory
    import relief_visibility as vis

    vis.WIDTH, vis.HEIGHT = 2560, 1440
    vis.FOCAL = 720 / np.tan(np.radians(30))
    views = json.loads((Path(__file__).parents[1] / 'relief_views.json').read_text())
    names = ['outer-ridge'] if ridge else ['akil-ledge-near', 'akil-ledge-slide-end', 'akil-ledge-far']
    cameras = [next(v for v in views if v['name'] == name) for name in names]
    t, uv, mat, flags, _ = relief_inventory.load(base / 'worlds/NEWWORLD')
    ids = [300618] if ridge else [226352, 226351, 226342, 226341, 226340, 226354, 226361, 226380]
    expected = ('17e7c086cfa024aa57bfa1fae2e942f7995f6bfd010c10acf7992adfe98bf8a4' if ridge else
                '208d186ca7b9364ef4146be7b6d56fb12403ec92d88a2211d1614e7718614c3b')
    if (hashlib.sha256(t[ids[0]].astype('<f4').tobytes()).hexdigest() != expected
            or not np.all(flags[ids] == (16 if ridge else 148))
            or not np.all(mat[ids] == mat[ids[0]])):
        raise ValueError('Unexpected L0 patch')
    keep = (flags & 3) == 0
    keep[ids] = False
    return cameras, t[keep].astype(float), t[ids, ::-1].astype(float)/100, uv[ids, ::-1]


def attributes(out, faces, uv, mesh, method):
    # Recover original per-corner UVs by projection on each parent plane.
    count = 3 if method == 'A' else len(mesh)//len(faces)
    owners = np.repeat(np.arange(len(faces)), [count] + [1 if method == 'A' else count]*(len(faces)-1))
    coords, offsets = [], []
    for i, (a, b, c) in enumerate(faces):
        points = mesh[owners == i]
        frame = np.array([b-a, c-a])
        ab = (points-a) @ np.linalg.pinv(frame)
        coords.append(uv[i, 0] + ab @ (uv[i, 1:]-uv[i, 0]))
        offsets.extend(np.linalg.norm(points-a-ab @ frame, axis=2).ravel())
    np.save(out, np.concatenate(coords))
    return count, float(np.max(offsets))


def independent_tile():
    y, x = np.indices((512, 512)) * (2*np.pi/512)
    grey = 145 + 15*np.sin(9*y+2*x+np.sin(5*x)) + 8*np.cos(31*x-44*y)
    return Image.fromarray((grey[..., None]*[1., .94, .84]).astype('uint8'))


def generate(source, method, seed):
    start = perf_counter()
    mesh = patch(source, method, seed) if source is not None else standalone(method, seed)
    return mesh, dict(generation_s=perf_counter()-start, rss_kib=resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,
                      bytes=mesh.nbytes, sha=digest(mesh))


def isolated(source, method, seed):
    # Avoid charging previous renders and retained meshes to the next method.
    with get_context('forkserver').Pool(1) as pool:
        return pool.apply(generate, (source, method, seed))


def study(out, name, methods, seed, data=None, tile=None):
    out.mkdir(parents=True, exist_ok=False)
    source = None
    if data:
        import akil_profile
        import relief_contours

        cameras, common, original, uv = data
        eyes = [(np.array(v['eye'])/100, np.array(v['target'])/100) for v in cameras]
        if name == 'akil':
            eyes.append(([342, 46, 15], [348, 46, 19]))
        origin = original[0].mean(axis=0)
        source = original-origin
        nearby = common[np.any(np.linalg.norm(common/100-origin, axis=2) < 45, axis=1), ::-1]/100
    else:
        eyes = [(eye, [0, 1.65, 0]) for eye in ([3, 2, -7.3], [6, 2.4, -3.9], [4, 4, -12])]
        tile = independent_tile()
    masks = {}
    sheet = Image.new('RGB', (320*(len(eyes)+3), 202*len(methods)), '#18212b')
    draw = ImageDraw.Draw(sheet)
    errors = []
    for row, method in enumerate(methods):
        try:
            mesh, record = isolated(source, method, seed)
            record.update(audit(mesh, source))
            np.save(out / method, mesh)
            if data:
                count, offset = attributes(out / (method+'-uv'), source, uv, mesh, method)
                record['max_offset_m'] = offset
                world = mesh+origin
                scene = akil_profile.scene(np.concatenate([common, world[count:, ::-1]*100]), world[:count, ::-1]*100)
                for camera in cameras:
                    key = camera['name']
                    frame, mask, stats = relief_contours.render(scene, camera)
                    if method == 'base':
                        masks[key] = mask
                    ref = masks[key]
                    record[key] = [*stats, int((ref ^ mask).sum()), *relief_contours.distances(ref, mask)]
                    if camera == cameras[0]:
                        contour = Image.fromarray(frame).resize((640, 360))
                del scene
                geometry = np.concatenate([nearby, world])
            else:
                geometry = mesh
                if seed == 17:
                    record['repeat'] = digest(standalone(method, seed)) == record['sha']
            start = perf_counter()
            images = [render(geometry, *eye) for eye in eyes]
            if not data:
                pixels = np.asarray(images[0])
                contour = Image.fromarray(np.where((pixels == 202).all(2), 255, 0).astype('uint8')).convert('RGB')
            images.extend([contour, render(geometry, *eyes[0], 'wire'), render(geometry, *eyes[0], tile)])
            record['render_s'] = perf_counter()-start
            for col, image in enumerate(images):
                image.save(out / f'{method}-{col}.png')
                sheet.paste(image.resize((320, 180)), (col*320, row*202+22))
            draw.text((8, row*202+4), f"{name}   {method}     {len(mesh)} triangles    seed {seed}", fill='white')
            line = json.dumps(record, default=lambda x: x.item())
            (out / f'{method}.json').write_text(line+'\n')
            print(name, seed, method, line, flush=True)
        except Exception:
            traceback.print_exc()
            errors.append(method)
    sheet.save(out / 'sheet.jpg', quality=94)
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('out', type=Path)
    parser.add_argument('--base', type=Path)
    parser.add_argument('--albedo', type=Path)
    parser.add_argument('--ridge', choices=METHODS[1:])
    args = parser.parse_args()
    if bool(args.base) != bool(args.albedo) or (args.ridge and not args.base):
        parser.error('Terrain needs both --base and --albedo')
    print({p: version(p) for p in ('numpy', 'scipy', 'trimesh', 'pillow', 'scikit-image',
                                    'fast-simplification', 'embreex', 'networkx')})
    errors = []
    if not args.ridge:
        for seed in (17, 43):
            errors.extend(study(args.out / str(seed), 'free', METHODS, seed))
    if args.base:
        tile = Image.open(args.albedo).convert('RGB').resize((1024, 1024))
        name = 'ridge' if args.ridge else 'akil'
        methods = ['base', args.ridge] if args.ridge else METHODS
        errors.extend(study(args.out / name, name, methods, 17, terrain(args.base, args.ridge), tile))
    if errors:
        raise SystemExit(f'Incomplete cases: {errors}')


if __name__ == '__main__':
    main()
