#!/usr/bin/env python3
"""Extract ST-FLIP simulation caches into game-ready waterfall/bowl assets and pack DDS + content files.

Two subcommands:
  1. extract (timed streams use SciPy):
       uv run --no-project --with numpy --with scipy --with pillow python scripts/content/water/stflip_bake.py extract \
           --site ~/gothic-ai/st-flip/xardas_site \
           --cache ~/gothic-ai/st-flip/xardas_smoke/cache \
           --start-frame 70 --end-frame 120 \
           --out ~/gothic-ai/st-flip/xardas_baked

  2. pack (runs locally on Mac with numpy + Pillow):
       uv run --no-project --with numpy --with Pillow python scripts/content/water/stflip_bake.py pack \
           --site /path/to/xardas_site \
           --baked /path/to/xardas_baked \
           --out ~/.local/share/gothic-ai/content-staging/xardas-waterfall \
           --preview /path/to/xardas_bake_preview.png
"""
from __future__ import annotations

import argparse
import json
import math
import re
import shutil
import struct
import sys
import zlib
from pathlib import Path

import numpy as np


# ---------------------------------------------------------------------------
# Pure-NumPy math & image helpers (usable on both dev-ubuntu and Mac)
# ---------------------------------------------------------------------------

def smoothstep(edge0: float | np.ndarray, edge1: float | np.ndarray, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / np.maximum(edge1 - edge0, 1e-8), 0.0, 1.0)
    return (t * t * (3.0 - 2.0 * t)).astype(np.float32)


def gaussian_kernel_1d(sigma: float) -> np.ndarray:
    if sigma <= 0.0:
        return np.array([1.0], dtype=np.float32)
    radius = max(1, int(math.ceil(sigma * 3.0)))
    x = np.arange(-radius, radius + 1, dtype=np.float32)
    k = np.exp(-0.5 * (x / sigma) ** 2)
    return (k / k.sum()).astype(np.float32)


def gaussian_blur_2d(arr: np.ndarray, sigma_y: float, sigma_x: float | None = None,
                     mode: str = "edge") -> np.ndarray:
    if sigma_x is None:
        sigma_x = sigma_y
    out = arr.astype(np.float32, copy=True)
    if sigma_y > 0.0:
        ky = gaussian_kernel_1d(sigma_y)
        r = len(ky) // 2
        pad = np.pad(out, ((r, r), (0, 0)), mode=mode)
        acc = np.zeros_like(out)
        for i, w in enumerate(ky):
            acc += w * pad[i:i + out.shape[0], :]
        out = acc
    if sigma_x > 0.0:
        kx = gaussian_kernel_1d(sigma_x)
        r = len(kx) // 2
        pad = np.pad(out, ((0, 0), (r, r)), mode=mode)
        acc = np.zeros_like(out)
        for i, w in enumerate(kx):
            acc += w * pad[:, i:i + out.shape[1]]
        out = acc
    return out


def fill_missing_2d(field: np.ndarray, valid: np.ndarray, iterations: int = 80) -> np.ndarray:
    """Fill invalid cells by harmonic/iterative neighbor averaging from valid cells."""
    out = np.where(valid, field, 0.0).astype(np.float32)
    known = valid.astype(np.float32)
    if not np.any(valid):
        return out
    for _ in range(iterations):
        if np.all(known > 0.5):
            break
        p_val = np.pad(out * known, ((1, 1), (1, 1)), mode="edge")
        p_wt = np.pad(known, ((1, 1), (1, 1)), mode="edge")
        num = (p_val[:-2, 1:-1] + p_val[2:, 1:-1] + p_val[1:-1, :-2] + p_val[1:-1, 2:]
               + 0.5 * (p_val[:-2, :-2] + p_val[:-2, 2:] + p_val[2:, :-2] + p_val[2:, 2:]))
        den = (p_wt[:-2, 1:-1] + p_wt[2:, 1:-1] + p_wt[1:-1, :-2] + p_wt[1:-1, 2:]
               + 0.5 * (p_wt[:-2, :-2] + p_wt[:-2, 2:] + p_wt[2:, :-2] + p_wt[2:, 2:]))
        grow = (known < 0.5) & (den > 1e-6)
        out = np.where(grow, num / np.maximum(den, 1e-6), out)
        known = np.where(grow, 1.0, known)
    # Relax filled area smoothly while keeping valid cells pinned
    for _ in range(12):
        p = np.pad(out, ((1, 1), (1, 1)), mode="edge")
        avg = 0.25 * (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:])
        out = np.where(valid, field, avg)
    return out


def gaussian_blur_periodic_x(arr: np.ndarray, sigma_y: float, sigma_x: float) -> np.ndarray:
    """2D Gaussian blur with edge-clamping on Y (height) and exact circular wrapping on X (360-deg theta)."""
    out = arr.astype(np.float32, copy=True)
    if sigma_y > 0.0:
        ky = gaussian_kernel_1d(sigma_y)
        r = len(ky) // 2
        pad = np.pad(out, ((r, r), (0, 0)), mode="edge")
        acc = np.zeros_like(out)
        for i, w in enumerate(ky):
            acc += w * pad[i:i + out.shape[0], :]
        out = acc
    if sigma_x > 0.0:
        kx = gaussian_kernel_1d(sigma_x)
        r = len(kx) // 2
        pad = np.pad(out, ((0, 0), (r, r)), mode="wrap")
        acc = np.zeros_like(out)
        for i, w in enumerate(kx):
            acc += w * pad[:, i:i + out.shape[1]]
        out = acc
    return out


def write_png_rgba16(path: Path, rgba_u16: np.ndarray) -> None:
    """Write a standard-compliant 16-bit lossless RGBA PNG (bit_depth=16, color_type=6, big-endian >u2)."""
    if rgba_u16.ndim != 3 or rgba_u16.shape[2] != 4:
        raise ValueError(f"Expected (H, W, 4) uint16 array, got {rgba_u16.shape}")
    h, w, _ = rgba_u16.shape
    be = np.ascontiguousarray(rgba_u16, dtype=">u2")
    raw = bytearray()
    row_bytes = w * 8
    be_bytes = be.tobytes()
    for y in range(h):
        raw.append(0)  # PNG filter type 0 (None)
        raw.extend(be_bytes[y * row_bytes:(y + 1) * row_bytes])

    def _chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", w, h, 16, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=6)
    png = b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", ihdr) + _chunk(b"IDAT", idat) + _chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def gaussian_blur_3d(arr: np.ndarray, sigma: float) -> np.ndarray:
    """Separable 3D Gaussian blur (edge-clamped) on a (nz, ny, nx) float32 grid."""
    if sigma <= 0.0:
        return arr.astype(np.float32, copy=True)
    k = gaussian_kernel_1d(sigma)
    r = len(k) // 2
    out = arr.astype(np.float32, copy=True)
    for axis in range(3):
        pad_w = [(0, 0), (0, 0), (0, 0)]
        pad_w[axis] = (r, r)
        padded = np.pad(out, pad_w, mode="edge")
        acc = np.zeros_like(out)
        n = out.shape[axis]
        for i, w in enumerate(k):
            sl = [slice(None), slice(None), slice(None)]
            sl[axis] = slice(i, i + n)
            acc += w * padded[tuple(sl)]
        out = acc
    return out


def load_obj_vertices(path: Path) -> np.ndarray:
    verts = []
    for line in path.read_text().splitlines():
        if line.startswith("v "):
            parts = line.split()
            if len(parts) >= 4:
                verts.append((float(parts[1]), float(parts[2]), float(parts[3])))
    return np.asarray(verts, dtype=np.float32) if verts else np.zeros((0, 3), dtype=np.float32)


def local_to_gothic_cm(pt_local: np.ndarray | tuple[float, float, float],
                       origin_blender_m: list[float]) -> list[float]:
    bx = float(pt_local[0]) + float(origin_blender_m[0])
    by = float(pt_local[1]) + float(origin_blender_m[1])
    bz = float(pt_local[2]) + float(origin_blender_m[2])
    # export_site.py: blender_m = (-gothic_x/100, -gothic_z/100, gothic_y/100)
    gx_cm = round(-bx * 100.0, 1)
    gy_cm = round(bz * 100.0, 1)
    gz_cm = round(-by * 100.0, 1)
    return [gx_cm, gy_cm, gz_cm]


def resize_bilinear(img: np.ndarray, out_h: int, out_w: int) -> np.ndarray:
    in_h, in_w = img.shape[:2]
    if in_h == out_h and in_w == out_w:
        return img.astype(np.float32, copy=True)
    y = np.linspace(0.0, in_h - 1.0, out_h, dtype=np.float32)
    x = np.linspace(0.0, in_w - 1.0, out_w, dtype=np.float32)
    y0 = np.floor(y).astype(np.int32)
    x0 = np.floor(x).astype(np.int32)
    y1 = np.minimum(y0 + 1, in_h - 1)
    x1 = np.minimum(x0 + 1, in_w - 1)
    wy = (y - y0)[:, None]
    wx = (x - x0)[None, :]
    if img.ndim == 3:
        wy = wy[:, :, None]
        wx = wx[:, :, None]
    v00 = img[y0[:, None], x0[None, :]]
    v01 = img[y0[:, None], x1[None, :]]
    v10 = img[y1[:, None], x0[None, :]]
    v11 = img[y1[:, None], x1[None, :]]
    return ((1.0 - wy) * ((1.0 - wx) * v00 + wx * v01)
            + wy * ((1.0 - wx) * v10 + wx * v11)).astype(np.float32)


def write_envelope_obj(path: Path, verts: np.ndarray, uvs_gltf: np.ndarray,
                       faces: list[tuple[int, int, int]], object_name: str,
                       material_name: str) -> None:
    lines = [
        f"# ST-FLIP baked waterfall envelope ({len(verts)} verts, {len(faces)} tris)",
        f"o {object_name}",
        f"usemtl {material_name}",
    ]
    for v in verts:
        lines.append(f"v {v[0]:.5f} {v[1]:.5f} {v[2]:.5f}")
    # OBJ/Blender V=0 is bottom, glTF/DDS V=0 is top -> flip V so Blender->glTF restores v_gltf.
    for uv in uvs_gltf:
        lines.append(f"vt {uv[0]:.5f} {1.0 - uv[1]:.5f}")
    for a, b, c in faces:
        ia, ib, ic = a + 1, b + 1, c + 1
        lines.append(f"f {ia}/{ia} {ib}/{ib} {ic}/{ic}")
    path.write_text("\n".join(lines) + "\n")


# ---------------------------------------------------------------------------
# Subcommand 1: EXTRACT (ST-FLIP .npz cache -> baked_fields.npz + envelope + hotspots)
# ---------------------------------------------------------------------------

