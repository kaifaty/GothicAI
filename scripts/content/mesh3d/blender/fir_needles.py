"""Export spruce A templates, a packing probe and the near sector for the 3 m camera.

    python fir_needles.py BOUGHS-ALBEDO.dds OUTPUT [--dynamic]

Use the same atlas and rig as fir_nanite.py. The templates are in metres until FIRG export.
The placement file maps engine centimetres to engine centimetres, one 3x4 matrix per bough.
With --dynamic, use OUTPUT/instances.txt for --shoots and OUTPUT/full/instances.txt
for --voxel-source. OUTPUT/mixed/instances.txt is a higher detail comparison for
--shoots that can exhaust the sun pair budget. All use OUTPUT/materials.
"""
from __future__ import annotations

import argparse
from itertools import product
import json
import shutil
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

import fir_boughs
import fir_nanite
import fir_tree
import tree_glb


def linear(srgb):
    c = np.asarray(srgb, np.float32) / 255.
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def palette(rgba):
    """Find opaque bilinear samples exactly on the 1/1024 UV grid of the 2048 atlas."""
    if rgba.shape != (2048, 2048, 4):
        raise ValueError('Expected the 2048² spruce A atlas')
    taps = np.stack([rgba[y:2046+y:2, x:2046+x:2] for y in (1, 2) for x in (1, 2)])
    y, x = np.nonzero(taps[:, :, :, 3].min(axis=0) == 255)
    if not len(y):
        raise ValueError('No opaque samples in the bough atlas')
    rgb = linear(taps[:, y, x, :3]).mean(axis=0)
    colours, first = np.unique(rgb, axis=0, return_index=True)
    return cKDTree(colours), (np.column_stack((x[first], y[first])) + 1) / 1024.


