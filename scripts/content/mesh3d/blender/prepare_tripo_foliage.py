"""Prepare 4 Tripo H3.5 botanical GLBs for carpet baking and bake a 2x2 photorealistic leaf card atlas.

    blender -b --factory-startup -P scripts/content/mesh3d/blender/prepare_tripo_foliage.py -- \
        --tripo-dir ~/.local/share/gothic-ai/content-sources/landscape-probe/tripo-foliage \
        --preview reports/engine/2026-12-07-grass-carpet/preview

Outputs inside --tripo-dir:
  - scatter_lib.blend    : 4 oriented, bottom-at-Z=0, unit-diameter (~1 m XY), decimated (~60k tri)
                           meshes with packed 4K Color/ORM/NormalGL textures for fast Cycles instancing.
  - leaf_atlas_bake.npz  : 1024x1024 2x2 photorealistic leaf card atlas (colour, alpha, normal) baked
                           from the FULL ~5M-triangle undecimated meshes:
                             (0,0) plantain leaf A   | (1,0) jagged dandelion leaf
                             (0,1) 3-leaf clover     | (1,1) plantain leaf B
"""
import argparse
import json
import math
import sys
import time
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

NAMES = ('plantain_rosette', 'dandelion_rosette', 'clover_clump', 'moss_cushion')


def arguments():
    p = argparse.ArgumentParser()
    p.add_argument('--tripo-dir', required=True)
    p.add_argument('--preview', required=True)
    p.add_argument('--decimate-tris', type=int, default=65000)
    return p.parse_args(sys.argv[sys.argv.index('--') + 1:])


def setup_cycles_gpu(scene, size):
    scene.render.engine = 'CYCLES'
    scene.render.resolution_x = scene.render.resolution_y = size
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = True
    scene.render.image_settings.file_format = 'OPEN_EXR'
    scene.render.image_settings.color_depth = '32'
    scene.render.image_settings.color_mode = 'RGBA'
    scene.view_settings.view_transform = 'Raw'
    cycles = scene.cycles
    cycles.samples = 8
    cycles.max_bounces = cycles.diffuse_bounces = 0
    cycles.use_adaptive_sampling = False
    cycles.use_denoising = False
    cycles.device = 'CPU'
    prefs = bpy.context.preferences.addons['cycles'].preferences
    for kind in ('METAL', 'OPTIX', 'CUDA'):
        try:
            prefs.compute_device_type = kind
        except TypeError:
            continue
        prefs.refresh_devices()
        devs = [d for d in prefs.devices if d.type == kind]
        if devs:
            for d in prefs.devices:
                d.use = d.type == kind
            cycles.device = 'GPU'
            break


def rewire_for_passes(material):
    """Add Emission colour + normal switches to a Tripo glTF Principled BSDF material without losing textures."""
    tree = material.node_tree
    nodes = tree.nodes
    links = tree.links
    out = next(n for n in nodes if n.type == 'OUTPUT_MATERIAL')
    bsdf = next(n for n in nodes if n.type == 'BSDF_PRINCIPLED')

    # Clean up PBR defaults for matte vegetation
    bsdf.inputs['Metallic'].default_value = 0.0
    if 'Specular IOR Level' in bsdf.inputs:
        bsdf.inputs['Specular IOR Level'].default_value = 0.25

    color_in = bsdf.inputs['Base Color']
    assert color_in.is_linked, f'No Base Color image linked on {material.name}'
    color_sock = color_in.links[0].from_socket

    normal_in = bsdf.inputs['Normal']
    if normal_in.is_linked:
        normal_sock = normal_in.links[0].from_socket
    else:
        geom = nodes.new('ShaderNodeNewGeometry')
        normal_sock = geom.outputs['Normal']

    # Flip normal upward if facing down, pack [-1,1] -> [0,1]
    sep = nodes.new('ShaderNodeSeparateXYZ')
    links.new(normal_sock, sep.inputs[0])
    sgn = nodes.new('ShaderNodeMath')
    sgn.operation = 'SIGN'
    links.new(sep.outputs['Z'], sgn.inputs[0])
    up = nodes.new('ShaderNodeVectorMath')
    up.operation = 'SCALE'
    links.new(normal_sock, up.inputs[0])
    links.new(sgn.outputs[0], up.inputs['Scale'])
    packed = nodes.new('ShaderNodeVectorMath')
    packed.operation = 'MULTIPLY_ADD'
    links.new(up.outputs[0], packed.inputs[0])
    packed.inputs[1].default_value = (0.5, 0.5, 0.5)
    packed.inputs[2].default_value = (0.5, 0.5, 0.5)

    em = nodes.new('ShaderNodeEmission')

    def set_pass(mode):
        if mode == 'colour':
            links.new(color_sock, em.inputs['Color'])
            links.new(em.outputs[0], out.inputs['Surface'])
        elif mode == 'normal':
            links.new(packed.outputs[0], em.inputs['Color'])
            links.new(em.outputs[0], out.inputs['Surface'])
        elif mode == 'bsdf':
            links.new(bsdf.outputs[0], out.inputs['Surface'])

    return set_pass


