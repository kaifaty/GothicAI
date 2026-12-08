#!/usr/bin/env python3
"""GPU-simplify, UV-unwrap, PBR-bake and pack 10 TRELLIS.2 botanical 3D species into a 2-LOD OpenGothic pack.

Runs on dev-ubuntu (RTX 3090, MIT CuMesh, zero nvdiffrast):
    ~/gothic-ai/mesh3d/.venv-trellis2/bin/python build_flora_mesh_pack.py \\
        --raw-dir ~/gothic-ai/mesh3d/tmp/flora_all/raw \\
        --out-dir ~/gothic-ai/mesh3d/tmp/flora_all/pack

Outputs into --out-dir:
  meshes.bin   - GFLM v1 binary (64-byte FloraMeshVertex + 2-LOD index tables for 10 species)
  albedo.dds   - 4096x4096 DXT1 sRGB albedo atlas (10x 1024 LOD0 + 10x 512 LOD1 tiles, 16px gutter dilation)
  normal.dds   - 4096x4096 DXT1 tangent-space normal atlas (OpenGL +Y)
  orm.dds      - 4096x4096 DXT5 linear RGBA (R=AO, G=Roughness, B=Botanical SSS, A=FoliageHarmony)
  albedo_preview.png - 1024x1024 visual inspection sheet of the packed 4K atlas
"""
from __future__ import annotations

import argparse
import math
import struct
import sys
import time
from pathlib import Path

import numpy as np
from PIL import Image

# Exact 10 species IDs matching OpenGothic/common/graphics/grass/grassfloramesh.h & grass_mesh.vert
SPECIES = [
    # (id, name, target_height_scale, max_radius_ratio, sss_base, cattail_head_mode, bury_frac)
    (0, "daisy",      1.00, 0.72, 0.78, False, 0.025),
    (1, "buttercup",  1.00, 0.78, 0.76, False, 0.025),
    (2, "clover",     0.96, 0.78, 0.74, False, 0.025),
    (3, "cornflower", 1.00, 0.74, 0.78, False, 0.025),
    (4, "poppy",      1.00, 0.78, 0.84, False, 0.025),
    (5, "plantain",   0.78, 1.10, 0.68, False, 0.025),
    (6, "yarrow",     1.00, 0.74, 0.76, False, 0.025),
    (7, "panicle",    1.04, 0.68, 0.74, False, 0.025),
    (8, "fern",       0.94, 1.42, 0.76, False, 0.160),  # bury rhizome stub so shuttlecock fronds emerge flush from forest floor
    (9, "cattail",    1.02, 0.56, 0.56, True,  0.030),
]

ATLAS_SIZE = 4096
LOD0_TILE  = 1024
LOD1_TILE  = 512
LOD0_TARGET_FACES = 5400
LOD1_TARGET_FACES = 2200

GFLM_MAGIC   = 0x4D4C4647
GFLM_VERSION = 1


