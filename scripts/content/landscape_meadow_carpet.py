#!/usr/bin/env python3
"""Build a staging set with a 6-slice volumetric near carpet under the meadow's grass.

    uv run --no-project --with numpy --with pillow --with scipy python \
        scripts/content/landscape_meadow_carpet.py meadow-carpet-1 [--from working-47] [--again] \
        [--size 1024] [--tile 2.0] [--depth-cm 6.0] [--rebake] [--preview DIR]

See reports/engine/2026-12-07-grass-carpet/README.md.
Bakes 6 horizontal height slabs (soil floor + 5 translucent moss/clover/tuft/thatch layers) via
mesh3d/blender/meadow_carpet.py, tones them so the top-down composite matches the source set's meadow_sward
linear mean, dilates RGB/normals into transparent texels at every mip level to prevent DXT5 halos, writes
DXT5 RGBA + DXT5nm DDS maps, and attaches `ground.carpet` to NW_NATURE_WALDBODEN_03.TGA.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
import math
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
from scipy.ndimage import distance_transform_edt, gaussian_filter

HERE = Path(__file__).parent
SOURCES = Path.home() / '.local/share/gothic-ai/content-sources/landscape-probe'
STAGING = Path.home() / '.local/share/gothic-ai/content-staging'
TUFTS, ROCKS, GROUND = 'grass_medium_01', 'rock_moss_set_01', 'sparse_grass'
MEADOW = 'NW_NATURE_WALDBODEN_03'

# Subtle root-to-tip height ramp across slabs 0..5 on top of Cycles sky occlusion
SLAB_LIFT = (0.70, 0.80, 0.88, 0.96, 1.04, 1.12)
CARPET_CONTRAST = 1.14
LEVEL_M, LEVEL_SHARE = 0.45, 0.45   # calm macro blotches > 45 cm so a 2 m tile never repeats noticeably
NORMAL_UP = 0.22                    # slight blend toward flat up normal to prevent micro-sparkle under TAA
SCREEN = (1.0, 1.0, 1.0)


def sibling(name: str):
    path = HERE / name
    spec = importlib.util.spec_from_file_location(path.stem.replace('-', '_'), path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def luma(rgb: np.ndarray) -> np.ndarray:
    return rgb @ np.array((0.2126, 0.7152, 0.0722), dtype=np.float32)


def bake(folder: Path, size: int, tile: float, seed: int, samples: int, light_samples: int,
         tripo_lib: Path | None = None) -> None:
    blender = os.environ.get('BLENDER') or shutil.which('blender') or '/Applications/Blender.app/Contents/MacOS/Blender'
    cmd = [
        blender, '-b', '-P', str(HERE / 'mesh3d/blender/meadow_carpet.py'), '--',
        '--tufts', str(SOURCES / TUFTS / f'{TUFTS}_4k.gltf'),
        '--rocks', str(SOURCES / ROCKS / f'{ROCKS}_4k.gltf'),
        '--ground', str(SOURCES / GROUND),
        '--out', str(folder),
        '--size', str(size),
        '--tile', str(tile),
        '--seed', str(seed),
        '--samples', str(samples),
        '--light-samples', str(light_samples),
    ]
    if tripo_lib is not None:
        cmd.extend(['--tripo-lib', str(tripo_lib)])
    subprocess.run(cmd, check=True)


def dilate_torus(rgb: np.ndarray, alpha: np.ndarray, threshold: float = 0.05) -> np.ndarray:
    """Fill transparent texels with the nearest opaque texel on a wrapping torus (eliminates DXT5 dark halos)."""
    mask = alpha >= threshold
    if mask.all() or not mask.any():
        return rgb.copy()
    h, w = alpha.shape
    pad = min(64, h // 2)
    mask_p = np.pad(mask, ((pad, pad), (pad, pad)), mode='wrap')
    rgb_p = np.pad(rgb, ((pad, pad), (pad, pad), (0, 0)), mode='wrap')
    _, (iy, ix) = distance_transform_edt(~mask_p, return_indices=True)
    filled = rgb_p[iy, ix][pad:pad + h, pad:pad + w]
    return np.where(mask[..., None], rgb, filled)


def downsample_rgba_linear(rgb: np.ndarray, alpha: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Alpha-weighted linear 2x2 box filter for colour + standard mean for alpha."""
    h, w = alpha.shape
    a_b = alpha.reshape(h // 2, 2, w // 2, 2)
    rgb_b = rgb.reshape(h // 2, 2, w // 2, 2, 3)
    w_sum = a_b.sum(axis=(1, 3))
    a_next = a_b.mean(axis=(1, 3))
    rgb_weighted = (rgb_b * a_b[..., None]).sum(axis=(1, 3))
    rgb_plain = rgb_b.mean(axis=(1, 3))
    valid = w_sum > 1e-5
    rgb_next = np.where(valid[..., None], rgb_weighted / np.maximum(w_sum[..., None], 1e-5), rgb_plain)
    return rgb_next.astype(np.float32), a_next.astype(np.float32)


def downsample_normal_weighted(nrm: np.ndarray, alpha: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    h, w = alpha.shape
    a_b = alpha.reshape(h // 2, 2, w // 2, 2)
    n_b = nrm.reshape(h // 2, 2, w // 2, 2, 3)
    w_sum = a_b.sum(axis=(1, 3))
    a_next = a_b.mean(axis=(1, 3))
    n_sum = (n_b * a_b[..., None]).sum(axis=(1, 3))
    n_plain = n_b.mean(axis=(1, 3))
    n_next = np.where((w_sum > 1e-5)[..., None], n_sum, n_plain)
    length = np.linalg.norm(n_next, axis=2, keepdims=True)
    n_next = np.where(length > 1e-6, n_next / np.maximum(length, 1e-6), np.array((0.0, 0.0, 1.0), dtype=np.float32))
    return n_next.astype(np.float32), a_next.astype(np.float32)


def dilate_quadrants(arr: np.ndarray, alpha: np.ndarray, threshold: float = 0.05) -> np.ndarray:
    """Dilate transparent texels independently inside each 2x2 atlas quadrant (zero bleed across seams)."""
    h, w = alpha.shape
    if h < 8:
        mask = alpha >= threshold
        if mask.all() or not mask.any():
            return arr.copy()
        _, (iy, ix) = distance_transform_edt(~mask, return_indices=True)
        return np.where(mask[..., None], arr, arr[iy, ix])
    out = arr.copy()
    hh, hw = h // 2, w // 2
    for qy in (0, 1):
        for qx in (0, 1):
            ys = slice(qy * hh, (qy + 1) * hh)
            xs = slice(qx * hw, (qx + 1) * hw)
            sub_a = alpha[ys, xs]
            sub_v = arr[ys, xs]
            mask = sub_a >= threshold
            if mask.all() or not mask.any():
                continue
            _, (iy, ix) = distance_transform_edt(~mask, return_indices=True)
            out[ys, xs] = np.where(mask[..., None], sub_v, sub_v[iy, ix])
    return out


def write_dxt5_rgba_quadrants(dds, pilot, path: Path, rgb_linear: np.ndarray, alpha: np.ndarray) -> None:
    """Write a 2x2 leaf atlas DXT5 RGBA DDS with per-quadrant dilation and coverage-preserving alpha mips."""
    size = rgb_linear.shape[0]
    levels = int(math.log2(size)) + 1
    header = [124, 0xA1007, size, size, (size // 4) ** 2 * 16, 0, levels] + [0] * 11
    header += [32, 4, int.from_bytes(b'DXT5', 'little'), 0, 0, 0, 0, 0, 0x401008, 0, 0, 0, 0]
    rgb = rgb_linear.astype(np.float32)
    a = alpha.astype(np.float32)
    with path.open('wb') as out:
        out.write(b'DDS ' + struct.pack('<31I', *header))
        for level in range(levels):
            rgb_d = dilate_quadrants(rgb, a, threshold=0.05)
            srgb = pilot.encode(np.clip(rgb_d, 0.0, 1.0))
            a_boost = np.clip(a * (1.06 if 1 <= level <= 3 else 1.0), 0.0, 1.0)
            a_u8 = np.rint(a_boost * 255.0).astype(np.uint8)
            rgba = np.concatenate([srgb, a_u8[..., None]], axis=2)
            out.write(dds.bc3(dds.blocks(rgba)).tobytes())
            if level + 1 < levels:
                rgb, a = downsample_rgba_linear(rgb, a)


def write_dxt5_normal_quadrants(dds, path: Path, normal: np.ndarray, alpha: np.ndarray) -> None:
    """Write a 2x2 leaf atlas DXT5nm normal map with per-quadrant dilation on every mip."""
    size = normal.shape[0]
    levels = int(math.log2(size)) + 1
    header = [124, 0xA1007, size, size, (size // 4) ** 2 * 16, 0, levels] + [0] * 11
    header += [32, 4, int.from_bytes(b'DXT5', 'little'), 0, 0, 0, 0, 0, 0x401008, 0, 0, 0, 0]
    nrm = normal.astype(np.float32).copy()
    nrm[..., 1] *= -1.0  # +Y up in Blender vs +V down in engine
    a = alpha.astype(np.float32)
    with path.open('wb') as out:
        out.write(b'DDS ' + struct.pack('<31I', *header))
        for level in range(levels):
            n_d = dilate_quadrants(nrm, a, threshold=0.05)
            n_d /= np.maximum(np.linalg.norm(n_d, axis=2, keepdims=True), 1e-6)
            enc = np.ones((*n_d.shape[:2], 4), dtype=np.float32)
            enc[..., 1] = n_d[..., 1] * 0.5 + 0.5
            enc[..., 3] = n_d[..., 0] * 0.5 + 0.5
            out.write(dds.bc3(dds.blocks(dds.quantize(enc))).tobytes())
            if level + 1 < levels:
                nrm, a = downsample_normal_weighted(nrm, a)


def write_dxt5_rgba(dds, pilot, path: Path, rgb_linear: np.ndarray, alpha: np.ndarray) -> None:
    """Write a DXT5 RGBA DDS mip chain from linear RGB + alpha, dilating RGB on every mip."""
    size = rgb_linear.shape[0]
    levels = int(math.log2(size)) + 1
    header = [124, 0xA1007, size, size, (size // 4) ** 2 * 16, 0, levels] + [0] * 11
    header += [32, 4, int.from_bytes(b'DXT5', 'little'), 0, 0, 0, 0, 0, 0x401008, 0, 0, 0, 0]
    rgb = rgb_linear.astype(np.float32)
    a = alpha.astype(np.float32)
    with path.open('wb') as out:
        out.write(b'DDS ' + struct.pack('<31I', *header))
        for level in range(levels):
            rgb_d = dilate_torus(rgb, a, threshold=0.04)
            srgb = pilot.encode(np.clip(rgb_d, 0.0, 1.0))  # uint8 [0..255]
            a_u8 = np.rint(np.clip(a, 0.0, 1.0) * 255.0).astype(np.uint8)
            rgba = np.concatenate([srgb, a_u8[..., None]], axis=2)
            out.write(dds.bc3(dds.blocks(rgba)).tobytes())
            if level + 1 < levels:
                rgb, a = downsample_rgba_linear(rgb, a)


def write_dxt5_normal_masked(dds, path: Path, normal: np.ndarray, alpha: np.ndarray) -> None:
    """Write a DXT5nm normal map with alpha-weighted mips and dilation on each mip."""
    size = normal.shape[0]
    levels = int(math.log2(size)) + 1
    header = [124, 0xA1007, size, size, (size // 4) ** 2 * 16, 0, levels] + [0] * 11
    header += [32, 4, int.from_bytes(b'DXT5', 'little'), 0, 0, 0, 0, 0, 0x401008, 0, 0, 0, 0]
    nrm = normal.astype(np.float32).copy()
    nrm[..., 1] *= -1.0  # +Y up in Blender vs +V down in engine
    a = alpha.astype(np.float32)
    with path.open('wb') as out:
        out.write(b'DDS ' + struct.pack('<31I', *header))
        for level in range(levels):
            n_d = dilate_torus(nrm, a, threshold=0.04)
            n_d /= np.maximum(np.linalg.norm(n_d, axis=2, keepdims=True), 1e-6)
            enc = np.ones((*n_d.shape[:2], 4), dtype=np.float32)
            enc[..., 1] = n_d[..., 1] * 0.5 + 0.5
            enc[..., 3] = n_d[..., 0] * 0.5 + 0.5
            out.write(dds.bc3(dds.blocks(dds.quantize(enc))).tobytes())
            if level + 1 < levels:
                nrm, a = downsample_normal_weighted(nrm, a)


def composite_top_down(rgbs: list[np.ndarray], alphas: list[np.ndarray]) -> np.ndarray:
    """Front-to-back composite of slabs N-1..0, matching the shader at NdotV=1 (zero parallax)."""
    acc_rgb = np.zeros_like(rgbs[0], dtype=np.float32)
    acc_a = np.zeros_like(alphas[0], dtype=np.float32)
    for rgb, a in zip(reversed(rgbs[1:]), reversed(alphas[1:])):
        w = (1.0 - acc_a) * a
        acc_rgb += rgb * w[..., None]
        acc_a += w
    acc_rgb += rgbs[0] * (1.0 - acc_a)[..., None]
    return acc_rgb


def sward_target_mean(source_dir: Path, pilot) -> np.ndarray:
    """Exact linear RGB mean of the source set's existing meadow_sward/albedo.dds."""
    from PIL import Image
    p = source_dir / 'materials/meadow_sward/albedo.dds'
    with Image.open(p) as im:
        lin = pilot.linear(np.asarray(im.convert('RGB')))
    return lin.reshape(-1, 3).mean(axis=0).astype(np.float32)


def spread(value: np.ndarray, mid_luma: float, exponent: float) -> np.ndarray:
    lv = np.maximum(luma(value), 1e-5)
    return value * ((lv / max(mid_luma, 1e-5)) ** (exponent - 1.0))[..., None]


def warm_olive_harmonize(rgb: np.ndarray) -> np.ndarray:
    """Pull overly cool/bright emerald greens (moss cushions, studio leaves) into Gothic's warm olive-ochre meadow palette."""
    out = rgb.copy()
    r, g, b = out[..., 0], out[..., 1], out[..., 2]
    # Softly fold excess green-over-red into warm olive-yellow without dulling soil or dry stems
    g_over = np.maximum(g - r * 0.96, 0.0)
    out[..., 0] = r + g_over * 0.36
    out[..., 1] = g - g_over * 0.26
    out[..., 2] = b * 0.82
    # Gentle saturation calm (14%) toward local luminance so moss cushions sit naturally beside dry meadow thatch
    lv = luma(out)[..., None]
    out = out * 0.86 + lv * 0.14
    return np.maximum(out, 0.0).astype(np.float32)


def save_previews(folder: Path, rgbs: list[np.ndarray], alphas: list[np.ndarray],
                  full_ref: np.ndarray, pilot) -> None:
    from PIL import Image
    folder.mkdir(parents=True, exist_ok=True)
    # 3x2 grid of all 6 slabs over dark neutral backdrop
    h, w = alphas[0].shape
    s = min(512, h)
    step = h // s
    tiles = []
    bg = np.array((0.02, 0.02, 0.02), dtype=np.float32)
    for idx, (rgb, a) in enumerate(zip(rgbs, alphas)):
        vis = rgb * a[..., None] + bg * (1.0 - a)[..., None]
        small = vis.reshape(s, step, s, step, 3).mean(axis=(1, 3))
        tiles.append(pilot.encode(np.clip(small, 0.0, 1.0)))
    grid = np.vstack([np.hstack(tiles[:3]), np.hstack(tiles[3:6])])
    Image.fromarray(grid).save(folder / 'slabs-grid.png')

    comp = composite_top_down(rgbs, alphas)
    c_small = comp.reshape(s, step, s, step, 3).mean(axis=(1, 3))
    f_small = full_ref.reshape(s, step, s, step, 3).mean(axis=(1, 3))
    # Also save a 1:1 512x512 near crop of the composite (1x1 m at 2 mm/texel)
    near_crop = comp[:512, :512]
    pair = np.hstack([
        pilot.encode(np.clip(c_small, 0.0, 1.0)),
        pilot.encode(np.clip(f_small, 0.0, 1.0)),
        pilot.encode(np.clip(near_crop, 0.0, 1.0)),
    ])
    Image.fromarray(pair).save(folder / 'composite-vs-full-and-near.png')


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('set')
    parser.add_argument('--from', dest='source', default='working-47')
    parser.add_argument('--again', action='store_true')
    parser.add_argument('--work', type=Path, default=SOURCES / 'work/meadow-carpet')
    parser.add_argument('--rebake', action='store_true')
    parser.add_argument('--size', type=int, default=1024)
    parser.add_argument('--tile', type=float, default=2.0)
    parser.add_argument('--depth-cm', type=float, default=6.0)
    parser.add_argument('--seed', type=int, default=19)
    parser.add_argument('--samples', type=int, default=8)
    parser.add_argument('--light-samples', type=int, default=24)
    parser.add_argument('--tripo-lib', type=Path, help='optional scatter_lib.blend of Tripo H3.5 botanical models')
    parser.add_argument('--leaf-atlas', type=Path, help='optional leaf_atlas_bake.npz for 2x2 KindBroadleaf cards')
    parser.add_argument('--preview', type=Path)
    args = parser.parse_args()

    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'character-tool' / 'src'))
    from character_tool.body import dds
    pilot = sibling('megascans_pilot.py')

    source_p = Path(args.source).expanduser()
    source = source_p if source_p.is_absolute() else (STAGING / args.source)
    preview_only = bool(args.preview) and args.set == '-'
    if args.set == '-' and not args.preview:
        raise SystemExit('set name "-" is only valid with --preview DIR')
    output = STAGING / args.set
    mine = (output / 'meadow-carpet.json').exists()
    if not preview_only and output.exists() and not (args.again and mine):
        raise SystemExit(f'{output}: staging set exists; use --again or a new name')

    bake_file = args.work / 'carpet_bake.npz'
    if args.rebake or not bake_file.exists():
        bake(args.work, args.size, args.tile, args.seed, args.samples, args.light_samples, args.tripo_lib)
    patch_info = json.loads((args.work / 'patch.json').read_text())
    data = np.load(bake_file)

    n_slabs = len(patch_info['slabs'])
    assert n_slabs == len(SLAB_LIFT), f'Expected {len(SLAB_LIFT)} slabs, got {n_slabs}'

    raw_rgbs, alphas, normals = [], [], []
    for i in range(n_slabs):
        col = data[f'colour_{i}'].astype(np.float32)
        a = np.clip(data[f'alpha_{i}'].astype(np.float32), 0.0, 1.0)
        lit = np.clip(data[f'light_{i}'].astype(np.float32), 0.04, 1.6)
        nrm = data[f'normal_{i}'].astype(np.float32)
        # Blend normal slightly toward flat +Z so fine subpixel geometry doesn't sparkle under TAA
        nrm = nrm * (1.0 - NORMAL_UP) + np.array((0.0, 0.0, NORMAL_UP), dtype=np.float32)
        nrm /= np.maximum(np.linalg.norm(nrm, axis=2, keepdims=True), 1e-6)
        # Multiply baked linear albedo by sky-occluded light and gentle height ramp
        shaded = col * (lit ** 0.85)[..., None] * SLAB_LIFT[i]
        raw_rgbs.append(shaded)
        alphas.append(a)
        normals.append(nrm)

    # Smooth macro brightness leveling on the composite so the 2 m tile has no obvious bright/dark repeat
    comp0 = composite_top_down(raw_rgbs, alphas)
    texel = args.tile / args.size
    low = gaussian_filter(luma(comp0), LEVEL_M / texel, mode='wrap')
    level_scale = (1.0 / np.maximum(low / max(float(low.mean()), 1e-5), 0.35) ** LEVEL_SHARE).astype(np.float32)

    mid_luma = float(np.exp(np.log(np.maximum(luma(comp0 * level_scale[..., None]), 1e-5)).mean()))
    toned = [warm_olive_harmonize(spread(rgb * level_scale[..., None], mid_luma, CARPET_CONTRAST)) for rgb in raw_rgbs]

    # Calibrate linear mean of the top-down composite to match the source set's existing meadow_sward
    target = sward_target_mean(source, pilot)
    gains = np.ones(3, dtype=np.float32)
    for _ in range(5):
        comp_now = composite_top_down([np.clip(r * gains, 0.0, 1.0) for r in toned], alphas)
        mean_now = np.maximum(comp_now.reshape(-1, 3).mean(axis=0), 1e-5)
        gains *= (target * np.array(SCREEN, dtype=np.float32)) / mean_now
    final_rgbs = [np.clip(r * gains, 0.0, 1.0) for r in toned]

    full_col = data['full_colour'].astype(np.float32) * (np.clip(data['full_light'].astype(np.float32), 0.04, 1.6) ** 0.85)[..., None]
    full_ref = np.clip(spread(full_col * level_scale[..., None], mid_luma, CARPET_CONTRAST) * gains, 0.0, 1.0)

    comp_final = composite_top_down(final_rgbs, alphas)
    if args.preview:
        save_previews(args.preview, final_rgbs, alphas, full_ref, pilot)

    report = dict(
        source=args.source,
        tile_m=args.tile,
        depth_cm=args.depth_cm,
        size=args.size,
        seed=args.seed,
        slabs=n_slabs,
        slab_coverage=[round(float(a.mean()), 4) for a in alphas],
        target_sward_mean=target.round(4).tolist(),
        composite_mean=comp_final.reshape(-1, 3).mean(axis=0).round(4).tolist(),
        gains=gains.round(3).tolist(),
        placed=patch_info['placed'],
    )

    if preview_only:
        print(json.dumps(report, indent=2))
        return 0

    if not mine:
        shutil.copytree(source, output, ignore=shutil.ignore_patterns('bakeoff'))

    carpet_dir = output / 'materials/meadow_carpet'
    carpet_dir.mkdir(parents=True, exist_ok=True)
    slice_entries = []
    for i in range(n_slabs):
        a_path = carpet_dir / f'slice_{i}_albedo.dds'
        n_path = carpet_dir / f'slice_{i}_normal.dds'
        write_dxt5_rgba(dds, pilot, a_path, final_rgbs[i], alphas[i])
        write_dxt5_normal_masked(dds, n_path, normals[i], alphas[i])
        slice_entries.append(dict(
            albedo=f'meadow_carpet/slice_{i}_albedo.dds',
            normal=f'meadow_carpet/slice_{i}_normal.dds',
        ))

    carpet_record = dict(
        tile_m=args.tile,
        depth_cm=args.depth_cm,
        slices=slice_entries,
    )

    if args.leaf_atlas is not None:
        la_data = np.load(args.leaf_atlas)
        la_col = la_data['colour'].astype(np.float32)
        la_alp = np.clip(la_data['alpha'].astype(np.float32), 0.0, 1.0)
        la_nrm = la_data['normal'].astype(np.float32)
        # Harmonize baked Tripo leaf albedo gently toward meadow sward linear palette,
        # keeping sunlit top leaves ~1.22x brighter and richer green than the shaded carpet floor.
        op_mask = la_alp > 0.5
        la_mean = np.maximum(la_col[op_mask].mean(axis=0), 1e-4)
        leaf_target = target * np.array((1.08, 1.28, 0.96), dtype=np.float32)
        # Blend 65% toward meadow white balance so natural plantain/dandelion/clover hues stay distinct
        raw_gain = leaf_target / la_mean
        lum_gain = float(luma(leaf_target) / max(float(luma(la_mean)), 1e-4))
        leaf_gain = 0.65 * raw_gain + 0.35 * np.full(3, lum_gain, dtype=np.float32)
        la_toned = np.clip(la_col * leaf_gain, 0.0, 1.0)
        # Soft normal blend toward +Z (12%) to avoid micro-sparkle on fine veins under TAA
        la_nrm = la_nrm * 0.88 + np.array((0.0, 0.0, 0.12), dtype=np.float32)
        la_nrm /= np.maximum(np.linalg.norm(la_nrm, axis=2, keepdims=True), 1e-6)

        write_dxt5_rgba_quadrants(dds, pilot, carpet_dir / 'leaf_albedo.dds', la_toned, la_alp)
        write_dxt5_normal_quadrants(dds, carpet_dir / 'leaf_normal.dds', la_nrm, la_alp)
        carpet_record['leaf_albedo'] = 'meadow_carpet/leaf_albedo.dds'
        carpet_record['leaf_normal'] = 'meadow_carpet/leaf_normal.dds'
        report['leaf_atlas'] = dict(
            source=str(args.leaf_atlas),
            gain=leaf_gain.round(3).tolist(),
            opaque_mean=la_toned[op_mask].mean(axis=0).round(4).tolist(),
        )
        if args.preview:
            from PIL import Image
            bg = np.array((0.04, 0.04, 0.04), dtype=np.float32)
            vis = la_toned * la_alp[..., None] + bg * (1.0 - la_alp[..., None])
            Image.fromarray(pilot.encode(np.clip(vis, 0.0, 1.0))).save(args.preview / 'leaf-atlas-toned.png')

    index_path = output / 'materials/materials.json'
    index = json.loads(index_path.read_text())
    record = index[f'{MEADOW}.TGA']
    if 'ground' not in record:
        raise SystemExit(f'{source}: {MEADOW}.TGA has no ground field')
    record['ground']['carpet'] = carpet_record
    index_path.write_text(json.dumps(index, indent=2) + '\n')
    (output / 'meadow-carpet.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