def cmd_extract(args: argparse.Namespace) -> int:
    site_dir = Path(args.site).expanduser().resolve()
    cache_dir = Path(args.cache).expanduser().resolve()
    out_dir = Path(args.out).expanduser().resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    meta = json.loads((site_dir / "site.json").read_text())
    origin_m = [float(x) for x in meta["origin_blender_m"]]
    fx, fy = [float(x) for x in meta["flow_dir_blender_xy"]]
    flen = math.hypot(fx, fy)
    flow_xy = np.array([fx / flen, fy / flen], dtype=np.float32)
    # right_xy x (0, 0, -1) = +flow_xy -> front face normal faces viewer in plunge pool
    right_xy = np.array([flow_xy[1], -flow_xy[0]], dtype=np.float32)

    # Locate cache frames
    frame_re = re.compile(r"stflip_(\d{6})\.npz$")
    all_frames: list[tuple[int, Path]] = []
    for p in sorted(cache_dir.glob("stflip_*.npz")):
        m = frame_re.match(p.name)
        if m:
            all_frames.append((int(m.group(1)), p))
    if not all_frames:
        raise SystemExit(f"No stflip_NNNNNN.npz files found in {cache_dir}")

    max_avail = all_frames[-1][0]
    f0 = args.start_frame if args.start_frame is not None else max(all_frames[0][0], int(max_avail * 0.6))
    f1 = args.end_frame if args.end_frame is not None else max_avail
    selected = [(f, p) for f, p in all_frames if f0 <= f <= f1][::max(1, args.stride)]
    if not selected:
        raise SystemExit(f"No frames in [{f0}, {f1}] (available: {all_frames[0][0]}..{max_avail})")

    print(f"[extract] Using {len(selected)} frames in [{selected[0][0]}..{selected[-1][0]}] (stride={args.stride})")

    run = cache_dir.parent / "run_meta.json"
    sample_fps = None
    run_info = {}
    if run.exists():
        from stflip_streams import source_ids
        run_info = json.loads(run.read_text())
        sample_fps = float(run_info["fps"]) / max(1, args.stride)
        if not 0 < sample_fps <= 240 or any(b[0]-a[0] != max(1, args.stride) for a, b in zip(selected, selected[1:])):
            raise ValueError("Invalid ST-FLIP sample timing")

    # Load original geometry for bounds & profile comparison
    rock_v = load_obj_vertices(site_dir / "collider_rock.obj")
    orig_wf_v = load_obj_vertices(site_dir / "orig_waterfall.obj")
    orig_u = orig_wf_v[:, 0] * right_xy[0] + orig_wf_v[:, 1] * right_xy[1]
    orig_d = orig_wf_v[:, 0] * flow_xy[0] + orig_wf_v[:, 1] * flow_xy[1]
    orig_z = orig_wf_v[:, 2]

    # Accumulate steady-state liquid & whitewater arrays (plus per-frame slices for 64-frame 3D VAT)
    wf_pts_list, wf_vel_list, wf_src_list = [], [], []
    pool_pts_list, pool_vel_list = [], []
    ww_pts_list, ww_kind_list = [], []
    impact_pts_list = []
    frame_wf_data: list[tuple[np.ndarray, np.ndarray]] = []
    frame_ww_data: list[np.ndarray] = []

    z_min_sheet = -1.60
    z_max_sheet = float(meta["crest_local_bbox"]["max"][2]) - 0.10

    total_liquid_frames = 0
    total_ww_frames = 0
    for fnum, fpath in selected:
        d = np.load(fpath)
        pos = d["positions"].astype(np.float32)
        vel = d["velocities"].astype(np.float32)
        src = d["attr_source"]
        if run_info:
            src = source_ids(src, run_info)
        total_liquid_frames += 1

        # Falling stream: all inflow particles (src >= 1; multi-stream waterfalls use 1, 2, ...)
        m_wf = (src >= 1) & (pos[:, 2] >= z_min_sheet) & (pos[:, 2] <= z_max_sheet + 1.0)
        if np.any(m_wf):
            p_wf = pos[m_wf]
            s_wf = src[m_wf].astype(np.int32)
            wf_pts_list.append(p_wf)
            wf_vel_list.append(vel[m_wf])
            wf_src_list.append(s_wf)
            frame_wf_data.append((p_wf, s_wf))
            # Impact zone: inflow particles entering pool surface
            m_imp = m_wf & (pos[:, 2] >= -0.4) & (pos[:, 2] <= 1.2)
            if np.any(m_imp):
                impact_pts_list.append(pos[m_imp])
        else:
            frame_wf_data.append((np.zeros((0, 3), dtype=np.float32), np.zeros((0,), dtype=np.int32)))

        # Plunge pool surface: all liquid particles near Z = 0
        m_pool = (pos[:, 2] >= -0.75) & (pos[:, 2] <= 0.75)
        if np.any(m_pool):
            pool_pts_list.append(pos[m_pool])
            pool_vel_list.append(vel[m_pool])

        ww_path = cache_dir / f"stflip_ww_{fnum:06d}.npz"
        if ww_path.is_file():
            w = np.load(ww_path)
            if len(w["pos"]) > 0:
                wp_f = w["pos"].astype(np.float32)
                ww_pts_list.append(wp_f)
                ww_kind_list.append(w["kind"].astype(np.uint8))
                frame_ww_data.append(wp_f)
                total_ww_frames += 1
            else:
                frame_ww_data.append(np.zeros((0, 3), dtype=np.float32))
        else:
            frame_ww_data.append(np.zeros((0, 3), dtype=np.float32))

    if not wf_pts_list:
        raise SystemExit("No inflow particles found in selected frames")

    wf_pts = np.concatenate(wf_pts_list, axis=0)
    wf_vel = np.concatenate(wf_vel_list, axis=0)
    wf_src = np.concatenate(wf_src_list, axis=0)
    pool_pts = np.concatenate(pool_pts_list, axis=0)
    pool_vel = np.concatenate(pool_vel_list, axis=0)
    ww_pts = np.concatenate(ww_pts_list, axis=0) if ww_pts_list else np.zeros((0, 3), dtype=np.float32)
    ww_kind = np.concatenate(ww_kind_list, axis=0) if ww_kind_list else np.zeros((0,), dtype=np.uint8)
    print(f"[extract] Accumulated {len(wf_pts):,} stream samples, {len(pool_pts):,} pool surface samples, {len(ww_pts):,} WW samples")

    # Project stream particles into (u, d, z)
    wf_u = wf_pts[:, 0] * right_xy[0] + wf_pts[:, 1] * right_xy[1]
    wf_d = wf_pts[:, 0] * flow_xy[0] + wf_pts[:, 1] * flow_xy[1]
    wf_z = wf_pts[:, 2]

    # Determine sheet lateral span (u_min..u_max) from 1st..99th percentile + 1.0 m feather margin
    u_lo = float(np.percentile(wf_u, 1.0))
    u_hi = float(np.percentile(wf_u, 99.0))
    # Clamp lateral span so outlier side-droplets don't dilute UV resolution
    orig_u_lo, orig_u_hi = float(orig_u.min()), float(orig_u.max())
    u_min = max(u_lo - 0.8, orig_u_lo - 4.0)
    u_max = min(u_hi + 0.8, orig_u_hi + 4.0)

    ny, nx = args.grid_size, args.grid_size
    ix = np.floor((wf_u - u_min) / max(u_max - u_min, 1e-4) * nx).astype(np.int32)
    # Row 0 = z_max_sheet (crest), Row ny-1 = z_min_sheet (pool)
    iy = np.floor((z_max_sheet - wf_z) / max(z_max_sheet - z_min_sheet, 1e-4) * ny).astype(np.int32)
    in_bounds = (ix >= 0) & (ix < nx) & (iy >= 0) & (iy < ny)
    ix = ix[in_bounds]
    iy = iy[in_bounds]
    d_in = wf_d[in_bounds]
    vel_in = wf_vel[in_bounds]

    # Tangential velocity components: v_right along +u, v_along_sheet along +v (downward + forward)
    v_u_raw = vel_in[:, 0] * right_xy[0] + vel_in[:, 1] * right_xy[1]
    v_d_raw = vel_in[:, 0] * flow_xy[0] + vel_in[:, 1] * flow_xy[1]
    v_down_raw = -vel_in[:, 2]
    # Along the steep waterfall sheet, speed along +v is primarily downward + forward projection
    v_v_raw = np.sign(v_down_raw) * np.hypot(v_down_raw, np.maximum(v_d_raw, 0.0))

    # Bin by cell_id for exact per-cell 80th percentile front surface & mean velocities
    cell_id = iy * nx + ix
    order = np.argsort(cell_id, kind="mergesort")
    cell_sorted = cell_id[order]
    d_sorted = d_in[order]
    vu_sorted = v_u_raw[order]
    vv_sorted = v_v_raw[order]

    uniq_cells, starts, counts = np.unique(cell_sorted, return_index=True, return_counts=True)

    sheet_occ = np.zeros((ny, nx), dtype=np.float32)
    sheet_d_raw = np.zeros((ny, nx), dtype=np.float32)
    sheet_vu_raw = np.zeros((ny, nx), dtype=np.float32)
    sheet_vv_raw = np.zeros((ny, nx), dtype=np.float32)

    occ_flat = sheet_occ.ravel()
    d_flat = sheet_d_raw.ravel()
    vu_flat = sheet_vu_raw.ravel()
    vv_flat = sheet_vv_raw.ravel()

    # Vectorized mean via add.at + per-cell 80th percentile on sorted slices
    occ_flat[uniq_cells] = counts.astype(np.float32) / float(total_liquid_frames)
    # Use prefix sums for O(N) vectorized cell means
    cs_vu = np.concatenate(([0.0], np.cumsum(vu_sorted, dtype=np.float64)))
    cs_vv = np.concatenate(([0.0], np.cumsum(vv_sorted, dtype=np.float64)))
    ends = starts + counts
    vu_flat[uniq_cells] = ((cs_vu[ends] - cs_vu[starts]) / counts).astype(np.float32)
    vv_flat[uniq_cells] = ((cs_vv[ends] - cs_vv[starts]) / counts).astype(np.float32)

    # Exact 80th percentile front displacement per cell
    for cid, st, cnt in zip(uniq_cells, starts, counts):
        sl = d_sorted[st:st + cnt]
        if cnt >= 5:
            d_flat[cid] = float(np.percentile(sl, 80.0))
        else:
            d_flat[cid] = float(np.max(sl))

    # Valid occupancy threshold: at least 0.35 particles/frame average in cell
    valid_sheet = sheet_occ >= 0.35
    if np.count_nonzero(valid_sheet) < 32:
        valid_sheet = sheet_occ > 0.0

    # Smooth occupancy -> soft-edge alpha mask with wide lateral gradient for shader filament erosion
    # plus strong asymmetric fanning (left channel widens into lower fan; right channel stays sleeker with outer braid).
    occ_smooth = gaussian_blur_2d(sheet_occ, sigma_y=2.2, sigma_x=4.0)
    occ_hi = float(np.percentile(occ_smooth[valid_sheet], 82.0)) if np.any(valid_sheet) else 1.0
    occ_norm = occ_smooth / max(occ_hi, 1.0)

    u_lin = np.linspace(0.0, 1.0, nx, dtype=np.float32)[None, :]
    v_lin = np.linspace(0.0, 1.0, ny, dtype=np.float32)[:, None]
    z_lin = z_max_sheet - v_lin * (z_max_sheet - z_min_sheet)

    # Extend above-water stream occupancy cleanly through z=0 down to z_min_sheet so the sheet never
    # pinches off horizontally just above the waterline; underwater taper happens strictly below z = -0.15 m.
    row_ref = int(np.clip(np.argmin(np.abs(z_lin[:, 0] - 0.85)), 0, ny - 1))
    below_ref = z_lin < 0.85
    occ_ext = np.where(below_ref, np.maximum(occ_norm, occ_norm[row_ref:row_ref + 1, :]), occ_norm)
    sheet_edge_base = smoothstep(0.015, 0.66, occ_ext)

    # Asymmetric organic edge erosion & staggered crest line:
    is_left = 1.0 - smoothstep(0.42, 0.56, u_lin)
    v_top_asym = (0.012 + 0.038 * (1.0 - is_left)
                  + 0.020 * np.sin(u_lin * 19.0 + 0.6)
                  + 0.014 * np.cos(u_lin * 37.0 - 0.4))
    top_fade = smoothstep(v_top_asym, v_top_asym + 0.075, v_lin)
    # Full strength down to z = -0.15 m (below lake surface), smooth taper underwater in [-1.55 .. -0.15] m
    bot_fade = smoothstep(-1.55, -0.15, z_lin)
    lat_margin = smoothstep(0.0, 0.05, u_lin) * smoothstep(0.0, 0.05, 1.0 - u_lin)

    # Strong organic ragged silhouette waves along v (distinct phase/frequency left vs right)
    edge_wave_l = 0.5 + 0.5 * (0.58 * np.sin(v_lin * 20.0 + u_lin * 13.0)
                               + 0.42 * np.cos(v_lin * 37.0 - u_lin * 23.0))
    edge_wave_r = 0.5 + 0.5 * (0.58 * np.sin(v_lin * 16.0 - u_lin * 15.0 + 1.9)
                               + 0.42 * np.cos(v_lin * 31.0 + u_lin * 21.0 - 0.8))
    edge_wave = is_left * edge_wave_l + (1.0 - is_left) * edge_wave_r
    fringe = (1.0 - smoothstep(0.24, 0.86, sheet_edge_base)) * smoothstep(0.03, 0.45, sheet_edge_base)
    sheet_edge = sheet_edge_base * (1.0 - 0.68 * fringe * (1.0 - edge_wave))
    sheet_edge = np.clip(sheet_edge * lat_margin * top_fade * bot_fade, 0.0, 1.0).astype(np.float32)

    # Fill and smooth front surface d(v, u) & velocity fields (ST-FLIP already collided against Cliff_Collider)
    sheet_d = fill_missing_2d(sheet_d_raw, valid_sheet, iterations=120)
    # Prevent plunge-pool surface particles near Z<=1.4 m from bending the falling sheet into a horizontal
    # floating shelf above the lake: extrapolate the falling-sheet trajectory cleanly down into Z=-1.6 m.
    row_dref = int(np.clip(np.argmin(np.abs(z_lin[:, 0] - 1.45)), 0, ny - 1))
    below_dref = z_lin < 1.45
    d_ref_row = sheet_d[row_dref:row_dref + 1, :]
    d_plunge_ext = d_ref_row + np.clip(1.45 - z_lin, 0.0, 3.2) * 0.14
    sheet_d = np.where(below_dref, d_plunge_ext, sheet_d)
    sheet_d = gaussian_blur_2d(sheet_d, sigma_y=2.0, sigma_x=2.0)
    # Keep front surface flush with ST-FLIP fluid (already collided against Cliff_Collider) so real
    # rock protrusions split the flow instead of floating +0.28 m in front of the cliff like a curtain.
    braid_relief = 0.08 * np.sin(u_lin * 26.0 + v_lin * 6.5) * sheet_edge_base
    sheet_d = (sheet_d + braid_relief).astype(np.float32)

    sheet_vu = fill_missing_2d(sheet_vu_raw, valid_sheet, iterations=80)
    sheet_vv = fill_missing_2d(sheet_vv_raw, valid_sheet, iterations=80)
    sheet_vu = gaussian_blur_2d(sheet_vu, sigma_y=1.8, sigma_x=1.8)
    sheet_vv = gaussian_blur_2d(sheet_vv, sigma_y=1.8, sigma_x=1.8)

    speed_mag = np.hypot(sheet_vu, sheet_vv)
    max_sheet_speed = float(np.percentile(speed_mag[valid_sheet], 98.0)) if np.any(valid_sheet) else 10.0
    max_sheet_speed = max(max_sheet_speed, 2.0)
    sheet_vu_norm = np.clip(sheet_vu / max_sheet_speed, -1.0, 1.0)
    sheet_vv_norm = np.clip(sheet_vv / max_sheet_speed, -1.0, 1.0)

    # Whitewater foam density on sheet (FOAM=0 weight 1.0, SPRAY=2 weight 0.55)
    sheet_foam = np.zeros((ny, nx), dtype=np.float32)
    if len(ww_pts) > 0 and total_ww_frames > 0:
        ww_u = ww_pts[:, 0] * right_xy[0] + ww_pts[:, 1] * right_xy[1]
        ww_d = ww_pts[:, 0] * flow_xy[0] + ww_pts[:, 1] * flow_xy[1]
        ww_z = ww_pts[:, 2]
        w_ix = np.floor((ww_u - u_min) / max(u_max - u_min, 1e-4) * nx).astype(np.int32)
        w_iy = np.floor((z_max_sheet - ww_z) / max(z_max_sheet - z_min_sheet, 1e-4) * ny).astype(np.int32)
        w_in = (w_ix >= 0) & (w_ix < nx) & (w_iy >= 0) & (w_iy < ny)
        w_ix = w_ix[w_in]
        w_iy = w_iy[w_in]
        w_d = ww_d[w_in]
        w_k = ww_kind[w_in]
        # Keep WW particles within 2.5 m of the sheet surface
        near_sheet = np.abs(w_d - sheet_d[w_iy, w_ix]) <= 2.5
        w_ix = w_ix[near_sheet]
        w_iy = w_iy[near_sheet]
        w_k = w_k[near_sheet]
        weights = np.where(w_k == 0, 1.0, np.where(w_k == 2, 0.55, 0.35)).astype(np.float32)
        np.add.at(sheet_foam, (w_iy, w_ix), weights)
        sheet_foam /= float(total_ww_frames)
        sheet_foam = gaussian_blur_2d(sheet_foam, sigma_y=1.8, sigma_x=1.8)
        nz = sheet_foam[valid_sheet & (sheet_foam > 1e-5)]
        f_scale = float(np.percentile(nz, 92.0)) if len(nz) > 10 else 1.0
        sheet_foam = np.clip(sheet_foam / max(f_scale, 1e-4), 0.0, 1.0)
    # Physical aeration: ST-FLIP whitewater + velocity-driven air entrainment on high-speed free fall
    # (real 24m falls break into frothy white filaments once speed exceeds ~7 m/s even without hitting rock)
    air_entrain = smoothstep(4.5, 16.5, speed_mag)
    crest_aeration = 0.42 * np.exp(-((v_lin - 0.05) / 0.08) ** 2)
    plunge_aeration = 0.72 * smoothstep(0.76, 0.94, v_lin)
    sheet_foam = np.clip(0.68 * sheet_foam + 0.44 * air_entrain + crest_aeration + plunge_aeration, 0.0, 1.0)
    sheet_foam *= smoothstep(0.0, 0.20, sheet_edge)

    # ------------------------------------------------------------------
    # Plunge Pool Radial Bowl (centered on ST-FLIP impact centroid)
    # ------------------------------------------------------------------
    if impact_pts_list:
        imp_pts = np.concatenate(impact_pts_list, axis=0)
        bowl_cx = float(np.median(imp_pts[:, 0]))
        bowl_cy = float(np.median(imp_pts[:, 1]))
        imp_u = imp_pts[:, 0] * right_xy[0] + imp_pts[:, 1] * right_xy[1]
        imp_span = float(np.percentile(imp_u, 95.0) - np.percentile(imp_u, 5.0))
    else:
        bowl_cx = float(np.median(orig_wf_v[:, 0]))
        bowl_cy = float(np.median(orig_wf_v[:, 1]))
        imp_span = float(orig_u_hi - orig_u_lo)
    bowl_radius = max(9.0, min(14.0, imp_span * 0.85 + 3.0))

    bn = args.grid_size
    # Bowl UV: +u_bowl = +right_xy, +v_bowl = +flow_xy (pointing away from cliff across pool)
    p_rel_x = pool_pts[:, 0] - bowl_cx
    p_rel_y = pool_pts[:, 1] - bowl_cy
    p_u = p_rel_x * right_xy[0] + p_rel_y * right_xy[1]
    p_v = p_rel_x * flow_xy[0] + p_rel_y * flow_xy[1]
    b_ix = np.floor((p_u + bowl_radius) / (2.0 * bowl_radius) * bn).astype(np.int32)
    b_iy = np.floor((p_v + bowl_radius) / (2.0 * bowl_radius) * bn).astype(np.int32)
    b_in = (b_ix >= 0) & (b_ix < bn) & (b_iy >= 0) & (b_iy < bn)

    bowl_cnt = np.zeros((bn, bn), dtype=np.float32)
    bowl_vu_sum = np.zeros((bn, bn), dtype=np.float64)
    bowl_vv_sum = np.zeros((bn, bn), dtype=np.float64)
    pv_u = pool_vel[b_in, 0] * right_xy[0] + pool_vel[b_in, 1] * right_xy[1]
    pv_v = pool_vel[b_in, 0] * flow_xy[0] + pool_vel[b_in, 1] * flow_xy[1]
    np.add.at(bowl_cnt, (b_iy[b_in], b_ix[b_in]), 1.0)
    np.add.at(bowl_vu_sum, (b_iy[b_in], b_ix[b_in]), pv_u)
    np.add.at(bowl_vv_sum, (b_iy[b_in], b_ix[b_in]), pv_v)

    valid_bowl = bowl_cnt >= max(1.0, 0.25 * total_liquid_frames)
    bowl_vu_raw = np.where(valid_bowl, bowl_vu_sum / np.maximum(bowl_cnt, 1.0), 0.0).astype(np.float32)
    bowl_vv_raw = np.where(valid_bowl, bowl_vv_sum / np.maximum(bowl_cnt, 1.0), 0.0).astype(np.float32)
    bowl_vu = gaussian_blur_2d(fill_missing_2d(bowl_vu_raw, valid_bowl, iterations=60), sigma_y=2.2, sigma_x=2.2)
    bowl_vv = gaussian_blur_2d(fill_missing_2d(bowl_vv_raw, valid_bowl, iterations=60), sigma_y=2.2, sigma_x=2.2)

    bowl_spd = np.hypot(bowl_vu, bowl_vv)
    max_bowl_speed = float(np.percentile(bowl_spd[valid_bowl], 97.0)) if np.any(valid_bowl) else 3.0
    max_bowl_speed = max(max_bowl_speed, 1.0)
    bowl_vu_norm = np.clip(bowl_vu / max_bowl_speed, -1.0, 1.0)
    bowl_vv_norm = np.clip(bowl_vv / max_bowl_speed, -1.0, 1.0)

    # Radial outer taper AND twin-center distance from actual ST-FLIP impact cores (drives multi-center ripples in mainWater)
    yy_b, xx_b = np.mgrid[:bn, :bn].astype(np.float32)
    r_norm = np.hypot((xx_b + 0.5) / bn * 2.0 - 1.0, (yy_b + 0.5) / bn * 2.0 - 1.0)
    outer_taper = (1.0 - smoothstep(0.68, 0.98, r_norm)).astype(np.float32)

    # Impact core density map in bowl coordinates (automatically captures 1, 2, or N streams!)
    imp_density = np.zeros((bn, bn), dtype=np.float32)
    if impact_pts_list:
        imp_all = np.concatenate(impact_pts_list, axis=0)
        iu = (imp_all[:, 0] - bowl_cx) * right_xy[0] + (imp_all[:, 1] - bowl_cy) * right_xy[1]
        iv = (imp_all[:, 0] - bowl_cx) * flow_xy[0] + (imp_all[:, 1] - bowl_cy) * flow_xy[1]
        iix = np.floor((iu + bowl_radius) / (2.0 * bowl_radius) * bn).astype(np.int32)
        iiy = np.floor((iv + bowl_radius) / (2.0 * bowl_radius) * bn).astype(np.int32)
        iin = (iix >= 0) & (iix < bn) & (iiy >= 0) & (iiy < bn)
        np.add.at(imp_density, (iiy[iin], iix[iin]), 1.0)
        imp_density /= float(max(total_liquid_frames, 1))
        imp_density = gaussian_blur_2d(imp_density, sigma_y=2.2, sigma_x=2.2)
    imp_max = float(imp_density.max()) if imp_density.size else 0.0
    if imp_max > 1e-4:
        core_mask = imp_density >= (0.28 * imp_max)
        cy_pts, cx_pts = np.nonzero(core_mask)
        # Subsample core pixels if dense, then compute exact Euclidean distance in normalized bowl coords
        step_c = max(1, len(cy_pts) // 256)
        cy_s = (cy_pts[::step_c].astype(np.float32) + 0.5) / bn
        cx_s = (cx_pts[::step_c].astype(np.float32) + 0.5) / bn
        ux = (xx_b + 0.5) / bn
        vy = (yy_b + 0.5) / bn
        d_core = np.full((bn, bn), 1e9, dtype=np.float32)
        for ky, kx in zip(cy_s, cx_s):
            d_core = np.minimum(d_core, np.hypot(ux - kx, vy - ky))
        # Normalized distance from nearest impact plume core (0 at core -> 1 at bowl edge)
        d_core_norm = np.clip(d_core / 0.52, 0.0, 1.0)
        bowl_edge = np.clip((1.0 - d_core_norm) * outer_taper, 0.0, 1.0).astype(np.float32)
    else:
        bowl_edge = outer_taper
    bowl_vu_norm *= outer_taper
    bowl_vv_norm *= outer_taper

    # Bowl whitewater foam ring (WW near Z in [-1.0, 1.3]):
    # Keep intensity in [0.18 .. 0.78] across most of the plume so mainWater shows translucent Voronoi lace
    # over glowing turquoise subsurface aeration rather than solid opaque chalk!
    bowl_foam = np.zeros((bn, bn), dtype=np.float32)
    if len(ww_pts) > 0 and total_ww_frames > 0:
        m_bww = (ww_pts[:, 2] >= -1.0) & (ww_pts[:, 2] <= 1.3)
        if np.any(m_bww):
            bp = ww_pts[m_bww]
            bk = ww_kind[m_bww]
            wu = (bp[:, 0] - bowl_cx) * right_xy[0] + (bp[:, 1] - bowl_cy) * right_xy[1]
            wv = (bp[:, 0] - bowl_cx) * flow_xy[0] + (bp[:, 1] - bowl_cy) * flow_xy[1]
            wix = np.floor((wu + bowl_radius) / (2.0 * bowl_radius) * bn).astype(np.int32)
            wiy = np.floor((wv + bowl_radius) / (2.0 * bowl_radius) * bn).astype(np.int32)
            win = (wix >= 0) & (wix < bn) & (wiy >= 0) & (wiy < bn)
            wts = np.where(bk[win] == 0, 1.0, np.where(bk[win] == 1, 0.7, 0.5)).astype(np.float32)
            np.add.at(bowl_foam, (wiy[win], wix[win]), wts)
            bowl_foam /= float(total_ww_frames)
            bowl_foam = gaussian_blur_2d(bowl_foam, sigma_y=2.2, sigma_x=2.2)
            nz_b = bowl_foam[bowl_foam > 1e-5]
            bf_scale = float(np.percentile(nz_b, 96.5)) if len(nz_b) > 10 else 1.0
            bowl_foam = np.clip(bowl_foam / max(bf_scale, 1e-4) * 0.86, 0.0, 0.88) * outer_taper

    # Broad churning impact boil directly under BOTH twin plunge points while outer bowl stays lacy & turquoise
    imp_broad = gaussian_blur_2d(imp_density, sigma_y=3.2, sigma_x=3.2) if imp_max > 1e-4 else imp_density
    imp_bmax = float(imp_broad.max()) if imp_broad.size else 0.0
    imp_norm = np.clip(imp_broad / max(imp_bmax, 1e-4), 0.0, 1.0) if imp_bmax > 1e-4 else np.zeros((bn, bn), dtype=np.float32)
    pit_boil = smoothstep(0.06, 0.48, imp_norm) * 0.86
    bowl_foam = np.clip(np.maximum(bowl_foam, pit_boil) * outer_taper, 0.0, 0.92).astype(np.float32)

    # Centered single-strand flowmaps (localU in [0..1] per strand; localU=0.5 is strand centerline)
    u_s = np.linspace(0.0, 1.0, nx, dtype=np.float32)[None, :]
    v_s = np.linspace(0.0, 1.0, ny, dtype=np.float32)[:, None]
    z_s = z_max_sheet - v_s * (z_max_sheet - z_min_sheet)
    active_cols = np.maximum(sheet_edge, 0.0)
    col_sum = np.maximum(active_cols.sum(axis=1, keepdims=True), 1e-4)
    row_vv = (sheet_vv_norm * active_cols).sum(axis=1, keepdims=True) / col_sum
    row_foam = (sheet_foam * active_cols).sum(axis=1, keepdims=True) / col_sum
    # 360-degree volumetric column flowmap: uniform around perimeter (optical silhouette & spray dispersion
    # are driven view-dependently from EVERY camera azimuth via NdotV in mainWaterfall), with smooth crest
    # and gentle plunge-entry toe feathering so the falling column dissolves cleanly into the boiling collar.
    top_s = smoothstep(0.0, 0.085, v_s)
    bot_s = smoothstep(-0.85, 0.65, z_s)
    perim_var = 0.90 + 0.10 * np.cos(u_s * 2.0 * np.pi)
    strand_edge = np.clip(top_s * bot_s * perim_var, 0.0, 1.0).astype(np.float32)
    strand_vu = np.clip(0.08 * np.sin(u_s * 2.0 * np.pi) * smoothstep(0.10, 0.90, v_s), -0.35, 0.35).astype(np.float32)
    strand_vv = np.clip(np.broadcast_to(row_vv, (ny, nx)), 0.35, 0.98).astype(np.float32)
    strand_foam = np.clip(
        (0.38 + 0.62 * np.broadcast_to(row_foam, (ny, nx))) * smoothstep(0.01, 0.22, strand_edge),
        0.0, 1.0,
    ).astype(np.float32)

    # Centered single-strand crown overflow flowmap (localU in [0..1])
    u_bn = np.linspace(0.0, 1.0, bn, dtype=np.float32)[None, :]
    v_bn = np.linspace(0.0, 1.0, bn, dtype=np.float32)[:, None]
    crown_lat = smoothstep(0.03, 0.24, u_bn) * smoothstep(0.03, 0.24, 1.0 - u_bn)
    crown_edge = (smoothstep(0.0, 0.26, v_bn) * smoothstep(0.0, 0.32, 1.0 - v_bn) * crown_lat).astype(np.float32)
    crown_foam = np.clip((0.20 + 0.38 * v_bn) * smoothstep(0.05, 0.45, crown_edge), 0.0, 0.62).astype(np.float32)
    crown_z = np.zeros((bn, bn), dtype=np.float32)

    # Submerged soft froth collar (no rigid 3-lobe skirt! Let 3D bowl boil_height_cm + splash bursts carry impact)
    col_u = smoothstep(0.06, 0.28, u_bn) * smoothstep(0.06, 0.28, 1.0 - u_bn)
    col_v = smoothstep(0.16, 0.40, v_bn) * (1.0 - smoothstep(0.50, 0.92, v_bn))
    collar_edge = np.clip(col_u * col_v * 0.78, 0.0, 1.0).astype(np.float32)
    collar_foam = np.clip((0.96 - 0.38 * smoothstep(0.32, 0.88, v_bn)) * (0.70 + 0.30 * col_u), 0.0, 1.0).astype(np.float32)
    collar_vv = np.clip(0.86 + 0.12 * smoothstep(0.30, 0.92, v_bn), 0.85, 0.98).astype(np.float32)

    # ------------------------------------------------------------------
    # Build Real ST-FLIP Organic 3D Columns (Core + Veil) & 64-Frame Seamless RGBA16 VAT
    # ------------------------------------------------------------------
    nu_m, nv_m = args.mesh_u, args.mesh_v
    v_vals = np.linspace(0.0, 1.0, nv_m, dtype=np.float32)

    def _sample_sheet_d(u_m_val: float, v_g_val: float) -> float:
        u_n = float(np.clip((u_m_val - u_min) / max(u_max - u_min, 1e-4), 0.0, 1.0))
        v_n = float(np.clip(v_g_val, 0.0, 1.0))
        fx_i = u_n * (nx - 1)
        fy_i = v_n * (ny - 1)
        x0, y0 = int(math.floor(fx_i)), int(math.floor(fy_i))
        x1, y1 = min(x0 + 1, nx - 1), min(y0 + 1, ny - 1)
        tx, ty = fx_i - x0, fy_i - y0
        return float(
            (1.0 - ty) * ((1.0 - tx) * sheet_d[y0, x0] + tx * sheet_d[y0, x1])
            + ty * ((1.0 - tx) * sheet_d[y1, x0] + tx * sheet_d[y1, x1])
        )

    # Detect left & right main stream channel centroids (works on both twin Xardas and synthetic caches)
    u_prof = sheet_edge[max(1, ny // 6):max(2, 5 * ny // 6), :].mean(axis=0)
    u_axis_m = np.linspace(u_min, u_max, nx, dtype=np.float32)
    half_idx = nx // 2
    w_l = np.maximum(u_prof[:half_idx], 0.0)
    w_r = np.maximum(u_prof[half_idx:], 0.0)
    u_left_c = float(np.sum(u_axis_m[:half_idx] * w_l) / w_l.sum()) if w_l.sum() > 1e-4 else (u_min + 0.28 * (u_max - u_min))
    u_right_c = float(np.sum(u_axis_m[half_idx:] * w_r) / w_r.sum()) if w_r.sum() > 1e-4 else (u_min + 0.72 * (u_max - u_min))
    span_u = max(u_max - u_min, 3.0)
    scale_w = float(np.clip(span_u / 13.5, 0.45, 1.15))

    # Assign ST-FLIP stream IDs (left = smaller median u, right = larger median u)
    m_s1 = wf_src == 1
    m_s2 = wf_src == 2
    use_src_split = (np.count_nonzero(m_s1) >= 200) and (np.count_nonzero(m_s2) >= 200)
    if use_src_split:
        u_s1_med = float(np.median(wf_u[m_s1]))
        u_s2_med = float(np.median(wf_u[m_s2]))
        stream_src_ids = (1, 2) if u_s1_med <= u_s2_med else (2, 1)
        u_split = 0.5 * (u_s1_med + u_s2_med)
    else:
        stream_src_ids = (-1, -2)
        u_split = 0.5 * (u_left_c + u_right_c)

    nv_vat = 64
    nth_vat = 31  # 31 unique sectors; col 31 duplicates col 0 -> 32 texels per stream, zero 360-deg seam!
    n_vat_frames = 64
    thetas_vat = np.linspace(-0.5 * math.pi, 1.5 * math.pi, nth_vat, endpoint=False, dtype=np.float32)
    v_vat = np.linspace(0.0, 1.0, nv_vat, dtype=np.float32)
    z_drops_s = (0.25, 0.55)
    z_extrap = min(1.35, 0.12 * max(z_max_sheet - z_min_sheet, 2.0))

    def _bin_radial_p85(j_idx: np.ndarray, th_idx: np.ndarray, r_vals: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        out_r = np.zeros((nv_vat, nth_vat), dtype=np.float32)
        out_cnt = np.zeros((nv_vat, nth_vat), dtype=np.int32)
        if len(r_vals) == 0:
            return out_r, out_cnt
        cid = j_idx * nth_vat + th_idx
        ord_i = np.argsort(cid, kind="mergesort")
        c_s = cid[ord_i]
        r_s = r_vals[ord_i]
        uc, st, cnt = np.unique(c_s, return_index=True, return_counts=True)
        r_flat = out_r.ravel()
        cnt_flat = out_cnt.ravel()
        cnt_flat[uc] = cnt.astype(np.int32)
        for c_id, s0, n0 in zip(uc, st, cnt):
            sl = r_s[s0:s0 + n0]
            r_flat[c_id] = float(np.percentile(sl, 85.0)) if n0 >= 4 else float(np.median(sl))
        return out_r, out_cnt

    stream_spines_u: list[np.ndarray] = []
    stream_spines_d: list[np.ndarray] = []
    stream_r_mean: list[np.ndarray] = []
    vat_xyz_loop = np.zeros((n_vat_frames, 2, nv_vat, nth_vat + 1, 3), dtype=np.float32)
    vat_surge_loop = np.full((n_vat_frames, 2, nv_vat, nth_vat + 1), 0.5, dtype=np.float32)
    n_src_frames = len(frame_wf_data)

    for s_idx in range(2):
        z_start_s = z_max_sheet - z_drops_s[s_idx]
        z_rows = z_start_s - v_vat * (z_start_s - z_min_sheet)
        dz_row = max((z_start_s - z_min_sheet) / float(nv_vat), 0.15)
        u_fallback = u_left_c if s_idx == 0 else u_right_c

        # Pool all frames of this stream to get rock-solid spine (u_c(j), d_c(j)) and all-frame mean contour R_all(j, th)
        if use_src_split:
            ms_all = wf_src == stream_src_ids[s_idx]
        else:
            ms_all = (wf_u < u_split) if s_idx == 0 else (wf_u >= u_split)
        su_all = wf_u[ms_all]
        sd_all = wf_d[ms_all]
        sz_all = wf_z[ms_all]

        u_c = np.full(nv_vat, u_fallback, dtype=np.float32)
        d_c = np.array([_sample_sheet_d(u_fallback, float(vv)) - 0.18 for vv in v_vat], dtype=np.float32)
        valid_spine = np.zeros(nv_vat, dtype=bool)
        for j in range(nv_vat):
            if z_rows[j] < z_extrap:
                continue
            mj = np.abs(sz_all - z_rows[j]) <= dz_row * 0.9
            if np.count_nonzero(mj) >= 12:
                u_c[j] = 0.5 * (float(np.percentile(su_all[mj], 12.0)) + float(np.percentile(su_all[mj], 88.0)))
                d_c[j] = 0.5 * (float(np.percentile(sd_all[mj], 18.0)) + float(np.percentile(sd_all[mj], 82.0)))
                valid_spine[j] = True
        if np.count_nonzero(valid_spine) >= 4:
            v_idx = np.nonzero(valid_spine)[0]
            u_c = np.interp(np.arange(nv_vat), v_idx, u_c[v_idx]).astype(np.float32)
            d_c = np.interp(np.arange(nv_vat), v_idx, d_c[v_idx]).astype(np.float32)
            # Smoothly extrapolate falling trajectory below z_extrap into plunge pool (clamp lateral kick!)
            j_last = int(v_idx[-1])
            j_prev = max(int(v_idx[0]), j_last - 8)
            if j_last > j_prev:
                du_dj = float(np.clip((u_c[j_last] - u_c[j_prev]) / float(j_last - j_prev), -0.025, 0.025))
                dd_dj = float(np.clip((d_c[j_last] - d_c[j_prev]) / float(j_last - j_prev), 0.02, 0.14))
                for j in range(j_last + 1, nv_vat):
                    u_c[j] = u_c[j_last] + du_dj * (j - j_last)
                    d_c[j] = d_c[j_last] + dd_dj * (j - j_last)
        # Mild 1D Gaussian smooth along height
        k_sp = gaussian_kernel_1d(1.8)
        r_sp = len(k_sp) // 2
        u_c = np.convolve(np.pad(u_c, r_sp, mode="edge"), k_sp, mode="valid").astype(np.float32)
        d_c = np.convolve(np.pad(d_c, r_sp, mode="edge"), k_sp, mode="valid").astype(np.float32)

        # All-frame baseline radial contour R_all(j, th)
        j_all = np.floor((z_start_s - sz_all) / max(z_start_s - z_min_sheet, 1e-4) * nv_vat).astype(np.int32)
        m_above = (j_all >= 0) & (j_all < nv_vat) & (sz_all >= z_extrap)
        j_a = j_all[m_above]
        du_a = su_all[m_above] - u_c[j_a]
        dd_a = sd_all[m_above] - d_c[j_a]
        r_a = np.hypot(du_a, dd_a)
        th_a = (np.arctan2(dd_a, du_a) + 0.5 * math.pi) % (2.0 * math.pi)
        thi_a = np.clip(np.floor(th_a / (2.0 * math.pi) * nth_vat).astype(np.int32), 0, nth_vat - 1)
        r_all_raw, cnt_all = _bin_radial_p85(j_a, thi_a, r_a)
        r_all_raw = np.clip(r_all_raw, 0.26, 2.85)
        valid_r_all = cnt_all >= max(3, n_src_frames // 4)
        if np.count_nonzero(valid_r_all) < 16:
            valid_r_all = cnt_all >= 1
        if np.any(valid_r_all):
            r_all_fill = fill_missing_2d(r_all_raw, valid_r_all, iterations=60)
        else:
            # Analytic fallback if degenerate cache
            r_all_fill = np.hypot(1.5 * scale_w * np.cos(thetas_vat)[None, :],
                                  0.45 * np.sin(thetas_vat)[None, :]).repeat(nv_vat, axis=0).astype(np.float32)
        # Extrapolate bottom rows cleanly into plunge pool (below z_extrap)
        j_ext = int(np.clip(np.argmin(np.abs(z_rows - (z_extrap + 0.55))), 0, nv_vat - 1))
        for j in range(j_ext + 1, nv_vat):
            t_ex = (j - j_ext) / float(max(nv_vat - 1 - j_ext, 1))
            r_all_fill[j] = r_all_fill[j_ext] * (1.0 + 0.14 * t_ex)
        r_all_base = gaussian_blur_periodic_x(r_all_fill, sigma_y=2.0, sigma_x=1.8)

        # Per-frame 3D radial surface R(f, j, th) & WW burst density
        r_frames = np.zeros((n_src_frames, nv_vat, nth_vat), dtype=np.float32)
        ww_frames = np.zeros((n_src_frames, nv_vat, nth_vat), dtype=np.float32)
        for fi in range(n_src_frames):
            pf, sf = frame_wf_data[fi]
            if len(pf) > 0:
                fu = pf[:, 0] * right_xy[0] + pf[:, 1] * right_xy[1]
                fd = pf[:, 0] * flow_xy[0] + pf[:, 1] * flow_xy[1]
                fz = pf[:, 2]
                mf = (sf == stream_src_ids[s_idx]) if use_src_split else ((fu < u_split) if s_idx == 0 else (fu >= u_split))
                jf = np.floor((z_start_s - fz[mf]) / max(z_start_s - z_min_sheet, 1e-4) * nv_vat).astype(np.int32)
                ma = (jf >= 0) & (jf < nv_vat) & (fz[mf] >= z_extrap)
                if np.any(ma):
                    j_v = jf[ma]
                    du_v = fu[mf][ma] - u_c[j_v]
                    dd_v = fd[mf][ma] - d_c[j_v]
                    r_v = np.hypot(du_v, dd_v)
                    th_v = (np.arctan2(dd_v, du_v) + 0.5 * math.pi) % (2.0 * math.pi)
                    thi_v = np.clip(np.floor(th_v / (2.0 * math.pi) * nth_vat).astype(np.int32), 0, nth_vat - 1)
                    rf_raw, cf_raw = _bin_radial_p85(j_v, thi_v, r_v)
                    rf_raw = np.clip(rf_raw, 0.26, 2.95)
                    # Blend valid bins toward real frame sample; fallback empty bins to baseline
                    wt_f = smoothstep(2.0, 7.0, cf_raw.astype(np.float32))
                    rf = wt_f * rf_raw + (1.0 - wt_f) * r_all_base
                else:
                    rf = r_all_base.copy()
            else:
                rf = r_all_base.copy()

            # Incorporate nearby frame whitewater into outer spray envelope & surge intensity
            wwf = frame_ww_data[fi]
            if len(wwf) > 0:
                wu_f = wwf[:, 0] * right_xy[0] + wwf[:, 1] * right_xy[1]
                wd_f = wwf[:, 0] * flow_xy[0] + wwf[:, 1] * flow_xy[1]
                wz_f = wwf[:, 2]
                jw = np.floor((z_start_s - wz_f) / max(z_start_s - z_min_sheet, 1e-4) * nv_vat).astype(np.int32)
                mw = (jw >= 0) & (jw < nv_vat) & (wz_f >= z_extrap)
                if np.any(mw):
                    jw_v = jw[mw]
                    du_w = wu_f[mw] - u_c[jw_v]
                    dd_w = wd_f[mw] - d_c[jw_v]
                    r_w = np.hypot(du_w, dd_w)
                    near_w = r_w <= 3.1
                    if np.any(near_w):
                        th_w = (np.arctan2(dd_w[near_w], du_w[near_w]) + 0.5 * math.pi) % (2.0 * math.pi)
                        thi_w = np.clip(np.floor(th_w / (2.0 * math.pi) * nth_vat).astype(np.int32), 0, nth_vat - 1)
                        np.add.at(ww_frames[fi], (jw_v[near_w], thi_w), 1.0)
                        rw_raw, cw_raw = _bin_radial_p85(jw_v[near_w], thi_w, r_w[near_w])
                        wt_w = smoothstep(3.0, 12.0, cw_raw.astype(np.float32)) * 0.22
                        rf = np.maximum(rf, rf * (1.0 - wt_w) + np.clip(rw_raw, 0.28, 3.15) * wt_w)

            # Smoothly taper bottom rows toward r_all_base below z_extrap (zero vertical stripe dots at bottom!)
            for j in range(j_ext + 1, nv_vat):
                t_ex = (j - j_ext) / float(max(nv_vat - 1 - j_ext, 1))
                rf[j] = (1.0 - t_ex) * rf[j_ext] + t_ex * r_all_base[j]

            r_frames[fi] = gaussian_blur_periodic_x(rf, sigma_y=1.75, sigma_x=1.75)
            ww_frames[fi] = gaussian_blur_periodic_x(ww_frames[fi], sigma_y=1.5, sigma_x=1.4)

        # Mild temporal Gaussian smoothing to remove single-frame particle jitter while keeping coherent falling surges
        if n_src_frames >= 6:
            kt = gaussian_kernel_1d(0.75)
            rt = len(kt) // 2
            pad_r = np.pad(r_frames, ((rt, rt), (0, 0), (0, 0)), mode="edge")
            pad_w = np.pad(ww_frames, ((rt, rt), (0, 0), (0, 0)), mode="edge")
            r_sm = np.zeros_like(r_frames)
            w_sm = np.zeros_like(ww_frames)
            for ti, tw in enumerate(kt):
                r_sm += tw * pad_r[ti:ti + n_src_frames]
                w_sm += tw * pad_w[ti:ti + n_src_frames]
            r_frames = r_sm
            ww_frames = w_sm

        # Time-mean organic 3D surface R_mean(j, th) + physical lower-drop aerodynamic spray dispersion flare
        r_raw_mean = r_frames.mean(axis=0).astype(np.float32)
        front_side_w = (0.5 + 0.5 * np.sin(thetas_vat))[None, :]  # 0 at cliff back (-pi/2) -> 1 at front (+pi/2)
        v_col = v_vat[:, None]
        aero_flare = (1.0 + (0.40 + 0.24 * front_side_w) * smoothstep(0.12, 0.92, v_col)).astype(np.float32)
        r_mean_s = np.clip(r_raw_mean * aero_flare, 0.28, 3.60)

        # Guard against Left/Right column intersection across the central dark wet rock pillar
        cos_th = np.cos(thetas_vat)[None, :]
        if s_idx == 0:
            inward = cos_th > 0.05
            gap_u = np.maximum(0.32, (u_split - 0.38) - u_c[:, None])
            cap_r = np.where(inward, gap_u / np.maximum(cos_th, 0.05), 9.0)
        else:
            inward = cos_th < -0.05
            gap_u = np.maximum(0.32, u_c[:, None] - (u_split + 0.38))
            cap_r = np.where(inward, gap_u / np.maximum(-cos_th, 0.05), 9.0)
        r_mean_s = np.minimum(r_mean_s, cap_r).astype(np.float32)
        r_mean_s = gaussian_blur_periodic_x(r_mean_s, sigma_y=1.6, sigma_x=1.4)

        stream_spines_u.append(u_c)
        stream_spines_d.append(d_c)
        stream_r_mean.append(r_mean_s)

        # Per-frame real ST-FLIP 3D displacement deltas in Gothic world cm + aerated surge intensity
        pin_v = (smoothstep(0.0, 0.08, v_col) * (1.0 - smoothstep(0.86, 0.98, v_col))).astype(np.float32)
        dR_raw = (r_frames - r_raw_mean[None, :, :]) * aero_flare[None, :, :]
        # Smoothly filter per-frame deltas so adjacent-vertex jumps stay strictly below mesh spacing (ZERO triangle fold-overs!)
        for fi in range(n_src_frames):
            dR_raw[fi] = gaussian_blur_periodic_x(dR_raw[fi], sigma_y=1.4, sigma_x=1.5)
        # Equalize calmer free-fall stream so BOTH falls express vivid real ST-FLIP 3D billowing (~18-22 cm RMS)
        dR_active_std = float(np.std(dR_raw[:, 6:-8, :]))
        stream_gain = float(np.clip(0.20 / max(dR_active_std, 0.05), 1.0, 2.4))
        # C-infinity smooth tanh saturation (no flat rectangular clipping plateaus!)
        dR_frames = (0.78 * np.tanh((dR_raw * stream_gain) / 0.78) * pin_v[None, :, :]).astype(np.float32)

        # Convert local Blender radial+gravity-sag delta (du, dd, dz) -> Gothic world cm (dgx, dgy, dgz)
        sin_th = np.sin(thetas_vat)[None, None, :]
        cos_th3 = np.cos(thetas_vat)[None, None, :]
        du_f = dR_frames * cos_th3
        dd_f = dR_frames * sin_th
        dz_f = -0.22 * dR_frames * smoothstep(0.08, 0.85, v_col)[None, :, :]
        dbx = du_f * float(right_xy[0]) + dd_f * float(flow_xy[0])
        dby = du_f * float(right_xy[1]) + dd_f * float(flow_xy[1])
        dgx_cm = -dbx * 100.0
        dgy_cm = dz_f * 100.0
        dgz_cm = -dby * 100.0
        xyz_src = np.stack((dgx_cm, dgy_cm, dgz_cm), axis=-1).astype(np.float32)

        dR_std = max(float(np.std(dR_frames)), 0.14)
        surge_r = np.clip(0.5 + 0.5 * (dR_frames / (1.85 * dR_std)), 0.0, 1.0)
        ww_p95 = float(np.percentile(ww_frames, 95.0)) if np.any(ww_frames > 0) else 1.0
        ww_norm = np.clip(ww_frames / max(ww_p95, 1e-3), 0.0, 1.0)
        surge_src = np.clip(0.72 * surge_r + 0.28 * ww_norm, 0.0, 1.0).astype(np.float32)

        # Resample N source frames -> 64 seamlessly looping frames via variance-preserving C1 cosine cross-fade
        if n_src_frames >= 4:
            overlap = min(14, max(1, n_src_frames // 3))
            period = max(1, n_src_frames - overlap)

            def _interp_src(arr_f: np.ndarray, t_pos: float) -> np.ndarray:
                t_c = float(np.clip(t_pos, 0.0, n_src_frames - 1.0001))
                i0 = int(math.floor(t_c))
                i1 = min(i0 + 1, n_src_frames - 1)
                frac = t_c - i0
                return (1.0 - frac) * arr_f[i0] + frac * arr_f[i1]

            for k in range(n_vat_frames):
                s_pos = (k / float(n_vat_frames)) * float(period)
                a_xyz = _interp_src(xyz_src, s_pos)
                a_srg = _interp_src(surge_src, s_pos)
                if s_pos < float(overlap):
                    b_xyz = _interp_src(xyz_src, s_pos + float(period))
                    b_srg = _interp_src(surge_src, s_pos + float(period))
                    w = 0.5 - 0.5 * math.cos(math.pi * s_pos / float(overlap))
                    # Variance-preserving blend keeps RMS 3D surge height constant through the cross-fade
                    inv_rms = 1.0 / math.sqrt(w * w + (1.0 - w) * (1.0 - w))
                    out_xyz = (w * a_xyz + (1.0 - w) * b_xyz) * inv_rms
                    out_srg = w * a_srg + (1.0 - w) * b_srg
                else:
                    out_xyz = a_xyz
                    out_srg = a_srg
                vat_xyz_loop[k, s_idx, :, :nth_vat, :] = out_xyz
                vat_xyz_loop[k, s_idx, :, nth_vat, :] = out_xyz[:, 0, :]
                vat_surge_loop[k, s_idx, :, :nth_vat] = out_srg
                vat_surge_loop[k, s_idx, :, nth_vat] = out_srg[:, 0]
        else:
            # Degenerate <4 frame fallback: smooth periodic traveling wave
            for k in range(n_vat_frames):
                ph_k = 2.0 * math.pi * k / float(n_vat_frames)
                wave_r = 0.22 * np.sin(v_col * 10.0 - ph_k + np.cos(thetas_vat)[None, :]) * pin_v
                dbx_k = wave_r * (np.cos(thetas_vat)[None, :] * float(right_xy[0]) + np.sin(thetas_vat)[None, :] * float(flow_xy[0]))
                dby_k = wave_r * (np.cos(thetas_vat)[None, :] * float(right_xy[1]) + np.sin(thetas_vat)[None, :] * float(flow_xy[1]))
                out_xyz = np.stack((-dbx_k * 100.0, -20.0 * wave_r, -dby_k * 100.0), axis=-1)
                out_srg = np.clip(0.5 + 1.5 * wave_r, 0.0, 1.0)
                vat_xyz_loop[k, s_idx, :, :nth_vat, :] = out_xyz
                vat_xyz_loop[k, s_idx, :, nth_vat, :] = out_xyz[:, 0, :]
                vat_surge_loop[k, s_idx, :, :nth_vat] = out_srg
                vat_surge_loop[k, s_idx, :, nth_vat] = out_srg[:, 0]

    vat_abs_max = float(np.max(np.abs(vat_xyz_loop)))
    vat_scale_cm = float(np.clip(math.ceil(max(vat_abs_max, 60.0) / 10.0) * 10.0, 60.0, 220.0))
    vat_disp_mag = np.linalg.norm(vat_xyz_loop, axis=-1)
    vat_rms_cm = float(np.sqrt(np.mean(vat_disp_mag ** 2)))
    vat_p95_cm = float(np.percentile(vat_disp_mag, 95.0))
    vat_fps = 24.0
    if sample_fps is not None:
        from stflip_streams import extract_streams, pool_grid, write_profiles, write_spray
        if n_src_frames < 4:
            raise ValueError("At least four ST-FLIP frames are required")
        if len(wf_vel_list) != len(frame_wf_data):
            raise ValueError("Empty falling-water frame in ST-FLIP cache")
        vat_fps = n_vat_frames * sample_fps / period
        if vat_fps > 120:
            raise ValueError("ST-FLIP loop is too short for the material playback rate")
        streams = extract_streams(wf_pts, wf_vel, wf_src, origin_m, z_max_sheet, sample_fps)
        streams["pool"], streams["mask"] = pool_grid(
            site_dir / "orig_pool.obj", (bowl_cx, bowl_cy), bowl_radius, origin_m)
        write_profiles(streams, ((p, ids, v, w) for (p, ids), v, w in
                                 zip(frame_wf_data, wf_vel_list, frame_ww_data)),
                       origin_m, out_dir / "streams.flow", run_info.get("dx_m", .225))
        write_spray((cache_dir / f"stflip_ww_{i:06d}.npz" for i, _ in selected),
                    streams, origin_m, out_dir / "streams.spray")
        (out_dir / "streams.json").write_text(json.dumps(streams, allow_nan=False))

    # Derive legacy-compatible strand_specs metadata (used by ledge-impact rock probe & hotspots summary)
    strand_specs = []
    for s_idx, role_pair in enumerate((("core", 0, 1.0), ("core", 1, 1.0))):
        pass
    for role, base_sid, rad_mult_t, rad_mult_b, z_extra in (
        ("core", 0, 1.00, 1.00, 0.0),
        ("veil", 2, 1.15, 1.34, 0.60),
    ):
        for s_idx in range(2):
            sid = base_sid + s_idx
            u_sp = stream_spines_u[s_idx]
            rm = stream_r_mean[s_idx]
            hw_t = float(np.median(rm[4:12, :])) * rad_mult_t
            hw_b = float(np.median(rm[48:58, :])) * rad_mult_b
            strand_specs.append((
                sid, role, float(u_sp[2]), float(u_sp[-4]), hw_t, hw_b,
                z_drops_s[s_idx] + z_extra, -0.14 if role == "core" else -0.04,
                hw_t * 0.45, hw_b * 0.55, 0.0, 0.4 if s_idx == 0 else 2.9,
            ))

    rock_u_arr = rock_v[:, 0] * right_xy[0] + rock_v[:, 1] * right_xy[1] if len(rock_v) else np.array([], dtype=np.float32)
    rock_d_arr = rock_v[:, 0] * flow_xy[0] + rock_v[:, 1] * flow_xy[1] if len(rock_v) else np.array([], dtype=np.float32)
    rock_z_arr = rock_v[:, 2] if len(rock_v) else np.array([], dtype=np.float32)

    def _build_strand_group(specs: list) -> tuple[np.ndarray, np.ndarray, np.ndarray, list[tuple[int, int, int]], list[dict]]:
        vl: list[tuple[float, float, float]] = []
        vw: list[tuple[float, float, float]] = []
        uvs: list[tuple[float, float]] = []
        fl: list[tuple[int, int, int]] = []
        meta_list: list[dict] = []
        # 31 circumferential segments (32 ring verts matching the 32 VAT columns 1:1, seam at -pi/2 facing dark cliff)
        nu_s = max(12, min(nth_vat, nu_m))
        thetas = np.linspace(-0.5 * math.pi, 1.5 * math.pi, nu_s + 1, dtype=np.float32)
        local_u_lin = np.linspace(0.002, 0.998, nu_s + 1, dtype=np.float32)
        n_ring = nu_s + 1
        for sid, role, u_t, u_b, hw_t, hw_b, z_drop, _d_off, _hd_t, _hd_b, _c_amp, _ph in specs:
            s_idx = sid % 2
            u_sp = stream_spines_u[s_idx]
            d_sp = stream_spines_d[s_idx]
            r_grid = stream_r_mean[s_idx]
            # Append periodic closing column so bilinear interpolation wraps cleanly at 2pi
            r_per = np.concatenate([r_grid, r_grid[:, :1]], axis=1)
            base_idx = len(vl)
            z_start_s = z_max_sheet - z_drops_s[s_idx]
            v_start_s = 0.08 if role == "veil" else 0.0
            for j in range(nv_m):
                v_g = v_start_s + (1.0 - v_start_s) * float(v_vals[j])
                z_v = z_start_s - v_g * (z_start_s - z_min_sheet)
                lip_t = max(0.0, 1.0 - v_g / 0.12)
                lip_back = -(1.45 if role == "core" else 0.75) * (lip_t * lip_t)
                lip_drop = -0.35 * (lip_t * lip_t)
                # Interpolate real ST-FLIP spine & organic 360-deg contour at v_g
                fj = float(np.clip(v_g * (nv_vat - 1), 0.0, nv_vat - 1.0001))
                j0 = int(math.floor(fj))
                j1 = min(j0 + 1, nv_vat - 1)
                tj = fj - j0
                u_c_v = (1.0 - tj) * float(u_sp[j0]) + tj * float(u_sp[j1])
                d_c_v = (1.0 - tj) * float(d_sp[j0]) + tj * float(d_sp[j1]) + lip_back
                r_row = (1.0 - tj) * r_per[j0] + tj * r_per[j1]
                # Veil strictly envelops core with clean radial clearance that fans outward smoothly
                t_fan = float(smoothstep(0.10, 0.90, np.array([v_g]))[0])
                r_scale = (1.15 + 0.19 * t_fan) if role == "veil" else 1.0
                for i in range(n_ring):
                    th = float(thetas[i])
                    fi_th = (i / float(nu_s)) * float(nth_vat)
                    i0 = int(math.floor(fi_th)) % nth_vat
                    i1 = i0 + 1
                    ti = fi_th - math.floor(fi_th)
                    rad = ((1.0 - ti) * float(r_row[i0]) + ti * float(r_row[i1])) * r_scale
                    u_pt = u_c_v + rad * math.cos(th)
                    d_pt = d_c_v + rad * math.sin(th)
                    if role == "veil":
                        # Keep left/right veils cleanly separated over central wet rock pillar
                        if s_idx == 0:
                            u_pt = min(u_pt, u_split - 0.15)
                        else:
                            u_pt = max(u_pt, u_split + 0.15)
                    lx = u_pt * float(right_xy[0]) + d_pt * float(flow_xy[0])
                    ly = u_pt * float(right_xy[1]) + d_pt * float(flow_xy[1])
                    lz = z_v + lip_drop
                    vl.append((lx, ly, lz))
                    vw.append((lx + origin_m[0], ly + origin_m[1], lz + origin_m[2]))
                    uvs.append((float(sid) + float(local_u_lin[i]), v_g))
            for j in range(nv_m - 1):
                for i in range(nu_s):
                    v00 = base_idx + j * n_ring + i
                    v10 = v00 + 1
                    v01 = v00 + n_ring
                    v11 = v01 + 1
                    # Outward CCW winding on all 360 deg: (-Z) x d_theta = (+cos(th)*right + sin(th)*flow) = outward!
                    fl.append((v00, v11, v10))
                    fl.append((v00, v01, v11))
            meta_list.append({
                "strand_id": sid,
                "role": role,
                "u_top_m": round(u_t, 3),
                "u_bot_m": round(u_b, 3),
                "width_top_m": round(2.0 * hw_t, 3),
                "width_bot_m": round(2.0 * hw_b, 3),
                "z_top_m": round(z_start_s, 3),
                "z_bot_m": round(z_min_sheet, 3),
            })
        return (np.asarray(vl, dtype=np.float32), np.asarray(vw, dtype=np.float32),
                np.asarray(uvs, dtype=np.float32), fl, meta_list)

    core_specs = [s for s in strand_specs if s[1] == "core"]
    veil_specs = [s for s in strand_specs if s[1] == "veil"]
    verts_local_arr, verts_world_arr, uvs_gltf_arr, faces, core_meta = _build_strand_group(core_specs)
    veil_local_arr, veil_world_arr, veil_uvs_arr, veil_faces, veil_meta = _build_strand_group(veil_specs)
    strands_meta = core_meta + veil_meta

    write_envelope_obj(out_dir / "envelope_sheet_local.obj", verts_local_arr, uvs_gltf_arr, faces,
                       "Xardas_Waterfall_Envelope", "OWN_WFALL_XARDAS_01")
    write_envelope_obj(out_dir / "envelope_sheet_world.obj", verts_world_arr, uvs_gltf_arr, faces,
                       "Xardas_Waterfall_Envelope", "OWN_WFALL_XARDAS_01")
    write_envelope_obj(out_dir / "envelope_veil_local.obj", veil_local_arr, veil_uvs_arr, veil_faces,
                       "Xardas_Waterfall_Veil", "OWN_WFALL_XARDAS_VEIL")
    write_envelope_obj(out_dir / "envelope_veil_world.obj", veil_world_arr, veil_uvs_arr, veil_faces,
                       "Xardas_Waterfall_Veil", "OWN_WFALL_XARDAS_VEIL")

    # ------------------------------------------------------------------
    # Build Layer 3a: Irregular Stepped Crest Overflow Lip (per-channel tucked into cliff gorge)
    # ------------------------------------------------------------------
    cn_u = 10
    cn_s = 12
    crown_vl: list[tuple[float, float, float]] = []
    crown_vw: list[tuple[float, float, float]] = []
    crown_uvs: list[tuple[float, float]] = []
    crown_faces: list[tuple[int, int, int]] = []
    s_vals = np.linspace(0.0, 1.0, cn_s, dtype=np.float32)
    c_u_lin = np.linspace(0.002, 0.998, cn_u, dtype=np.float32)
    crown_channels = [
        (0, float(stream_spines_u[0][0]), float(np.median(stream_r_mean[0][0:6, :])) * 1.10, -0.58, float(stream_spines_d[0][2])),
        (1, float(stream_spines_u[1][0]), float(np.median(stream_r_mean[1][0:6, :])) * 1.10, -0.88, float(stream_spines_d[1][2])),
    ]
    for cid, u_ch, hw_ch, z_off_ch, d_lip in crown_channels:
        base_idx = len(crown_vl)
        for j in range(cn_s):
            s_t = float(s_vals[j])
            for i in range(cn_u):
                s_i = (i / float(cn_u - 1)) * 2.0 - 1.0
                u_m = u_ch + s_i * hw_ch * (0.85 + 0.20 * s_t)
                edge_tuck = -0.30 * max(0.0, (abs(s_i) - 0.72) / 0.28) ** 1.5
                d_c = (d_lip - 2.25) + 2.35 * math.sin(s_t * math.pi * 0.5) + 0.22 * (1.0 - s_i * s_i) + edge_tuck
                z_c = (z_max_sheet + z_off_ch + 0.16 * math.sin(s_i * 4.5 + cid * 1.7)) - 3.50 * (s_t ** 1.65)
                lx = u_m * float(right_xy[0]) + d_c * float(flow_xy[0])
                ly = u_m * float(right_xy[1]) + d_c * float(flow_xy[1])
                crown_vl.append((lx, ly, z_c))
                crown_vw.append((lx + origin_m[0], ly + origin_m[1], z_c + origin_m[2]))
                crown_uvs.append((float(cid) + float(c_u_lin[i]), s_t))
        for j in range(cn_s - 1):
            for i in range(cn_u - 1):
                v00 = base_idx + j * cn_u + i
                v10 = v00 + 1
                v01 = v00 + cn_u
                v11 = v01 + 1
                crown_faces.append((v00, v10, v11))
                crown_faces.append((v00, v11, v01))
    crown_vl_arr = np.asarray(crown_vl, dtype=np.float32)
    crown_vw_arr = np.asarray(crown_vw, dtype=np.float32)
    crown_uvs_arr = np.asarray(crown_uvs, dtype=np.float32)
    write_envelope_obj(out_dir / "envelope_crown_local.obj", crown_vl_arr, crown_uvs_arr, crown_faces,
                       "Xardas_Waterfall_Crown", "OWN_WFALL_XARDAS_CROWN")
    write_envelope_obj(out_dir / "envelope_crown_world.obj", crown_vw_arr, crown_uvs_arr, crown_faces,
                       "Xardas_Waterfall_Crown", "OWN_WFALL_XARDAS_CROWN")

    # ------------------------------------------------------------------
    # Build Layer 3b: Sculpted Wet Rock Teeth along the upper gorge lip (OWN_WFALL_WETROCK_01)
    # ------------------------------------------------------------------
    rock_teeth_vl: list[tuple[float, float, float]] = []
    rock_teeth_vw: list[tuple[float, float, float]] = []
    rock_teeth_uvs: list[tuple[float, float]] = []
    rock_teeth_faces: list[tuple[int, int, int]] = []
    tooth_specs = [
        # Embedded deeply inside the dark cliff gorge behind the overflow lip (no floating dark pebbles on crest-close!)
        (u_left_c + 0.12 * scale_w,    _sample_sheet_d(u_left_c, 0.08) - 1.45,   z_max_sheet - 0.85, 1.35 * scale_w, 0.70, 0.42, 11),
        (0.5 * (u_left_c + u_right_c), _sample_sheet_d(0.5 * (u_left_c + u_right_c), 0.10) - 1.05, z_max_sheet - 1.35, 1.65 * scale_w, 0.85, 0.55, 23),
        (u_right_c + 0.10 * scale_w,   _sample_sheet_d(u_right_c, 0.08) - 1.42,  z_max_sheet - 1.15, 1.30 * scale_w, 0.68, 0.42, 37),
    ]
    n_lon, n_lat = 10, 6
    for u_t, d_t, z_t, rx_m, rd_m, rz_m, seed_t in tooth_specs:
        base_idx = len(rock_teeth_vl)
        for jl in range(n_lat):
            phi = -0.5 * math.pi + math.pi * (jl / float(n_lat - 1))  # -pi/2 (bottom) .. +pi/2 (top)
            for il in range(n_lon):
                theta = 2.0 * math.pi * (il / float(n_lon - 1))
                # Deterministic craggy rock perturbation
                crag = 1.0 + 0.16 * math.sin(theta * 3.0 + seed_t) * math.cos(phi * 2.0) + 0.10 * math.cos(theta * 5.0 - phi * 3.0 + seed_t)
                du = math.cos(phi) * math.cos(theta) * rx_m * crag
                dd = math.cos(phi) * math.sin(theta) * rd_m * crag
                dz = math.sin(phi) * rz_m * crag
                lx = (u_t + du) * float(right_xy[0]) + (d_t + dd) * float(flow_xy[0])
                ly = (u_t + du) * float(right_xy[1]) + (d_t + dd) * float(flow_xy[1])
                lz = z_t + dz
                rock_teeth_vl.append((lx, ly, lz))
                rock_teeth_vw.append((lx + origin_m[0], ly + origin_m[1], lz + origin_m[2]))
                rock_teeth_uvs.append((il / float(n_lon - 1), jl / float(n_lat - 1)))
        for jl in range(n_lat - 1):
            for il in range(n_lon - 1):
                v00 = base_idx + jl * n_lon + il
                v10 = v00 + 1
                v01 = v00 + n_lon
                v11 = v01 + 1
                # Outward CCW winding on (right_xy, flow_xy, +Z) right-handed frame (since right x flow = +Z):
                # increasing theta moves +flow at theta=0, increasing phi moves +Z -> d_theta x d_phi = +right (outward!)
                rock_teeth_faces.append((v00, v10, v11))
                rock_teeth_faces.append((v00, v11, v01))
    rock_teeth_vl_arr = np.asarray(rock_teeth_vl, dtype=np.float32)
    rock_teeth_vw_arr = np.asarray(rock_teeth_vw, dtype=np.float32)
    rock_teeth_uvs_arr = np.asarray(rock_teeth_uvs, dtype=np.float32)
    write_envelope_obj(out_dir / "envelope_crown_rock_local.obj", rock_teeth_vl_arr, rock_teeth_uvs_arr, rock_teeth_faces,
                       "Xardas_Waterfall_CrownRock", "OWN_WFALL_WETROCK_01")
    write_envelope_obj(out_dir / "envelope_crown_rock_world.obj", rock_teeth_vw_arr, rock_teeth_uvs_arr, rock_teeth_faces,
                       "Xardas_Waterfall_CrownRock", "OWN_WFALL_WETROCK_01")

    # ------------------------------------------------------------------
    # Build Layer 4: Thin Organic Rock-Hugging Side Trickles (OWN_WFALL_XARDAS_TRICKLE)
    # ------------------------------------------------------------------
    trickle_vl: list[tuple[float, float, float]] = []
    trickle_vw: list[tuple[float, float, float]] = []
    trickle_uvs: list[tuple[float, float]] = []
    trickle_faces: list[tuple[int, int, int]] = []
    # Subtle rock-hugging seepage streaks tucked along the outer wet cliff shoulders (full crest-to-pool span,
    # never starting/ending in mid-air across the dry central rock pillar).
    # (tuple: tid, u_center_m, u_ref_sheet_m, half_w_m, v0, v1, wiggle_m)
    trickle_specs = [
        (7, u_left_c - 1.65 * scale_w,  u_left_c,  0.22 * scale_w, 0.06, 0.94, 0.18),
        (8, u_right_c + 1.65 * scale_w, u_right_c, 0.20 * scale_w, 0.08, 0.94, 0.16),
    ]
    nt_v, nt_u = 28, 6
    tr_u_lin = np.linspace(0.002, 0.998, nt_u, dtype=np.float32)
    for tid, u_c_m, u_ref_m, half_w_m, v0_n, v1_n, wig_m in trickle_specs:
        base_idx = len(trickle_vl)
        d_prev = _sample_sheet_d(u_ref_m, v0_n) - 0.28
        for j in range(nt_v):
            t_j = j / float(nt_v - 1)
            v_n = v0_n + t_j * (v1_n - v0_n)
            z_v = z_max_sheet - v_n * (z_max_sheet - z_min_sheet)
            wiggle = wig_m * math.sin(t_j * 8.5 + tid * 2.3) + 0.10 * math.cos(t_j * 15.0 + tid)
            d_ref_s = _sample_sheet_d(u_ref_m, v_n)
            # Keep rivulets strictly tucked behind the main sheet plane (hugging wet cliff rock,
            # NEVER jutting forward into open air or sky).
            m_near = (
                (np.abs(rock_z_arr - z_v) <= 1.4)
                & (np.abs(rock_u_arr - (u_c_m + wiggle)) <= 1.2)
                & (np.abs(rock_d_arr - d_ref_s) <= 1.6)
            ) if len(rock_v) else np.array([], dtype=bool)
            if len(m_near) and np.any(m_near):
                d_raw = float(np.clip(np.percentile(rock_d_arr[m_near], 70.0) + 0.06, d_ref_s - 0.55, d_ref_s - 0.08))
                d_surf = 0.65 * d_prev + 0.35 * d_raw if j > 0 else d_raw
            else:
                d_surf = d_ref_s - 0.28
            d_prev = d_surf
            w_local = half_w_m * (0.55 + 0.55 * math.sin(t_j * math.pi))
            for i in range(nt_u):
                s_i = (i / float(nt_u - 1)) * 2.0 - 1.0
                u_pt = u_c_m + wiggle + s_i * w_local
                edge_tuck = -0.18 * max(0.0, (abs(s_i) - 0.65) / 0.35) ** 1.5
                d_pt = d_surf + 0.08 * (1.0 - s_i * s_i) + edge_tuck
                lx = u_pt * float(right_xy[0]) + d_pt * float(flow_xy[0])
                ly = u_pt * float(right_xy[1]) + d_pt * float(flow_xy[1])
                trickle_vl.append((lx, ly, z_v))
                trickle_vw.append((lx + origin_m[0], ly + origin_m[1], z_v + origin_m[2]))
                trickle_uvs.append((float(tid) + float(tr_u_lin[i]), v_n))
        for j in range(nt_v - 1):
            for i in range(nt_u - 1):
                v00 = base_idx + j * nt_u + i
                v10 = v00 + 1
                v01 = v00 + nt_u
                v11 = v01 + 1
                trickle_faces.append((v00, v10, v11))
                trickle_faces.append((v00, v11, v01))
    trickle_vl_arr = np.asarray(trickle_vl, dtype=np.float32)
    trickle_vw_arr = np.asarray(trickle_vw, dtype=np.float32)
    trickle_uvs_arr = np.asarray(trickle_uvs, dtype=np.float32)
    write_envelope_obj(out_dir / "envelope_trickles_local.obj", trickle_vl_arr, trickle_uvs_arr, trickle_faces,
                       "Xardas_Waterfall_Trickles", "OWN_WFALL_XARDAS_TRICKLE")
    write_envelope_obj(out_dir / "envelope_trickles_world.obj", trickle_vw_arr, trickle_uvs_arr, trickle_faces,
                       "Xardas_Waterfall_Trickles", "OWN_WFALL_XARDAS_TRICKLE")

    # ------------------------------------------------------------------
    # Build Layer 5: Asymmetric 3D Boiling Splash Collar (OWN_WFALL_XARDAS_COLLAR)
    # Open horseshoe arc (-118..+118 deg around +flow_xy) -> seam tucked behind cliff/strands;
    # v.uv.y strictly in [0.30..0.95] so crestShade==1, aerateRamp==1, upper collar WPO live!
    # ------------------------------------------------------------------
    collar_vl: list[tuple[float, float, float]] = []
    collar_vw: list[tuple[float, float, float]] = []
    collar_uvs: list[tuple[float, float]] = []
    collar_faces: list[tuple[int, int, int]] = []
    col_nt, col_ns = 20, 9
    thetas = np.linspace(-math.radians(118.0), math.radians(118.0), col_nt, dtype=np.float32)
    col_u_lin = np.linspace(0.002, 0.998, col_nt, dtype=np.float32)
    col_s_lin = np.linspace(0.0, 1.0, col_ns, dtype=np.float32)
    collar_centers = [
        (0, u_left_c - 0.25 * scale_w,  _sample_sheet_d(u_left_c, 0.94) + 0.14,  2.65 * scale_w, 0.24),
        (1, u_right_c + 0.18 * scale_w, _sample_sheet_d(u_right_c, 0.94) + 0.14, 2.45 * scale_w, 0.22),
    ]
    for col_id, c_u, c_d, r_max, h_peak in collar_centers:
        base_idx = len(collar_vl)
        for j in range(col_ns):
            s_t = float(col_s_lin[j])  # 0=inner boiling crest -> 1=outer submerged toe
            v_uv = 0.30 + 0.65 * s_t   # strictly in [0.30, 0.95]
            for i in range(col_nt):
                th = float(thetas[i])
                # Subtle organic contour (no artificial 3-lobe starfish silhouette!)
                lobe = 1.0 + 0.06 * math.sin(th * 2.0 + col_id * 1.7) + 0.05 * math.cos(th * 5.0 - col_id * 2.3) + 0.04 * math.sin(th * 7.0 + col_id)
                r_in = 0.40 * scale_w * lobe
                r_out = r_max * lobe
                rad = r_in + (r_out - r_in) * (s_t ** 0.85)
                # Low submerged boiling froth apron that merges invisibly into the 68 cm 3D bowl boil dome
                crest_var = 0.06 * math.sin(th * 4.0 + col_id) + 0.04 * math.cos(th * 7.0 - col_id * 1.9)
                z_mound = h_peak * (1.0 - s_t ** 1.25) - 0.36 * (s_t ** 1.7) + crest_var * (1.0 - s_t)
                # Tuck horseshoe endcaps downward so CullMode::Front never exposes open side edges
                end_tuck = max(0.0, (abs(th) - math.radians(92.0)) / math.radians(26.0))
                z_pt = z_mound - 0.55 * (end_tuck ** 1.5)
                u_pt = c_u + rad * math.sin(th)
                d_pt = c_d + rad * math.cos(th)
                lx = u_pt * float(right_xy[0]) + d_pt * float(flow_xy[0])
                ly = u_pt * float(right_xy[1]) + d_pt * float(flow_xy[1])
                collar_vl.append((lx, ly, z_pt))
                collar_vw.append((lx + origin_m[0], ly + origin_m[1], z_pt + origin_m[2]))
                collar_uvs.append((float(col_id) + float(col_u_lin[i]), v_uv))
        for j in range(col_ns - 1):
            for i in range(col_nt - 1):
                v00 = base_idx + j * col_nt + i
                v10 = v00 + 1
                v01 = v00 + col_nt
                v11 = v01 + 1
                # Outward-and-upward CCW winding: d_theta (+right) x d_s (+flow - Z) = (+Z + flow)
                collar_faces.append((v00, v10, v11))
                collar_faces.append((v00, v11, v01))
    collar_vl_arr = np.asarray(collar_vl, dtype=np.float32)
    collar_vw_arr = np.asarray(collar_vw, dtype=np.float32)
    collar_uvs_arr = np.asarray(collar_uvs, dtype=np.float32)
    write_envelope_obj(out_dir / "envelope_collar_local.obj", collar_vl_arr, collar_uvs_arr, collar_faces,
                       "Xardas_Waterfall_Collar", "OWN_WFALL_XARDAS_COLLAR")
    write_envelope_obj(out_dir / "envelope_collar_world.obj", collar_vw_arr, collar_uvs_arr, collar_faces,
                       "Xardas_Waterfall_Collar", "OWN_WFALL_XARDAS_COLLAR")

    # ------------------------------------------------------------------
    # Extract Emitter Hotspots (Crest, Real Cliff-Ledge Impacts, Plunge Splash/Spray, Outward Ground Mist)
    # Zero OWN_WFALL_CASCADE ("confetti")!
    # ------------------------------------------------------------------
    def sheet_pt_local(u_norm: float, v_norm: float, d_offset: float = 0.25) -> np.ndarray:
        iy_h = int(np.clip(round(v_norm * (ny - 1)), 0, ny - 1))
        ix_h = int(np.clip(round(u_norm * (nx - 1)), 0, nx - 1))
        u_m = u_min + u_norm * (u_max - u_min)
        d_m = float(sheet_d[iy_h, ix_h]) + d_offset
        z_m = z_max_sheet - v_norm * (z_max_sheet - z_min_sheet)
        return np.array([u_m * right_xy[0] + d_m * flow_xy[0],
                         u_m * right_xy[1] + d_m * flow_xy[1],
                         z_m], dtype=np.float32)

    def active_u_quantiles(v_slice: slice, qs: list[float]) -> list[float]:
        band = sheet_edge[v_slice, :].mean(axis=0)
        xs = np.linspace(0.0, 1.0, nx)
        w = np.maximum(band, 0.0)
        if w.sum() <= 1e-6:
            return qs
        cdf = np.cumsum(w) / w.sum()
        return [float(np.interp(q, cdf, xs)) for q in qs]

    def _yaw_deg_from_blender_xy(vx_b: float, vy_b: float) -> float:
        # Matches voblayer.cpp:113-116, worldobjects.cpp:1253, and stflip_bake.py:115-118
        return round(math.degrees(math.atan2(vx_b, -vy_b)), 1)

    crest_us = active_u_quantiles(slice(0, max(4, ny // 12)), [0.24, 0.76])
    splash_us = active_u_quantiles(slice(int(ny * 0.86), ny), [0.18, 0.29, 0.71, 0.82])
    spray_us = active_u_quantiles(slice(int(ny * 0.86), ny), [0.22, 0.78])

    # Detect real strand/rock collision points where |d_stream - d_rock| < 0.35 m along cliff ledges
    ledge_hits: list[tuple[float, float, float]] = []
    if len(rock_v) >= 6:
        candidates: list[tuple[float, float, float, float]] = []  # (gap, u_m, d_m, z_m)
        for sid, role, u_t, u_b, _hwt, _hwb, z_drop, d_off, _hdt, _hdb, c_amp, ph in core_specs:
            z_start_s = z_max_sheet - z_drop
            for v_probe in np.linspace(0.18, 0.78, 13):
                t_f = float(smoothstep(0.08, 0.90, np.array([v_probe]))[0])
                u_p = u_t + (u_b - u_t) * t_f + c_amp * math.sin(v_probe * 7.5 + ph) * t_f
                z_p = z_start_s - float(v_probe) * (z_start_s - z_min_sheet)
                d_p = _sample_sheet_d(u_p, float(v_probe)) + d_off
                mr = (np.abs(rock_z_arr - z_p) <= 1.2) & (np.abs(rock_u_arr - u_p) <= 1.2)
                if np.any(mr):
                    d_rk = float(np.percentile(rock_d_arr[mr], 90.0))
                    gap = abs(d_p - d_rk)
                    if gap < 0.35:
                        candidates.append((gap, u_p, max(d_p, d_rk) + 0.22, z_p))
        candidates.sort(key=lambda c: c[0])
        for _gap, u_p, d_p, z_p in candidates:
            if all(math.hypot(u_p - hu, z_p - hz) >= 2.8 for hu, _, hz in ledge_hits):
                ledge_hits.append((u_p, d_p, z_p))
                if len(ledge_hits) >= 4:
                    break
    # Fallback to steepest cliff-step points along core strands if collider has < 3 tight hits
    if len(ledge_hits) < 3:
        fallback_probes = [
            (u_left_c - 0.35 * scale_w, 0.34),
            (u_right_c + 0.15 * scale_w, 0.28),
            (u_left_c + 0.40 * scale_w, 0.62),
            (u_right_c - 0.25 * scale_w, 0.58),
        ]
        for u_p, v_p in fallback_probes:
            z_p = z_max_sheet - v_p * (z_max_sheet - z_min_sheet)
            d_p = _sample_sheet_d(u_p, v_p) + 0.22
            if all(math.hypot(u_p - hu, z_p - hz) >= 2.2 for hu, _, hz in ledge_hits):
                ledge_hits.append((u_p, d_p, z_p))
            if len(ledge_hits) >= 4:
                break

    emitters = []
    for k, u_n in enumerate(crest_us, 1):
        p = sheet_pt_local(u_n, 0.05, d_offset=0.20)
        p[2] -= 0.85
        emitters.append({
            "key": f"xardas-wfall-crest-{k}",
            "role": "crest",
            "pfx": "OWN_WFALL_CREST",
            "yaw_deg": 0.0,
            "local_blender_m": [round(float(x), 3) for x in p],
            "gothic_cm": local_to_gothic_cm(p, origin_m),
        })
    for k, (u_p, d_p, z_p) in enumerate(ledge_hits, 1):
        p = np.array([u_p * right_xy[0] + d_p * flow_xy[0],
                      u_p * right_xy[1] + d_p * flow_xy[1],
                      z_p], dtype=np.float32)
        emitters.append({
            "key": f"xardas-wfall-ledge-splash-{k}",
            "role": "ledge",
            "pfx": "OWN_WFALL_LEDGE_SPLASH",
            "yaw_deg": _yaw_deg_from_blender_xy(float(flow_xy[0]), float(flow_xy[1])),
            "local_blender_m": [round(float(x), 3) for x in p],
            "gothic_cm": local_to_gothic_cm(p, origin_m),
        })
        if k <= 2:
            p_sp = p + np.array([flow_xy[0] * 0.25, flow_xy[1] * 0.25, 0.10], dtype=np.float32)
            emitters.append({
                "key": f"xardas-wfall-ledge-spray-{k}",
                "role": "ledge",
                "pfx": "OWN_WFALL_SPRAY",
                "yaw_deg": 0.0,
                "local_blender_m": [round(float(x), 3) for x in p_sp],
                "gothic_cm": local_to_gothic_cm(p_sp, origin_m),
            })
    for k, u_n in enumerate(splash_us, 1):
        p = sheet_pt_local(u_n, 0.93, d_offset=0.72)
        p[2] = 0.44
        emitters.append({
            "key": f"xardas-wfall-splash-{k}",
            "role": "impact",
            "pfx": "OWN_WFALL_SPLASH",
            "yaw_deg": 0.0,
            "local_blender_m": [round(float(x), 3) for x in p],
            "gothic_cm": local_to_gothic_cm(p, origin_m),
        })
    for k, u_n in enumerate(spray_us, 1):
        p = sheet_pt_local(u_n, 0.95, d_offset=1.05)
        p[2] = 0.50
        emitters.append({
            "key": f"xardas-wfall-spray-{k}",
            "role": "impact",
            "pfx": "OWN_WFALL_SPRAY",
            "yaw_deg": 0.0,
            "local_blender_m": [round(float(x), 3) for x in p],
            "gothic_cm": local_to_gothic_cm(p, origin_m),
        })

    # Edge-shedding volumetric falling spray wisps tearing off the lower 60% outer flanks & front face
    # (RDR2 / Horizon technique: visibly expands fine-spray cone toward the ground & dissolves mesh contour!)
    wisp_specs = [
        (u_left_c - 1.95 * scale_w, 0.44, 0.25),
        (u_left_c - 2.35 * scale_w, 0.68, 0.45),
        (u_left_c + 0.15 * scale_w, 0.58, 0.82),
        (u_right_c + 1.85 * scale_w, 0.46, 0.25),
        (u_right_c + 2.25 * scale_w, 0.70, 0.45),
        (u_right_c - 0.10 * scale_w, 0.60, 0.80),
    ]
    for k, (u_w, v_w, d_off_w) in enumerate(wisp_specs, 1):
        z_w = z_max_sheet - v_w * (z_max_sheet - z_min_sheet)
        d_w = _sample_sheet_d(u_w, v_w) + d_off_w
        p_w = np.array([u_w * right_xy[0] + d_w * flow_xy[0],
                        u_w * right_xy[1] + d_w * flow_xy[1],
                        z_w], dtype=np.float32)
        emitters.append({
            "key": f"xardas-wfall-wisp-{k}",
            "role": "edge_wisp",
            "pfx": "OWN_WFALL_EDGE_WISP",
            "yaw_deg": _yaw_deg_from_blender_xy(float(flow_xy[0]), float(flow_xy[1])),
            "local_blender_m": [round(float(x), 3) for x in p_w],
            "gothic_cm": local_to_gothic_cm(p_w, origin_m),
        })

    # Low ground-hugging outward-fanning mist along the front arc of the plunge boil (z = 0.35..0.60 m)
    mist_arc_angles = [-42.0, -20.0, 0.0, 22.0, 44.0]
    mist_u_c = 0.5 * (u_left_c + u_right_c)
    mist_d_c = 0.5 * (_sample_sheet_d(u_left_c, 0.95) + _sample_sheet_d(u_right_c, 0.95))
    for k, deg in enumerate(mist_arc_angles, 1):
        rad = math.radians(deg)
        mist_dir = math.sin(rad) * right_xy + math.cos(rad) * flow_xy
        out_len = max(float(np.hypot(mist_dir[0], mist_dir[1])), 1e-6)
        vx_b, vy_b = float(mist_dir[0] / out_len), float(mist_dir[1] / out_len)
        u_m_pt = mist_u_c + math.sin(rad) * (3.6 * scale_w)
        d_m_pt = mist_d_c + 2.0 + math.cos(rad) * 1.4
        z_m_pt = 0.38 + 0.05 * (k % 3)  # strictly in [0.35..0.60] m
        p = np.array([u_m_pt * right_xy[0] + d_m_pt * flow_xy[0],
                      u_m_pt * right_xy[1] + d_m_pt * flow_xy[1],
                      z_m_pt], dtype=np.float32)
        emitters.append({
            "key": f"xardas-wfall-mist-{k}",
            "role": "mist",
            "pfx": "OWN_WFALL_MIST",
            "yaw_deg": _yaw_deg_from_blender_xy(vx_b, vy_b),
            "local_blender_m": [round(float(x), 3) for x in p],
            "gothic_cm": local_to_gothic_cm(p, origin_m),
        })

    # 9 localized per-pixel wet rock & shoreline zones (8..10 zones, strictly <= 12 within WetZones::MaxZones = 16)
    wet_zones = []
    # 2 crest gorge rock zones (tighter on left crest so sun-facing outer cliff triangle doesn't glare)
    for k, (u_ch, rad_cm, str_w) in enumerate(((u_left_c + 0.45 * scale_w, 210.0, 0.64), (u_right_c, 280.0, 0.82)), 1):
        d_c = _sample_sheet_d(u_ch, 0.06) - 0.85
        p_z = np.array([u_ch * right_xy[0] + d_c * flow_xy[0],
                        u_ch * right_xy[1] + d_c * flow_xy[1],
                        z_max_sheet - 1.6], dtype=np.float32)
        wet_zones.append({
            "name": f"xardas-crest-gorge-{k}",
            "center": local_to_gothic_cm(p_z, origin_m),
            "radius_cm": rad_cm,
            "half_height_cm": 310.0,
            "fade_cm": 190.0,
            "strength": str_w,
        })
    # 4 mid/lower cliff stream & ledge-impact wet zones
    for k, (u_p, d_p, z_p) in enumerate(ledge_hits[:4], 1):
        p_z = np.array([u_p * right_xy[0] + (d_p - 0.80) * flow_xy[0],
                        u_p * right_xy[1] + (d_p - 0.80) * flow_xy[1],
                        z_p], dtype=np.float32)
        wet_zones.append({
            "name": f"xardas-cliff-ledge-{k}",
            "center": local_to_gothic_cm(p_z, origin_m),
            "radius_cm": 360.0,
            "half_height_cm": 420.0,
            "fade_cm": 240.0,
            "strength": 0.92,
        })
    # 1 central cliff pillar damp runoff zone
    u_pil = 0.5 * (u_left_c + u_right_c)
    d_pil = _sample_sheet_d(u_pil, 0.55) - 0.75
    p_pil = np.array([u_pil * right_xy[0] + d_pil * flow_xy[0],
                      u_pil * right_xy[1] + d_pil * flow_xy[1],
                      0.45 * (z_min_sheet + z_max_sheet)], dtype=np.float32)
    wet_zones.append({
        "name": "xardas-central-pillar",
        "center": local_to_gothic_cm(p_pil, origin_m),
        "radius_cm": 340.0,
        "half_height_cm": round((0.45 * (z_max_sheet - z_min_sheet)) * 100.0, 1),
        "fade_cm": 240.0,
        "strength": 0.82,
    })
    # 2 plunge shoreline & flanking boulder spray-wetting zones
    p_bowl = np.array([bowl_cx, bowl_cy, 0.85], dtype=np.float32)
    wet_zones.append({
        "name": "xardas-plunge-shoreline",
        "center": local_to_gothic_cm(p_bowl, origin_m),
        "radius_cm": round((bowl_radius + 1.8) * 100.0, 1),
        "half_height_cm": 240.0,
        "fade_cm": 320.0,
        "strength": 0.86,
    })
    p_flank = np.array([(u_right_c + 1.8 * scale_w) * right_xy[0] + (_sample_sheet_d(u_right_c, 0.80) - 0.4) * flow_xy[0],
                        (u_right_c + 1.8 * scale_w) * right_xy[1] + (_sample_sheet_d(u_right_c, 0.80) - 0.4) * flow_xy[1],
                        3.2], dtype=np.float32)
    wet_zones.append({
        "name": "xardas-right-flank-spray",
        "center": local_to_gothic_cm(p_flank, origin_m),
        "radius_cm": 380.0,
        "half_height_cm": 480.0,
        "fade_cm": 260.0,
        "strength": 0.78,
    })

    # Side profile comparison curves (median d vs z for orig, sim, rock)
    z_bins = np.linspace(z_min_sheet, z_max_sheet, 48, dtype=np.float32)
    sim_prof_d = np.full(len(z_bins), np.nan, dtype=np.float32)
    orig_prof_d = np.full(len(z_bins), np.nan, dtype=np.float32)
    rock_prof_d = np.full(len(z_bins), np.nan, dtype=np.float32)
    u_mid_lo = u_min + 0.25 * (u_max - u_min)
    u_mid_hi = u_min + 0.75 * (u_max - u_min)
    rock_u_all = rock_v[:, 0] * right_xy[0] + rock_v[:, 1] * right_xy[1] if len(rock_v) else np.array([])
    rock_d_all = rock_v[:, 0] * flow_xy[0] + rock_v[:, 1] * flow_xy[1] if len(rock_v) else np.array([])
    rock_z_all = rock_v[:, 2] if len(rock_v) else np.array([])

    dz_half = 0.55 * (z_max_sheet - z_min_sheet) / len(z_bins)
    for k, zb in enumerate(z_bins):
        # Sim centerline envelope
        row_k = int(np.clip(round((z_max_sheet - zb) / (z_max_sheet - z_min_sheet) * (ny - 1)), 0, ny - 1))
        m_row = sheet_edge[row_k] > 0.2
        if np.any(m_row):
            sim_prof_d[k] = float(np.median(sheet_d[row_k, m_row]))
        mo = (np.abs(orig_z - zb) <= dz_half * 1.5)
        if np.any(mo):
            orig_prof_d[k] = float(np.median(orig_d[mo]))
        if len(rock_v):
            mr = (np.abs(rock_z_all - zb) <= dz_half * 1.5) & (rock_u_all >= u_mid_lo) & (rock_u_all <= u_mid_hi)
            if np.any(mr):
                rock_prof_d[k] = float(np.median(rock_d_all[mr]))

    # Subsample up to 4000 WW points for preview plot
    if len(ww_pts) > 4000:
        step = max(1, len(ww_pts) // 4000)
        ww_sample = ww_pts[::step]
        ww_sample_d = ww_sample[:, 0] * flow_xy[0] + ww_sample[:, 1] * flow_xy[1]
        ww_sample_z = ww_sample[:, 2]
    else:
        ww_sample_d = ww_pts[:, 0] * flow_xy[0] + ww_pts[:, 1] * flow_xy[1] if len(ww_pts) else np.array([], dtype=np.float32)
        ww_sample_z = ww_pts[:, 2] if len(ww_pts) else np.array([], dtype=np.float32)

    np.savez_compressed(
        out_dir / "baked_fields.npz",
        sheet_d=sheet_d.astype(np.float32),
        sheet_vu=sheet_vu_norm.astype(np.float32),
        sheet_vv=sheet_vv_norm.astype(np.float32),
        sheet_foam=sheet_foam.astype(np.float32),
        sheet_edge=sheet_edge.astype(np.float32),
        sheet_occ=sheet_occ.astype(np.float32),
        strand_vu=strand_vu.astype(np.float32),
        strand_vv=strand_vv.astype(np.float32),
        strand_foam=strand_foam.astype(np.float32),
        strand_edge=strand_edge.astype(np.float32),
        bowl_vu=bowl_vu_norm.astype(np.float32),
        bowl_vv=bowl_vv_norm.astype(np.float32),
        bowl_foam=bowl_foam.astype(np.float32),
        bowl_edge=bowl_edge.astype(np.float32),
        crown_foam=crown_foam.astype(np.float32),
        crown_edge=crown_edge.astype(np.float32),
        crown_z=crown_z.astype(np.float32),
        collar_foam=collar_foam.astype(np.float32),
        collar_edge=collar_edge.astype(np.float32),
        collar_vv=collar_vv.astype(np.float32),
        profile_z=z_bins,
        profile_sim_d=sim_prof_d,
        profile_orig_d=orig_prof_d,
        profile_rock_d=rock_prof_d,
        ww_sample_d=ww_sample_d.astype(np.float32),
        ww_sample_z=ww_sample_z.astype(np.float32),
    )

    np.savez_compressed(
        out_dir / "vat_frames.npz",
        vat_xyz_cm=vat_xyz_loop.astype(np.float32),
        vat_surge=vat_surge_loop.astype(np.float32),
        vat_scale_cm=np.array([vat_scale_cm], dtype=np.float32),
        vat_fps=np.array([vat_fps], dtype=np.float32),
    )

    # ------------------------------------------------------------------
    # Extract 3D ST-FLIP Velocity Field (Gothic world cm AABB + m/s vectors) for Jolt Physics (Block B)
    # ------------------------------------------------------------------
    p_dist_bowl = np.hypot(pool_pts[:, 0] - bowl_cx, pool_pts[:, 1] - bowl_cy)
    m_pool_vf = p_dist_bowl <= (bowl_radius + 1.5)
    vf_pts_b = np.concatenate([wf_pts, pool_pts[m_pool_vf]], axis=0) if np.any(m_pool_vf) else wf_pts
    vf_vel_b = np.concatenate([wf_vel, pool_vel[m_pool_vf]], axis=0) if np.any(m_pool_vf) else wf_vel
    # Convert local Blender meters -> world Gothic cm (export_site.py: gx=-bx*100, gy=bz*100, gz=-by*100)
    vf_gx = -(vf_pts_b[:, 0] + origin_m[0]) * 100.0
    vf_gy = (vf_pts_b[:, 2] + origin_m[2]) * 100.0
    vf_gz = -(vf_pts_b[:, 1] + origin_m[1]) * 100.0
    vf_vx = -vf_vel_b[:, 0]
    vf_vy = vf_vel_b[:, 2]
    vf_vz = -vf_vel_b[:, 1]

    vf_dims = (32, 32, 32)  # (nx, ny, nz)
    vf_nx, vf_ny, vf_nz = vf_dims
    vf_min_cm = np.array([
        float(np.percentile(vf_gx, 0.2)) - 150.0,
        float(np.min(vf_gy)) - 150.0,
        float(np.percentile(vf_gz, 0.2)) - 150.0,
    ], dtype=np.float32)
    vf_max_cm = np.array([
        float(np.percentile(vf_gx, 99.8)) + 150.0,
        float(np.max(vf_gy)) + 150.0,
        float(np.percentile(vf_gz, 99.8)) + 150.0,
    ], dtype=np.float32)
    vf_span = np.maximum(vf_max_cm - vf_min_cm, 100.0)

    ix_v = np.floor((vf_gx - vf_min_cm[0]) / vf_span[0] * vf_nx).astype(np.int32)
    iy_v = np.floor((vf_gy - vf_min_cm[1]) / vf_span[1] * vf_ny).astype(np.int32)
    iz_v = np.floor((vf_gz - vf_min_cm[2]) / vf_span[2] * vf_nz).astype(np.int32)
    in_v = (ix_v >= 0) & (ix_v < vf_nx) & (iy_v >= 0) & (iy_v < vf_ny) & (iz_v >= 0) & (iz_v < vf_nz)

    vf_cnt = np.zeros((vf_nz, vf_ny, vf_nx), dtype=np.float32)
    vf_sum = np.zeros((vf_nz, vf_ny, vf_nx, 3), dtype=np.float64)
    np.add.at(vf_cnt, (iz_v[in_v], iy_v[in_v], ix_v[in_v]), 1.0)
    np.add.at(vf_sum[:, :, :, 0], (iz_v[in_v], iy_v[in_v], ix_v[in_v]), vf_vx[in_v])
    np.add.at(vf_sum[:, :, :, 1], (iz_v[in_v], iy_v[in_v], ix_v[in_v]), vf_vy[in_v])
    np.add.at(vf_sum[:, :, :, 2], (iz_v[in_v], iy_v[in_v], ix_v[in_v]), vf_vz[in_v])

    vf_wt = smoothstep(0.0, max(2.0, 0.25 * total_liquid_frames), vf_cnt)
    vf_mean = np.where(vf_cnt[..., None] >= 1.0, vf_sum / np.maximum(vf_cnt[..., None], 1.0), 0.0).astype(np.float32)
    # Normalized weighted 3D Gaussian smoothing preserves peak currents without diluting sparse boundary cells
    wt_blur = gaussian_blur_3d(vf_wt, sigma=1.0)
    vf_grid = np.zeros((vf_nz, vf_ny, vf_nx, 3), dtype=np.float32)
    occ_mask = smoothstep(0.02, 0.30, wt_blur)
    for c_i in range(3):
        v_blur = gaussian_blur_3d(vf_mean[:, :, :, c_i] * vf_wt, sigma=1.0)
        vf_grid[:, :, :, c_i] = (v_blur / np.maximum(wt_blur, 1e-4)) * occ_mask

    # Taper outer 2 voxel cells smoothly to 0.0 so crossing the AABB boundary has zero step discontinuity
    def _edge_taper(n_cells: int) -> np.ndarray:
        t = np.linspace(0.0, 1.0, n_cells, dtype=np.float32)
        return (smoothstep(0.0, 2.5 / max(n_cells - 1, 1), t)
                * smoothstep(0.0, 2.5 / max(n_cells - 1, 1), 1.0 - t)).astype(np.float32)

    taper_3d = _edge_taper(vf_nz)[:, None, None] * _edge_taper(vf_ny)[None, :, None] * _edge_taper(vf_nx)[None, None, :]
    vf_grid *= taper_3d[..., None]
    vf_max_speed = float(max(math.ceil(float(np.max(np.abs(vf_grid))) * 10.0) / 10.0, 1.0))
    vf_spd_mag = np.linalg.norm(vf_grid, axis=-1)
    vf_nonzero = vf_spd_mag[vf_spd_mag > 0.1]
    vf_p95_speed = float(np.percentile(vf_nonzero, 95.0)) if len(vf_nonzero) else 0.0

    np.savez_compressed(
        out_dir / "water_velocity_field.npz",
        velocity_ms=vf_grid.astype(np.float32),
        min_cm=vf_min_cm.astype(np.float32),
        max_cm=vf_max_cm.astype(np.float32),
        dims=np.array(vf_dims, dtype=np.int32),
        max_speed_m_s=np.array([vf_max_speed], dtype=np.float32),
    )

    hotspots = {
        "site": {k: meta[k] for k in ("site_id", "box_gothic_m", "pool_material", "waterfall_material") if k in meta},
        "streams": sample_fps is not None,
        "frames_used": [selected[0][0], selected[-1][0]],
        "frame_count": len(selected),
        "stream_samples": int(len(wf_pts)),
        "pool_samples": int(len(pool_pts)),
        "whitewater_samples": int(len(ww_pts)),
        "origin_blender_m": origin_m,
        "flow_dir_blender_xy": [round(float(flow_xy[0]), 5), round(float(flow_xy[1]), 5)],
        "right_dir_blender_xy": [round(float(right_xy[0]), 5), round(float(right_xy[1]), 5)],
        "vat": {
            "frames": n_vat_frames,
            "fps": vat_fps,
            "scale_cm": round(vat_scale_cm, 1),
            "rms_disp_cm": round(vat_rms_cm, 2),
            "p95_disp_cm": round(vat_p95_cm, 2),
            "file": "vat_frames.npz",
        },
        "velocity_field": {
            "dims": list(vf_dims),
            "min_cm": [round(float(x), 1) for x in vf_min_cm],
            "max_cm": [round(float(x), 1) for x in vf_max_cm],
            "max_speed_m_s": round(vf_max_speed, 2),
            "p95_speed_m_s": round(vf_p95_speed, 2),
            "file": "water_velocity_field.npz",
        },
        "sheet_bounds": {
            "u_min_m": round(u_min, 3),
            "u_max_m": round(u_max, 3),
            "z_min_m": round(z_min_sheet, 3),
            "z_max_m": round(z_max_sheet, 3),
            "max_speed_m_s": round(max_sheet_speed, 2),
        },
        "bowl_bounds": {
            "center_local_xy_m": [round(bowl_cx, 3), round(bowl_cy, 3)],
            "center_world_xy_m": [round(bowl_cx + origin_m[0], 3), round(bowl_cy + origin_m[1], 3)],
            "radius_m": round(bowl_radius, 3),
            "max_speed_m_s": round(max_bowl_speed, 2),
        },
        "envelope_mesh": {
            "verts": len(verts_local_arr),
            "tris": len(faces),
            "local_obj": "envelope_sheet_local.obj",
            "world_obj": "envelope_sheet_world.obj",
        },
        "veil_mesh": {
            "verts": len(veil_local_arr),
            "tris": len(veil_faces),
            "local_obj": "envelope_veil_local.obj",
            "world_obj": "envelope_veil_world.obj",
        },
        "crown_mesh": {
            "verts": len(crown_vl_arr),
            "tris": len(crown_faces),
            "local_obj": "envelope_crown_local.obj",
            "world_obj": "envelope_crown_world.obj",
        },
        "crown_rock_mesh": {
            "verts": len(rock_teeth_vl_arr),
            "tris": len(rock_teeth_faces),
            "local_obj": "envelope_crown_rock_local.obj",
            "world_obj": "envelope_crown_rock_world.obj",
        },
        "trickle_mesh": {
            "verts": len(trickle_vl_arr),
            "tris": len(trickle_faces),
            "local_obj": "envelope_trickles_local.obj",
            "world_obj": "envelope_trickles_world.obj",
        },
        "collar_mesh": {
            "verts": len(collar_vl_arr),
            "tris": len(collar_faces),
            "local_obj": "envelope_collar_local.obj",
            "world_obj": "envelope_collar_world.obj",
        },
        "strands": strands_meta,
        "wet_zones": wet_zones,
        "emitters": emitters,
    }
    (out_dir / "hotspots.json").write_text(json.dumps(hotspots, indent=2) + "\n")
    print(f"[extract] Wrote baked_fields.npz + vat_frames.npz (scale={vat_scale_cm:.0f} cm, rms={vat_rms_cm:.1f} cm, p95={vat_p95_cm:.1f} cm), {len(strands_meta)} strands (core {len(faces)} tris, veil {len(veil_faces)} tris), crown ({len(crown_faces)} tris), collar ({len(collar_faces)} tris), trickles ({len(trickle_faces)} tris), {len(emitters)} emitters, {len(wet_zones)} wet zones")
    print(f"[extract] Sheet u=[{u_min:.2f}..{u_max:.2f}] m, z=[{z_min_sheet:.2f}..{z_max_sheet:.2f}] m, max_speed={max_sheet_speed:.2f} m/s")
    print(f"[extract] Bowl center_local=({bowl_cx:.2f}, {bowl_cy:.2f}), radius={bowl_radius:.2f} m, max_speed={max_bowl_speed:.2f} m/s")
    return 0


# ---------------------------------------------------------------------------
# Subcommand 2: PACK (baked_fields.npz -> DDS + materials.json + vobs.d + particles.d + preview)
# ---------------------------------------------------------------------------

def load_dds_tools():
    repo = Path(__file__).resolve().parents[3]
    sys.path.insert(0, str(repo / "character-tool" / "src"))
    from character_tool.body.dds import bc1, bc3, blocks, downsample, quantize, write_dds
    return bc1, bc3, blocks, downsample, quantize, write_dds


def write_dds_dxt5_linear(path: Path, rgba: np.ndarray) -> None:
    """Write a smooth 4-channel RGBA DXT5 mip chain WITHOUT cutout alpha hardening."""
    _, bc3, blocks, downsample, quantize, _ = load_dds_tools()
    size = rgba.shape[0]
    if rgba.shape != (size, size, 4) or (size & (size - 1)) != 0:
        raise ValueError(f"Expected square power-of-two RGBA image, got {rgba.shape}")
    levels = int(math.log2(size)) + 1
    header = [124, 0xA1007, size, size, (size // 4) ** 2 * 16, 0, levels]
    header += [0] * 11
    header += [32, 4, int.from_bytes(b"DXT5", "little"), 0, 0, 0, 0, 0]
    header += [0x401008, 0, 0, 0, 0]
    mip = np.clip(rgba, 0.0, 1.0).astype(np.float32)
    with path.open("wb") as f:
        f.write(b"DDS " + struct.pack("<31I", *header))
        for level in range(levels):
            f.write(bc3(blocks(quantize(mip))).tobytes())
            if level + 1 < levels:
                mip = downsample(mip)


def periodic_fbm(size: int, base_fx: int, base_fy: int, octaves: int, seed: int,
                 persistence: float = 0.55) -> np.ndarray:
    """100% tileable periodic 2D fBm via exact wrapped bilinear value noise."""
    rng = np.random.default_rng(seed)
    y_grid, x_grid = np.mgrid[:size, :size].astype(np.float32)
    u = x_grid / float(size)
    v = y_grid / float(size)
    acc = np.zeros((size, size), dtype=np.float32)
    amp = 1.0
    norm = 0.0
    for o in range(octaves):
        fx = base_fx * (1 << o)
        fy = base_fy * (1 << o)
        if fx >= size or fy >= size:
            break
        grid = rng.random((fy, fx), dtype=np.float32)
        gx = u * fx
        gy = v * fy
        x0 = np.floor(gx).astype(np.int32) % fx
        y0 = np.floor(gy).astype(np.int32) % fy
        x1 = (x0 + 1) % fx
        y1 = (y0 + 1) % fy
        tx = gx - np.floor(gx)
        ty = gy - np.floor(gy)
        # Quintic fade for C2 continuity
        sx = tx * tx * tx * (tx * (tx * 6.0 - 15.0) + 10.0)
        sy = ty * ty * ty * (ty * (ty * 6.0 - 15.0) + 10.0)
        v00 = grid[y0, x0]
        v10 = grid[y0, x1]
        v01 = grid[y1, x0]
        v11 = grid[y1, x1]
        val = (1.0 - sy) * ((1.0 - sx) * v00 + sx * v10) + sy * ((1.0 - sx) * v01 + sx * v11)
        acc += amp * val
        norm += amp
        amp *= persistence
    return (acc / max(norm, 1e-6)).astype(np.float32)


def periodic_voronoi_lace(size: int, n_cells: int, seed: int, ridge_width: float = 0.14,
                          warp_amp: float = 0.55) -> np.ndarray:
    """100% tileable domain-warped Worley/Voronoi foam lace (organic irregular bubble webs, zero geometric hexagons)."""
    rng = np.random.default_rng(seed)
    pts_x = (np.arange(n_cells, dtype=np.float32)[None, :] + 0.10 + 0.80 * rng.random((n_cells, n_cells)).astype(np.float32))
    pts_y = (np.arange(n_cells, dtype=np.float32)[:, None] + 0.10 + 0.80 * rng.random((n_cells, n_cells)).astype(np.float32))
    y_grid, x_grid = np.mgrid[:size, :size].astype(np.float32)
    gx = x_grid / float(size) * n_cells
    gy = y_grid / float(size) * n_cells
    if warp_amp > 0.0:
        wx = periodic_fbm(size, base_fx=max(4, n_cells // 2), base_fy=max(4, n_cells // 2), octaves=3, seed=seed + 101) - 0.5
        wy = periodic_fbm(size, base_fx=max(4, n_cells // 2), base_fy=max(4, n_cells // 2), octaves=3, seed=seed + 202) - 0.5
        gx = (gx + warp_amp * wx * 2.2) % float(n_cells)
        gy = (gy + warp_amp * wy * 2.2) % float(n_cells)
    cx = np.floor(gx).astype(np.int32)
    cy = np.floor(gy).astype(np.int32)

    d1 = np.full((size, size), 1e9, dtype=np.float32)
    d2 = np.full((size, size), 1e9, dtype=np.float32)
    for dy in (-1, 0, 1):
        ny = (cy + dy) % n_cells
        off_y = ((cy + dy) // n_cells) * n_cells
        for dx in (-1, 0, 1):
            nx = (cx + dx) % n_cells
            off_x = ((cx + dx) // n_cells) * n_cells
            px = pts_x[ny, nx] + off_x
            py = pts_y[ny, nx] + off_y
            dist = np.hypot(gx - px, gy - py)
            closer = dist < d1
            d2 = np.where(closer, d1, np.minimum(d2, dist))
            d1 = np.where(closer, dist, d1)

    edge = d2 - d1
    lace = np.exp(-((edge / max(ridge_width, 1e-4)) ** 1.5))
    return np.clip(lace, 0.0, 1.0).astype(np.float32)


def make_waterfall_detail_maps(size: int) -> tuple[np.ndarray, np.ndarray]:
    """Seamless tumbling teardrop water-packet normal (XYZ) and high-contrast frothy packet albedo (RGB)."""
    # 1. Multi-scale tumbling bulbous water packets (frothy rounded heads pointing +V downward + trailing aerated tails)
    #    100% periodic on [0, 1)^2 so zero tiling seam!
    y_g, x_g = np.mgrid[:size, :size].astype(np.float32)
    u = x_g / float(size)
    v = y_g / float(size)
    rng = np.random.default_rng(421)

    packets_hi = np.zeros((size, size), dtype=np.float32)
    packets_ht = np.zeros((size, size), dtype=np.float32)
    # Layer A (macro billows) + Layer B (mid tumbling lumps) + Layer C (fine frothy knots)
    layers = [
        (32, 0.068, 0.145, 0.95),
        (72, 0.038, 0.088, 0.72),
        (130, 0.022, 0.052, 0.48),
    ]
    for count, rx_base, ry_base, w_layer in layers:
        for _ in range(count):
            cu = float(rng.uniform(0.0, 1.0))
            cv = float(rng.uniform(0.0, 1.0))
            rx = rx_base * float(rng.uniform(0.75, 1.30))
            ry = ry_base * float(rng.uniform(0.75, 1.35))
            amp = w_layer * float(rng.uniform(0.65, 1.15))
            # Shortest periodic delta in [-0.5, 0.5]
            du = ((u - cu + 0.5) % 1.0) - 0.5
            dv = ((v - cv + 0.5) % 1.0) - 0.5
            # Teardrop shape: fat bulbous head at dv > 0 (leading downward edge), narrower aerated tail at dv < 0!
            taper = np.where(dv < 0.0, 1.0 - np.clip(-dv / (ry * 1.4), 0.0, 0.65), 1.0 + np.clip(dv / (ry * 1.2), 0.0, 0.25))
            rx_eff = np.maximum(rx * taper, 1e-4)
            # Asymmetric vertical falloff: sharp leading nose (+dv), long trailing wispy tail (-dv)
            vy_scale = np.where(dv >= 0.0, ry * 0.58, ry * 1.35)
            d2 = (du / rx_eff) ** 2 + (dv / vy_scale) ** 2
            lobe = np.exp(-d2 * 1.9) * amp
            # Frothy head highlight concentrated near leading downward nose
            head = np.exp(-((du / (rx * 0.9)) ** 2 + ((dv - ry * 0.14) / (ry * 0.36)) ** 2) * 2.2) * amp * 0.65
            packets_ht = np.maximum(packets_ht, lobe)
            packets_hi = np.clip(packets_hi + 0.58 * lobe + head, 0.0, 1.6)

    # 2. Modulate packets with anisotropic fluid ribbons & turbulent micro-breakup
    streaks_lo = periodic_fbm(size, base_fx=14, base_fy=4, octaves=4, seed=401)
    streaks_mid = periodic_fbm(size, base_fx=28, base_fy=8, octaves=4, seed=402)
    streaks_hi = periodic_fbm(size, base_fx=56, base_fy=16, octaves=3, seed=404)
    mist_grain = periodic_fbm(size, base_fx=32, base_fy=32, octaves=3, seed=405)

    p_norm = np.clip(packets_hi / max(float(np.percentile(packets_hi, 98.5)), 1e-4), 0.0, 1.0)
    h_norm = np.clip(packets_ht / max(float(np.percentile(packets_ht, 99.0)), 1e-4), 0.0, 1.0)

    height = 0.46 * h_norm + 0.26 * streaks_lo + 0.18 * streaks_mid + 0.06 * streaks_hi + 0.04 * mist_grain
    du = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * (size * 0.5)
    dv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * (size * 0.5)
    strength = 0.056
    normal = np.stack((-du * strength, -dv * strength, np.ones_like(height)), axis=2)
    normal /= np.maximum(np.linalg.norm(normal, axis=2, keepdims=True), 1e-8)

    # High-contrast frothy tumbling packets blended with rich continuous falling water ribbons
    ribbons = smoothstep(0.22, 0.76, 0.55 * streaks_lo + 0.30 * streaks_mid + 0.15 * streaks_hi)
    packet_froth = smoothstep(0.16, 0.80, p_norm * (0.68 + 0.52 * streaks_mid))
    fine = smoothstep(0.34, 0.78, mist_grain)
    foam = np.clip(0.32 + 0.44 * packet_froth + 0.30 * ribbons * (0.55 + 0.45 * p_norm) + 0.08 * fine, 0.0, 1.0)
    albedo = np.stack((foam * 0.93, foam * 0.97, foam * 1.00), axis=2).astype(np.float32)
    return albedo, normal.astype(np.float32)


def make_bowl_detail_maps(size: int) -> tuple[np.ndarray, np.ndarray]:
    """Seamless turbulent plunge-pool normal (XYZ) and crisp organic lacy foam web (RGB)."""
    ripples_lo = periodic_fbm(size, base_fx=10, base_fy=10, octaves=4, seed=501)
    ripples_hi = periodic_fbm(size, base_fx=26, base_fy=26, octaves=4, seed=502)
    height = 0.58 * ripples_lo + 0.42 * ripples_hi
    du = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * (size * 0.5)
    dv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * (size * 0.5)
    strength = 0.045
    normal = np.stack((-du * strength, -dv * strength, np.ones_like(height)), axis=2)
    normal /= np.maximum(np.linalg.norm(normal, axis=2, keepdims=True), 1e-8)

    # Crisp domain-warped cellular foam lace with open dark cells so turquoise water glows underneath
    lace_macro = periodic_voronoi_lace(size, n_cells=8, seed=511, ridge_width=0.13, warp_amp=0.85)
    lace_mid = periodic_voronoi_lace(size, n_cells=18, seed=512, ridge_width=0.16, warp_amp=0.75)
    fine_bubbles = periodic_voronoi_lace(size, n_cells=36, seed=513, ridge_width=0.20, warp_amp=0.60)
    patches = smoothstep(0.20, 0.76, periodic_fbm(size, base_fx=6, base_fy=6, octaves=4, seed=514))
    wisps = periodic_fbm(size, base_fx=16, base_fy=16, octaves=4, seed=515)
    r_ch = np.clip((0.55 * lace_macro + 0.45 * lace_mid) * (0.30 + 0.85 * patches) + 0.18 * wisps * patches, 0.0, 1.0)
    g_ch = np.clip(0.56 * fine_bubbles + 0.44 * wisps, 0.0, 1.0)
    b_ch = np.clip(0.70 * r_ch + 0.30 * g_ch, 0.0, 1.0)
    albedo = np.stack((r_ch, g_ch, b_ch), axis=2).astype(np.float32)
    return albedo, normal.astype(np.float32)


def make_mist_and_droplet_sprites(mist_size: int = 256, drop_size: int = 128) -> tuple[np.ndarray, np.ndarray]:
    """Pure white water-mist & spray-droplet RGBA sprites (no dark smoke smudge from stock LIGHTSMOKE)."""
    # 1. Soft wispy water-mist cloud
    noise = 0.60 * periodic_fbm(mist_size, base_fx=4, base_fy=4, octaves=4, seed=601) + \
            0.40 * periodic_fbm(mist_size, base_fx=10, base_fy=10, octaves=3, seed=602)
    noise = (noise - noise.min()) / max(float(noise.max() - noise.min()), 1e-6)
    yy, xx = np.mgrid[:mist_size, :mist_size].astype(np.float32)
    r = np.hypot((xx + 0.5) / mist_size * 2.0 - 1.0, (yy + 0.5) / mist_size * 2.0 - 1.0)
    win = np.clip((1.0 - r) / 0.78, 0.0, 1.0)
    win = win * win * (3.0 - 2.0 * win)
    mist_a = np.clip(win * (0.28 + 0.72 * noise), 0.0, 1.0).astype(np.float32)
    mist_rgba = np.dstack([np.ones((mist_size, mist_size, 3), dtype=np.float32), mist_a])

    # 2. Sparkling spray droplet cluster (sharp bright core + tiny satellite beads)
    rng = np.random.default_rng(605)
    yd, xd = np.mgrid[:drop_size, :drop_size].astype(np.float32)
    u = (xd + 0.5) / drop_size * 2.0 - 1.0
    v = (yd + 0.5) / drop_size * 2.0 - 1.0
    drop_a = np.exp(-((u / 0.28) ** 2 + (v / 0.55) ** 2) * 2.6).astype(np.float32)
    for _ in range(9):
        cx = float(rng.uniform(-0.55, 0.55))
        cy = float(rng.uniform(-0.65, 0.65))
        rx = float(rng.uniform(0.06, 0.14))
        ry = rx * float(rng.uniform(1.3, 2.2))
        drop_a = np.maximum(drop_a, 0.85 * np.exp(-(((u - cx) / rx) ** 2 + ((v - cy) / ry) ** 2) * 2.2))
    drop_a *= np.clip((1.0 - np.hypot(u, v)) / 0.25, 0.0, 1.0)
    drop_rgba = np.dstack([np.ones((drop_size, drop_size, 3), dtype=np.float32), np.clip(drop_a, 0.0, 1.0)])
    return mist_rgba.astype(np.float32), drop_rgba.astype(np.float32)


def make_wet_rock_maps(size: int = 512) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Natural stratified damp cliff rock matching Khorinis NW_MISC_CAVEWALL_02 (NO polygonal Voronoi tiles)."""
    strata = periodic_fbm(size, base_fx=4, base_fy=10, octaves=5, seed=701)
    crags = periodic_fbm(size, base_fx=12, base_fy=12, octaves=4, seed=702)
    grain = periodic_fbm(size, base_fx=32, base_fy=32, octaves=4, seed=703)
    runoff = periodic_fbm(size, base_fx=20, base_fy=4, octaves=3, seed=705)

    height = 0.50 * strata + 0.32 * crags + 0.18 * grain
    du = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * (size * 0.5)
    dv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * (size * 0.5)
    strength = 0.048
    normal = np.stack((-du * strength, -dv * strength, np.ones_like(height)), axis=2)
    normal /= np.maximum(np.linalg.norm(normal, axis=2, keepdims=True), 1e-8)

    # Warm-brown/grey damp cliff rock (~35% darker than dry Khorinis cavewall, subtle wet moss patches)
    moss = smoothstep(0.56, 0.82, periodic_fbm(size, base_fx=8, base_fy=8, octaves=4, seed=704)) * 0.40
    wet_film = smoothstep(0.35, 0.72, runoff)
    base_val = np.clip(0.15 + 0.14 * strata + 0.09 * crags + 0.05 * grain - 0.04 * wet_film, 0.06, 0.36)
    albedo = np.stack((
        base_val * (1.02 - 0.24 * moss),
        base_val * (0.96 + 0.10 * moss),
        base_val * (0.82 - 0.18 * moss),
    ), axis=2).astype(np.float32)

    ao = np.clip(0.55 + 0.45 * smoothstep(0.20, 0.75, 0.6 * strata + 0.4 * crags), 0.38, 1.0).astype(np.float32)
    # Realistic damp cliff sheen (roughness 0.24..0.46, glossy streaks along runoff, matte in moss)
    roughness = np.clip(0.34 - 0.12 * wet_film + 0.20 * moss + 0.08 * (1.0 - crags), 0.20, 0.62).astype(np.float32)
    metallic = np.zeros_like(ao)
    orm = np.stack((ao, roughness, metallic), axis=2).astype(np.float32)
    return np.clip(albedo, 0.0, 1.0), normal.astype(np.float32), orm


def check_staging_root(path: Path) -> Path:
    out = path.expanduser().resolve()
    live = (Path.home() / ".local/share/gothic-ai/content").resolve()
    if out.is_relative_to(live) or live.is_relative_to(out):
        raise ValueError(f"Refusing to write into live content root: {out}")
    return out


def render_preview(preview_path: Path, baked: dict[str, np.ndarray], hotspots: dict,
                   site_meta: dict, wfall_albedo: np.ndarray, wfall_normal: np.ndarray) -> None:
    from PIL import Image, ImageDraw

    W, H = 1560, 1020
    bg = (18, 22, 28)
    canvas = Image.new("RGB", (W, H), bg)
    draw = ImageDraw.Draw(canvas)

    def panel_box(col: int, row: int) -> tuple[int, int, int, int]:
        pw, ph = 490, 460
        x0 = 24 + col * (pw + 22)
        y0 = 42 + row * (ph + 36)
        draw.rectangle([x0 - 2, y0 - 2, x0 + pw + 2, y0 + ph + 2], outline=(70, 82, 98), width=2)
        return x0, y0, pw, ph

    def put_rgb(arr_f32: np.ndarray, box: tuple[int, int, int, int], title: str) -> None:
        x0, y0, pw, ph = box
        u8 = np.rint(np.clip(arr_f32, 0.0, 1.0) * 255.0).astype(np.uint8)
        im = Image.fromarray(u8, mode="RGB").resize((pw, ph), Image.Resampling.BILINEAR)
        canvas.paste(im, (x0, y0))
        draw.text((x0 + 4, y0 - 22), title, fill=(225, 232, 240))

    # Panel (0,0): Side Profile (D along flow vs Z height)
    x0, y0, pw, ph = panel_box(0, 0)
    draw.rectangle([x0, y0, x0 + pw, y0 + ph], fill=(14, 18, 24))
    draw.text((x0 + 4, y0 - 22), "1. Side Profile: Cliff (grey) vs Orig (red) vs ST-FLIP (cyan) + WW", fill=(225, 232, 240))

    pz = baked["profile_z"]
    psim = baked["profile_sim_d"]
    porig = baked["profile_orig_d"]
    prock = baked["profile_rock_d"]
    ww_d = baked["ww_sample_d"]
    ww_z = baked["ww_sample_z"]

    valid_ds = np.concatenate([
        psim[np.isfinite(psim)], porig[np.isfinite(porig)]
    ])
    d_lo = float(np.min(valid_ds)) - 3.0 if len(valid_ds) else -6.0
    d_hi = float(np.max(valid_ds)) + 5.5 if len(valid_ds) else 8.0
    z_lo, z_hi = float(pz.min()) - 1.5, float(pz.max()) + 1.5

    def to_px(d_val: float, z_val: float) -> tuple[int, int]:
        px = x0 + int((d_val - d_lo) / max(d_hi - d_lo, 1e-4) * (pw - 24)) + 12
        py = y0 + ph - 12 - int((z_val - z_lo) / max(z_hi - z_lo, 1e-4) * (ph - 24))
        return px, py

    # Pool level line Z=0
    _, py0 = to_px(d_lo, 0.0)
    draw.line([(x0 + 4, py0), (x0 + pw - 4, py0)], fill=(45, 110, 175), width=2)
    draw.text((x0 + 10, py0 - 14), "Plunge pool Z=0 m", fill=(90, 175, 240))

    # WW spray dots
    for dv, zv in zip(ww_d, ww_z):
        if d_lo <= dv <= d_hi and z_lo <= zv <= z_hi:
            px, py = to_px(float(dv), float(zv))
            draw.point((px, py), fill=(195, 225, 255))

    def draw_curve(d_arr: np.ndarray, color: tuple[int, int, int], width: int) -> None:
        pts = [to_px(float(dv), float(zv)) for dv, zv in zip(d_arr, pz) if np.isfinite(dv)]
        if len(pts) >= 2:
            draw.line(pts, fill=color, width=width)

    draw_curve(prock, (135, 130, 125), 3)
    draw_curve(porig, (235, 85, 80), 2)
    draw_curve(psim, (50, 235, 245), 4)
    draw.text((x0 + 10, y0 + 8), f"D=[{d_lo:.1f}..{d_hi:.1f}] m  Z=[{z_lo:.1f}..{z_hi:.1f}] m", fill=(180, 190, 200))

    # Panel (1,0): Sheet Flowmap RG + Velocity Quiver
    svu, svv = baked["sheet_vu"], baked["sheet_vv"]
    sedge = baked["sheet_edge"]
    flow_vis = np.stack((0.5 + 0.5 * svu, 0.5 + 0.5 * svv, 0.15 + 0.35 * sedge), axis=2)
    b10 = panel_box(1, 0)
    put_rgb(flow_vis, b10, f"2. Sheet Flowmap RG + Quiver (max {hotspots['sheet_bounds']['max_speed_m_s']} m/s)")
    x0, y0, pw, ph = b10
    ny, nx = svu.shape
    for gy in range(6, ny, max(1, ny // 14)):
        for gx in range(6, nx, max(1, nx // 14)):
            if sedge[gy, gx] < 0.15:
                continue
            cx = x0 + int((gx + 0.5) / nx * pw)
            cy = y0 + int((gy + 0.5) / ny * ph)
            dx = int(svu[gy, gx] * 22.0)
            dy = int(svv[gy, gx] * 22.0)
            draw.line([(cx, cy), (cx + dx, cy + dy)], fill=(255, 255, 255), width=2)
            draw.ellipse([cx - 2, cy - 2, cx + 2, cy + 2], fill=(255, 220, 80))

    # Panel (2,0): Sheet Foam (B) + Soft-Edge (A)
    sfoam = baked["sheet_foam"]
    fe_vis = np.stack((sfoam, 0.65 * sfoam + 0.35 * sedge, sedge), axis=2)
    put_rgb(fe_vis, panel_box(2, 0), "3. Sheet Whitewater Foam (white/yellow) + Soft-Edge Mask (blue)")

    # Panel (0,1): Radial Bowl Flowmap + Foam Ring + Impact Hotspots
    bvu, bvv, bfoam, bedge = baked["bowl_vu"], baked["bowl_vv"], baked["bowl_foam"], baked["bowl_edge"]
    bowl_vis = np.stack((
        np.clip(0.5 + 0.5 * bvu * 0.7 + 0.45 * bfoam, 0.0, 1.0),
        np.clip(0.5 + 0.5 * bvv * 0.7 + 0.45 * bfoam, 0.0, 1.0),
        np.clip(0.25 * bedge + 0.75 * bfoam, 0.0, 1.0),
    ), axis=2)
    b01 = panel_box(0, 1)
    put_rgb(bowl_vis, b01, f"4. Plunge Pool Bowl Flow + Foam Ring (R={hotspots['bowl_bounds']['radius_m']} m)")
    x0, y0, pw, ph = b01
    bn = bvu.shape[0]
    for gy in range(8, bn, max(1, bn // 12)):
        for gx in range(8, bn, max(1, bn // 12)):
            if bedge[gy, gx] < 0.15:
                continue
            cx = x0 + int((gx + 0.5) / bn * pw)
            cy = y0 + int((gy + 0.5) / bn * ph)
            dx = int(bvu[gy, gx] * 22.0)
            dy = int(bvv[gy, gx] * 22.0)
            draw.line([(cx, cy), (cx + dx, cy + dy)], fill=(255, 255, 255), width=2)
    # Draw impact & mist emitter markers in bowl coords
    bcx, bcy = hotspots["bowl_bounds"]["center_local_xy_m"]
    brad = hotspots["bowl_bounds"]["radius_m"]
    fxy = hotspots["flow_dir_blender_xy"]
    rxy = hotspots["right_dir_blender_xy"]
    for em in hotspots["emitters"]:
        if em["role"] in ("impact", "mist"):
            ex, ey = em["local_blender_m"][0] - bcx, em["local_blender_m"][1] - bcy
            eu = (ex * rxy[0] + ey * rxy[1] + brad) / (2.0 * brad)
            ev = (ex * fxy[0] + ey * fxy[1] + brad) / (2.0 * brad)
            if 0.0 <= eu <= 1.0 and 0.0 <= ev <= 1.0:
                px, py = x0 + int(eu * pw), y0 + int(ev * ph)
                col = (255, 80, 80) if em["role"] == "impact" else (80, 255, 160)
                draw.ellipse([px - 6, py - 6, px + 6, py + 6], fill=col, outline=(255, 255, 255), width=2)

    # Panel (1,1): Seamless Detail Maps (Left half Normal, Right half Albedo)
    half = wfall_albedo.shape[1] // 2
    norm_vis = np.clip(wfall_normal * 0.5 + 0.5, 0.0, 1.0)
    combo = np.concatenate([norm_vis[:, :half, :], wfall_albedo[:, half:, :]], axis=1)
    put_rgb(combo, panel_box(1, 1), "5. Seamless Waterfall Detail: Normal (left) | Foam Albedo (right)")

    # Panel (2,1): Quantitative Summary
    x0, y0, pw, ph = panel_box(2, 1)
    draw.rectangle([x0, y0, x0 + pw, y0 + ph], fill=(22, 27, 35))
    draw.text((x0 + 4, y0 - 22), "6. ST-FLIP Bake Summary (Xardas Tower Waterfall)", fill=(225, 232, 240))
    sb = hotspots["sheet_bounds"]
    bb = hotspots["bowl_bounds"]
    em_mesh = hotspots["envelope_mesh"]
    summary_lines = [
        f"World / Chunks:  {site_meta['world']} / {', '.join(site_meta['chunks'])}",
        f"Drop height:     {site_meta['drop_height_m']:.2f} m",
        f"ST-FLIP frames:  {hotspots['frames_used'][0]}..{hotspots['frames_used'][1]} ({hotspots['frame_count']} steady frames)",
        f"Stream samples:  {hotspots['stream_samples']:,}",
        f"WW samples:      {hotspots['whitewater_samples']:,}",
        "",
        f"Sheet width (U): {sb['u_max_m'] - sb['u_min_m']:.2f} m  [{sb['u_min_m']:.2f} .. {sb['u_max_m']:.2f}]",
        f"Sheet height:    {sb['z_max_m'] - sb['z_min_m']:.2f} m  [{sb['z_min_m']:.2f} .. {sb['z_max_m']:.2f}]",
        f"Peak flow speed: {sb['max_speed_m_s']:.2f} m/s",
        f"Envelope mesh:   {em_mesh['verts']} verts, {em_mesh['tris']} tris",
        "",
        f"Bowl radius:     {bb['radius_m']:.2f} m (max {bb['max_speed_m_s']:.2f} m/s)",
        f"Legacy decals:   {len(site_meta.get('legacy_decals', []))} removed via vobs.d",
        f"PFX emitters:    {len(hotspots['emitters'])} (crest / spray / mist)",
        "",
        "Emitters (Gothic cm):",
    ]
    for em in hotspots["emitters"]:
        g = em["gothic_cm"]
        summary_lines.append(f"  {em['key']}: [{g[0]:.0f}, {g[1]:.0f}, {g[2]:.0f}]")

    ty = y0 + 14
    for line in summary_lines:
        draw.text((x0 + 14, ty), line, fill=(215, 224, 234))
        ty += 19

    preview_path.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(preview_path)
    print(f"[pack] Wrote diagnostic preview: {preview_path}")


def cmd_pack(args: argparse.Namespace) -> int:
    site_dir = Path(args.site).expanduser().resolve()
    baked_dir = Path(args.baked).expanduser().resolve()
    out_root = check_staging_root(Path(args.out))

    site_meta = json.loads((site_dir / "site.json").read_text())
    hotspots = json.loads((baked_dir / "hotspots.json").read_text())
    baked = dict(np.load(baked_dir / "baked_fields.npz"))

    _, _, _, _, _, write_dds = load_dds_tools()

    tex_size = args.tex_size
    slug = site_meta.get("site_id", "xardas")
    if not re.fullmatch(r"[a-z][a-z0-9_]*", slug):
        raise ValueError("Invalid waterfall site_id")
    extra = slug != "xardas"
    if slug != hotspots.get("site", {}).get("site_id", "xardas"):
        raise ValueError("Waterfall site and baked data do not match")
    if extra and not hotspots.get("streams"):
        raise ValueError("Additional sites require stream data")
    mat_dir = out_root / "materials" / f"{slug}-waterfall"
    mat_dir.mkdir(parents=True, exist_ok=True)

    bowl_vu_u = resize_bilinear(baked["bowl_vu"], tex_size, tex_size)
    bowl_vv_u = resize_bilinear(baked["bowl_vv"], tex_size, tex_size)
    bowl_rgba = np.stack((
        0.5 + 0.5 * bowl_vu_u,
        0.5 + 0.5 * bowl_vv_u,
        resize_bilinear(baked["bowl_foam"], tex_size, tex_size),
        resize_bilinear(baked["bowl_edge"], tex_size, tex_size),
    ), axis=2)
    write_dds_dxt5_linear(mat_dir / "bowl_flow.dds", bowl_rgba)

    bowl_albedo, bowl_normal = make_bowl_detail_maps(tex_size)
    write_dds(mat_dir / "bowl_albedo.dds", bowl_albedo)
    write_dds(mat_dir / "bowl_normal.dds", bowl_normal, normal=True)
    mat_index_path = out_root / "materials" / "materials.json"
    mat_index = json.loads(mat_index_path.read_text()) if mat_index_path.exists() else {}
    bowl_entry = {
        "albedo": f"{slug}-waterfall/bowl_albedo.dds",
        "normal": f"{slug}-waterfall/bowl_normal.dds",
        "water": {
            "kind": "lake",
            "flow": f"{slug}-waterfall/bowl_flow.dds",
            "flow_speed": 0.92,
            "flow_distort": 1.10,
            "detail_uv_scale": 8.5,
            "wave_scale": 0.50,
            "foam_strength": 1.18,
            "roughness": 0.12,
            "indoor_sky_vis": 1.0,
            "absorption": [4.2, 1.8, 1.0],
            "absorption_depth_cm": 4200.0,
            "boil_height_cm": 68.0,
            "foam_scatter": 0.80,
        },
    }
    has_surface = False
    if hotspots.get("streams"):
        stream_path = out_root / "worlds" / site_meta["world"] / "waterfall-streams.json"
        bowl_entry["water"]["boil_height_cm"] = 0.0
        if extra:
            stream_path = stream_path.parent / "waterfall-streams.d" / f"{slug}.json"
        stream_path.parent.mkdir(parents=True, exist_ok=True)
        metadata = json.loads((baked_dir / "streams.json").read_text())
        # Preserve the original profiler slots and packet phases across renames.
        seed = 2166136261
        for byte in slug.encode("ascii"):
            seed = ((seed ^ byte) * 16777619) & 0xffffffff
        metadata["site_order"] = {"xardas": "0", "greg": "1"}.get(slug, "2:" + slug)
        metadata["seed_base"] = {"xardas": 0, "greg": 41}.get(slug, seed % 1000000)
        stream_path.write_text(json.dumps(metadata, separators=(",", ":")))
        stream_path.with_suffix(".flow").write_bytes((baked_dir / "streams.flow").read_bytes())
        has_surface = "surface" in metadata
        if has_surface:
            # The runtime now emits foam at each landing. Keep the time-averaged
            # bowl map as residual aeration, without a second white core.
            bowl_entry["water"]["foam_strength"] = 0.24
        for part in ("spray", "surface"):
            if part in metadata:
                shutil.copyfile(baked_dir / f"streams.{part}", stream_path.with_suffix(f".{part}"))
    mat_index[f"OWN_WFALL_{slug.upper()}_BOWL.TGA"] = bowl_entry
    if extra:
        if args.preview or args.atlases:
            raise ValueError("Legacy sheet previews and atlases require the original site")
        mat_index_path.write_text(json.dumps(mat_index, indent=2) + "\n")
        pack_world(site_meta, hotspots, baked_dir, out_root, slug, has_surface)
        return 0

    # 1. Upsample & pack centered single-strand sheet flowmap (512x512 DXT5 linear RGBA)
    #    Because mainWaterfall samples textureOrm at (localU, uv.y) per strand (localU=0.5 is strand centerline),
    #    wfall_flow.dds MUST encode a centered single-strand profile (high core at localU~0.5, tapering at 0/1).
    s_vu = baked["strand_vu"] if "strand_vu" in baked else baked["sheet_vu"]
    s_vv = baked["strand_vv"] if "strand_vv" in baked else baked["sheet_vv"]
    s_fm = baked["strand_foam"] if "strand_foam" in baked else baked["sheet_foam"]
    s_ed = baked["strand_edge"] if "strand_edge" in baked else baked["sheet_edge"]
    sheet_rgba = np.stack((
        0.5 + 0.5 * resize_bilinear(s_vu, tex_size, tex_size),
        0.5 + 0.5 * resize_bilinear(s_vv, tex_size, tex_size),
        resize_bilinear(s_fm, tex_size, tex_size),
        resize_bilinear(s_ed, tex_size, tex_size),
    ), axis=2)
    write_dds_dxt5_linear(mat_dir / "wfall_flow.dds", sheet_rgba)

    # 2. Upsample & pack plunge-pool bowl flowmap, crown flowmap, and 3D splash-collar flowmap
    crown_foam_src = baked["crown_foam"] if "crown_foam" in baked else baked["bowl_foam"]
    crown_edge_src = baked["crown_edge"] if "crown_edge" in baked else baked["bowl_edge"]
    crown_rgba = np.stack((
        np.full((tex_size, tex_size), 0.5, dtype=np.float32),
        np.full((tex_size, tex_size), 0.92, dtype=np.float32),
        resize_bilinear(crown_foam_src, tex_size, tex_size),
        resize_bilinear(crown_edge_src, tex_size, tex_size),
    ), axis=2)
    write_dds_dxt5_linear(mat_dir / "crown_flow.dds", crown_rgba)

    collar_foam_src = baked["collar_foam"] if "collar_foam" in baked else crown_foam_src
    collar_edge_src = baked["collar_edge"] if "collar_edge" in baked else crown_edge_src
    collar_vv_src = baked["collar_vv"] if "collar_vv" in baked else np.full((64, 64), 0.92, dtype=np.float32)
    collar_rgba = np.stack((
        np.full((tex_size, tex_size), 0.5, dtype=np.float32),
        resize_bilinear(collar_vv_src, tex_size, tex_size),
        resize_bilinear(collar_foam_src, tex_size, tex_size),
        resize_bilinear(collar_edge_src, tex_size, tex_size),
    ), axis=2)
    write_dds_dxt5_linear(mat_dir / "collar_flow.dds", collar_rgba)

    # 3. Bowl detail maps + droplet sprite + wet cliff rock PBR.
    # CRITICAL (R2/R3): Preserve M2's 5 Cycles OptiX .dds textures (wfall_albedo, wfall_normal,
    # wfall_mist_fb, wfall_splash_fb, wfall_cascade_fb) — NEVER overwrite them with NumPy maps!
    mist_rgba, drop_rgba = make_mist_and_droplet_sprites(min(256, tex_size), min(128, tex_size))
    wet_albedo, wet_normal, wet_orm = make_wet_rock_maps(tex_size)

    write_dds_dxt5_linear(mat_dir / "wfall_mist.dds", mist_rgba)
    write_dds_dxt5_linear(mat_dir / "wfall_droplet.dds", drop_rgba)
    write_dds(mat_dir / "wetrock_albedo.dds", wet_albedo)
    write_dds(mat_dir / "wetrock_normal.dds", wet_normal, normal=True)
    write_dds(mat_dir / "wetrock_orm.dds", wet_orm)

    wfall_albedo_path = mat_dir / "wfall_albedo.dds"
    wfall_normal_path = mat_dir / "wfall_normal.dds"
    if not wfall_albedo_path.is_file() or not wfall_normal_path.is_file():
        if not args.allow_synthetic_sheet:
            raise FileNotFoundError(
                f"Missing Cycles OptiX wfall_albedo.dds / wfall_normal.dds in {mat_dir}. "
                "Run stflip_cycles_render.py pack-dds first (or pass --allow-synthetic-sheet in unit tests)."
            )
        wfall_albedo, wfall_normal = make_waterfall_detail_maps(tex_size)
        write_dds_dxt5_linear(wfall_albedo_path, np.dstack([wfall_albedo, np.ones((tex_size, tex_size, 1), dtype=np.float32)]))
        write_dds(wfall_normal_path, wfall_normal, normal=True)
    else:
        print(f"[pack] Preserving existing Cycles OptiX sheet textures in {mat_dir}")
        wfall_albedo = np.ones((tex_size, tex_size, 3), dtype=np.float32) * 0.85
        wfall_normal = np.dstack([
            np.zeros((tex_size, tex_size), dtype=np.float32),
            np.zeros((tex_size, tex_size), dtype=np.float32),
            np.ones((tex_size, tex_size), dtype=np.float32),
        ])

    # 3b. 64-frame (8x8) ST-FLIP + Cycles OptiX flipbooks (preserve existing .dds if present; NO cascade_fb!)
    stale_cascade = mat_dir / "wfall_cascade_fb.dds"
    if stale_cascade.exists():
        stale_cascade.unlink()
    has_splash_fb = (mat_dir / "wfall_splash_fb.dds").is_file()
    has_mist_fb = (mat_dir / "wfall_mist_fb.dds").is_file()
    has_wisp_fb = (mat_dir / "wfall_wisp_fb.dds").is_file()
    if args.atlases:
        from PIL import Image
        atl_dir = Path(args.atlases).expanduser().resolve()
        for png_name, dds_name, flag_name in (
            ("wfall_splash_fb.png", "wfall_splash_fb.dds", "splash"),
            ("wfall_mist_fb.png", "wfall_mist_fb.dds", "mist"),
        ):
            src_png = atl_dir / png_name
            dst_dds = mat_dir / dds_name
            if src_png.is_file() and not dst_dds.is_file():
                arr = np.asarray(Image.open(src_png).convert("RGBA"), dtype=np.float32) / 255.0
                write_dds_dxt5_linear(dst_dds, arr)
                if flag_name == "splash":
                    has_splash_fb = True
                elif flag_name == "mist":
                    has_mist_fb = True

    # 3c. Pack 64-frame (8x8) seamless 3D ST-FLIP VAT into lossless 512x512 RGBA16 PNG (wfall_vat.png)
    has_vat = False
    vat_scale_cm = 0.0
    vat_fps = 24.0
    vat_npz_path = baked_dir / "vat_frames.npz"
    if vat_npz_path.is_file():
        vat_data = np.load(vat_npz_path)
        v_xyz = vat_data["vat_xyz_cm"].astype(np.float32)  # [64, 2, 64, 32, 3]
        v_srg = vat_data["vat_surge"].astype(np.float32)   # [64, 2, 64, 32]
        vat_scale_cm = float(vat_data["vat_scale_cm"][0])
        vat_fps = float(vat_data["vat_fps"][0])
        atlas = np.zeros((512, 512, 4), dtype=np.uint16)
        inv_s = 0.5 / max(vat_scale_cm, 1.0)
        for f_idx in range(64):
            r_cell = f_idx // 8
            c_cell = f_idx % 8
            y0 = r_cell * 64
            x0 = c_cell * 64
            for s_idx in range(2):
                xs = x0 + s_idx * 32
                enc_xyz = np.clip(v_xyz[f_idx, s_idx] * inv_s + 0.5, 0.0, 1.0)
                enc_a = np.clip(v_srg[f_idx, s_idx], 0.0, 1.0)
                atlas[y0:y0 + 64, xs:xs + 32, 0:3] = np.rint(enc_xyz * 65535.0).astype(np.uint16)
                atlas[y0:y0 + 64, xs:xs + 32, 3] = np.rint(enc_a * 65535.0).astype(np.uint16)
        write_png_rgba16(mat_dir / "wfall_vat.png", atlas)
        has_vat = True
        print(f"[pack] Packed 512x512 RGBA16 lossless VAT: wfall_vat.png (scale={vat_scale_cm:.1f} cm, fps={vat_fps:.1f})")
        if args.preview:
            from PIL import Image, ImageDraw
            prev_vat = Path(args.preview).expanduser().resolve().with_name("wfall_vat_preview.png")
            vis = np.zeros((512, 512, 3), dtype=np.uint8)
            # Visualize RGB displacement centered at 128 (amplified 2.5x for visual clarity) + surge tint
            f_rgb = (atlas[:, :, 0:3].astype(np.float32) / 65535.0 - 0.5) * 2.5 + 0.5
            vis[:, :, :] = np.rint(np.clip(f_rgb, 0.0, 1.0) * 255.0).astype(np.uint8)
            im_v = Image.fromarray(vis, mode="RGB")
            dr_v = ImageDraw.Draw(im_v)
            for gi in range(1, 8):
                dr_v.line([(gi * 64, 0), (gi * 64, 511)], fill=(45, 55, 70), width=1)
                dr_v.line([(0, gi * 64), (511, gi * 64)], fill=(45, 55, 70), width=1)
            prev_vat.parent.mkdir(parents=True, exist_ok=True)
            im_v.save(prev_vat)
            print(f"[pack] Wrote VAT preview: {prev_vat}")

    # 4. Write materials/materials.json (preserve unrelated keys if present, drop stale OWN_WFALL_CASCADE_FB.TGA)
    mat_index.pop("OWN_WFALL_CASCADE_FB.TGA", None)
    wfall_entry = {
        "albedo": "xardas-waterfall/wfall_albedo.dds",
        "normal": "xardas-waterfall/wfall_normal.dds",
        "water": {
            "kind": "waterfall",
            "flow": "xardas-waterfall/wfall_flow.dds",
            "flow_speed": 1.65,
            "flow_distort": 2.65,
            "detail_uv_scale": 1.45,
            "soft_edge_cm": 130.0,
            "wave_scale": 0.55 if has_vat else 0.90,
            "foam_strength": 1.22,
            "roughness": 0.34,
            "indoor_sky_vis": 1.0,
            "refraction": 0.04,
            "opacity": 0.94,
            "curl_warp": 0.24,
        },
    }
    veil_entry = {
        "albedo": "xardas-waterfall/wfall_albedo.dds",
        "normal": "xardas-waterfall/wfall_normal.dds",
        "water": {
            "kind": "waterfall",
            "flow": "xardas-waterfall/wfall_flow.dds",
            "flow_speed": 1.85,
            "flow_distort": 2.95,
            "detail_uv_scale": 1.75,
            "soft_edge_cm": 150.0,
            "wave_scale": 0.65 if has_vat else 1.10,
            "foam_strength": 1.25,
            "roughness": 0.38,
            "indoor_sky_vis": 1.0,
            "refraction": 0.02,
            "opacity": 0.22 if has_vat else 0.38,
            "curl_warp": 0.30,
        },
    }
    if has_vat:
        wfall_entry["water"]["vat"] = "xardas-waterfall/wfall_vat.png"
        wfall_entry["water"]["vat_scale_cm"] = round(vat_scale_cm, 1)
        wfall_entry["water"]["vat_fps"] = round(vat_fps, 1)
        veil_entry["water"]["vat"] = "xardas-waterfall/wfall_vat.png"
        # Exact same VAT vector as core so veil maintains positive clearance everywhere (zero interpenetration!)
        veil_entry["water"]["vat_scale_cm"] = round(vat_scale_cm, 1)
        veil_entry["water"]["vat_fps"] = round(vat_fps, 1)
    crown_entry = {
        "albedo": "xardas-waterfall/wfall_albedo.dds",
        "normal": "xardas-waterfall/wfall_normal.dds",
        "water": {
            "kind": "waterfall",
            "flow": "xardas-waterfall/crown_flow.dds",
            "flow_speed": 1.35,
            "flow_distort": 1.45,
            "detail_uv_scale": 2.0,
            "soft_edge_cm": 85.0,
            "wave_scale": 0.35,
            "foam_strength": 0.62,
            "roughness": 0.30,
            "indoor_sky_vis": 0.72,
            "refraction": 0.06,
            "opacity": 0.56,
            "curl_warp": 0.18,
        },
    }
    trickle_entry = {
        "albedo": "xardas-waterfall/wfall_albedo.dds",
        "normal": "xardas-waterfall/wfall_normal.dds",
        "water": {
            "kind": "waterfall",
            "flow": "xardas-waterfall/wfall_flow.dds",
            "flow_speed": 1.40,
            "flow_distort": 1.80,
            "detail_uv_scale": 2.2,
            "soft_edge_cm": 45.0,
            "wave_scale": 0.22,
            "foam_strength": 0.45,
            "roughness": 0.24,
            "indoor_sky_vis": 0.85,
            "refraction": 0.06,
            "opacity": 0.18,
            "curl_warp": 0.16,
        },
    }
    collar_entry = {
        "albedo": "xardas-waterfall/wfall_albedo.dds",
        "normal": "xardas-waterfall/wfall_normal.dds",
        "water": {
            "kind": "waterfall",
            "flow": "xardas-waterfall/collar_flow.dds",
            "flow_speed": 1.65,
            "flow_distort": 1.50,
            "detail_uv_scale": 3.25,
            "soft_edge_cm": 135.0,
            "wave_scale": 0.45,
            "foam_strength": 1.22,
            "roughness": 0.32,
            "indoor_sky_vis": 1.0,
            "refraction": 0.04,
            "opacity": 0.34,
            "curl_warp": 0.22,
        },
    }
    # Primary ST-FLIP strands + veil + stepped crest + rock trickles + 3D splash collar + bowl + wet rock + PFX
    if hotspots.get("streams"):
        # Retain the crest and rock trickles, replace both overlapping shells.
        for entry in (wfall_entry, veil_entry, collar_entry):
            entry["water"]["opacity"] = 0.0
    mat_index["OWN_WFALL_XARDAS_01.TGA"] = wfall_entry
    mat_index["OWN_WFALL_XARDAS_VEIL.TGA"] = veil_entry
    mat_index["OWN_WFALL_XARDAS_CROWN.TGA"] = crown_entry
    mat_index["OWN_WFALL_XARDAS_TRICKLE.TGA"] = trickle_entry
    mat_index["OWN_WFALL_XARDAS_COLLAR.TGA"] = collar_entry
    mat_index["OWN_WFALL_WETROCK_01.TGA"] = {
        "albedo": "xardas-waterfall/wetrock_albedo.dds",
        "normal": "xardas-waterfall/wetrock_normal.dds",
        "orm": "xardas-waterfall/wetrock_orm.dds",
        "scale": 1.0,
    }
    mat_index["OWN_WFALL_MIST.TGA"] = {"albedo": "xardas-waterfall/wfall_mist.dds"}
    mat_index["OWN_WFALL_DROPLET.TGA"] = {"albedo": "xardas-waterfall/wfall_droplet.dds"}
    if has_splash_fb:
        sp_entry = {"albedo": "xardas-waterfall/wfall_splash_fb.dds"}
        if (mat_dir / "wfall_splash_6way_pos.dds").is_file() and (mat_dir / "wfall_splash_6way_neg.dds").is_file():
            sp_entry["normal"] = "xardas-waterfall/wfall_splash_6way_pos.dds"
            sp_entry["orm"] = "xardas-waterfall/wfall_splash_6way_neg.dds"
        mat_index["OWN_WFALL_SPLASH_FB.TGA"] = sp_entry
    if has_mist_fb:
        ms_entry = {"albedo": "xardas-waterfall/wfall_mist_fb.dds"}
        if (mat_dir / "wfall_mist_6way_pos.dds").is_file() and (mat_dir / "wfall_mist_6way_neg.dds").is_file():
            ms_entry["normal"] = "xardas-waterfall/wfall_mist_6way_pos.dds"
            ms_entry["orm"] = "xardas-waterfall/wfall_mist_6way_neg.dds"
        mat_index["OWN_WFALL_MIST_FB.TGA"] = ms_entry
    if has_wisp_fb:
        ws_entry = {"albedo": "xardas-waterfall/wfall_wisp_fb.dds"}
        if (mat_dir / "wfall_wisp_6way_pos.dds").is_file() and (mat_dir / "wfall_wisp_6way_neg.dds").is_file():
            ws_entry["normal"] = "xardas-waterfall/wfall_wisp_6way_pos.dds"
            ws_entry["orm"] = "xardas-waterfall/wfall_wisp_6way_neg.dds"
        mat_index["OWN_WFALL_WISP_FB.TGA"] = ws_entry
    # Also map legacy OWODWFALL_WATERFALL_01.TGA as a graceful fallback before world mesh swap
    mat_index["OWODWFALL_WATERFALL_01.TGA"] = {
        "albedo": "xardas-waterfall/wfall_albedo.dds",
        "normal": "xardas-waterfall/wfall_normal.dds",
        "water": {
            "kind": "waterfall",
            "flow_speed": 0.0,
            "flow_distort": 0.0,
            "detail_uv_scale": 2.0,
            "soft_edge_cm": 45.0,
            "wave_scale": 0.0,
            "foam_strength": 0.90,
            "roughness": 0.22,
            "refraction": 0.06,
            "opacity": 0.85,
        },
    }
    mat_index_path.write_text(json.dumps(mat_index, indent=2) + "\n")

    # 5. Write particles.d/waterfalls.json (crest, ledge splash, plunge splash, ballistic droplets, low outward mist)
    #    ZERO OWN_WFALL_CASCADE ("confetti")!
    pfx_dir = out_root / "particles.d"
    pfx_dir.mkdir(parents=True, exist_ok=True)
    mist_tex = "OWN_WFALL_MIST_FB.TGA" if has_mist_fb else "OWN_WFALL_MIST.TGA"
    splash_tex = "OWN_WFALL_SPLASH_FB.TGA" if has_splash_fb else "OWN_WFALL_MIST.TGA"
    wisp_tex = "OWN_WFALL_WISP_FB.TGA" if has_wisp_fb else mist_tex

    crest_fx: dict = {
        "name": "OWN_WFALL_CREST",
        "base": "LIGHTSMOKE",
        "softDepth": 90.0,
        "curl": {"strength": 0.34, "frequency": 0.4, "speed": 0.3},
        "drag": 0.55,
        "set": {
            "visName_S": mist_tex,
            "visTexAniFPS": 0.0,
            "visTexAniIsLooping": 0,
            "visAlphaFunc_S": "BLEND",
            "visTexColorStart_S": "238 244 250",
            "visTexColorEnd_S": "228 236 242",
            "visAlphaStart": 42.0,
            "visAlphaEnd": 0.0,
            "visSizeStart_S": "95 95",
            "visSizeEndScale": 1.45,
            "lspPartAvg": 1150.0,
            "lspPartVar": 240.0,
            "ppsValue": 4.5,
            "ppsIsLooping": 1,
            "ppsIsSmooth": 1,
            "ppsFPS": 0.4,
            "ppsScaleKeys_S": "0.8 1.2 1.0 0.7 1.3 1.0",
            "shpType_S": "CIRCLE",
            "shpIsVolume": 1,
            "shpDim_S": "110 20 75",
            "dirMode_S": "DIR",
            "dirAngleElev": -35.0,
            "dirAngleElevVar": 18.0,
            "dirAngleHead": 0.0,
            "dirAngleHeadVar": 179.0,
            "velAvg": 0.05,
            "velVar": 0.02,
            "flyGravity_S": "0 -0.00035 0",
        },
    }
    if has_mist_fb:
        crest_fx["flipbook"] = {"cols": 8, "rows": 8, "frames": 64, "fps": 14.0, "once": False}

    ledge_splash_fx: dict = {
        "name": "OWN_WFALL_LEDGE_SPLASH",
        "base": "LIGHTSMOKE",
        "softDepth": 30.0,
        "curl": {"strength": 0.30, "frequency": 0.5, "speed": 0.35},
        "drag": 0.70,
        "set": {
            "visName_S": mist_tex,
            "visOrientation_S": "NONE",
            "visTexAniFPS": 0.0,
            "visTexAniIsLooping": 0,
            "visAlphaFunc_S": "BLEND",
            "visTexColorStart_S": "242 248 254",
            "visTexColorEnd_S": "230 240 248",
            "visAlphaStart": 36.0,
            "visAlphaEnd": 0.0,
            "visSizeStart_S": "92 92",
            "visSizeEndScale": 1.48,
            "lspPartAvg": 1100.0,
            "lspPartVar": 260.0,
            "ppsValue": 3.5,
            "ppsIsLooping": 1,
            "ppsIsSmooth": 1,
            "ppsFPS": 0.5,
            "ppsScaleKeys_S": "0.85 1.15 1.0 0.9 1.2",
            "shpType_S": "CIRCLE",
            "shpIsVolume": 1,
            "shpDim_S": "70 20 60",
            "dirMode_S": "DIR",
            "dirFOR_S": "OBJECT",
            "dirAngleElev": 22.0,
            "dirAngleElevVar": 22.0,
            "dirAngleHead": 0.0,
            "dirAngleHeadVar": 48.0,
            "velAvg": 0.14,
            "velVar": 0.05,
            "flyGravity_S": "0 -0.00028 0",
        },
    }
    if has_mist_fb:
        ledge_splash_fx["flipbook"] = {"cols": 8, "rows": 8, "frames": 64, "fps": 16.0, "once": False}

    splash_fx: dict = {
        "name": "OWN_WFALL_SPLASH",
        "base": "LIGHTSMOKE",
        "softDepth": 30.0,
        "drag": 0.80,
        "set": {
            "visName_S": splash_tex,
            "visOrientation_S": "NONE",
            "visTexAniFPS": 0.0,
            "visTexAniIsLooping": 0,
            "visAlphaFunc_S": "BLEND",
            "visTexColorStart_S": "244 250 255",
            "visTexColorEnd_S": "232 240 248",
            "visAlphaStart": 128.0,
            "visAlphaEnd": 0.0,
            "visSizeStart_S": "122 122",
            "visSizeEndScale": 1.58,
            "lspPartAvg": 880.0,
            "lspPartVar": 220.0,
            "ppsValue": 11.5,
            "ppsIsLooping": 1,
            "ppsIsSmooth": 1,
            "ppsFPS": 0.5,
            "ppsScaleKeys_S": "0.85 1.15 1.0 0.9 1.2",
            "shpType_S": "CIRCLE",
            "shpIsVolume": 1,
            "shpDim_S": "155 24 125",
            "dirMode_S": "DIR",
            "dirAngleElev": 68.0,
            "dirAngleElevVar": 24.0,
            "dirAngleHead": 0.0,
            "dirAngleHeadVar": 179.0,
            "velAvg": 0.25,
            "velVar": 0.08,
            "flyGravity_S": "0 -0.00048 0",
        },
    }
    if has_splash_fb:
        splash_fx["flipbook"] = {"cols": 8, "rows": 8, "frames": 64, "fps": 56.0, "once": True}

    spray_fx: dict = {
        "name": "OWN_WFALL_SPRAY",
        "base": "LIGHTSMOKE",
        "drag": 1.15,
        "stretch": 0.030,
        "minPixels": 1.5,
        "set": {
            "visName_S": "OWN_WFALL_DROPLET.TGA",
            "visOrientation_S": "VELO",
            "visTexAniFPS": 0.0,
            "visTexAniIsLooping": 0,
            "visAlphaFunc_S": "BLEND",
            "visTexColorStart_S": "246 251 255",
            "visTexColorEnd_S": "234 244 252",
            "visAlphaStart": 128.0,
            "visAlphaEnd": 0.0,
            "visSizeStart_S": "9 9",
            "visSizeEndScale": 1.05,
            "lspPartAvg": 620.0,
            "lspPartVar": 180.0,
            "ppsValue": 36.0,
            "ppsIsLooping": 1,
            "ppsIsSmooth": 1,
            "ppsFPS": 0.6,
            "ppsScaleKeys_S": "0.8 1.2 1.0 0.75 1.3 0.9",
            "shpType_S": "CIRCLE",
            "shpIsVolume": 1,
            "shpDim_S": "110 18 90",
            "dirMode_S": "DIR",
            "dirAngleElev": 62.0,
            "dirAngleElevVar": 22.0,
            "dirAngleHead": 0.0,
            "dirAngleHeadVar": 179.0,
            "velAvg": 0.34,
            "velVar": 0.11,
            "flyGravity_S": "0 -0.00086 0",
        },
    }

    mist_fx: dict = {
        "name": "OWN_WFALL_MIST",
        "base": "LIGHTSMOKE",
        "softDepth": 30.0,
        "curl": {"strength": 0.42, "frequency": 0.45, "speed": 0.30},
        "drag": 0.65,
        "set": {
            "visName_S": mist_tex,
            "visTexAniFPS": 0.0,
            "visTexAniIsLooping": 0,
            "visAlphaFunc_S": "BLEND",
            "visTexColorStart_S": "244 248 252",
            "visTexColorEnd_S": "234 242 248",
            "visAlphaStart": 62.0,
            "visAlphaEnd": 0.0,
            "visSizeStart_S": "165 165",
            "visSizeEndScale": 1.65,
            "lspPartAvg": 2200.0,
            "lspPartVar": 480.0,
            "ppsValue": 16.0,
            "ppsIsLooping": 1,
            "ppsIsSmooth": 1,
            "ppsFPS": 0.3,
            "ppsScaleKeys_S": "0.85 1.05 1.15 0.9 1.05",
            "shpType_S": "CIRCLE",
            "shpIsVolume": 1,
            "shpDim_S": "140 22 110",
            "dirMode_S": "DIR",
            "dirFOR_S": "OBJECT",
            "dirAngleElev": 22.0,
            "dirAngleElevVar": 16.0,
            "dirAngleHead": 0.0,
            "dirAngleHeadVar": 28.0,
            "velAvg": 0.14,
            "velVar": 0.05,
            "flyGravity_S": "0 0.000018 0",
        },
    }
    if has_mist_fb:
        mist_fx["flipbook"] = {"cols": 8, "rows": 8, "frames": 64, "fps": 14.0, "once": False}

    edge_wisp_fx: dict = {
        "name": "OWN_WFALL_EDGE_WISP",
        "base": "LIGHTSMOKE",
        "softDepth": 65.0,
        "curl": {"strength": 0.42, "frequency": 0.45, "speed": 0.55},
        "drag": 0.42,
        "set": {
            "visName_S": wisp_tex,
            "visOrientation_S": "VELO",
            "visTexAniFPS": 0.0,
            "visTexAniIsLooping": 0,
            "visAlphaFunc_S": "BLEND",
            "visTexColorStart_S": "244 249 255",
            "visTexColorEnd_S": "232 240 248",
            "visAlphaStart": 36.0,
            "visAlphaEnd": 0.0,
            "visSizeStart_S": "125 185",
            "visSizeEndScale": 1.68,
            "lspPartAvg": 1050.0,
            "lspPartVar": 260.0,
            "ppsValue": 6.5,
            "ppsIsLooping": 1,
            "ppsIsSmooth": 1,
            "ppsFPS": 0.45,
            "ppsScaleKeys_S": "0.85 1.15 1.0 0.9 1.15",
            "shpType_S": "CIRCLE",
            "shpIsVolume": 1,
            "shpDim_S": "55 40 55",
            "dirMode_S": "DIR",
            "dirFOR_S": "OBJECT",
            "dirAngleElev": -68.0,
            "dirAngleElevVar": 16.0,
            "dirAngleHead": 0.0,
            "dirAngleHeadVar": 32.0,
            "velAvg": 0.36,
            "velVar": 0.12,
            "flyGravity_S": "0 -0.00082 0",
        },
    }
    if has_wisp_fb or has_mist_fb:
        edge_wisp_fx["flipbook"] = {"cols": 8, "rows": 8, "frames": 64, "fps": 22.0, "once": False}

    pfx_doc = {
        "format": 1,
        "effects": [crest_fx, ledge_splash_fx, splash_fx, spray_fx, mist_fx, edge_wisp_fx],
    }
    (pfx_dir / "waterfalls.json").write_text(json.dumps(pfx_doc, indent=2) + "\n")

    pack_world(site_meta, hotspots, baked_dir, out_root, slug, has_surface)
    print(f"[pack] Staged content in {out_root}:")
    print(f"  - materials/xardas-waterfall/{{wfall_flow,bowl_flow,crown_flow,collar_flow,wfall_normal,wfall_albedo,bowl_normal,bowl_albedo}}.dds ({tex_size}x{tex_size})")
    print(f"  - flipbooks: splash={has_splash_fb}, mist={has_mist_fb}")
    print(f"  - materials/materials.json ({len(mat_index)} entries)")
    print(f"  - particles.d/waterfalls.json ({len(pfx_doc['effects'])} effects)")
    if args.preview:
        render_preview(Path(args.preview).expanduser().resolve(), baked, hotspots, site_meta, wfall_albedo, wfall_normal)
    return 0


def pack_world(site_meta, hotspots, baked_dir, out_root, slug, has_surface):
    extra = slug != "xardas"
    # 6. Write worlds/NEWWORLD/vobs.d/{slug}_waterfall.json & wet-zones.d/{slug}_waterfall.json
    # Remove legacy 2D waterfall decals AND standing duckweed/pondgrass inside the boiling plunge pool (keep 250/252/263 calm-shore waterlilies).
    vobs_dir = out_root / "worlds" / site_meta["world"] / "vobs.d"
    vobs_dir.mkdir(parents=True, exist_ok=True)
    remove = [d["key"] for d in site_meta.get("legacy_decals", [])]
    remove.extend(site_meta.get("remove_placements", []))
    if "remove_vobs" in site_meta or any(not isinstance(key, str) or not key for key in remove):
        raise ValueError("Expected placement keys. Re-export the waterfall site from scene.json.")
    if not extra and site_meta.get("world") == "NEWWORLD" and "4_-4" in site_meta.get("chunks", []):
        remove.extend(["NEWWORLD.ZEN/base_gothic/249", "NEWWORLD.ZEN/base_gothic/255", "NEWWORLD.ZEN/base_gothic/258"])
    remove_keys = sorted(set(remove))
    vob_layer = {
        "format": 1,
        "remove": remove_keys,
        "add": [
            {
                "key": em["key"],
                "kind": "emitter",
                "position": em["gothic_cm"],
                "yaw_deg": float(em.get("yaw_deg", 0.0)),
                "pfx": em["pfx"],
            }
            for em in hotspots["emitters"] if not extra
            # The animated surface already emits mist at the moving impact.
            if not has_surface or em["pfx"] != "OWN_WFALL_MIST"
            if not hotspots.get("streams") or em["pfx"] not in ("OWN_WFALL_SPLASH", "OWN_WFALL_SPRAY", "OWN_WFALL_EDGE_WISP")
        ],
    }
    (vobs_dir / f"{slug}_waterfall.json").write_text(json.dumps(vob_layer, indent=2) + "\n")

    wet_zones = hotspots.get("wet_zones", [])
    if extra:
        wet_zones = [dict(z, name=slug + "-" + z["name"].removeprefix("xardas-")) for z in wet_zones]
    if wet_zones:
        wz_dir = out_root / "worlds" / site_meta["world"] / "wet-zones.d"
        wz_dir.mkdir(parents=True, exist_ok=True)
        (wz_dir / f"{slug}_waterfall.json").write_text(json.dumps({"format": 1, "zones": wet_zones}, indent=2) + "\n")

    # 6b. Write worlds/<WORLD>/water-fields.d/{slug}_waterfall.{json,wvf} (Block B: Jolt 3D velocity field)
    vf_npz_path = baked_dir / "water_velocity_field.npz"
    has_vf = False
    if vf_npz_path.is_file():
        vfd = np.load(vf_npz_path)
        vf_vel = vfd["velocity_ms"].astype(np.float32)  # [nz, ny, nx, 3]
        vf_min = [round(float(x), 1) for x in vfd["min_cm"]]
        vf_max = [round(float(x), 1) for x in vfd["max_cm"]]
        vf_dims_l = [int(x) for x in vfd["dims"]]
        vf_max_spd = float(vfd["max_speed_m_s"][0])
        wf_dir = out_root / "worlds" / site_meta["world"] / "water-fields.d"
        wf_dir.mkdir(parents=True, exist_ok=True)
        q_i16 = np.rint(np.clip(vf_vel / max(vf_max_spd, 1e-4), -1.0, 1.0) * 32767.0).astype("<i2")
        (wf_dir / f"{slug}_waterfall.wvf").write_bytes(q_i16.tobytes())
        vf_doc = {
            "format": 1,
            "volumes": [
                {
                    "name": f"{slug}-waterfall",
                    "min_cm": vf_min,
                    "max_cm": vf_max,
                    "dims": vf_dims_l,
                    "max_speed_m_s": round(vf_max_spd, 2),
                    "strength": 1.0,
                    "npc_scale": 0.75,
                    "air_drag": 0.85,
                    "data": f"{slug}_waterfall.wvf",
                }
            ],
        }
        (wf_dir / f"{slug}_waterfall.json").write_text(json.dumps(vf_doc, indent=2) + "\n")
        has_vf = True

    # 7. Copy envelope meshes & hotspots into staging/baked/ for world_edit.py
    staged_baked = out_root / "baked"
    if extra:
        staged_baked = staged_baked / slug
    staged_baked.mkdir(parents=True, exist_ok=True)
    for fname in ("envelope_sheet_world.obj", "envelope_sheet_local.obj",
                  "envelope_veil_world.obj", "envelope_veil_local.obj",
                  "envelope_crown_world.obj", "envelope_crown_local.obj",
                  "envelope_crown_rock_world.obj", "envelope_crown_rock_local.obj",
                  "envelope_trickles_world.obj", "envelope_trickles_local.obj",
                  "envelope_collar_world.obj", "envelope_collar_local.obj",
                  "hotspots.json"):
        src = baked_dir / fname
        if src.is_file():
            shutil.copy2(src, staged_baked / fname)

    print(f"  - worlds/{site_meta['world']}/vobs.d/{slug}_waterfall.json (remove={len(remove_keys)}, add={len(vob_layer['add'])})")
    print(f"  - worlds/{site_meta['world']}/wet-zones.d/{slug}_waterfall.json ({len(wet_zones)} zones)")
    if has_vf:
        print(f"  - worlds/{site_meta['world']}/water-fields.d/{slug}_waterfall.{{json,wvf}} ({vf_dims_l}, max={vf_max_spd:.2f} m/s)")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    ex = sub.add_parser("extract", help="Extract steady-state ST-FLIP fields, envelope mesh, and hotspots")
    ex.add_argument("--site", required=True)
    ex.add_argument("--cache", required=True)
    ex.add_argument("--out", required=True)
    ex.add_argument("--start-frame", type=int, default=None)
    ex.add_argument("--end-frame", type=int, default=None)
    ex.add_argument("--stride", type=int, default=1)
    ex.add_argument("--grid-size", type=int, default=128)
    ex.add_argument("--mesh-u", type=int, default=56)
    ex.add_argument("--mesh-v", type=int, default=96)

    pk = sub.add_parser("pack", help="Pack DDS maps, materials.json, vobs.d, particles.d, and diagnostic preview")
    pk.add_argument("--site", required=True)
    pk.add_argument("--baked", required=True)
    pk.add_argument("--out", required=True)
    pk.add_argument("--tex-size", type=int, default=512)
    pk.add_argument("--atlases", default=None, help="Directory with wfall_splash_fb/mist_fb/cascade_fb PNGs (8x8 RGBA)")
    pk.add_argument("--allow-synthetic-sheet", action="store_true",
                    help="Allow unit-test fallback if Cycles OptiX wfall_albedo/normal DDS are absent")
    pk.add_argument("--preview", default=None)

    args = ap.parse_args()
    return cmd_extract(args) if args.cmd == "extract" else cmd_pack(args)


if __name__ == "__main__":
    raise SystemExit(main())