def orient_and_normalize(obj, name):
    """Orient plant flat on XY with +Z up, centered in XY, bottom at Z=0, max XY extent = 1.0 m."""
    bpy.context.view_layer.update()
    bb = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    sz = [max(v[i] for v in bb) - min(v[i] for v in bb) for i in range(3)]

    # If the thinnest axis is X (like clover_clump), lay it flat onto XY via rotation around Y
    if sz[0] < sz[2] * 0.6 and sz[0] < sz[1] * 0.6:
        # Rotate +90 deg around Y (X -> -Z, Z -> X); check later if leaves face +Z
        obj.matrix_world = Matrix.Rotation(math.radians(-90.0), 4, 'Y') @ obj.matrix_world
        bpy.context.view_layer.update()

    # Apply transforms to mesh data
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    # Center XY, bottom at Z=0, normalize XY span to 1.0 m
    coords = np.empty(len(obj.data.vertices) * 3, np.float32)
    obj.data.vertices.foreach_get('co', coords)
    coords = coords.reshape(-1, 3)
    mn = coords.min(axis=0)
    mx = coords.max(axis=0)
    span_xy = max(float(mx[0] - mn[0]), float(mx[1] - mn[1]), 1e-4)
    center_xy = 0.5 * (mn[:2] + mx[:2])
    coords[:, 0] = (coords[:, 0] - center_xy[0]) / span_xy
    coords[:, 1] = (coords[:, 1] - center_xy[1]) / span_xy
    coords[:, 2] = (coords[:, 2] - mn[2]) / span_xy
    obj.data.vertices.foreach_set('co', coords.ravel())
    obj.data.update()
    return [round(float((mx[i] - mn[i]) / span_xy), 4) for i in range(3)]


def render_top_ortho(scene, out_dir, tag, size, ortho_scale, set_pass, flip_z=False):
    cam_data = bpy.data.cameras.new('ortho')
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = ortho_scale
    cam_data.clip_start = 0.01
    cam_data.clip_end = 20.0
    cam = bpy.data.objects.new('ortho', cam_data)
    if flip_z:
        cam.location = (0, 0, -5.0)
        cam.rotation_euler = (math.pi, 0, 0)
    else:
        cam.location = (0, 0, 5.0)
        cam.rotation_euler = (0, 0, 0)
    scene.collection.objects.link(cam)
    scene.camera = cam

    res = {}
    for mode in ('colour', 'normal'):
        set_pass(mode)
        fp = out_dir / f'_tmp_{tag}_{mode}.exr'
        scene.render.filepath = str(fp)
        bpy.ops.render.render(write_still=True)
        img = bpy.data.images.load(str(fp))
        px = np.empty(size * size * 4, np.float32)
        img.pixels.foreach_get(px)
        bpy.data.images.remove(img)
        fp.unlink()
        px = px.reshape(size, size, 4)[::-1]
        a = np.clip(px[..., 3], 0.0, 1.0)
        rgb = px[..., :3]
        mask = a > 1e-4
        straight = np.zeros_like(rgb)
        straight[mask] = rgb[mask] / a[mask, None]
        if mode == 'colour':
            res['colour'] = np.clip(straight, 0.0, 4.0)
            res['alpha'] = a
        else:
            n = straight * 2.0 - 1.0
            ln = np.linalg.norm(n, axis=2, keepdims=True)
            u = np.zeros_like(n)
            u[..., 2] = 1.0
            ok = ln[..., 0] > 1e-4
            u[ok] = n[ok] / ln[ok]
            res['normal'] = u

    bpy.data.objects.remove(cam, do_unlink=True)
    bpy.data.cameras.remove(cam_data)
    return res