def twig_atlas(albedo, dest, atlas):
    """Fill the unused 512x96 strip below the sparse shoot. Leave all other BC blocks intact."""
    from scipy.ndimage import gaussian_filter, map_coordinates
    sys.path.insert(0, str(fir_boughs.HERE.parents[3] / 'character-tool/src'))
    from character_tool.body.dds import bc1, bc3, blocks, downsample, quantize

    for cell in atlas['cells'].values():
        x, y, w, h = cell['cell']
        if x < 512 and y + h > 1952:
            raise ValueError('The spruce twig strip overlaps a bough')
    if albedo.parent.resolve() == dest.resolve():
        raise ValueError('Use a separate output directory for the spruce material')
    dest.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(4107)
    y, x = np.mgrid[0:96, 0:512]

    def noise(sy, sx):
        a = gaussian_filter(rng.normal(size=x.shape), (sy, sx))
        return (a - a.mean()) / a.std()

    # Wavy longitudinal fibres, interrupted by short transverse lenticels.
    warp = y + 2.2 * noise(12, 22) + .46 * noise(4, 6)
    fibre = map_coordinates(noise(1.35, 14), [warp, x], mode='reflect')
    fleck = np.maximum(noise(.65, 2.2) - 1.7, 0)
    scars = np.maximum(noise(3.3, 1.4) - 1.65, 0)
    cracks = np.maximum(-fibre - .85, 0)
    grain = noise(.45, .65)
    flakes = noise(3, 5.5)
    rims = np.exp(-((flakes + .62) / .24)**2)
    light = (.13 * noise(6, 19) + .13 * fibre + .08 * grain + .12 * flakes -
             .37 * rims + .22 * fleck + .47 * scars - .22 * cracks)
    height = .38 * fibre + .11 * grain + .32 * fleck + .85 * scars - .5 * cracks - .6 * rims
    dv, du = np.gradient(height)
    normal = np.ones((*x.shape, 4))
    length = np.sqrt(1 + du**2 + dv**2)
    normal[..., 3], normal[..., 1] = .5 - .5 * du / length, .5 - .5 * dv / length
    tint = np.ones_like(normal)
    tint[..., :3] = np.exp(light[..., None]) * np.array([39., 28., 20.]) / 255
    orm = np.stack((1. - .15 * cracks, .81 - .09 * light, np.zeros_like(light)), axis=2)
    for name, image, size, codec in (('albedo', tint, 2048, bc3), ('normal', normal, 2048, bc3),
                                     ('orm', downsample(orm), 1024, bc1)):
        path = albedo.with_name(f'boughs-{name}.dds')
        data = bytearray(path.read_bytes())
        if (data[:4] != b'DDS ' or struct.unpack_from('<II', data, 12) != (size, size)
                or data[84:88] != (b'DXT5' if codec == bc3 else b'DXT1')):
            raise ValueError(f'Unexpected spruce atlas format: {path}')
        offset = 128
        # Stop before a compression block would cross into a neighbouring chart.
        while image.shape[0] % 4 == 0:
            h, w = image.shape[:2]
            patch = codec(blocks(quantize(image)))
            stride = patch.shape[1]
            level = np.frombuffer(data, dtype=np.uint8, count=(size // 4)**2 * stride,
                                  offset=offset).reshape(size // 4, size // 4, stride)
            level[-h // 4:, :w // 4] = patch.reshape(h // 4, w // 4, stride)
            offset += level.nbytes
            size //= 2
            image = downsample(image)
        (dest / path.name).write_bytes(data)
        bark = path.with_name(f'bark-{name}.dds')
        shutil.copyfile(bark, dest / bark.name)
    shutil.copyfile(albedo.parent.parent / 'materials.json', dest.parent / 'materials.json')


def twig_uv(uv, positions, stems):
    """Keep the five ring vertices welded. Fold the chart around the hidden side."""
    for k, (first, count) in enumerate(stems):
        sl = slice(first, first + count * 5)
        rings = positions[sl].reshape(count, 5, 3)
        centre = rings.mean(axis=1)
        step = np.linalg.norm(np.diff(centre, axis=0), axis=1).mean()
        period = max(2, round(.16 / step))
        phase = (np.arange(count) + 7 * k) % (2 * period)
        u = 16 + 480 * np.minimum(phase, 2 * period - phase) / period
        radius = np.linalg.norm(rings[:, 0] - centre, axis=1)
        span = np.clip(9500 * radius, 10., 68.)
        base = 1966 + (68 - span) * ((k * .618034) % 1)
        v = base[:, None] + span[:, None] * np.array([0., .5, 1., .68, .22])
        uv[sl, 0] = np.repeat(u, 5) / 2048
        uv[sl, 1] = v.ravel() / 2048


def profile(part, compact):
    # Round to the same float32 centimetres as the accepted FIRG reference.
    v = np.zeros(len(part['position']), dtype=fir_nanite.VERTEX)
    v['position'] = 100 * fir_nanite.engine_axes(part['position'])
    v['uv'], v['colour'], v['lock'] = part['uv'], part['colour'], part['skin'][:, 3]
    v, faces = fir_nanite.slender_needles(v, part['index'], compact=compact)
    pos = v['position'] @ fir_nanite.engine_axes(np.eye(3)).T / 100
    normal = vertex_normals(pos, faces)
    skin = np.zeros((len(pos), 4), np.uint16)
    skin[:, 2], skin[:, 3] = 255, v['lock']
    return dict(position=pos, normal=normal, colour=v['colour'], uv=v['uv'], skin=skin, index=faces)


def template(kind, atlas, colours, target, *, twigs=False):
    cell = atlas['cells'][kind]
    outline = fir_boughs.Outline(cell, atlas['px_per_m'])
    rng = np.random.default_rng([11, list(atlas['cells']).index(kind)])
    geo = fir_boughs.Bough(kind, outline, rng, margin=.022).geometry(solid=True)
    pos, triangles = geo['position'], geo['index']
    pos -= pos[:5].mean(axis=0)
    # The renderer reserves vertex RGB for the wind. Each solid needle samples one atlas colour.
    lookup, uv = colours
    _, tone = lookup.query(geo['colour'] * (target / fir_boughs.NEEDLE))
    colour = np.zeros((len(pos), 4), np.uint8)
    colour[:, 2] = np.rint(255 * np.clip(pos[:, 0] / outline.length, 0, 1))
    colour[:, 3] = 255
    skin = np.zeros((len(pos), 4), np.uint16)
    skin[:, 2] = 255
    skin[:5, 3] = 1
    coords = uv[tone]
    if twigs:
        twig_uv(coords, pos, geo['stems'])
    return dict(position=pos, normal=None if twigs else vertex_normals(pos, triangles),
                colour=colour, uv=coords, skin=skin, index=triangles)


def vertex_normals(pos, triangles):
    a, b, c = pos[triangles].transpose(1, 0, 2)
    face = np.cross(b - a, c - a)
    normals = np.zeros_like(pos)
    for corner in triangles.T:
        np.add.at(normals, corner, face)
    lengths = np.linalg.norm(normals, axis=1)
    if np.any(lengths <= 1e-14):
        raise ValueError('Degenerate bough normal')
    normals /= lengths[:, None]
    return normals


def placement(points, cell, ppm):
    """Use the stem, tip and first two wings. A keel shares the same shoot."""
    length, width = cell['cell'][2:]
    if cell.get('turn'):
        length, width = width, length
    x = (points[3] - points[0]) * (ppm / length)
    y = (points[1] - points[5]) * (ppm / (width * cell['sections'][0][1]))
    z = np.cross(x, y)
    area = np.linalg.norm(z)
    if area < 1.e-8:
        raise ValueError('Collapsed spruce bough frame')
    return np.column_stack([x, y, z / np.sqrt(area)]), points[0]


def engine_transform(basis, origin):
    # engine_axes transforms row vectors. The instance reader multiplies column vectors.
    axes = fir_nanite.engine_axes(np.eye(3)).T
    return np.column_stack((axes @ basis @ axes.T, 100 * axes @ origin))


def posed(part, basis, origin, skin, cards, start, openness):
    result = {k: v.copy() for k, v in part.items()}
    result['position'] = part['position'] @ basis.T + origin
    result['normal'] = part['normal'] @ np.linalg.inv(basis)
    result['normal'] /= np.linalg.norm(result['normal'], axis=1, keepdims=True)
    result['skin'][:, :3] = skin
    result['colour'][:, :2] = cards['colour'][start, :2]
    result['colour'][:, 3] = openness
    result.update(name=cards['name'], cutout=False, two_sided=True)
    return result


def in_near_sector(points):
    """Test a box or a batch of triangle bounds against the 3 m probe."""
    offsets = 100 * fir_nanite.engine_axes(points) - (0., 170., 300.)
    lo, hi = offsets.min(axis=-2), offsets.max(axis=-2)
    closest = np.clip(0., lo, hi)
    near = np.sum(closest * closest, axis=-1) <= 100**2
    # Look down -Z. The farthest face has the widest frustum cross section.
    h = -lo[..., 2] * np.tan(np.deg2rad(67.5 / 2))
    w = h * (16 / 9)
    return bool(np.any(near & (h >= 0) & (lo[..., 0] <= w) & (hi[..., 0] >= -w)
                       & (lo[..., 1] <= h) & (hi[..., 1] >= -h)))


def export(albedo, out, *, dynamic=False):
    cfg = json.loads((fir_boughs.HERE / 'fir.json').read_text())
    export_tree(fir_tree.build(cfg), cfg, albedo, out, dynamic=dynamic)


def export_tree(tree, cfg, albedo, out, *, dynamic):
    atlas = cfg['atlas']
    bones, bark, bindings = fir_nanite.rig(tree)
    wood, cards = tree.parts
    wood = dict(wood, skin=bark)
    with Image.open(albedo) as image:
        pixels = np.asarray(image.convert('RGBA'))
        colours = palette(pixels)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'geometry-rig.json').write_text(json.dumps(dict(version=1, bones=bones), separators=(',', ':')) + '\n')
    if dynamic:
        (out / 'full').mkdir(exist_ok=True)
        (out / 'mixed').mkdir(exist_ok=True)
        twig_atlas(albedo, out / 'materials/trees_fir', atlas)
    templates, rows, total = {}, [], 0
    sector, remaining = {}, []
    probe_written = False
    for record in tree.cards:
        kind, start = record['kind'], record['first']
        if kind not in templates:
            part = template(kind, atlas, colours, linear(cfg['palette']['needles_srgb']), twigs=dynamic)
            path = out / f'{kind}.firg'
            if dynamic:
                full = profile(part, compact=False)
                detailed = out / 'full' / path.name
                fir_nanite.write_mesh(detailed, [full], closed_foliage=True, first_material=1)
                part = profile(part, compact=True)
            fir_nanite.write_mesh(path, [part], closed_foliage=True, first_material=1)
            if dynamic:
                # ShootData addresses 4096 groups per placement, ClusterLod allows
                # 64 triangles per group. The cook also checks the packed count.
                selected = detailed if len(full['index']) <= 4096 * 64 else path
                shutil.copyfile(selected, out / 'mixed' / path.name)
            pos = part['position']
            corners = np.array(list(product(*zip(pos.min(axis=0), pos.max(axis=0)))))
            templates[kind] = part, corners
        part, corners = templates[kind]
        span = slice(start, start + record['count'])
        points = cards['position'][span].astype(float)
        basis, origin = placement(points, atlas['cells'][kind], atlas['px_per_m'])
        matrix = engine_transform(basis, origin)
        skin = bindings[start, :3]
        openness = round(float(cards['colour'][span, 3].mean()))
        rows.append(' '.join([f'{kind}.firg', *(f'{v:.9g}' for v in matrix.flat), *map(str, skin), str(openness)]))
        total += len(part['index'])
        if dynamic:
            continue
        # The carrier can miss protruding needles. Reject distant templates
        # cheaply, then require a single face to meet all selection criteria.
        if (in_near_sector(corners @ basis.T + origin) and
                in_near_sector((part['position'] @ basis.T + origin)[part['index']])):
            sector[start] = posed(part, basis, origin, skin, cards, start, openness)
        else:
            remaining.append(rows[-1])
        if kind == 'shoot_1' and not probe_written:
            probe = posed(part, basis, origin, skin, cards, start, openness)
            fir_nanite.write_mesh(out / 'fir-a.firg', [wood, probe], closed_foliage=True)
            tree_glb.write(out / 'fir-a.glb', [wood, probe])
            probe_written = True
    alpha = pixels[..., 3].astype(np.float32) / 255
    (out / 'instances.txt').write_text('\n'.join(rows) + '\n')
    if dynamic:
        crown, _ = fir_nanite.opaque_crown(cards, tree, bindings, alpha, atlas, 24, 1., track_shoots=True)
        fir_nanite.shade_crown(crown, tree.metrics['height_m'])
        fir_nanite.write_mesh(out / 'dynamic.firg', [wood, crown])
        for name in ('instances.txt', 'geometry-rig.json', 'dynamic.firg'):
            shutil.copyfile(out / name, out / 'full' / name)
        shutil.copyfile(out / 'instances.txt', out / 'mixed' / 'instances.txt')
        print(json.dumps(dict(templates=len(templates), placements=len(rows), triangles=total,
                              contours=len(crown['index']))))
        return
    if not probe_written:
        raise ValueError('Spruce A has no shoot_1 attachment')
    if not sector or not remaining:
        raise ValueError('Expected a non-empty near sector and a voxel-only remainder')
    combined = join_shoots(sector.values())
    fir_nanite.write_mesh(out / 'sector.firg', [wood, combined], closed_foliage=True)
    # Slot 2 keeps the solid sector on its own fine LOD chain. The contours
    # in slot 1 and remaining.txt cover exactly the same set of other shoots.
    rest, _ = fir_nanite.opaque_crown(cards, tree, bindings, alpha, atlas, 24, 1., skip_starts=sector)
    fir_nanite.shade_crown(rest, tree.metrics['height_m'])
    fir_nanite.write_mesh(out / 'mixed.firg', [wood, rest, combined], closed_foliage=True)
    (out / 'remaining.txt').write_text('\n'.join(remaining) + '\n')
    print(json.dumps(dict(templates=len(templates), placements=len(rows), triangles=total,
                          near_boughs=len(sector), near_triangles=len(combined['index']),
                          stored_triangles=sum(len(t['index']) for t, _ in templates.values()))))


def join_shoots(parts):
    indices, offset = [], 0
    for part in parts:
        indices.append(part['index'] + offset)
        offset += len(part['position'])
    combined = {key: np.concatenate([p[key] for p in parts])
                for key in ('position', 'normal', 'uv', 'colour', 'skin')}
    combined['index'] = np.concatenate(indices)
    return combined


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('albedo', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--dynamic', action='store_true', help='Export near shoots, full voxel sources and twig maps')
    args = parser.parse_args()
    export(args.albedo, args.output, dynamic=args.dynamic)