def tile_rect(species_id: int, lod: int) -> tuple[int, int, int]:
    """Return (x0, y0, size) in the 4096x4096 atlas (top-left pixel origin).

    Cells 0..9 (4x4 grid of 1024x1024) hold LOD0 (1024x1024 each).
    Cells 10..12 (each split 2x2 into four 512x512 sub-tiles) hold LOD1 (512x512 each).
    """
    if lod == 0:
        cx = species_id % 4
        cy = species_id // 4
        return cx * LOD0_TILE, cy * LOD0_TILE, LOD0_TILE
    cell = 10 + (species_id // 4)
    sub  = species_id % 4
    cx   = cell % 4
    cy   = cell // 4
    sx   = sub % 2
    sy   = sub // 2
    return cx * LOD0_TILE + sx * LOD1_TILE, cy * LOD0_TILE + sy * LOD1_TILE, LOD1_TILE


def trellis_to_opengothic_yup(verts: np.ndarray, height_scale: float, max_rad_ratio: float, bury_frac: float = 0.025) -> tuple[np.ndarray, float]:
    """Convert Z-up TRELLIS.2 vertices to right-handed Y-up OpenGothic plant coordinates.

    Roots sit slightly buried so plants never float on sloped terrain.
    """
    v = np.empty_like(verts, dtype=np.float32)
    v[:, 0] =  verts[:, 0]
    v[:, 1] =  verts[:, 2]
    v[:, 2] = -verts[:, 1]

    # Center horizontally around lower-stem/basal mass (bottom 35% of height) so stems anchor at (0,0)
    ymin = float(v[:, 1].min())
    ymax = float(v[:, 1].max())
    h_raw = max(ymax - ymin, 1e-5)
    base_mask = v[:, 1] <= (ymin + 0.35 * h_raw)
    if base_mask.sum() >= 16:
        cx = float(np.median(v[base_mask, 0]))
        cz = float(np.median(v[base_mask, 2]))
    else:
        cx = 0.5 * float(v[:, 0].min() + v[:, 0].max())
        cz = 0.5 * float(v[:, 2].min() + v[:, 2].max())

    v[:, 0] -= cx
    v[:, 2] -= cz
    v[:, 1] -= ymin

    scale = height_scale / h_raw
    v *= scale
    # Clamp extreme horizontal spread (e.g. very flat rosettes) while keeping natural aspect
    rad = np.sqrt(v[:, 0] * v[:, 0] + v[:, 2] * v[:, 2])
    r98 = float(np.percentile(rad, 98))
    max_r = height_scale * max_rad_ratio
    if r98 > max_r and r98 > 1e-5:
        xz_s = max_r / r98
        v[:, 0] *= xz_s
        v[:, 2] *= xz_s

    v[:, 1] -= bury_frac * height_scale
    return v, float(max(v[:, 1].max(), 0.25))


def compute_vertex_normals(v, f):
    import torch
    v0, v1, v2 = v[f[:, 0]], v[f[:, 1]], v[f[:, 2]]
    fn = torch.cross(v1 - v0, v2 - v0, dim=-1)
    vn = torch.zeros_like(v)
    vn.index_add_(0, f[:, 0], fn)
    vn.index_add_(0, f[:, 1], fn)
    vn.index_add_(0, f[:, 2], fn)
    ln = torch.linalg.norm(vn, dim=-1, keepdim=True).clamp(min=1e-8)
    return vn / ln


def compute_vertex_tangents(v, f, uv, vn):
    import torch
    v0, v1, v2 = v[f[:, 0]], v[f[:, 1]], v[f[:, 2]]
    uv0, uv1, uv2 = uv[f[:, 0]], uv[f[:, 1]], uv[f[:, 2]]
    e1 = v1 - v0
    e2 = v2 - v0
    duv1 = uv1 - uv0
    duv2 = uv2 - uv0
    det = duv1[:, 0] * duv2[:, 1] - duv1[:, 1] * duv2[:, 0]
    safe_det = torch.where(det.abs() > 1e-10, det, torch.ones_like(det))
    inv_det = torch.where(det.abs() > 1e-10, 1.0 / safe_det, torch.zeros_like(det))
    ft = (e1 * duv2[:, 1:2] - e2 * duv1[:, 1:2]) * inv_det[:, None]
    fb = (-e1 * duv2[:, 0:1] + e2 * duv1[:, 0:1]) * inv_det[:, None]
    vt = torch.zeros_like(v)
    vb = torch.zeros_like(v)
    for k in range(3):
        vt.index_add_(0, f[:, k], ft)
        vb.index_add_(0, f[:, k], fb)
    t = vt - vn * (vn * vt).sum(dim=-1, keepdim=True)
    tn = torch.linalg.norm(t, dim=-1, keepdim=True)
    fallback = torch.where(
        vn[:, 1:2].abs() < 0.9,
        torch.tensor([0.0, 1.0, 0.0], device=v.device),
        torch.tensor([1.0, 0.0, 0.0], device=v.device),
    )
    ft_orth = torch.cross(fallback, vn, dim=-1)
    ft_orth = ft_orth / torch.linalg.norm(ft_orth, dim=-1, keepdim=True).clamp(min=1e-8)
    t = torch.where(tn > 1e-6, t / tn.clamp(min=1e-6), ft_orth)
    cross_nt = torch.cross(vn, t, dim=-1)
    sign = torch.where((cross_nt * vb).sum(dim=-1, keepdim=True) < 0.0, -1.0, 1.0)
    b = cross_nt * sign
    return t, b, sign.squeeze(-1)


def rasterize_uv_cpu(faces_np: np.ndarray, uv_np: np.ndarray, size: int):
    mask = np.zeros((size, size), dtype=bool)
    tri_id = np.full((size, size), -1, dtype=np.int32)
    bary = np.zeros((size, size, 3), dtype=np.float32)

    u = uv_np[:, 0] * size
    v = (1.0 - uv_np[:, 1]) * size
    p0 = np.stack([u[faces_np[:, 0]], v[faces_np[:, 0]]], axis=-1)
    p1 = np.stack([u[faces_np[:, 1]], v[faces_np[:, 1]]], axis=-1)
    p2 = np.stack([u[faces_np[:, 2]], v[faces_np[:, 2]]], axis=-1)

    for fi in range(len(faces_np)):
        x0, y0 = p0[fi]
        x1, y1 = p1[fi]
        x2, y2 = p2[fi]
        minx = max(0, int(math.floor(min(x0, x1, x2))))
        maxx = min(size - 1, int(math.ceil(max(x0, x1, x2))))
        miny = max(0, int(math.floor(min(y0, y1, y2))))
        maxy = min(size - 1, int(math.ceil(max(y0, y1, y2))))
        if minx > maxx or miny > maxy:
            continue
        area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(area) < 1e-7:
            continue
        inv_a = 1.0 / area
        xs = np.arange(minx, maxx + 1, dtype=np.float32) + 0.5
        ys = np.arange(miny, maxy + 1, dtype=np.float32) + 0.5
        gx, gy = np.meshgrid(xs, ys)
        w0 = ((x1 - gx) * (y2 - gy) - (x2 - gx) * (y1 - gy)) * inv_a
        w1 = ((x2 - gx) * (y0 - gy) - (x0 - gx) * (y2 - gy)) * inv_a
        w2 = 1.0 - w0 - w1
        inside = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
        if not inside.any():
            continue
        mask[miny:maxy+1, minx:maxx+1][inside] = True
        tri_id[miny:maxy+1, minx:maxx+1][inside] = fi
        bary[miny:maxy+1, minx:maxx+1][inside, 0] = np.clip(w0[inside], 0.0, 1.0)
        bary[miny:maxy+1, minx:maxx+1][inside, 1] = np.clip(w1[inside], 0.0, 1.0)
        bary[miny:maxy+1, minx:maxx+1][inside, 2] = np.clip(w2[inside], 0.0, 1.0)
    return mask, tri_id, bary


def dilate_tile(img: np.ndarray, mask: np.ndarray, iters: int = 16) -> np.ndarray:
    out = img.copy()
    cur = mask.copy()
    for _ in range(iters):
        if cur.all():
            break
        acc = np.zeros_like(out, dtype=np.float32)
        cnt = np.zeros(cur.shape, dtype=np.float32)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            sy = slice(max(0, dy), cur.shape[0] + min(0, dy))
            sx = slice(max(0, dx), cur.shape[1] + min(0, dx))
            ty = slice(max(0, -dy), cur.shape[0] + min(0, -dy))
            tx = slice(max(0, -dx), cur.shape[1] + min(0, -dx))
            m = cur[sy, sx]
            acc[ty, tx] += out[sy, sx] * m[..., None] if out.ndim == 3 else out[sy, sx] * m
            cnt[ty, tx] += m
        fill = (~cur) & (cnt > 0)
        if not fill.any():
            break
        if out.ndim == 3:
            out[fill] = acc[fill] / cnt[fill, None]
        else:
            out[fill] = acc[fill] / cnt[fill]
        cur[fill] = True
    return out


def linear_to_srgb(c: np.ndarray) -> np.ndarray:
    c = np.clip(c, 0.0, 1.0)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * np.power(np.maximum(c, 1e-8), 1.0 / 2.4) - 0.055)


