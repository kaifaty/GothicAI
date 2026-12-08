"""Bake a tiling 6-slab volumetric meadow carpet (soil, moss, clover, low tufts, dry stems) in Blender Cycles.

    blender -b -P meadow_carpet.py -- \
        --tufts grass_medium_01/grass_medium_01_4k.gltf \
        --rocks rock_moss_set_01/rock_moss_set_01_4k.gltf \
        --ground sparse_grass --out work/meadow-carpet \
        [--size 1024] [--tile 2.0] [--seed 19]

See reports/engine/2026-12-07-grass-carpet/README.md.
Each slab covers a horizontal Z-interval [z_min, z_max] clipped only for camera rays (Light Path -> Is Camera Ray),
so diffuse/sky occlusion in the `light` pass still sees the full 3D canopy above every slab.
Writes `carpet_bake.npz` with per-slab arrays `colour_i`, `alpha_i`, `normal_i`, `light_i` (i = 0..5) plus
`full_colour` and `full_light` (the unclipped top-down reference), and `patch.json`.
"""
import argparse
import importlib.util
import json
import math
import sys
import time
from pathlib import Path

import bpy
import numpy as np
from mathutils import Euler, Matrix, Vector

# Six horizontal height slabs in metres (total carpet depth 6.0 cm):
# slab 0 is the opaque floor (soil, micro-pebbles, lowest moss base); slabs 1..5 are translucent RGBA layers.
SLABS = (
    (-1.000, 0.009),
    ( 0.009, 0.018),
    ( 0.018, 0.028),
    ( 0.028, 0.038),
    ( 0.038, 0.049),
    ( 0.049, 0.085),
)

# Colour palettes in linear RGB (calibrated to meadow tone in landscape_meadow_carpet.py)
MOSS_BASE   = (0.045, 0.095, 0.018)
MOSS_TIP    = (0.145, 0.255, 0.038)
MOSS_DRY    = (0.190, 0.215, 0.045)
CLOVER_DEEP = (0.048, 0.145, 0.026)
CLOVER_MID  = (0.072, 0.195, 0.036)
CLOVER_MARK = (0.175, 0.285, 0.095)   # subtle pale chevron mark on clover leaflets
ROSETTE_CLR = (0.062, 0.155, 0.030)
STEM_COLOURS = ((0.46, 0.37, 0.17), (0.36, 0.29, 0.14), (0.30, 0.25, 0.15), (0.52, 0.44, 0.24))


def arguments():
    parser = argparse.ArgumentParser()
    parser.add_argument('--tufts', required=True, help='glTF of the grass tufts')
    parser.add_argument('--rocks', required=True, help='glTF of the rocks for micro-pebbles')
    parser.add_argument('--ground', required=True, help='folder of the ground scan (sparse_grass)')
    parser.add_argument('--tripo-lib', default='', help='optional scatter_lib.blend of Tripo H3.5 botanical hero models')
    parser.add_argument('--out', required=True)
    parser.add_argument('--size', type=int, default=1024)
    parser.add_argument('--tile', type=float, default=2.0)
    parser.add_argument('--seed', type=int, default=19)
    parser.add_argument('--samples', type=int, default=8, help='samples of colour/normal passes')
    parser.add_argument('--light-samples', type=int, default=24, help='samples of sky AO pass')
    parser.add_argument('--device', choices=('cpu', 'gpu'), default='gpu')
    return parser.parse_args(sys.argv[sys.argv.index('--') + 1:])


