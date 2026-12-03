#!/usr/bin/env python3
"""Pack Blender Mantaflow FLIP 6-way frames (pos/, neg/, nrm/) into seamless looping
DXT5 flipbook atlases with cyclic DIS Optical Flow motion vectors and visual previews.

Usage:
    OPENCV_IO_ENABLE_OPENEXR=1 uv run --offline --with numpy --with pillow --with opencv-python-headless \
        python3 scripts/content/water/waterfall_flip_atlas.py SIM_DIR OUT_PREFIX \
        [--frames 64] [--fade 12] [--cols 8] [--rows 8] [--max-disp 24.0] \
        [--sides 0.08] [--top-fade 0.08] [--bot-fade 0.06] [--preview-dir DIR]

Outputs (all 2048x2048 DXT5 with per-cell mip-safe padding):
  <OUT_PREFIX>_pos.dds : R = +X (right), G = +Y (top),    B = +Z (front),    A = alpha
  <OUT_PREFIX>_neg.dds : R = -X (left),  G = -Y (bottom), B = -Z (back SSS), A = crisp highlight/density mask
  <OUT_PREFIX>_mv.dds  : R = flow dU [0..1] (0.5=0), G = flow dV [0..1], B = view normal X, A = view normal Y
"""
from __future__ import annotations

import argparse
import importlib.util
import struct
import subprocess
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location('material_fixture', ROOT / 'scripts/content/test-material.py')
dds_mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dds_mod)


def load_exr_rgba(path: Path) -> np.ndarray:
    a = cv2.imread(str(path), cv2.IMREAD_UNCHANGED)
    if a is not None and a.ndim == 3 and a.shape[2] >= 4:
        # OpenCV reads BGRA -> convert to RGBA float32
        rgba = np.empty_like(a, dtype=np.float32)
        rgba[..., 0] = a[..., 2]
        rgba[..., 1] = a[..., 1]
        rgba[..., 2] = a[..., 0]
        rgba[..., 3] = a[..., 3]
        return np.nan_to_num(rgba, nan=0.0, posinf=4.0, neginf=0.0)
    # Fallback when OpenCV wheel is compiled without OpenEXR: probe dimensions & decode linear float32 via ffmpeg.
    probe = subprocess.run(
        ['ffprobe', '-v', 'error', '-select_streams', 'v:0',
         '-show_entries', 'stream=width,height', '-of', 'csv=p=0:s=x', str(path)],
        capture_output=True, text=True, check=True,
    )
    w, h = (int(x) for x in probe.stdout.strip().split('x'))
    raw = subprocess.run(
        ['ffmpeg', '-v', 'error', '-i', str(path), '-f', 'rawvideo', '-pix_fmt', 'gbrapf32le', '-'],
        capture_output=True, check=True,
    ).stdout
    planes = np.frombuffer(raw, dtype=np.float32).reshape(4, h, w)
    # gbrapf32le plane order: 0=G, 1=B, 2=R, 3=A -> RGBA
    rgba = np.stack([planes[2], planes[0], planes[1], planes[3]], axis=-1).copy()
    return np.nan_to_num(rgba, nan=0.0, posinf=4.0, neginf=0.0)