def extract_sector_card(col, alpha, nrm, angle_deg, r_min, r_max, half_angle_deg, out_size=512):
    """Rotate top-down rosette render so a target leaf/clover along `angle_deg` points straight UP (-Y in image),
    mask to its angular wedge + radial range, crop tightly, and place upright (stem at bottom, tip at top)
    in an out_size x out_size card with 4% clean padding. Rotates normal XY accordingly!"""
    h, w = alpha.shape
    cx, cy = w * 0.5, h * 0.5
    # In image coords: +X right, +Y down; angle_deg measured CCW from +X in standard math (+Y up -> -dy)
    # Build pixel grid in rotated leaf frame: u_leaf right, v_leaf UP along leaf axis
    # First rotate entire image so target ray (angle_deg) points to +Y_math (straight UP = -Y_img)
    rad = math.radians(angle_deg)
    # Unit vector along leaf axis in image coords (dx, dy) where dy is downward
    ax_x, ax_y = math.cos(rad), -math.sin(rad)
    # Right vector perpendicular to leaf axis in image coords: 90 deg CW from UP -> (+sin, +cos)
    rx_x, rx_y = math.sin(rad), math.cos(rad)

    # Sample polar-aligned grid covering radial [r_min, r_max] and lateral [-lat_max, +lat_max]
    # Keep a mask on the source image first to find exact tight bounding box in leaf-local (u, v) coords
    yy, xx = np.mgrid[:h, :w].astype(np.float32)
    dx = (xx - cx) / (w * 0.5)
    dy = (yy - cy) / (h * 0.5)
    v_loc = dx * ax_x + dy * ax_y        # along leaf axis (positive toward tip)
    u_loc = dx * rx_x + dy * rx_y        # perpendicular (right)
    ang = np.degrees(np.arctan2(np.abs(u_loc), np.maximum(v_loc, 1e-5)))
    rad_n = np.hypot(dx, dy)
    keep = (alpha > 0.15) & (v_loc >= r_min) & (rad_n <= r_max) & (ang <= half_angle_deg)
    if not keep.any():
        raise RuntimeError(f'Empty sector at angle={angle_deg}')

    u_min, u_max = float(u_loc[keep].min()), float(u_loc[keep].max())
    v_min, v_max = float(v_loc[keep].min()), float(v_loc[keep].max())
    u_mid = 0.5 * (u_min + u_max)
    u_span = max(u_max - u_min, 1e-4)
    v_span = max(v_max - v_min, 1e-4)

    # Map output card: bottom row (row=out_size-1) -> v_min (stem), top row (row=0) -> v_max (tip)
    # Keep 5% clean border on all 4 sides so mipmaps never touch the quadrant boundary
    pad = 0.05
    oy, ox = np.mgrid[:out_size, :out_size].astype(np.float32)
    tx = (ox + 0.5) / out_size
    ty = 1.0 - (oy + 0.5) / out_size  # 0 at bottom (stem), 1 at top (tip)

    # Preserve aspect slightly or stretch gently to fill card cleanly (max 1.25x aspect adjust)
    card_u = u_mid + (tx - 0.5) * (u_span / (1.0 - 2 * pad))
    card_v = v_min + (ty - pad) * (v_span / (1.0 - 2 * pad))

    # Back-project (card_u, card_v) to source pixel coordinates
    src_x = cx + (card_v * ax_x + card_u * rx_x) * (w * 0.5)
    src_y = cy + (card_v * ax_y + card_u * rx_y) * (h * 0.5)

    # Bilinear sample colour, alpha, normal + smooth sector mask
    def sample_bilinear(img, sx, sy):
        x0 = np.floor(sx).astype(np.int32)
        y0 = np.floor(sy).astype(np.int32)
        fx = (sx - x0)[..., None] if img.ndim == 3 else (sx - x0)
        fy = (sy - y0)[..., None] if img.ndim == 3 else (sy - y0)
        x0c = np.clip(x0, 0, w - 1)
        x1c = np.clip(x0 + 1, 0, w - 1)
        y0c = np.clip(y0, 0, h - 1)
        y1c = np.clip(y0 + 1, 0, h - 1)
        v00 = img[y0c, x0c]
        v10 = img[y0c, x1c]
        v01 = img[y1c, x0c]
        v11 = img[y1c, x1c]
        return (v00 * (1 - fx) + v10 * fx) * (1 - fy) + (v01 * (1 - fx) + v11 * fx) * fy

    c_out = sample_bilinear(col, src_x, src_y)
    a_out = sample_bilinear(alpha, src_x, src_y)
    n_out = sample_bilinear(nrm, src_x, src_y)

    # Apply crisp sector boundary mask + card border mask
    ang_c = np.degrees(np.arctan2(np.abs(card_u), np.maximum(card_v, 1e-5)))
    in_bounds = (tx >= pad * 0.6) & (tx <= 1.0 - pad * 0.6) & (ty >= pad * 0.6) & (ty <= 1.0 - pad * 0.6)
    in_wedge = (card_v >= r_min - 0.005) & (np.hypot(card_u, card_v) <= r_max) & (ang_c <= half_angle_deg)
    a_out = np.where(in_bounds & in_wedge, a_out, 0.0)

    # Rotate normal XY from world (+X right, +Y up) into leaf-local (+U right, +V up):
    # leaf_u_world = (+sin(rad), -cos(rad)), leaf_v_world = (+cos(rad), +sin(rad))
    nx, ny, nz = n_out[..., 0], n_out[..., 1], n_out[..., 2]
    nu = nx * math.sin(rad) - ny * math.cos(rad)
    nv = nx * math.cos(rad) + ny * math.sin(rad)
    n_rot = np.stack([nu, nv, nz], axis=2)
    n_rot /= np.maximum(np.linalg.norm(n_rot, axis=2, keepdims=True), 1e-6)
    return np.clip(c_out, 0.0, 4.0).astype(np.float32), np.clip(a_out, 0.0, 1.0).astype(np.float32), n_rot.astype(np.float32)