def load_sibling(name: str):
    path = Path(__file__).with_name(name)
    spec = importlib.util.spec_from_file_location(path.stem, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def add_slab_clip(patch, tree, nodes):
    """Wrap the existing Material Output Surface input with camera-ray-only Z-slab clipping.
    Returns (z_min_node, z_max_node) whose outputs[0].default_value can be updated per slab."""
    out = nodes['Material Output']
    surface_in = out.inputs['Surface']
    assert surface_in.is_linked, f'Material {tree} has unlinked Material Output'
    orig_socket = surface_in.links[0].from_socket

    geom = nodes.new('ShaderNodeNewGeometry')
    sep = nodes.new('ShaderNodeSeparateXYZ')
    patch.link(tree, geom.outputs['Position'], sep.inputs[0])

    z_min = nodes.new('ShaderNodeValue')
    z_min.outputs[0].default_value = -1.0
    z_max = nodes.new('ShaderNodeValue')
    z_max.outputs[0].default_value = 10.0

    ge = nodes.new('ShaderNodeMath')
    ge.operation = 'GREATER_THAN'
    patch.link(tree, sep.outputs['Z'], ge.inputs[0])
    patch.link(tree, z_min.outputs[0], ge.inputs[1])

    lt = nodes.new('ShaderNodeMath')
    lt.operation = 'LESS_THAN'
    patch.link(tree, sep.outputs['Z'], lt.inputs[0])
    patch.link(tree, z_max.outputs[0], lt.inputs[1])

    in_slab = nodes.new('ShaderNodeMath')
    in_slab.operation = 'MULTIPLY'
    patch.link(tree, ge.outputs[0], in_slab.inputs[0])
    patch.link(tree, lt.outputs[0], in_slab.inputs[1])

    outside = nodes.new('ShaderNodeMath')
    outside.operation = 'SUBTRACT'
    outside.inputs[0].default_value = 1.0
    patch.link(tree, in_slab.outputs[0], outside.inputs[1])

    lp = nodes.new('ShaderNodeLightPath')
    hide = nodes.new('ShaderNodeMath')
    hide.operation = 'MULTIPLY'
    patch.link(tree, lp.outputs['Is Camera Ray'], hide.inputs[0])
    patch.link(tree, outside.outputs[0], hide.inputs[1])

    transp = nodes.new('ShaderNodeBsdfTransparent')
    mix = nodes.new('ShaderNodeMixShader')
    patch.link(tree, hide.outputs[0], mix.inputs[0])
    patch.link(tree, orig_socket, mix.inputs[1])
    patch.link(tree, transp.outputs[0], mix.inputs[2])
    patch.link(tree, mix.outputs[0], surface_in)
    return z_min.outputs[0], z_max.outputs[0]


def vertex_colour_material(patch, name: str, leaf_albedo: float = 0.45, through: float = 0.18):
    """Material driven by corner color attribute `tint`, supporting colour/normal/light passes + slab clip."""
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    tree = material.node_tree
    nodes = tree.nodes
    nodes.remove(nodes['Principled BSDF'])

    geometry = nodes.new('ShaderNodeNewGeometry')
    tint = nodes.new('ShaderNodeAttribute')
    tint.attribute_name = 'tint'

    facing = nodes.new('ShaderNodeSeparateXYZ')
    patch.link(tree, geometry.outputs['Normal'], facing.inputs[0])
    sign = nodes.new('ShaderNodeMath')
    sign.operation = 'SIGN'
    patch.link(tree, facing.outputs['Z'], sign.inputs[0])
    up = nodes.new('ShaderNodeVectorMath')
    up.operation = 'SCALE'
    patch.link(tree, geometry.outputs['Normal'], up.inputs[0])
    patch.link(tree, sign.outputs[0], up.inputs['Scale'])
    packed = nodes.new('ShaderNodeVectorMath')
    packed.operation = 'MULTIPLY_ADD'
    patch.link(tree, up.outputs[0], packed.inputs[0])
    packed.inputs[1].default_value = (0.5, 0.5, 0.5)
    packed.inputs[2].default_value = (0.5, 0.5, 0.5)

    emission = nodes.new('ShaderNodeEmission')
    diffuse = nodes.new('ShaderNodeBsdfDiffuse')
    diffuse.inputs['Color'].default_value = (leaf_albedo,) * 3 + (1.0,)
    translucent = nodes.new('ShaderNodeBsdfTranslucent')
    translucent.inputs['Color'].default_value = (through,) * 3 + (1.0,)
    lit_shader = nodes.new('ShaderNodeAddShader')
    patch.link(tree, diffuse.outputs[0], lit_shader.inputs[0])
    patch.link(tree, translucent.outputs[0], lit_shader.inputs[1])

    # Placeholder link before wrapping with slab clip
    surface = nodes['Material Output'].inputs['Surface']
    switcher = nodes.new('ShaderNodeMixShader')
    switcher.inputs[0].default_value = 0.0
    patch.link(tree, emission.outputs[0], switcher.inputs[1])
    patch.link(tree, lit_shader.outputs[0], switcher.inputs[2])
    patch.link(tree, switcher.outputs[0], surface)
    z_min, z_max = add_slab_clip(patch, tree, nodes)

    sources = dict(colour=tint.outputs['Color'], normal=packed.outputs[0])

    def choose(pass_name):
        if pass_name == 'light':
            switcher.inputs[0].default_value = 1.0
        else:
            switcher.inputs[0].default_value = 0.0
            patch.link(tree, sources[pass_name], emission.inputs['Color'])

    return material, choose, (z_min, z_max)


def tripo_material(patch, material, leaf_albedo: float = 0.45, through: float = 0.18):
    """Wrap a Tripo H3.5 4K PBR material for colour/normal/light passes + per-instance tint + camera-ray slab clip."""
    tree = material.node_tree
    nodes = tree.nodes
    bsdf = next(n for n in nodes if n.type == 'BSDF_PRINCIPLED')
    out = next(n for n in nodes if n.type == 'OUTPUT_MATERIAL')

    color_in = bsdf.inputs['Base Color']
    assert color_in.is_linked, f'Tripo material {material.name} missing Base Color link'
    color_sock = color_in.links[0].from_socket

    normal_in = bsdf.inputs['Normal']
    if normal_in.is_linked:
        normal_sock = normal_in.links[0].from_socket
    else:
        geom = nodes.new('ShaderNodeNewGeometry')
        normal_sock = geom.outputs['Normal']

    # Per-instance brightness (Object Info Color R) and warm dryness tint (G)
    obj_info = nodes.new('ShaderNodeObjectInfo')
    sep_c = nodes.new('ShaderNodeSeparateColor')
    patch.link(tree, obj_info.outputs['Color'], sep_c.inputs[0])

    # Dryness shift: gently warm green leaves toward olive/golden straw when G > 0
    dry_tint = nodes.new('ShaderNodeMix')
    dry_tint.data_type = 'RGBA'
    dry_tint.blend_type = 'MULTIPLY'
    dry_tint.inputs['B'].default_value = (1.28, 1.04, 0.56, 1.0)
    patch.link(tree, sep_c.outputs['Green'], dry_tint.inputs['Factor'])
    patch.link(tree, color_sock, dry_tint.inputs['A'])

    # Scale by instance brightness (R, default 1.0)
    bright = nodes.new('ShaderNodeVectorMath')
    bright.operation = 'SCALE'
    patch.link(tree, dry_tint.outputs['Result'], bright.inputs[0])
    patch.link(tree, sep_c.outputs['Red'], bright.inputs['Scale'])

    # Flip normal upward (+Z) and pack [-1, 1] -> [0, 1]
    sep_n = nodes.new('ShaderNodeSeparateXYZ')
    patch.link(tree, normal_sock, sep_n.inputs[0])
    sgn = nodes.new('ShaderNodeMath')
    sgn.operation = 'SIGN'
    patch.link(tree, sep_n.outputs['Z'], sgn.inputs[0])
    up_n = nodes.new('ShaderNodeVectorMath')
    up_n.operation = 'SCALE'
    patch.link(tree, normal_sock, up_n.inputs[0])
    patch.link(tree, sgn.outputs[0], up_n.inputs['Scale'])
    packed_n = nodes.new('ShaderNodeVectorMath')
    packed_n.operation = 'MULTIPLY_ADD'
    patch.link(tree, up_n.outputs[0], packed_n.inputs[0])
    packed_n.inputs[1].default_value = (0.5, 0.5, 0.5)
    packed_n.inputs[2].default_value = (0.5, 0.5, 0.5)

    emission = nodes.new('ShaderNodeEmission')
    diffuse = nodes.new('ShaderNodeBsdfDiffuse')
    diffuse.inputs['Color'].default_value = (leaf_albedo,) * 3 + (1.0,)
    patch.link(tree, normal_sock, diffuse.inputs['Normal'])
    translucent = nodes.new('ShaderNodeBsdfTranslucent')
    translucent.inputs['Color'].default_value = (through,) * 3 + (1.0,)
    patch.link(tree, normal_sock, translucent.inputs['Normal'])
    lit_shader = nodes.new('ShaderNodeAddShader')
    patch.link(tree, diffuse.outputs[0], lit_shader.inputs[0])
    patch.link(tree, translucent.outputs[0], lit_shader.inputs[1])

    switcher = nodes.new('ShaderNodeMixShader')
    switcher.inputs[0].default_value = 0.0
    patch.link(tree, emission.outputs[0], switcher.inputs[1])
    patch.link(tree, lit_shader.outputs[0], switcher.inputs[2])
    patch.link(tree, switcher.outputs[0], out.inputs['Surface'])
    z_min, z_max = add_slab_clip(patch, tree, nodes)

    sources = dict(colour=bright.outputs[0], normal=packed_n.outputs[0])

    def choose(pass_name):
        if pass_name == 'light':
            switcher.inputs[0].default_value = 1.0
        else:
            switcher.inputs[0].default_value = 0.0
            patch.link(tree, sources[pass_name], emission.inputs['Color'])

    return choose, (z_min, z_max)


def scatter_tripo_botanicals(rng, collection, meadow, tripo_objs, tile, moss_field, clover_field, dry_field, dark_field):
    """Scatter instanced 4K PBR Tripo H3.5 moss cushions, clover clumps, plantain & dandelion rosettes across the torus."""
    stats = dict(moss_cushions=0, clover_clumps=0, plantain_rosettes=0, dandelion_rosettes=0)

    # 1. Plush velvety moss cushions across slabs 0..2 (height 0.6..2.8 cm)
    moss_src = tripo_objs['moss_cushion']
    moss_h0 = max(moss_src.dimensions.z, 1e-4)
    step_m = 0.070
    cm = int(round(tile / step_m))
    for i in range(cm):
        for j in range(cm):
            x = (i + rng.uniform(0.12, 0.88)) * tile / cm
            y = (j + rng.uniform(0.12, 0.88)) * tile / cm
            mf = moss_field(x, y)
            if mf < 0.24 or rng.random() > 0.35 + 0.65 * mf:
                continue
            diam = rng.uniform(0.068, 0.135) * (0.75 + 0.45 * mf)
            tall = rng.uniform(0.015, 0.032) * (0.70 + 0.50 * mf)
            sz = tall / moss_h0
            tilt = rng.uniform(0.0, math.radians(10.0))
            to = rng.uniform(0, 2 * math.pi)
            mat = (Matrix.Translation((0, 0, -0.002))
                   @ Matrix.Rotation(tilt, 4, Vector((-math.sin(to), math.cos(to), 0)))
                   @ Matrix.Rotation(rng.uniform(0, 2 * math.pi), 4, 'Z')
                   @ Matrix.Diagonal((diam, diam * rng.uniform(0.82, 1.18), sz, 1)))
            d = dry_field(x, y)
            bright = (0.76 + 0.32 * dark_field(x, y)) * rng.uniform(0.84, 1.16)
            dryness = 0.10 + 0.35 * d
            meadow.copies(collection, moss_src, tile, x, y, mat, diam * 0.65, (bright, dryness, 0, 1))
            stats['moss_cushions'] += 1

    # 2. Clover clumps across slabs 1..5 (height 1.8..5.5 cm)
    clover_src = tripo_objs['clover_clump']
    clover_h0 = max(clover_src.dimensions.z, 1e-4)
    step_c = 0.088
    cc = int(round(tile / step_c))
    for i in range(cc):
        for j in range(cc):
            x = (i + rng.uniform(0.10, 0.90)) * tile / cc
            y = (j + rng.uniform(0.10, 0.90)) * tile / cc
            cf = clover_field(x, y)
            if rng.random() > 0.22 + 0.72 * (cf ** 1.1):
                continue
            diam = rng.uniform(0.068, 0.118)
            tall = rng.uniform(0.024, 0.044)
            z_lift = rng.uniform(0.006, 0.018)
            sz = tall / clover_h0
            tilt = rng.uniform(0.0, math.radians(15.0))
            to = rng.uniform(0, 2 * math.pi)
            mat = (Matrix.Translation((0, 0, z_lift))
                   @ Matrix.Rotation(tilt, 4, Vector((-math.sin(to), math.cos(to), 0)))
                   @ Matrix.Rotation(rng.uniform(0, 2 * math.pi), 4, 'Z')
                   @ Matrix.Diagonal((diam, diam * rng.uniform(0.86, 1.14), sz, 1)))
            d = dry_field(x, y)
            bright = (0.80 + 0.28 * dark_field(x, y)) * rng.uniform(0.82, 1.18)
            dryness = 0.06 + 0.22 * d
            meadow.copies(collection, clover_src, tile, x, y, mat, diam * 0.65, (bright, dryness, 0, 1))
            stats['clover_clumps'] += 1

    # 3. Plantain basal rosettes (broad ribbed leaves across slabs 1..5)
    plantain_src = tripo_objs['plantain_rosette']
    plantain_h0 = max(plantain_src.dimensions.z, 1e-4)
    for _ in range(int(16 * tile * tile)):
        x, y = rng.uniform(0, tile, 2)
        diam = rng.uniform(0.105, 0.175)
        tall = rng.uniform(0.028, 0.052)
        z_lift = rng.uniform(0.005, 0.012)
        sz = tall / plantain_h0
        tilt = rng.uniform(0.0, math.radians(12.0))
        to = rng.uniform(0, 2 * math.pi)
        mat = (Matrix.Translation((0, 0, z_lift))
               @ Matrix.Rotation(tilt, 4, Vector((-math.sin(to), math.cos(to), 0)))
               @ Matrix.Rotation(rng.uniform(0, 2 * math.pi), 4, 'Z')
               @ Matrix.Diagonal((diam, diam * rng.uniform(0.88, 1.12), sz, 1)))
        d = dry_field(x, y)
        bright = (0.80 + 0.26 * dark_field(x, y)) * rng.uniform(0.84, 1.16)
        dryness = 0.08 + 0.25 * d
        meadow.copies(collection, plantain_src, tile, x, y, mat, diam * 0.65, (bright, dryness, 0, 1))
        stats['plantain_rosettes'] += 1

    # 4. Jagged dandelion rosettes hugging slabs 1..4
    dand_src = tripo_objs['dandelion_rosette']
    dand_h0 = max(dand_src.dimensions.z, 1e-4)
    for _ in range(int(14 * tile * tile)):
        x, y = rng.uniform(0, tile, 2)
        diam = rng.uniform(0.115, 0.195)
        tall = rng.uniform(0.016, 0.032)
        z_lift = rng.uniform(0.007, 0.016)
        sz = tall / dand_h0
        tilt = rng.uniform(0.0, math.radians(10.0))
        to = rng.uniform(0, 2 * math.pi)
        mat = (Matrix.Translation((0, 0, z_lift))
               @ Matrix.Rotation(tilt, 4, Vector((-math.sin(to), math.cos(to), 0)))
               @ Matrix.Rotation(rng.uniform(0, 2 * math.pi), 4, 'Z')
               @ Matrix.Diagonal((diam, diam * rng.uniform(0.88, 1.12), sz, 1)))
        d = dry_field(x, y)
        bright = (0.82 + 0.26 * dark_field(x, y)) * rng.uniform(0.84, 1.16)
        dryness = 0.08 + 0.28 * d
        meadow.copies(collection, dand_src, tile, x, y, mat, diam * 0.65, (bright, dryness, 0, 1))
        stats['dandelion_rosettes'] += 1

    return stats


def wrap_existing_chooser(patch, material, inner_choose):
    """Add camera-ray slab clip to an already-built grass/ground/stone material."""
    tree = material.node_tree
    nodes = tree.nodes
    # Ensure a stable switcher node sits upstream of the slab clip so inner_choose can rewire freely
    out = nodes['Material Output']
    surface_in = out.inputs['Surface']

    # Build a dummy pass-through mix shader (factor 0 -> input 1) as the target for inner_choose
    inner_choose('colour')
    orig = surface_in.links[0].from_socket
    pass_through = nodes.new('ShaderNodeMixShader')
    pass_through.inputs[0].default_value = 0.0
    patch.link(tree, orig, pass_through.inputs[1])
    patch.link(tree, pass_through.outputs[0], surface_in)
    z_min, z_max = add_slab_clip(patch, tree, nodes)

    # Re-route inner_choose so any link it makes to Material Output goes into pass_through.inputs[1]
    clip_mix = surface_in.links[0].from_node

    def choose(pass_name):
        # Let inner_choose wire to Material Output, then move that link into pass_through.inputs[1]
        inner_choose(pass_name)
        new_sock = surface_in.links[0].from_socket
        if new_sock != clip_mix.outputs[0]:
            patch.link(tree, new_sock, pass_through.inputs[1])
            patch.link(tree, clip_mix.outputs[0], surface_in)

    return choose, (z_min, z_max)


def build_moss_mesh(rng, tile, moss_field, dry_field, material):
    """Dense 3D velvety moss cushions: thousands of tiny branching mossy star-sprigs clustered in organic mounds."""
    verts, faces, colours = [], [], []
    base_c = np.array(MOSS_BASE)
    tip_c = np.array(MOSS_TIP)
    dry_c = np.array(MOSS_DRY)

    # Scatter moss cushions on a fine jittered grid (~65-75% coverage in plush organic drifts)
    step = 0.022
    cells = int(round(tile / step))
    cushion_count = 0
    sprig_count = 0

    for i in range(cells):
        for j in range(cells):
            cx = (i + rng.uniform(0.1, 0.9)) * tile / cells
            cy = (j + rng.uniform(0.1, 0.9)) * tile / cells
            m = moss_field(cx, cy)
            if m < 0.20:
                continue
            cushion_h = 0.012 + 0.022 * ((m - 0.20) / 0.80) ** 0.72 * rng.uniform(0.75, 1.25)
            d = dry_field(cx, cy)
            cushion_tip = tip_c * (1.0 - 0.45 * d) + dry_c * (0.45 * d)
            cushion_base = base_c * rng.uniform(0.8, 1.2)
            cushion_count += 1

            # 7-11 tiny mossy star-sprigs forming a plush tuft cushion
            n_sprigs = int(rng.integers(7, 12))
            local_v, local_f, local_c = [], [], []
            for s in range(n_sprigs):
                ang = rng.uniform(0, 2 * math.pi)
                rad = rng.uniform(0.0, 0.018) * (0.5 + 0.5 * m)
                sx = cx + math.cos(ang) * rad
                sy = cy + math.sin(ang) * rad
                dome = max(0.40, 1.0 - (rad / 0.022) ** 2)
                sh = cushion_h * dome * rng.uniform(0.68, 1.20)
                sw = rng.uniform(0.0036, 0.0064)
                lean = rng.uniform(0.20, 0.62)
                # 3 radiating tiny feathery leaflets per sprig (star shape from above)
                yaw0 = rng.uniform(0, 2 * math.pi)
                sprig_tint = rng.uniform(0.82, 1.18)
                for k in range(3):
                    a = yaw0 + k * (2 * math.pi / 3) + rng.uniform(-0.25, 0.25)
                    dx, dy = math.cos(a), math.sin(a)
                    px, py = -dy, dx
                    l_len = rng.uniform(0.0065, 0.0135)
                    z0 = max(0.001, sh * 0.25)
                    z1 = sh * 0.72
                    z2 = sh * rng.uniform(0.90, 1.08)
                    r1 = l_len * 0.55
                    r2 = l_len
                    # Quad tapering to a soft mossy tip
                    idx = len(local_v)
                    local_v.extend([
                        (sx - px * sw * 0.35, sy - py * sw * 0.35, z0),
                        (sx + px * sw * 0.35, sy + py * sw * 0.35, z0),
                        (sx + dx * r1 * lean + px * sw * 0.5, sy + dy * r1 * lean + py * sw * 0.5, z1),
                        (sx + dx * r1 * lean - px * sw * 0.5, sy + dy * r1 * lean - py * sw * 0.5, z1),
                        (sx + dx * r2 * (lean + 0.3), sy + dy * r2 * (lean + 0.3), z2),
                    ])
                    local_f.append((idx, idx + 1, idx + 2, idx + 3))
                    local_f.append((idx + 3, idx + 2, idx + 4))
                    c0 = cushion_base * sprig_tint
                    c1 = (cushion_base * 0.35 + cushion_tip * 0.65) * sprig_tint
                    c2 = cushion_tip * sprig_tint * 1.12
                    local_c.extend([c0, c0, c1, c1, c1, c1, c2])
                sprig_count += 1

            # Repeat cushion across torus borders if near edge
            reach = 0.04
            for ox in (-tile, 0.0, tile):
                for oy in (-tile, 0.0, tile):
                    if not (-reach < cx + ox < tile + reach and -reach < cy + oy < tile + reach):
                        continue
                    base_idx = len(verts)
                    verts.extend((vx + ox, vy + oy, vz) for vx, vy, vz in local_v)
                    faces.extend(tuple(base_idx + k for k in f) for f in local_f)
                    colours.extend(local_c)

    mesh = bpy.data.meshes.new('moss')
    mesh.from_pydata(verts, [], faces)
    attr = mesh.color_attributes.new('tint', 'FLOAT_COLOR', 'CORNER')
    attr.data.foreach_set('color', np.hstack([np.array(colours, np.float32), np.ones((len(colours), 1), np.float32)]).ravel())
    mesh.materials.append(material)
    mesh.validate()
    mesh.update()
    return bpy.data.objects.new('moss', mesh), dict(cushions=cushion_count, sprigs=sprig_count, faces=len(faces))


def add_clover_leaflet(verts, faces, colours, origin, direction, up_tilt, length, width, c_base, c_mid, c_mark):
    """One cupped obovate/heart-shaped clover leaflet (6 triangles) with a subtle pale chevron band."""
    dx, dy = direction
    px, py = -dy, dx
    ox, oy, oz = origin

    # 3 stations along the leaflet: stem base, widest mid (with chevron mark), notched heart tip
    s0 = (ox, oy, oz)
    z1 = oz + math.sin(up_tilt) * length * 0.48 - 0.0008
    z2 = oz + math.sin(up_tilt) * length * 0.88 + 0.0004
    z_tip = oz + math.sin(up_tilt) * length * 0.80 - 0.0006
    c_horiz = math.cos(up_tilt)

    x1, y1 = ox + dx * length * 0.48 * c_horiz, oy + dy * length * 0.48 * c_horiz
    x2, y2 = ox + dx * length * 0.88 * c_horiz, oy + dy * length * 0.88 * c_horiz
    xt, yt = ox + dx * length * 0.78 * c_horiz, oy + dy * length * 0.78 * c_horiz

    cup = width * 0.18
    idx = len(verts)
    verts.extend([
        s0,                                                                  # 0: base
        (x1 - px * width * 0.48, y1 - py * width * 0.48, z1 + cup),          # 1: mid-left
        (x1, y1, z1),                                                        # 2: mid-center
        (x1 + px * width * 0.48, y1 + py * width * 0.48, z1 + cup),          # 3: mid-right
        (x2 - px * width * 0.34, y2 - py * width * 0.34, z2 + cup * 0.6),    # 4: lobe-left
        (xt, yt, z_tip),                                                     # 5: heart notch
        (x2 + px * width * 0.34, y2 + py * width * 0.34, z2 + cup * 0.6),    # 6: lobe-right
    ])
    tris = (
        (0, 2, 1), (0, 3, 2),
        (1, 2, 4), (2, 5, 4),
        (2, 3, 6), (2, 6, 5),
    )
    c_map = (c_base, c_mark, c_mark, c_mark, c_mid, c_mid, c_mid)
    for a, b, c in tris:
        faces.append((idx + a, idx + b, idx + c))
        colours.extend([c_map[a], c_map[b], c_map[c]])


def build_clover_and_rosettes_mesh(rng, tile, clover_field, dry_field, material):
    """3D 3-leaf clover clusters and low meadow broadleaf rosettes hovering across slabs 1..4 (1.2..5.4 cm)."""
    verts, faces, colours = [], [], []
    c_deep = np.array(CLOVER_DEEP)
    c_mid = np.array(CLOVER_MID)
    c_mark = np.array(CLOVER_MARK)
    c_ros = np.array(ROSETTE_CLR)

    clovers = 0
    rosettes = 0
    # Dense drifts of clover: ~1400 clover stems per m^2 across slabs 1..5
    for _ in range(int(2100 * tile * tile)):
        cx, cy = rng.uniform(0, tile, 2)
        cf = clover_field(cx, cy)
        if rng.random() > 0.22 + 0.78 * (cf ** 1.15):
            continue
        clovers += 1
        h = rng.uniform(0.015, 0.056) * (0.78 + 0.36 * cf)
        size = rng.uniform(0.010, 0.020)
        yaw = rng.uniform(0, 2 * math.pi)
        tilt_dir = rng.uniform(0, 2 * math.pi)
        tilt_amt = rng.uniform(0.05, 0.42)
        d = dry_field(cx, cy)
        bright = rng.uniform(0.75, 1.22) * (1.0 - 0.18 * d)
        cb = c_deep * bright
        cm = (c_mid * (1.0 - 0.25 * d) + np.array((0.16, 0.20, 0.05)) * (0.25 * d)) * bright
        ck = (cm * 0.55 + c_mark * 0.45) * bright

        local_v, local_f, local_c = [], [], []
        # 3 leaflets radiating around stem apex
        for k in range(3):
            a = yaw + k * (2 * math.pi / 3) + rng.uniform(-0.18, 0.18)
            dd = (math.cos(a), math.sin(a))
            # Overall cluster tilt projects along leaflet direction
            leaf_tilt = rng.uniform(-0.12, 0.22) + math.cos(a - tilt_dir) * tilt_amt
            add_clover_leaflet(local_v, local_f, local_c, (cx, cy, h), dd, leaf_tilt,
                               size * rng.uniform(0.88, 1.12), size * rng.uniform(0.75, 0.95), cb, cm, ck)

        reach = 0.03
        for ox in (-tile, 0.0, tile):
            for oy in (-tile, 0.0, tile):
                if not (-reach < cx + ox < tile + reach and -reach < cy + oy < tile + reach):
                    continue
                base_idx = len(verts)
                verts.extend((vx + ox, vy + oy, vz) for vx, vy, vz in local_v)
                faces.extend(tuple(base_idx + k for k in f) for f in local_f)
                colours.extend(local_c)

    # Low broadleaf meadow rosettes (plantain/dandelion-like basal leaves at 1.0..4.2 cm)
    for _ in range(int(170 * tile * tile)):
        cx, cy = rng.uniform(0, tile, 2)
        rosettes += 1
        n_leaves = int(rng.integers(5, 8))
        yaw0 = rng.uniform(0, 2 * math.pi)
        bright = rng.uniform(0.75, 1.18)
        cb = c_deep * bright * 0.85
        cm = c_ros * bright
        ct = cm * 1.25

        local_v, local_f, local_c = [], [], []
        for k in range(n_leaves):
            a = yaw0 + k * (2 * math.pi / n_leaves) + rng.uniform(-0.22, 0.22)
            dx, dy = math.cos(a), math.sin(a)
            px, py = -dy, dx
            l_len = rng.uniform(0.024, 0.048)
            w = rng.uniform(0.008, 0.014)
            z0 = rng.uniform(0.008, 0.020)
            z1 = z0 + rng.uniform(0.008, 0.018)
            z2 = z1 + rng.uniform(0.002, 0.012)
            idx = len(local_v)
            local_v.extend([
                (cx, cy, z0),
                (cx + dx * l_len * 0.45 - px * w * 0.5, cy + dy * l_len * 0.45 - py * w * 0.5, z1 + 0.0015),
                (cx + dx * l_len * 0.45 + px * w * 0.5, cy + dy * l_len * 0.45 + py * w * 0.5, z1 + 0.0015),
                (cx + dx * l_len * 0.80 - px * w * 0.3, cy + dy * l_len * 0.80 - py * w * 0.3, z2),
                (cx + dx * l_len * 0.80 + px * w * 0.3, cy + dy * l_len * 0.80 + py * w * 0.3, z2),
                (cx + dx * l_len, cy + dy * l_len, z2 - 0.002),
            ])
            tris = ((0, 2, 1), (1, 2, 3), (2, 4, 3), (3, 4, 5))
            cmap = (cb, cm, cm, ct, ct, ct)
            for ta, tb, tc in tris:
                local_f.append((idx + ta, idx + tb, idx + tc))
                local_c.extend([cmap[ta], cmap[tb], cmap[tc]])

        reach = 0.06
        for ox in (-tile, 0.0, tile):
            for oy in (-tile, 0.0, tile):
                if not (-reach < cx + ox < tile + reach and -reach < cy + oy < tile + reach):
                    continue
                base_idx = len(verts)
                verts.extend((vx + ox, vy + oy, vz) for vx, vy, vz in local_v)
                faces.extend(tuple(base_idx + k for k in f) for f in local_f)
                colours.extend(local_c)

    mesh = bpy.data.meshes.new('clover_rosettes')
    mesh.from_pydata(verts, [], faces)
    attr = mesh.color_attributes.new('tint', 'FLOAT_COLOR', 'CORNER')
    attr.data.foreach_set('color', np.hstack([np.array(colours, np.float32), np.ones((len(colours), 1), np.float32)]).ravel())
    mesh.materials.append(material)
    mesh.validate()
    mesh.update()
    return bpy.data.objects.new('clover_rosettes', mesh), dict(clovers=clovers, rosettes=rosettes, faces=len(faces))


def build_ground_mesh(rng, patch, tile, material):
    """Slightly undulating soil floor (0..6 mm periodic micro-mounds) so soil is not a mathematically flat plane."""
    mound = patch.Field(rng, tile, 6)
    n = 48
    verts, faces = [], []
    # Cover [-tile, 2*tile] so no edge gap ever appears
    for iy in range(-n // 4, n + n // 4 + 1):
        for ix in range(-n // 4, n + n // 4 + 1):
            x = ix * tile / n
            y = iy * tile / n
            z = 0.006 * mound(x % tile, y % tile)
            verts.append((x, y, z))
    stride = n + 2 * (n // 4) + 1
    for iy in range(stride - 1):
        for ix in range(stride - 1):
            a = iy * stride + ix
            faces.append((a, a + 1, a + stride + 1, a + stride))
    mesh = bpy.data.meshes.new('ground')
    mesh.from_pydata(verts, [], faces)
    mesh.materials.append(material)
    mesh.validate()
    mesh.update()
    return bpy.data.objects.new('ground', mesh)


def render_slab_passes(scene, sky, cycles, out, size, slab_name, z_bounds, z_nodes, choosers, samples, light_samples, opaque):
    """Render colour, normal, and sky-occluded light for one height slab. Returns dict of float16 arrays + seconds."""
    z0, z1 = z_bounds
    for nmin, nmax in z_nodes:
        nmin.default_value = z0
        nmax.default_value = z1

    scene.render.film_transparent = not opaque
    scene.render.image_settings.color_mode = 'RGBA'

    out_arrays = {}
    seconds = {}
    alpha_ref = None

    for pass_name in ('colour', 'normal', 'light'):
        for choose in choosers:
            choose(pass_name)
        lit = pass_name == 'light'
        sky[0].default_value = (1, 1, 1, 1) if lit else (0, 0, 0, 1)
        cycles.samples = light_samples if lit else samples
        cycles.max_bounces = cycles.diffuse_bounces = 3 if lit else 0
        cycles.transmission_bounces = 3 if lit else 0
        # Never denoise RGBA slabs with transparent edges: denoiser bleeds black across alpha borders.
        cycles.use_denoising = False
        scene.render.filepath = str(out / f'{slab_name}_{pass_name}.exr')
        t0 = time.monotonic()
        bpy.ops.render.render(write_still=True)
        seconds[pass_name] = round(time.monotonic() - t0, 2)
        print(f'meadow_carpet: {slab_name} {pass_name} {seconds[pass_name]} s', flush=True)

        img = bpy.data.images.load(scene.render.filepath)
        px = np.empty(size * size * 4, np.float32)
        img.pixels.foreach_get(px)
        bpy.data.images.remove(img)
        Path(scene.render.filepath).unlink()

        px = px.reshape(size, size, 4)[::-1]  # top row first
        alpha = np.ones((size, size), np.float32) if opaque else np.clip(px[..., 3], 0.0, 1.0)
        rgb = px[..., :3]
        if not opaque:
            # Cycles writes premultiplied RGBA when film_transparent=True: recover straight values on covered texels
            mask = alpha > 1e-4
            straight = np.zeros_like(rgb)
            straight[mask] = rgb[mask] / alpha[mask, None]
            rgb = straight

        if pass_name == 'colour':
            alpha_ref = alpha
            out_arrays['colour'] = np.clip(rgb, 0.0, 4.0).astype(np.float16)
            out_arrays['alpha'] = alpha.astype(np.float16)
        elif pass_name == 'normal':
            nrm = rgb * 2.0 - 1.0
            norm = np.linalg.norm(nrm, axis=2, keepdims=True)
            valid = norm[..., 0] > 1e-4
            unit = np.zeros_like(nrm)
            unit[..., 2] = 1.0
            unit[valid] = nrm[valid] / norm[valid]
            out_arrays['normal'] = unit.astype(np.float16)
        elif pass_name == 'light':
            out_arrays['light'] = np.clip(rgb[..., 0] / 0.45, 0.0, 2.0).astype(np.float16)

    return out_arrays, seconds


def main():
    args = arguments()
    patch = load_sibling('grass_patch.py')
    meadow = load_sibling('meadow_patch.py')

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    tile = args.tile

    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene

    def imported(path):
        before = set(scene.objects)
        bpy.ops.import_scene.gltf(filepath=path)
        return {o.name: o for o in scene.objects if o not in before and o.type == 'MESH'}

    tufts = imported(args.tufts)
    rocks = imported(args.rocks)
    source = Path(args.tufts)

    tuft_mat = next(iter(tufts.values())).data.materials[0]
    rock_mat = next(iter(rocks.values())).data.materials[0]
    choose_tuft_raw = patch.grass_material(
        tuft_mat, source.parent / 'textures' / source.name.replace('.gltf', '.png').replace('_4k', '_alpha_4k'))
    choose_rock_raw = meadow.stone_material(patch, rock_mat)

    choose_tuft, z_tuft = wrap_existing_chooser(patch, tuft_mat, choose_tuft_raw)
    choose_rock, z_rock = wrap_existing_chooser(patch, rock_mat, choose_rock_raw)

    stem_mat, choose_stem, z_stem = vertex_colour_material(patch, 'stems', leaf_albedo=0.45, through=0.10)
    ground_mat, choose_ground_raw = patch.ground_material(Path(args.ground), 2.0, relief_m=0.015, shade=0.85)
    choose_ground, z_ground = wrap_existing_chooser(patch, ground_mat, choose_ground_raw)

    choosers = [choose_tuft, choose_rock, choose_stem, choose_ground]
    z_nodes = [z_tuft, z_rock, z_stem, z_ground]

    tripo_objs = {}
    if args.tripo_lib:
        tripo_names = ('plantain_rosette', 'dandelion_rosette', 'clover_clump', 'moss_cushion')
        with bpy.data.libraries.load(args.tripo_lib, link=False) as (data_from, data_to):
            data_to.objects = [n for n in tripo_names if n in data_from.objects]
        for obj in data_to.objects:
            if obj is not None:
                tripo_objs[obj.name] = obj
                through = 0.10 if obj.name == 'moss_cushion' else 0.22
                ch_t, zn_t = tripo_material(patch, obj.data.materials[0], leaf_albedo=0.45, through=through)
                choosers.append(ch_t)
                z_nodes.append(zn_t)
        assert len(tripo_objs) == 4, f'Expected 4 Tripo objects in {args.tripo_lib}, got {list(tripo_objs)}'
    else:
        moss_mat, choose_moss, z_moss = vertex_colour_material(patch, 'moss', leaf_albedo=0.45, through=0.12)
        clover_mat, choose_clover, z_clover = vertex_colour_material(patch, 'clover', leaf_albedo=0.45, through=0.22)
        choosers.extend([choose_moss, choose_clover])
        z_nodes.extend([z_moss, z_clover])

    rng = np.random.default_rng(args.seed)
    collection = bpy.data.collections.new('carpet')
    scene.collection.children.link(collection)

    # Organic periodic fields on the 2 m torus
    moss_field = patch.Field(rng, tile, 5)
    clover_field = patch.Field(rng, tile, 4)
    dry_field = patch.Field(rng, tile, 4)
    dark_field = patch.Field(rng, tile, 5)

    # 1. Undulating soil floor
    collection.objects.link(build_ground_mesh(rng, patch, tile, ground_mat))

    # 2 & 3. Moss cushions, clover clumps, and meadow broadleaf rosettes
    if tripo_objs:
        tripo_stats = scatter_tripo_botanicals(
            rng, collection, meadow, tripo_objs, tile, moss_field, clover_field, dry_field, dark_field)
        moss_stats = dict(tripo=True, cushions=tripo_stats['moss_cushions'])
        clover_stats = dict(
            tripo=True,
            clovers=tripo_stats['clover_clumps'],
            plantain=tripo_stats['plantain_rosettes'],
            dandelion=tripo_stats['dandelion_rosettes'],
        )
    else:
        moss_obj, moss_stats = build_moss_mesh(rng, tile, moss_field, dry_field, moss_mat)
        collection.objects.link(moss_obj)
        clover_obj, clover_stats = build_clover_and_rosettes_mesh(rng, tile, clover_field, dry_field, clover_mat)
        collection.objects.link(clover_obj)

    # 4. Low compressed scanned grass tufts arching across slabs 1..5 (3.2..6.8 cm)
    kinds = {key: sorted(n for n in tufts if f'_{key}_' in n) for key in ('large', 'mid', 'small', 'tiny')}
    tuft_placed = 0
    step = 0.036 if tripo_objs else 0.032
    cells = int(round(tile / step))
    for i in range(cells):
        for j in range(cells):
            x = (i + rng.uniform(0.1, 0.9)) * tile / cells
            y = (j + rng.uniform(0.1, 0.9)) * tile / cells
            # Leave organic pockets so Tripo moss, clover, rosettes and deep soil crevices show clearly
            if rng.random() < (0.26 if tripo_objs else 0.16):
                continue
            src = tufts[rng.choice(kinds['small'] * 2 + kinds['mid'] * 2 + kinds['large'])]
            tall = rng.uniform(0.032, 0.068)
            scale = tall / max(src.dimensions.z, 1e-4)
            wide = scale * rng.uniform(1.25, 1.85)
            to = rng.uniform(0, 2 * math.pi)
            lean = rng.uniform(math.radians(16), math.radians(52))
            matrix = (Matrix.Rotation(lean, 4, Vector((-math.sin(to), math.cos(to), 0)))
                      @ Matrix.Rotation(rng.uniform(0, 2 * math.pi), 4, 'Z')
                      @ Matrix.Diagonal((wide, wide, scale, 1)))
            d = dry_field(x, y)
            dryness = 0.18 + 0.42 * min(max((d - 0.55) / 0.35, 0.0), 1.0)
            brightness = (0.72 + 0.34 * dark_field(x, y)) * rng.uniform(0.85, 1.15)
            meadow.copies(collection, src, tile, x, y, matrix, 0.15, (brightness, dryness, 0, 1))
            tuft_placed += 1

    # 5. Tangled dry thatch stems weaving across slabs 1..5
    thatch_obj, stem_count = meadow.stems(
        rng, tile, int(680 * tile * tile), (0.032, 0.090), (0.0018, 0.0036), (0.008, 0.052),
        lambda x, y: 0.45 + 0.55 * dry_field(x, y), stem_mat)
    collection.objects.link(thatch_obj)

    # 6. Occasional tiny sunk pebbles on the soil floor (slab 0)
    pebbles = 0
    for _ in range(int(12 * tile * tile)):
        x, y = rng.uniform(0, tile, 2)
        if moss_field(x, y) > 0.5:
            continue
        src = rocks[rng.choice(sorted(rocks))]
        size = rng.uniform(0.010, 0.022)
        turn = Euler(rng.uniform(0, 2 * math.pi, 3)).to_matrix().to_4x4()
        scale = size / max(src.dimensions)
        flat = rng.uniform(0.45, 0.70)
        mat = Matrix.Translation((0, 0, size * flat * 0.12)) @ Matrix.Diagonal((1, 1, flat, 1)) @ turn @ Matrix.Diagonal((scale,) * 3 + (1,))
        meadow.copies(collection, src, tile, x, y, mat, size)
        pebbles += 1

    for src in (*tufts.values(), *rocks.values(), *tripo_objs.values()):
        bpy.data.objects.remove(src)

    sky, cycles = patch.stage(scene, tile, args.size, args.device)
    cycles.transparent_max_bounces = 256

    saved = {}
    timings = {}
    coverages = []
    for idx, bounds in enumerate(SLABS):
        opaque = (idx == 0)
        arrs, secs = render_slab_passes(
            scene, sky, cycles, out, args.size, f'slab{idx}', bounds, z_nodes, choosers,
            args.samples, args.light_samples, opaque)
        for k, v in arrs.items():
            saved[f'{k}_{idx}'] = v
        timings[f'slab{idx}'] = secs
        coverages.append(round(float(arrs['alpha'].astype(np.float32).mean()), 4))

    # Full unclipped top-down reference render for colour verification
    full_arrs, full_secs = render_slab_passes(
        scene, sky, cycles, out, args.size, 'full', (-1.0, 10.0), z_nodes, choosers,
        args.samples, args.light_samples, True)
    saved['full_colour'] = full_arrs['colour']
    saved['full_normal'] = full_arrs['normal']
    saved['full_light'] = full_arrs['light']
    timings['full'] = full_secs

    np.savez(out / 'carpet_bake.npz', **saved)
    report = dict(
        tile_m=tile, size=args.size, seed=args.seed, slabs=[list(s) for s in SLABS],
        slab_coverage=coverages,
        placed=dict(moss=moss_stats, clover=clover_stats, tufts=tuft_placed, stems=stem_count, pebbles=pebbles),
        samples=args.samples, light_samples=args.light_samples, device=cycles.device, seconds=timings,
    )
    (out / 'patch.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