def write_dxt5(path: Path, rgba_u8: np.ndarray) -> None:
    """Write DXT5 DDS with box-filtered mip chain (matches fire_atlas.py / OpenGothic)."""
    rgba = rgba_u8.astype(np.float32) / 255.0
    h, w = rgba.shape[:2]
    if (w & (w - 1)) or (h & (h - 1)):
        raise ValueError(f'{path}: power-of-two sides required, got {w}x{h}')
    levels = int(np.log2(min(w, h))) - 1
    header = [124, 0xA1007, h, w, (w // 4) * (h // 4) * 16, 0, levels] + [0] * 11
    header += [32, 4, int.from_bytes(b'DXT5', 'little'), 0, 0, 0, 0, 0, 0x401008, 0, 0, 0, 0]
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open('wb') as out:
        out.write(b'DDS ' + struct.pack('<31I', *header))
        for level in range(levels):
            out.write(dds_mod.bc3(dds_mod.blocks(dds_mod.quantize(rgba))).tobytes())
            if level + 1 < levels:
                rgba = dds_mod.downsample(rgba)


def make_edge_window(h: int, w: int, sides: float, top_fade: float, bot_fade: float,
                     top_crop: float = 0.0) -> np.ndarray:
    """Soft edge window so billboard quads NEVER show rectangular tile seams or flat top bars."""
    u = (np.arange(w, dtype=np.float32) + 0.5) / float(w)
    v = (np.arange(h, dtype=np.float32) + 0.5) / float(h)
    wx = np.ones((w,), dtype=np.float32)
    if sides > 0.0:
        d = np.minimum(u, 1.0 - u) / sides
        d = np.clip(d, 0.0, 1.0)
        wx = d * d * (3.0 - 2.0 * d)
    # 2D organic top feathering: gently undulates the fade onset across X so cropped inflows never form a straight bar!
    wt = np.ones((h, w), dtype=np.float32)
    if top_fade > 0.0:
        wave = 0.035 * np.sin(u * np.pi * 3.0 + 0.7) + 0.020 * np.cos(u * np.pi * 7.0 - 0.4)
        start = top_crop + np.maximum(wave, 0.0)
        dt = np.clip((v[:, None] - start[None, :]) / max(top_fade, 1e-4), 0.0, 1.0)
        wt = dt * dt * (3.0 - 2.0 * dt)
    wb = np.ones((h,), dtype=np.float32)
    if bot_fade > 0.0:
        db = np.clip((1.0 - v) / bot_fade, 0.0, 1.0)
        wb = db * db * (3.0 - 2.0 * db)
    return (wt * wb[:, None] * wx[None, :]).astype(np.float32)


def pack_grid(frames: list[np.ndarray], cols: int, rows: int) -> np.ndarray:
    h, w, c = frames[0].shape
    atlas = np.zeros((rows * h, cols * w, c), dtype=frames[0].dtype)
    for idx, f in enumerate(frames):
        r, col = divmod(idx, cols)
        atlas[r * h:(r + 1) * h, col * w:(col + 1) * w] = f
    return atlas


def main() -> int:
    parser = argparse.ArgumentParser(description="Pack 6-way FLIP renders into DXT5 atlases + optical flow")
    parser.add_argument('sim_dir', type=Path)
    parser.add_argument('out_prefix', type=Path)
    parser.add_argument('--frames', type=int, default=64)
    parser.add_argument('--fade', type=int, default=12)
    parser.add_argument('--cols', type=int, default=8)
    parser.add_argument('--rows', type=int, default=8)
    parser.add_argument('--max-disp', type=float, default=24.0, help='Max optical flow displacement in px encoded to +-0.5')
    parser.add_argument('--sides', type=float, default=0.08)
    parser.add_argument('--top-fade', type=float, default=0.08)
    parser.add_argument('--top-crop', type=float, default=0.0, help='Fraction of top rows zeroed before top-fade')
    parser.add_argument('--bot-fade', type=float, default=0.06)
    parser.add_argument('--preview-dir', type=Path)
    args = parser.parse_args()

    pos_files = sorted((args.sim_dir / 'pos').glob('frame_*.exr'))
    neg_files = sorted((args.sim_dir / 'neg').glob('frame_*.exr'))
    nrm_files = sorted((args.sim_dir / 'nrm').glob('frame_*.exr'))
    need = args.frames + args.fade
    if len(pos_files) < need or len(neg_files) < need or len(nrm_files) < need:
        raise SystemExit(f'Need {need} frames in pos/neg/nrm, got {len(pos_files)}/{len(neg_files)}/{len(nrm_files)}')

    pos_seq = [load_exr_rgba(p) for p in pos_files]
    neg_seq = [load_exr_rgba(p) for p in neg_files]
    nrm_seq = [load_exr_rgba(p) for p in nrm_files]
    h, w = pos_seq[0].shape[:2]

    # Search best seamless loop start index minimizing weighted alpha+intensity seam over fade window.
    n, fade = args.frames, args.fade
    best_s = len(pos_seq) - need
    if len(pos_seq) > need:
        ww = np.arange(fade, dtype=np.float32) / max(fade, 1)
        weight = ww * (1.0 - ww) + 0.05
        best_err = 1e30
        for s in range(len(pos_seq) - need + 1):
            err = 0.0
            for k in range(fade):
                a0 = pos_seq[s + k][..., 3]
                a1 = pos_seq[s + n + k][..., 3]
                err += float(weight[k]) * float(np.abs(a1 - a0).mean())
            if err < best_err:
                best_err = err
                best_s = s
        print(f'[flip_atlas] Best seamless loop start: {best_s}..{best_s + need - 1} (seam alpha err={best_err / weight.sum():.4f})')

    pos_win = pos_seq[best_s:best_s + need]
    neg_win = neg_seq[best_s:best_s + need]
    nrm_win = nrm_seq[best_s:best_s + need]

    # Cross-fade last `fade` frames into first `fade` frames for a seamless loop.
    loop_pos: list[np.ndarray] = []
    loop_neg: list[np.ndarray] = []
    loop_nrm: list[np.ndarray] = []
    edge_w = make_edge_window(h, w, args.sides, args.top_fade, args.bot_fade, args.top_crop)

    for i in range(n):
        if i < fade:
            t = float(i) / float(fade)
            t = t * t * (3.0 - 2.0 * t)
            p = pos_win[i] * t + pos_win[n + i] * (1.0 - t)
            ng = neg_win[i] * t + neg_win[n + i] * (1.0 - t)
            nr = nrm_win[i] * t + nrm_win[n + i] * (1.0 - t)
        else:
            p = pos_win[i].copy()
            ng = neg_win[i].copy()
            nr = nrm_win[i].copy()
        p[..., 3] = np.clip(p[..., 3] * edge_w, 0.0, 1.0)
        ng[..., 3] = np.clip(ng[..., 3] * edge_w, 0.0, 1.0)
        loop_pos.append(p)
        loop_neg.append(ng)
        loop_nrm.append(nr)

    # Single shared linear exposure shoulder across all 6 directional light channels so +X/+Y/+Z/-X/-Y/-Z stay balanced!
    all_lit = np.concatenate([
        np.concatenate([f[..., :3][f[..., 3] > 0.10] for f in loop_pos], axis=0),
        np.concatenate([f[..., :3][f[..., 3] > 0.10] for f in loop_neg], axis=0),
    ], axis=0)
    p99 = float(np.percentile(all_lit, 99.2)) if all_lit.size > 0 else 1.0
    p99 = max(p99, 0.15)
    # Shoulder: 1 - exp(-k * x) maps p99 -> 0.94 cleanly without clipping highlights!
    k_exp = -np.log(1.0 - 0.94) / p99
    print(f'[flip_atlas] Shared 6-way linear p99.2={p99:.3f} -> shoulder k={k_exp:.3f}')

    def tonemap_dir(rgb: np.ndarray, alpha: np.ndarray) -> np.ndarray:
        # Un-premultiply slightly where alpha > 0.02 so edge pixels don't darken artificially when alpha-blended!
        inv_a = np.where(alpha > 0.04, 1.0 / np.maximum(alpha, 0.08), 0.0)[..., None]
        raw = np.maximum(rgb * inv_a, 0.0)
        mapped = 1.0 - np.exp(-k_exp * raw)
        return np.clip(mapped, 0.0, 1.0)

    pos_u8_frames: list[np.ndarray] = []
    neg_u8_frames: list[np.ndarray] = []
    gray_frames: list[np.ndarray] = []
    nrm_xy_frames: list[np.ndarray] = []

    for i in range(n):
        a = np.clip(loop_pos[i][..., 3], 0.0, 1.0)
        p_rgb = tonemap_dir(loop_pos[i][..., :3], a)
        n_rgb = tonemap_dir(loop_neg[i][..., :3], a)

        # Specular / crispness mask in neg.a: strong where water surface is dense & has directional contrast
        dir_sum = (p_rgb.mean(axis=-1) + n_rgb.mean(axis=-1)) * 0.5
        spec_mask = np.clip(a * (0.45 + 0.55 * dir_sum), 0.0, 1.0)

        p_rgba = np.dstack([p_rgb, a])
        n_rgba = np.dstack([n_rgb, spec_mask])
        pos_u8_frames.append(np.clip(np.round(p_rgba * 255.0), 0, 255).astype(np.uint8))
        neg_u8_frames.append(np.clip(np.round(n_rgba * 255.0), 0, 255).astype(np.uint8))

        # Grayscale guide for optical flow: weighted blend of alpha & front/top lighting structure
        g = np.clip((a * 0.55 + (p_rgb[..., 1] * 0.5 + p_rgb[..., 2] * 0.5) * a * 0.45) * 255.0, 0, 255).astype(np.uint8)
        gray_frames.append(g)

        # Un-premultiply view-space normal XY (stored in [0..1] in nrm EXR where alpha > 0)
        nr = loop_nrm[i]
        inv_a = np.where(a > 0.04, 1.0 / np.maximum(a, 0.08), 0.0)
        nx = np.where(a > 0.04, np.clip(nr[..., 0] * inv_a, 0.0, 1.0), 0.5)
        ny = np.where(a > 0.04, np.clip(nr[..., 1] * inv_a, 0.0, 1.0), 0.5)
        nrm_xy_frames.append(np.dstack([nx, ny]).astype(np.float32))

    # Cyclic DIS Optical Flow between frame[i] and frame[(i + 1) % n]
    dis = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM)
    mv_u8_frames: list[np.ndarray] = []
    max_d = float(args.max_disp)
    flow_mags = []
    for i in range(n):
        f0 = gray_frames[i]
        f1 = gray_frames[(i + 1) % n]
        flow = dis.calc(f0, f1, None)  # (h, w, 2) in pixels: dx, dy from f0 -> f1
        # Zero flow where both frames are empty to avoid noisy background vectors
        mask = ((f0 > 4) | (f1 > 4)).astype(np.float32)
        flow = cv2.GaussianBlur(flow, (5, 5), 1.2) * mask[..., None]
        if mask.any():
            flow_mags.append(float(np.percentile(np.hypot(flow[..., 0], flow[..., 1])[mask > 0.5], 95)))
        enc_x = np.clip(0.5 + flow[..., 0] / (2.0 * max_d), 0.0, 1.0)
        enc_y = np.clip(0.5 + flow[..., 1] / (2.0 * max_d), 0.0, 1.0)
        mv_rgba = np.dstack([enc_x, enc_y, nrm_xy_frames[i][..., 0], nrm_xy_frames[i][..., 1]])
        mv_u8_frames.append(np.clip(np.round(mv_rgba * 255.0), 0, 255).astype(np.uint8))

    print(f'[flip_atlas] DIS Optical Flow p95 median disp={np.median(flow_mags):.2f} px (encoded max=+-{max_d:.1f} px)')

    atlas_pos = pack_grid(pos_u8_frames, args.cols, args.rows)
    atlas_neg = pack_grid(neg_u8_frames, args.cols, args.rows)
    atlas_mv  = pack_grid(mv_u8_frames,  args.cols, args.rows)

    out_pos = Path(f'{args.out_prefix}_pos.dds')
    out_neg = Path(f'{args.out_prefix}_neg.dds')
    out_mv  = Path(f'{args.out_prefix}_mv.dds')
    write_dxt5(out_pos, atlas_pos)
    write_dxt5(out_neg, atlas_neg)
    write_dxt5(out_mv,  atlas_mv)
    print(f'[flip_atlas] Wrote DXT5 atlases ({atlas_pos.shape[1]}x{atlas_pos.shape[0]}): {out_pos.name}, {out_neg.name}, {out_mv.name}')

    if args.preview_dir is not None:
        pdir = args.preview_dir
        pdir.mkdir(parents=True, exist_ok=True)
        # Save downscaled 1024x1024 inspection sheets + simulated 6-way sunlit preview on dark cliff background!
        def save_preview(arr: np.ndarray, name: str) -> None:
            Image.fromarray(arr).resize((1024, 1024), Image.Resampling.LANCZOS).save(pdir / name)

        save_preview(atlas_pos, f'{args.out_prefix.name}_pos.png')
        save_preview(atlas_neg, f'{args.out_prefix.name}_neg.png')
        save_preview(atlas_mv[..., :3], f'{args.out_prefix.name}_mv.png')

        # Simulate real 6-way directional sun from upper-right-front + cool sky ambient over dark rock!
        p_f = atlas_pos.astype(np.float32) / 255.0
        n_f = atlas_neg.astype(np.float32) / 255.0
        a_f = p_f[..., 3:4]
        # Sun from (+0.55, +0.72, +0.42) + subtle back rim
        sun_l = 0.55 * p_f[..., 0] + 0.72 * p_f[..., 1] + 0.42 * p_f[..., 2] + 0.18 * n_f[..., 2]
        sky_l = 0.48 * p_f[..., 1] + 0.14 * (p_f[..., 0] + n_f[..., 0] + p_f[..., 2] + n_f[..., 2]) + 0.16 * n_f[..., 1]
        lit = np.clip(sun_l * 0.88 + sky_l * 0.38, 0.0, 1.0)[..., None] * np.array([0.96, 0.98, 1.0], dtype=np.float32)
        bg = np.array([0.09, 0.11, 0.10], dtype=np.float32)
        comp = np.clip((lit * a_f + bg * (1.0 - a_f)) * 255.0, 0, 255).astype(np.uint8)
        save_preview(comp, f'{args.out_prefix.name}_lit_preview.png')
        print(f'[flip_atlas] Saved previews in {pdir}')

    return 0


if __name__ == '__main__':
    raise SystemExit(main())