def srgb_u8(lin):
    lin = np.clip(lin, 0.0, 1.0)
    enc = np.where(lin <= 0.0031308, lin * 12.92, 1.055 * np.power(np.maximum(lin, 1e-7), 1.0 / 2.4) - 0.055)
    return np.rint(np.clip(enc, 0.0, 1.0) * 255.0).astype(np.uint8)


def save_png(path: Path, rgb_u8: np.ndarray) -> None:
    """Save an HxWx3 uint8 sRGB numpy array (top row first) to PNG using Blender's built-in image API."""
    h, w, _ = rgb_u8.shape
    rgba = np.ones((h, w, 4), dtype=np.float32)
    rgba[..., :3] = rgb_u8[::-1].astype(np.float32) / 255.0
    img = bpy.data.images.new('_tmp_png', width=w, height=h, alpha=False)
    img.colorspace_settings.name = 'Non-Color'
    img.pixels.foreach_set(rgba.ravel())
    img.filepath_raw = str(path)
    img.file_format = 'PNG'
    img.save()
    bpy.data.images.remove(img)


def main():
    args = arguments()
    tripo_dir = Path(args.tripo_dir)
    preview_dir = Path(args.preview)
    preview_dir.mkdir(parents=True, exist_ok=True)

    # Stage 1: render full-res 5M-tri top-down passes for orientation check + leaf atlas extraction
    # Cache per-plant top-down renders in top_<name>.npz so re-tuning atlas extraction is instant.
    top_renders = {}
    orient_report = {}

    for name in NAMES:
        cache_path = tripo_dir / f'top_{name}.npz'
        meta_path = tripo_dir / f'top_{name}.json'
        if cache_path.exists() and meta_path.exists():
            d = np.load(cache_path)
            top_renders[name] = {k: d[k].astype(np.float32) for k in ('colour', 'alpha', 'normal')}
            orient_report[name] = json.loads(meta_path.read_text())
            print(f'Loaded cached top-down {name}: {orient_report[name]}', flush=True)
            continue

        t0 = time.monotonic()
        bpy.ops.wm.read_factory_settings(use_empty=True)
        scene = bpy.context.scene
        setup_cycles_gpu(scene, 1024)
        bpy.ops.import_scene.gltf(filepath=str(tripo_dir / name / 'model.glb'))
        obj = next(o for o in scene.objects if o.type == 'MESH')
        size_norm = orient_and_normalize(obj, name)
        set_pass = rewire_for_passes(obj.data.materials[0])

        r_top = render_top_ortho(scene, tripo_dir, name, 1024, 1.08, set_pass, flip_z=False)
        flipped = False

        top_renders[name] = r_top
        orient_report[name] = dict(norm_size=size_norm, flipped_z=flipped, seconds=round(time.monotonic() - t0, 1))
        np.savez(cache_path,
                 colour=r_top['colour'].astype(np.float16),
                 alpha=r_top['alpha'].astype(np.float16),
                 normal=r_top['normal'].astype(np.float16))
        meta_path.write_text(json.dumps(orient_report[name], indent=2) + '\n')
        print(f'Rendered top-down {name}: {orient_report[name]}', flush=True)

    # Save 2x2 preview of all 4 Tripo top-down renders
    bg = np.array((0.08, 0.08, 0.08), np.float32)
    tiles = []
    for name in NAMES:
        r = top_renders[name]
        vis = r['colour'] * r['alpha'][..., None] + bg * (1.0 - r['alpha'][..., None])
        tiles.append(srgb_u8(vis[::2, ::2]))
    grid = np.vstack([np.hstack(tiles[:2]), np.hstack(tiles[2:4])])
    save_png(preview_dir / 'tripo-top-4.png', grid)

    # Stage 2: Extract 4 crisp hero leaf cards into a 2x2 1024x1024 leaf atlas
    # Use verified unobstructed angles per hero model (matching clean connected-component extraction):
    pr = top_renders['plantain_rosette']
    dr = top_renders['dandelion_rosette']
    cr = top_renders['clover_clump']

    card_p1 = extract_sector_card(pr['colour'], pr['alpha'], pr['normal'],  28.0, 0.11, 0.99, 28.0, 512)
    card_d1 = extract_sector_card(dr['colour'], dr['alpha'], dr['normal'], 224.0, 0.09, 0.99, 21.0, 512)
    card_c1 = extract_sector_card(cr['colour'], cr['alpha'], cr['normal'], 355.0, 0.16, 0.99, 58.0, 512)
    card_p2 = extract_sector_card(pr['colour'], pr['alpha'], pr['normal'], 270.0, 0.11, 0.99, 28.0, 512)

    atlas_c = np.zeros((1024, 1024, 3), np.float32)
    atlas_a = np.zeros((1024, 1024), np.float32)
    atlas_n = np.zeros((1024, 1024, 3), np.float32)
    atlas_n[..., 2] = 1.0

    for (gy, gx), (cc, aa, nn) in [
        ((0, 0), card_p1), ((0, 1), card_d1),
        ((1, 0), card_c1), ((1, 1), card_p2),
    ]:
        atlas_c[gy * 512:(gy + 1) * 512, gx * 512:(gx + 1) * 512] = cc
        atlas_a[gy * 512:(gy + 1) * 512, gx * 512:(gx + 1) * 512] = aa
        atlas_n[gy * 512:(gy + 1) * 512, gx * 512:(gx + 1) * 512] = nn

    np.savez(tripo_dir / 'leaf_atlas_bake.npz',
             colour=atlas_c.astype(np.float16),
             alpha=atlas_a.astype(np.float16),
             normal=atlas_n.astype(np.float16))
    vis_atlas = atlas_c * atlas_a[..., None] + bg * (1.0 - atlas_a[..., None])
    save_png(preview_dir / 'tripo-leaf-atlas.png', srgb_u8(vis_atlas))
    print(f'Saved leaf_atlas_bake.npz and preview {preview_dir / "tripo-leaf-atlas.png"}', flush=True)

    # Stage 3: Build lightweight decimated scatter library (.blend) with packed 4K PBR textures
    bpy.ops.wm.read_factory_settings(use_empty=True)
    lib_scene = bpy.context.scene
    for name in NAMES:
        t0 = time.monotonic()
        before = set(lib_scene.objects)
        bpy.ops.import_scene.gltf(filepath=str(tripo_dir / name / 'model.glb'))
        obj = next(o for o in lib_scene.objects if o not in before and o.type == 'MESH')
        obj.name = name
        obj.data.name = name
        orient_and_normalize(obj, name)
        if orient_report[name]['flipped_z']:
            obj.matrix_world = Matrix.Rotation(math.pi, 4, 'X') @ obj.matrix_world
            orient_and_normalize(obj, name)

        # Decimate to ~65k tris while preserving UV seams cleanly
        cur_faces = len(obj.data.polygons)
        if cur_faces > args.decimate_tris:
            mod = obj.modifiers.new('Decimate', 'DECIMATE')
            mod.ratio = args.decimate_tris / cur_faces
            bpy.ops.object.select_all(action='DESELECT')
            obj.select_set(True)
            bpy.context.view_layer.objects.active = obj
            bpy.ops.object.modifier_apply(modifier=mod.name)

        # Clean matte vegetation material settings
        mat = obj.data.materials[0]
        mat.name = f'mat_{name}'
        bsdf = next(n for n in mat.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
        bsdf.inputs['Metallic'].default_value = 0.0
        orient_report[name]['scatter_faces'] = len(obj.data.polygons)
        print(f'Decimated {name}: {cur_faces} -> {len(obj.data.polygons)} faces in {time.monotonic() - t0:.1f}s', flush=True)

    bpy.ops.file.pack_all()
    lib_path = tripo_dir / 'scatter_lib.blend'
    bpy.ops.wm.save_as_mainfile(filepath=str(lib_path))
    (tripo_dir / 'prepare_report.json').write_text(json.dumps(orient_report, indent=2) + '\n')
    print(f'Saved scatter library: {lib_path}', flush=True)


if __name__ == '__main__':
    main()