def fibonacci_hemisphere(n: int, device):
    import torch
    idx = torch.arange(n, dtype=torch.float32, device=device) + 0.5
    phi = 2.0 * math.pi * idx / ((1.0 + math.sqrt(5.0)) * 0.5)
    cos_t = torch.sqrt(1.0 - idx / n)
    sin_t = torch.sqrt(idx / n)
    return torch.stack([sin_t * torch.cos(phi), sin_t * torch.sin(phi), cos_t], dim=-1)


def compute_botanical_channels(albedo_lin: np.ndarray, rough: np.ndarray, sss_base: float, cattail_mode: bool):
    """Derive botanical SSS (B) and foliage green harmony mask (A) from linear RGB albedo."""
    r, g, b = albedo_lin[..., 0], albedo_lin[..., 1], albedo_lin[..., 2]
    mx = np.maximum(np.maximum(r, g), b)
    mn = np.minimum(np.minimum(r, g), b)
    luma = 0.299 * r + 0.587 * g + 0.114 * b

    # Green foliage dominance: green clearly above red and blue (leaves & stems)
    green_excess = g - np.maximum(r * 0.92, b * 1.05)
    is_green = np.clip((green_excess - 0.008) / 0.055, 0.0, 1.0)
    # Exclude bright white petals (high luma, low chroma) & yellow/red/blue petals
    white_petal = np.clip((mn - 0.35) / 0.25, 0.0, 1.0)
    harmony = np.clip(is_green * (1.0 - white_petal), 0.0, 1.0)

    # Botanical translucency: petals & fresh green leaves are translucent; dark centers/cattail heads are opaque
    sss = np.full_like(luma, sss_base, dtype=np.float32)
    sss = np.where(harmony > 0.5, sss_base * 0.92, sss_base * 1.05)
    if cattail_mode:
        # Dark brown velvety cattail cigar is opaque & matte
        is_cigar = (r > g * 1.05) & (luma < 0.22)
        sss = np.where(is_cigar, 0.14, sss)
        rough = np.where(is_cigar, np.maximum(rough, 0.84), rough)
    else:
        # Dark seed/pollen centers have lower SSS than thin petals
        dark_core = np.clip((0.06 - luma) / 0.04, 0.0, 1.0) * (1.0 - harmony)
        sss = sss * (1.0 - 0.65 * dark_core)
    sss = np.clip(sss, 0.12, 0.90)
    rough = np.clip(rough, 0.28, 0.90)
    return rough.astype(np.float32), sss.astype(np.float32), harmony.astype(np.float32)


def bake_species_lod(raw_v_t, raw_f_t, raw_c_t, raw_r_t, raw_vn, bvh,
                     target_faces: int, tex_size: int, max_y: float,
                     sss_base: float, cattail_mode: bool,
                     pre_simplified: Path | None = None,
                     daisy_pollen_lift: bool = False):
    import torch
    import cumesh

    m = cumesh.CuMesh()
    if pre_simplified is not None and pre_simplified.is_file():
        pd = np.load(pre_simplified)
        pv = torch.tensor(pd["vertices"], dtype=torch.float32, device="cuda")
        pf = torch.tensor(pd["faces"], dtype=torch.int32, device="cuda")
        m.init(pv, pf)
        m.remove_unreferenced_vertices()
    else:
        m.init(raw_v_t.clone(), raw_f_t.int().clone())
        m.remove_duplicate_faces()
        m.remove_small_connected_components(1e-5)
        m.simplify(target_faces, verbose=False)
        m.remove_duplicate_faces()
    # Intentionally do NOT call unify_face_orientations(): open thin double-sided petals/discs flip inward!
    uv_v, uv_f, uv_c = m.uv_unwrap(
        compute_charts_kwargs={"threshold_cone_half_angle_rad": math.radians(78.0)},
        xatlas_pack_charts_kwargs={"padding": 6, "resolution": tex_size},
        verbose=False,
    )
    uv_v = uv_v.float().cuda()
    uv_f = uv_f.long().cuda()
    uv_c = uv_c.float().cuda()
    uv_min = uv_c.min(dim=0).values
    uv_max = uv_c.max(dim=0).values
    if uv_max.max() > 1.001 or uv_min.min() < -0.001:
        uv_c = (uv_c - uv_min) / (uv_max - uv_min).clamp(min=1e-6)
    # Inset UVs slightly (2 px) inside tile so edge dilation always guards mip sampling
    margin = 2.5 / tex_size
    uv_c = uv_c * (1.0 - 2.0 * margin) + margin

    vn = compute_vertex_normals(uv_v, uv_f)
    vt, vb, vsign = compute_vertex_tangents(uv_v, uv_f, uv_c, vn)

    mask, tri_id, bary = rasterize_uv_cpu(uv_f.cpu().numpy(), uv_c.cpu().numpy(), tex_size)
    ys, xs = np.nonzero(mask)
    tids = torch.tensor(tri_id[ys, xs], dtype=torch.long, device="cuda")
    ws = torch.tensor(bary[ys, xs], dtype=torch.float32, device="cuda")
    f_hit = uv_f[tids]

    P = (uv_v[f_hit] * ws[:, :, None]).sum(dim=1)
    N = (vn[f_hit] * ws[:, :, None]).sum(dim=1)
    N = N / torch.linalg.norm(N, dim=-1, keepdim=True).clamp(min=1e-8)
    T = (vt[f_hit] * ws[:, :, None]).sum(dim=1)
    T = T - N * (N * T).sum(dim=-1, keepdim=True)
    T = T / torch.linalg.norm(T, dim=-1, keepdim=True).clamp(min=1e-8)
    B = (vb[f_hit] * ws[:, :, None]).sum(dim=1)
    B = B / torch.linalg.norm(B, dim=-1, keepdim=True).clamp(min=1e-8)

    # Exact zero-miss closest-point transfer from 5M-tri raw mesh
    _, raw_fid, raw_uvw = bvh.unsigned_distance(P, return_uvw=True)
    raw_f = raw_f_t[raw_fid]
    albedo_lin = (raw_c_t[raw_f] * raw_uvw[:, :, None]).sum(dim=1)
    rough_raw  = (raw_r_t[raw_f] * raw_uvw).sum(dim=1)
    Nh = (raw_vn[raw_f] * raw_uvw[:, :, None]).sum(dim=1)
    Nh = Nh / torch.linalg.norm(Nh, dim=-1, keepdim=True).clamp(min=1e-8)
    flip = (Nh * N).sum(dim=-1, keepdim=True) < 0.0
    Nh = torch.where(flip, -Nh, Nh)

    # Tangent-space normal (OpenGL +Y) with crisp micro-relief boost so shaded leaves never read flat
    nx = (Nh * T).sum(dim=-1) * 1.32
    ny = (Nh * B).sum(dim=-1) * 1.32
    nz = (Nh * N).sum(dim=-1).clamp(min=0.14)
    nlen = torch.sqrt(nx * nx + ny * ny + nz * nz).clamp(min=1e-8)
    ts_n = torch.stack([nx / nlen, ny / nlen, nz / nlen], dim=-1) * 0.5 + 0.5

    # Dual-hemisphere 16-ray AO: prevents dark pinholes on double-sided petals & flower domes
    hemi = fibonacci_hemisphere(16, device="cuda")
    ao_pos = torch.zeros(len(P), dtype=torch.float32, device="cuda")
    orig_p = P + N * 0.006
    for r in range(16):
        rd = T * hemi[r, 0] + B * hemi[r, 1] + N * hemi[r, 2]
        _, hfid, depth = bvh.ray_trace(orig_p, rd)
        ao_pos += ((hfid >= 0) & (depth > 0.002) & (depth < 0.35)).float()
    ao = 1.0 - ao_pos / 16.0

    low_idx = torch.nonzero(ao < 0.28, as_tuple=False).squeeze(-1)
    if len(low_idx) > 0:
        ao_neg = torch.zeros(len(low_idx), dtype=torch.float32, device="cuda")
        P_l, N_l, T_l, B_l = P[low_idx], -N[low_idx], T[low_idx], B[low_idx]
        orig_n = P_l + N_l * 0.006
        for r in range(16):
            rd = T_l * hemi[r, 0] + B_l * hemi[r, 1] + N_l * hemi[r, 2]
            _, hfid, depth = bvh.ray_trace(orig_n, rd)
            ao_neg += ((hfid >= 0) & (depth > 0.002) & (depth < 0.35)).float()
        ao[low_idx] = torch.maximum(ao[low_idx], 1.0 - ao_neg / 16.0)
    # Deep natural botanical cavity AO so plants sculpt with rich 3D volume even in deep forest shade
    ao = (0.16 + 0.84 * torch.pow(ao.clamp(0.0, 1.0), 1.35)).clamp(0.16, 1.0)

    alb_np = albedo_lin.cpu().numpy()
    ao_np = ao.cpu().numpy()
    if daisy_pollen_lift:
        # TRELLIS.2 slightly under-warms the oxeye daisy pollen dome toward olive-green; lift upper warm-yellow discs to natural sunlit gold
        py_np = P[:, 1].cpu().numpy()
        r_c, g_c, b_c = alb_np[:, 0], alb_np[:, 1], alb_np[:, 2]
        is_disc = (py_np > 0.56 * max_y) & (g_c > b_c * 1.45) & (r_c > b_c * 1.25) & (b_c < 0.14) & (r_c < 0.42)
        if is_disc.any():
            alb_np[is_disc, 0] = np.clip(alb_np[is_disc, 0] * 2.35 + 0.14, 0.0, 0.92)
            alb_np[is_disc, 1] = np.clip(alb_np[is_disc, 1] * 1.55 + 0.08, 0.0, 0.78)
            alb_np[is_disc, 2] = np.clip(alb_np[is_disc, 2] * 0.55, 0.0, 0.12)
            ao_np[is_disc] = np.maximum(ao_np[is_disc], 0.80)
    rgh_np, sss_np, harm_np = compute_botanical_channels(alb_np, rough_raw.cpu().numpy(), sss_base, cattail_mode)

    alb_tile = np.zeros((tex_size, tex_size, 3), dtype=np.float32)
    nrm_tile = np.full((tex_size, tex_size, 3), [0.5, 0.5, 1.0], dtype=np.float32)
    orm_tile = np.zeros((tex_size, tex_size, 4), dtype=np.float32)
    orm_tile[..., 0] = 0.85
    orm_tile[..., 1] = 0.55
    orm_tile[..., 2] = sss_base
    orm_tile[..., 3] = 0.5

    alb_tile[ys, xs] = linear_to_srgb(alb_np)
    nrm_tile[ys, xs] = ts_n.cpu().numpy()
    orm_tile[ys, xs, 0] = ao_np
    orm_tile[ys, xs, 1] = rgh_np
    orm_tile[ys, xs, 2] = sss_np
    orm_tile[ys, xs, 3] = harm_np

    alb_tile = dilate_tile(alb_tile, mask, 16)
    nrm_tile = dilate_tile(nrm_tile, mask, 16)
    orm_tile = dilate_tile(orm_tile, mask, 16)

    # Assemble 64-byte FloraMeshVertex array (CPU)
    v_np  = uv_v.cpu().numpy().astype(np.float32)
    f_np  = uv_f.cpu().numpy().astype(np.uint32)
    n_np  = vn.cpu().numpy().astype(np.float32)
    t_np  = vt.cpu().numpy().astype(np.float32)
    ts_np = vsign.cpu().numpy().astype(np.float32)
    uv_np = uv_c.cpu().numpy().astype(np.float32)

    hfrac = np.clip(v_np[:, 1] / max(max_y, 1e-4), 0.0, 1.0)
    rad   = np.sqrt(v_np[:, 0] * v_np[:, 0] + v_np[:, 2] * v_np[:, 2])
    # Lock roots firmly at ground (y <= 0.04) and ramp sway smoothly toward tips/blossoms
    root_lock = np.clip((hfrac - 0.03) / 0.14, 0.0, 1.0)
    wflex = np.clip(root_lock * (np.power(hfrac, 1.18) + 0.18 * rad), 0.0, 1.25)

    # Per-vertex grounding/heart AO (deepens crown/stem base cavity in shade)
    ao_v = np.clip(0.58 + 0.42 * np.clip(hfrac * 1.35 + rad * 0.45, 0.0, 1.0), 0.45, 1.0).astype(np.float32)

    return {
        "v": v_np, "f": f_np, "n": n_np, "t": t_np, "tsign": ts_np, "uv": uv_np,
        "wflex": wflex.astype(np.float32), "hfrac": hfrac.astype(np.float32), "ao_v": ao_v,
        "alb": alb_tile, "nrm": nrm_tile, "orm": orm_tile,
        "cov": float(mask.mean() * 100.0),
    }


def write_dds_files(out_dir: Path, albedo: np.ndarray, normal: np.ndarray, orm: np.ndarray, repo_root: Path | None):
    if repo_root is not None:
        dds_pkg = repo_root / "character-tool" / "src"
        if dds_pkg.is_dir():
            sys.path.insert(0, str(dds_pkg))
    write_dds = None
    try:
        from character_tool.body.dds import write_dds as _w
        write_dds = _w
    except ImportError:
        local_dds = Path(__file__).resolve().parent / "dds.py"
        if local_dds.is_file():
            sys.path.insert(0, str(local_dds.parent))
            from dds import write_dds as _w
            write_dds = _w
    if write_dds is None:
        print("[pack] character_tool.body.dds not found here; saving 4K PNGs for local DDS compression")
        Image.fromarray((np.clip(albedo, 0, 1) * 255).astype(np.uint8)).save(out_dir / "albedo.png")
        Image.fromarray((np.clip(normal, 0, 1) * 255).astype(np.uint8)).save(out_dir / "normal.png")
        Image.fromarray((np.clip(orm,    0, 1) * 255).astype(np.uint8)).save(out_dir / "orm.png")
        return
    t0 = time.time()
    write_dds(out_dir / "albedo.dds", albedo.astype(np.float32), normal=False, linear_alpha=False)
    write_dds(out_dir / "normal.dds", normal.astype(np.float32), normal=False, linear_alpha=False)
    write_dds(out_dir / "orm.dds",    orm.astype(np.float32),    normal=False, linear_alpha=True)
    print(f"[pack] wrote DXT1/DXT5 4K DDS mipchains in {time.time()-t0:.1f}s")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--raw-dir", type=Path, required=True)
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--repo-root", type=Path, default=None)
    parser.add_argument("--pre-simplified-dir", type=Path, default=None)
    parser.add_argument("--override-dir", type=Path, default=None)
    parser.add_argument("--lod0-faces", type=int, default=LOD0_TARGET_FACES)
    parser.add_argument("--lod1-faces", type=int, default=LOD1_TARGET_FACES)
    parser.add_argument("--png-only", action="store_true")
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)

    import torch
    import cumesh

    atlas_alb = np.zeros((ATLAS_SIZE, ATLAS_SIZE, 3), dtype=np.float32)
    atlas_nrm = np.full((ATLAS_SIZE, ATLAS_SIZE, 3), [0.5, 0.5, 1.0], dtype=np.float32)
    atlas_orm = np.zeros((ATLAS_SIZE, ATLAS_SIZE, 4), dtype=np.float32)
    atlas_orm[..., 0] = 0.85
    atlas_orm[..., 1] = 0.55
    atlas_orm[..., 2] = 0.70
    atlas_orm[..., 3] = 0.50

    all_verts_chunks: list[np.ndarray] = []
    lod0_indices_per_sp: list[np.ndarray] = []
    lod1_indices_per_sp: list[np.ndarray] = []
    vert_offset = 0

    for sp_id, name, h_scale, max_r, sss_base, cattail_mode, bury_frac in SPECIES:
        t0 = time.time()
        print(f"=== [{sp_id}/9] {name} ===", flush=True)
        has_override = args.override_dir is not None and (args.override_dir / f"{name}_lod0" / "override.npz").is_file()
        if not has_override:
            raw_path = args.raw_dir / name / "raw.npz"
            if not raw_path.is_file():
                raise FileNotFoundError(f"Missing raw mesh for species {sp_id} ({name}): {raw_path}")
            d = np.load(raw_path)
            rv_np, max_y = trellis_to_opengothic_yup(d["vertices"], h_scale, max_r, bury_frac)
            rv = torch.tensor(rv_np, dtype=torch.float32, device="cuda")
            rf = torch.tensor(d["faces"], dtype=torch.long, device="cuda")
            rc = torch.tensor(d["color"], dtype=torch.float32, device="cuda")
            rr = torch.tensor(d["roughness"] if "roughness" in d else np.full(len(rv), 0.55), dtype=torch.float32, device="cuda")
            raw_vn = compute_vertex_normals(rv, rf)
            bvh = cumesh.cuBVH(rv, rf.int())

        for lod, (target_f, tsize) in enumerate([(args.lod0_faces, LOD0_TILE), (args.lod1_faces, LOD1_TILE)]):
            if has_override:
                od = np.load(args.override_dir / f"{name}_lod{lod}" / "override.npz")
                res = {
                    "v": od["v"], "f": od["f"], "n": od["n"], "t": od["t"], "tsign": od["tsign"],
                    "uv": od["uv"], "wflex": od["wflex"], "hfrac": od["hfrac"], "ao_v": od["ao_v"],
                    "alb": od["alb"], "nrm": od["nrm"], "orm": od["orm"], "cov": 100.0,
                }
            else:
                pre_p = (args.pre_simplified_dir / f"{name}_lod{lod}.npz") if args.pre_simplified_dir else None
                res = bake_species_lod(rv, rf, rc, rr, raw_vn, bvh, target_f, tsize, max_y, sss_base, cattail_mode,
                                       pre_simplified=pre_p, daisy_pollen_lift=(name == "daisy"))
            x0, y0, sz = tile_rect(sp_id, lod)
            atlas_alb[y0:y0+sz, x0:x0+sz] = res["alb"]
            atlas_nrm[y0:y0+sz, x0:x0+sz] = res["nrm"]
            atlas_orm[y0:y0+sz, x0:x0+sz] = res["orm"]

            u_atlas = (x0 + res["uv"][:, 0] * sz) / float(ATLAS_SIZE)
            v_atlas = (y0 + (1.0 - res["uv"][:, 1]) * sz) / float(ATLAS_SIZE)

            nv = len(res["v"])
            pack_v = np.zeros((nv, 16), dtype=np.float32)
            pack_v[:, 0:3] = res["v"]
            pack_v[:, 3]   = res["wflex"]
            pack_v[:, 4:7] = res["n"]
            pack_v[:, 7]   = sss_base
            pack_v[:, 8:11] = res["t"]
            pack_v[:, 11]  = res["tsign"]
            pack_v[:, 12]  = u_atlas
            pack_v[:, 13]  = v_atlas
            pack_v[:, 14]  = res["ao_v"]
            pack_v[:, 15]  = res["hfrac"]
            all_verts_chunks.append(pack_v)

            idx_flat = res["f"].reshape(-1).astype(np.uint32) + np.uint32(vert_offset)
            if lod == 0:
                lod0_indices_per_sp.append(idx_flat)
            else:
                lod1_indices_per_sp.append(idx_flat)
            vert_offset += nv
            tag = "override" if has_override else f"cov {res['cov']:.1f}%"
            print(f"  LOD{lod}: {nv} v, {len(res['f'])} f, {tag}", flush=True)

        if not has_override:
            del bvh, rv, rf, rc, rr, raw_vn
            torch.cuda.empty_cache()
        print(f"  done in {time.time()-t0:.1f}s", flush=True)

    lod0_stride = max(len(a) for a in lod0_indices_per_sp)
    lod1_stride = max(len(a) for a in lod1_indices_per_sp)
    verts_all = np.concatenate(all_verts_chunks, axis=0).astype("<f4")
    idx_count = len(SPECIES) * (lod0_stride + lod1_stride)
    idx_all = np.full(idx_count, 0xFFFFFFFF, dtype="<u4")
    for s in range(len(SPECIES)):
        a0 = lod0_indices_per_sp[s]
        idx_all[s * lod0_stride : s * lod0_stride + len(a0)] = a0
        base1 = len(SPECIES) * lod0_stride + s * lod1_stride
        a1 = lod1_indices_per_sp[s]
        idx_all[base1 : base1 + len(a1)] = a1

    bin_path = args.out_dir / "meshes.bin"
    with bin_path.open("wb") as f:
        f.write(struct.pack("<8I", GFLM_MAGIC, GFLM_VERSION, len(SPECIES), 2,
                            lod0_stride, lod1_stride, len(verts_all), idx_count))
        f.write(verts_all.tobytes())
        f.write(idx_all.tobytes())
    print(f"[pack] wrote {bin_path} ({bin_path.stat().st_size / (1024*1024):.2f} MiB): "
          f"{len(verts_all)} verts, LOD0 stride={lod0_stride//3} tris, LOD1 stride={lod1_stride//3} tris")

    # Preview sheet (1024x1024)
    prev = Image.fromarray((np.clip(atlas_alb, 0, 1) * 255).astype(np.uint8)).resize((1024, 1024), Image.Resampling.LANCZOS)
    prev.save(args.out_dir / "albedo_preview.png")

    if args.png_only:
        Image.fromarray((np.clip(atlas_alb, 0, 1) * 255).astype(np.uint8)).save(args.out_dir / "albedo.png")
        Image.fromarray((np.clip(atlas_nrm, 0, 1) * 255).astype(np.uint8)).save(args.out_dir / "normal.png")
        Image.fromarray((np.clip(atlas_orm, 0, 1) * 255).astype(np.uint8)).save(args.out_dir / "orm.png")
    else:
        write_dds_files(args.out_dir, atlas_alb, atlas_nrm, atlas_orm, args.repo_root)


if __name__ == "__main__":
    main()
