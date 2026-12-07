#!/usr/bin/env python3
"""Generate true 3D lacy woodland fern (Dryopteris filix-mas) and solid connected 3D meadow grass spike/panicle
with real Megascans-style photographic PBR textures (species 7: panicle, species 8: fern).

Combines:
  - 100% true 3D separated botanical geometry (zero solid banana-leaf sheets, zero floating shards, zero discard)
  - Multi-variant photographic PBR tiles extracted from real studio macro scans (fern_scan.jpg, glume_scan.jpg):
      * 4 distinct rotated real photographed fern pinnae + real dark fibrous rachis + mossy fiddleheads
      * 4 distinct real photographed golden/sage chaff glume strips + ribbed olive grass blades + weathered stalks
      * Multi-scale Sobel normal maps, crevice micro-AO, and waxy-vs-papery micro-roughness derived from the scans.
"""
from __future__ import annotations

import argparse
import math
from pathlib import Path
import numpy as np
from PIL import Image


def _norm(v: np.ndarray) -> np.ndarray:
    n = np.linalg.norm(v, axis=-1, keepdims=True)
    return v / np.maximum(n, 1e-8)


def _srgb_to_linear(c: np.ndarray) -> np.ndarray:
    c = np.clip(c, 0.0, 1.0)
    return np.where(c <= 0.04045, c / 12.92, np.power(np.maximum((c + 0.055) / 1.055, 1e-8), 2.4))


def _linear_to_srgb(c: np.ndarray) -> np.ndarray:
    c = np.clip(c, 0.0, 1.0)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * np.power(np.maximum(c, 1e-8), 1.0 / 2.4) - 0.055)


def _dilate_rgb(rgb: np.ndarray, mask: np.ndarray, iters: int = 24) -> np.ndarray:
    out = rgb.copy()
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
            acc[ty, tx] += out[sy, sx] * m[..., None]
            cnt[ty, tx] += m
        fill = (~cur) & (cnt > 0)
        if not fill.any():
            break
        out[fill] = acc[fill] / cnt[fill, None]
        cur[fill] = True
    return out


def _box_blur(img: np.ndarray, radius: int) -> np.ndarray:
    if radius <= 0:
        return img
    out = img.copy()
    for _ in range(2):
        acc = np.zeros_like(out)
        k = 2 * radius + 1
        for d in range(-radius, radius + 1):
            acc += np.roll(out, d, axis=1)
        out = acc / k
        acc = np.zeros_like(out)
        for d in range(-radius, radius + 1):
            acc += np.roll(out, d, axis=0)
        out = acc / k
    return out


def _photo_to_pbr(alb_srgb: np.ndarray, strength: float, base_rough: float, rough_span: float,
                  ao_floor: float, sss_map: np.ndarray, harm_map: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Derive multi-scale OpenGL tangent-space normal, crevice micro-AO, and micro-roughness from a real photo."""
    alb_lin = _srgb_to_linear(alb_srgb)
    # Luminance heightfield: bright pinnule domes & chaff ribs sit higher; dark veins & inter-husk clefts sit recessed
    luma = 0.25 * alb_srgb[..., 0] + 0.60 * alb_srgb[..., 1] + 0.15 * alb_srgb[..., 2]
    med = _box_blur(luma, 3)
    broad = _box_blur(luma, 10)
    # Combine high-frequency micro-veins + medium pinnule/chaff relief
    h_fine = luma - med
    h_med  = med - broad
    hmap = 0.55 * luma + 0.70 * h_med + 0.90 * h_fine

    # Multi-scale Sobel gradient (OpenGL +Y = row decreasing)
    dh_du = (np.roll(hmap, -1, axis=1) - np.roll(hmap, 1, axis=1)) * 0.5 * strength
    dh_dv = (np.roll(hmap, 1, axis=0) - np.roll(hmap, -1, axis=0)) * 0.5 * strength
    dh_du2 = (np.roll(med, -2, axis=1) - np.roll(med, 2, axis=1)) * 0.25 * (strength * 0.75)
    dh_dv2 = (np.roll(med, 2, axis=0) - np.roll(med, -2, axis=0)) * 0.25 * (strength * 0.75)

    nx = -(dh_du + dh_du2)
    ny = -(dh_dv + dh_dv2)
    nz = np.ones_like(nx)
    nlen = np.sqrt(nx * nx + ny * ny + nz * nz)
    nrm = np.stack([nx / nlen, ny / nlen, nz / nlen], axis=-1) * 0.5 + 0.5

    # Crevice micro-AO: dark veins, weathering specks & inter-lobe grooves get real dark occlusion
    rel_luma = np.clip((luma - np.percentile(luma, 5)) / max(np.percentile(luma, 95) - np.percentile(luma, 5), 1e-4), 0.0, 1.0)
    ao = np.clip(ao_floor + (1.0 - ao_floor) * np.power(rel_luma, 0.72), ao_floor, 1.0)

    # Micro-roughness: dry/pale papery chaff & weathered brown spots are rougher; moist green domes are waxier
    sat = (alb_srgb.max(axis=-1) - alb_srgb.min(axis=-1)) / np.maximum(alb_srgb.max(axis=-1), 1e-3)
    brownish = np.clip((alb_srgb[..., 0] - alb_srgb[..., 1] * 0.88) * 3.5, 0.0, 1.0)
    rough = np.clip(base_rough + rough_span * (1.0 - sat * 0.65) + 0.16 * brownish - 0.10 * rel_luma, 0.28, 0.90)

    orm = np.stack([ao, rough, np.clip(sss_map, 0.14, 0.90), np.clip(harm_map, 0.0, 1.0)], axis=-1).astype(np.float32)
    return alb_srgb.astype(np.float32), nrm.astype(np.float32), orm


class BotMesh:
    """Compact Y-up botanical 3D mesh builder with analytic UVs, vertex normals, and tangents."""

    def __init__(self) -> None:
        self.pos: list[tuple[float, float, float]] = []
        self.uv:  list[tuple[float, float]] = []
        self.col_hint: list[float] = []
        self.faces: list[tuple[int, int, int]] = []

    def add_vert(self, p: np.ndarray, u: float, v: float, ao: float = 1.0) -> int:
        idx = len(self.pos)
        self.pos.append((float(p[0]), float(p[1]), float(p[2])))
        self.uv.append((float(u), float(v)))
        self.col_hint.append(float(ao))
        return idx

    def add_tri(self, a: int, b: int, c: int) -> None:
        self.faces.append((a, b, c))

    def add_quad(self, a: int, b: int, c: int, d: int) -> None:
        self.faces.append((a, b, c))
        self.faces.append((a, c, d))

    def add_tube(self, pts: np.ndarray, radii: np.ndarray, sides: int,
                 u_range: tuple[float, float], v_range: tuple[float, float],
                 ao_range: tuple[float, float] = (0.35, 0.95), cap_tip: bool = False) -> None:
        n_pts = len(pts)
        rings: list[list[int]] = []
        ref = np.array([1.0, 0.0, 0.0], dtype=np.float32)
        for i in range(n_pts):
            if i == 0:
                tg = pts[1] - pts[0]
            elif i == n_pts - 1:
                tg = pts[-1] - pts[-2]
            else:
                tg = pts[i + 1] - pts[i - 1]
            tg = _norm(tg)
            if abs(float(np.dot(tg, ref))) > 0.92:
                ref = np.array([0.0, 0.0, 1.0], dtype=np.float32)
            right = _norm(np.cross(ref, tg))
            fwd = _norm(np.cross(tg, right))
            ref = right
            t = i / max(n_pts - 1, 1)
            v_uv = v_range[0] + (v_range[1] - v_range[0]) * t
            ao = ao_range[0] + (ao_range[1] - ao_range[0]) * t
            ring = []
            for s in range(sides + 1):
                ang = (s / sides) * (2.0 * math.pi)
                u_uv = u_range[0] + (u_range[1] - u_range[0]) * (s / sides)
                off = (math.cos(ang) * right + math.sin(ang) * fwd) * float(radii[i])
                ring.append(self.add_vert(pts[i] + off, u_uv, v_uv, ao))
            rings.append(ring)
        for i in range(n_pts - 1):
            r0, r1 = rings[i], rings[i + 1]
            for s in range(sides):
                self.add_quad(r0[s], r0[s + 1], r1[s + 1], r1[s])
        if cap_tip and n_pts >= 2:
            tip = self.add_vert(pts[-1] + _norm(pts[-1] - pts[-2]) * float(radii[-1]) * 1.4,
                                0.5 * (u_range[0] + u_range[1]), v_range[1], ao_range[1])
            r_last = rings[-1]
            for s in range(sides):
                self.add_tri(r_last[s], r_last[s + 1], tip)

    def add_v_blade(self, pts: np.ndarray, widths: np.ndarray, up_dirs: np.ndarray,
                    keel_depth: float, u_range: tuple[float, float], v_range: tuple[float, float],
                    ao_range: tuple[float, float] = (0.28, 1.0)) -> None:
        n_pts = len(pts)
        rows: list[tuple[int, int, int]] = []
        for i in range(n_pts - 1):
            tg = _norm(pts[i + 1] - pts[max(i - 1, 0)])
            up = up_dirs[i]
            side = _norm(np.cross(up, tg))
            nrm = _norm(np.cross(tg, side))
            t = i / max(n_pts - 1, 1)
            w = float(widths[i])
            k_d = keel_depth * w * math.sin(max(t, 0.05) * math.pi)
            v_uv = v_range[0] + (v_range[1] - v_range[0]) * t
            ao_e = ao_range[0] + (ao_range[1] - ao_range[0]) * t
            ao_c = ao_e * 0.86
            vL = self.add_vert(pts[i] - side * w + nrm * (k_d * 0.35), u_range[0], v_uv, ao_e)
            vC = self.add_vert(pts[i] - nrm * k_d,                     0.5 * (u_range[0] + u_range[1]), v_uv, ao_c)
            vR = self.add_vert(pts[i] + side * w + nrm * (k_d * 0.35), u_range[1], v_uv, ao_e)
            rows.append((vL, vC, vR))
        tip = self.add_vert(pts[-1], 0.5 * (u_range[0] + u_range[1]), v_range[1], ao_range[1])
        for i in range(len(rows) - 1):
            aL, aC, aR = rows[i]
            bL, bC, bR = rows[i + 1]
            self.add_quad(aL, aC, bC, bL)
            self.add_quad(aC, aR, bR, bC)
        lastL, lastC, lastR = rows[-1]
        self.add_tri(lastL, lastC, tip)
        self.add_tri(lastC, lastR, tip)

    def finalize(self):
        v = np.array(self.pos, dtype=np.float32)
        uv = np.array(self.uv, dtype=np.float32)
        f = np.array(self.faces, dtype=np.uint32)
        ao_v = np.array(self.col_hint, dtype=np.float32)

        v0, v1, v2 = v[f[:, 0]], v[f[:, 1]], v[f[:, 2]]
        fn = np.cross(v1 - v0, v2 - v0)
        vn = np.zeros_like(v)
        np.add.at(vn, f[:, 0], fn)
        np.add.at(vn, f[:, 1], fn)
        np.add.at(vn, f[:, 2], fn)
        vn = _norm(vn)

        uv0, uv1, uv2 = uv[f[:, 0]], uv[f[:, 1]], uv[f[:, 2]]
        e1, e2 = v1 - v0, v2 - v0
        duv1, duv2 = uv1 - uv0, uv2 - uv0
        det = duv1[:, 0] * duv2[:, 1] - duv1[:, 1] * duv2[:, 0]
        safe = np.where(np.abs(det) > 1e-10, det, 1.0)
        inv = np.where(np.abs(det) > 1e-10, 1.0 / safe, 0.0)
        ft = (e1 * duv2[:, 1:2] - e2 * duv1[:, 1:2]) * inv[:, None]
        fb = (-e1 * duv2[:, 0:1] + e2 * duv1[:, 0:1]) * inv[:, None]
        vt = np.zeros_like(v)
        vb = np.zeros_like(v)
        for k in range(3):
            np.add.at(vt, f[:, k], ft)
            np.add.at(vb, f[:, k], fb)
        vt = vt - vn * (vn * vt).sum(axis=-1, keepdims=True)
        tn = np.linalg.norm(vt, axis=-1, keepdims=True)
        fb_axis = np.where(np.abs(vn[:, 1:2]) < 0.9,
                           np.array([0.0, 1.0, 0.0], dtype=np.float32),
                           np.array([1.0, 0.0, 0.0], dtype=np.float32))
        orth = _norm(np.cross(fb_axis, vn))
        vt = np.where(tn > 1e-6, vt / np.maximum(tn, 1e-6), orth)
        cross_nt = np.cross(vn, vt)
        tsign = np.where((cross_nt * vb).sum(axis=-1) < 0.0, -1.0, 1.0).astype(np.float32)
        return v, f, vn, vt, tsign, uv, ao_v


# ---------------------------------------------------------------------------
# Species 8: True 3D Lacy Woodland Fern (4 real photographed pinna variants!)
# ---------------------------------------------------------------------------
# UV atlas layout inside fern tile (4 distinct photo pinna strips + real rachis + fiddlehead):
#   Pinna variants 0..3: u in [0.01..0.17], [0.19..0.35], [0.37..0.53], [0.55..0.71]
#   Rachis stem:         u in [0.74..0.86]
#   Fiddlehead crown:    u in [0.88..0.99]
FERN_PINNA_STRIPS = [(0.015, 0.165), (0.195, 0.345), (0.375, 0.525), (0.555, 0.705)]


def build_fern_mesh(lod: int) -> tuple[BotMesh, float]:
    rng = np.random.default_rng(801 + lod * 17)
    bm = BotMesh()

    if lod == 0:
        frond_specs = [
            (  5.0, 1.24, 0.86, 0.30, 0.255, 21, False),
            ( 77.0, 1.28, 0.84, 0.34, 0.265, 21, False),
            (148.0, 1.20, 0.88, 0.28, 0.248, 21, False),
            (221.0, 1.26, 0.82, 0.33, 0.260, 21, False),
            (294.0, 1.22, 0.86, 0.30, 0.252, 21, False),
            ( 42.0, 0.84, 0.96, 0.17, 0.195, 17, True),
            (165.0, 0.88, 0.94, 0.19, 0.200, 17, True),
            (282.0, 0.82, 0.98, 0.16, 0.190, 17, True),
        ]
        pinna_segs = 4
        rachis_segs = 10
        rachis_sides = 4
        n_fiddle = 3
    else:
        frond_specs = [
            ( 10.0, 1.24, 0.85, 0.31, 0.265, 13, False),
            (100.0, 1.28, 0.83, 0.33, 0.270, 13, False),
            (190.0, 1.22, 0.87, 0.29, 0.258, 13, False),
            (280.0, 1.26, 0.84, 0.32, 0.264, 13, False),
            ( 55.0, 0.86, 0.95, 0.18, 0.205, 11, True),
            (235.0, 0.84, 0.96, 0.17, 0.200, 11, True),
        ]
        pinna_segs = 3
        rachis_segs = 7
        rachis_sides = 3
        n_fiddle = 0

    for fi_idx, (yaw_deg, reach, height, droop, max_pinna, pairs, is_inner) in enumerate(frond_specs):
        yaw = math.radians(yaw_deg + float(rng.uniform(-5.0, 5.0)))
        twist_max = float(rng.uniform(-0.14, 0.14))
        rad_dir = np.array([math.cos(yaw), 0.0, math.sin(yaw)], dtype=np.float32)
        side_dir = np.array([-math.sin(yaw), 0.0, math.cos(yaw)], dtype=np.float32)
        root_off = rad_dir * (0.025 if is_inner else 0.042) + np.array([0.0, -0.04, 0.0], dtype=np.float32)

        def spine_pt(t: float) -> np.ndarray:
            r = reach * (0.12 * t + 0.88 * (t ** 1.12))
            y = height * math.sin(t * 0.56 * math.pi) - droop * (t ** 2.35)
            sway = math.sin(t * math.pi) * 0.03 * twist_max
            return root_off + rad_dir * r + np.array([0.0, y, 0.0], dtype=np.float32) + side_dir * sway

        ts_r = np.linspace(0.0, 0.97, rachis_segs)
        r_pts = np.stack([spine_pt(float(t)) for t in ts_r], axis=0)
        r_rad = np.linspace(0.014 if not is_inner else 0.011, 0.0022, rachis_segs).astype(np.float32)
        bm.add_tube(r_pts, r_rad, rachis_sides, (0.75, 0.85), (0.04, 0.96), ao_range=(0.20, 0.86), cap_tip=True)

        for pi in range(pairs):
            t = 0.13 + 0.83 * (pi / max(pairs - 1, 1))
            c = spine_pt(t)
            tg = _norm(spine_pt(min(t + 0.025, 1.0)) - spine_pt(max(t - 0.025, 0.0)))
            tw = twist_max * (t - 0.2)
            s_loc = _norm(side_dir * math.cos(tw) + np.array([0.0, math.sin(tw), 0.0], dtype=np.float32))
            up_loc = _norm(np.cross(s_loc, tg))
            if up_loc[1] < 0.0:
                up_loc = -up_loc

            env = math.sin(math.pow(max(t, 0.01), 0.70) * math.pi)
            p_len = max_pinna * (0.18 + 0.82 * env) * float(rng.uniform(0.95, 1.05))
            spacing = (reach * 0.83) / max(pairs, 1)
            p_half_w = min(spacing * 0.39, 0.025 * (0.45 + 0.65 * env))

            ao_base = (0.50 + 0.36 * (t ** 0.80)) * (0.88 if is_inner else 0.98)
            ao_tip  = min(1.0, ao_base + 0.22)

            for sgi, sg in enumerate((-1.0, 1.0)):
                c_p = c + tg * (spacing * 0.16 * sg)
                p_dir = _norm(s_loc * sg + tg * (0.26 + 0.24 * t) + up_loc * (0.18 - 0.08 * t))
                pts_p, wds_p, ups_p = [], [], []
                for k in range(pinna_segs + 1):
                    u_k = k / pinna_segs
                    arc_y = math.sin(u_k * math.pi) * (p_len * 0.08) - (u_k ** 2.2) * (p_len * 0.16)
                    p_k = c_p + p_dir * (p_len * u_k) + up_loc * arc_y
                    w_env = math.sin(math.pow(max(u_k, 0.04), 0.55) * math.pi)
                    scallop = 1.0 + 0.20 * math.sin(u_k * 3.0 * math.pi) if 0 < k < pinna_segs else 1.0
                    w_k = p_half_w * (0.35 + 0.74 * w_env) * scallop if k < pinna_segs else 0.0
                    pts_p.append(p_k)
                    wds_p.append(w_k)
                    ups_p.append(_norm(up_loc + s_loc * (sg * 0.22)))
                strip_id = (fi_idx * 3 + pi * 5 + sgi) % 4
                u_rng = FERN_PINNA_STRIPS[strip_id]
                bm.add_v_blade(np.stack(pts_p, axis=0), np.array(wds_p, dtype=np.float32),
                               np.stack(ups_p, axis=0), keel_depth=0.40,
                               u_range=u_rng, v_range=(0.04, 0.96),
                               ao_range=(ao_base, ao_tip))

        c_end = spine_pt(0.94)
        tg_end = _norm(spine_pt(1.0) - spine_pt(0.90))
        up_end = _norm(np.cross(side_dir, tg_end))
        if up_end[1] < 0.0:
            up_end = -up_end
        tip_pts = np.stack([c_end + tg_end * (0.09 * k / 3.0) - up_end * (0.015 * (k / 3.0) ** 2) for k in range(4)])
        tip_w = np.array([0.014, 0.012, 0.006, 0.0], dtype=np.float32)
        bm.add_v_blade(tip_pts, tip_w, np.tile(up_end, (4, 1)), keel_depth=0.38,
                       u_range=FERN_PINNA_STRIPS[fi_idx % 4], v_range=(0.25, 0.96), ao_range=(0.76, 1.0))

    for fi in range(n_fiddle):
        ang = math.radians(fi * 120.0 + 25.0)
        fd = np.array([math.cos(ang), 0.0, math.sin(ang)], dtype=np.float32)
        pts, rads = [], []
        for k in range(12):
            u = k / 11.0
            if u < 0.55:
                s = u / 0.55
                p = fd * (0.02 + 0.05 * s) + np.array([0.0, -0.02 + 0.24 * s, 0.0], dtype=np.float32)
                r = 0.012 - 0.003 * s
            else:
                s = (u - 0.55) / 0.45
                theta = s * 1.65 * math.pi
                coil_r = 0.032 * (1.0 - 0.55 * s)
                base_c = fd * 0.07 + np.array([0.0, 0.22, 0.0], dtype=np.float32)
                p = base_c + fd * (math.sin(theta) * coil_r) + np.array([0.0, math.cos(theta) * coil_r, 0.0], dtype=np.float32)
                r = 0.011 * (1.0 - 0.35 * s)
            pts.append(p)
            rads.append(r)
        bm.add_tube(np.stack(pts), np.array(rads, dtype=np.float32), 5,
                    (0.89, 0.98), (0.06, 0.94), ao_range=(0.22, 0.62), cap_tip=True)

    return bm, 0.95


def _extract_fern_pinna_strip(scan_img: Image.Image, crop_box: tuple[int, int, int, int],
                              rot_deg: float, w_out: int, h_out: int) -> np.ndarray:
    """Crop one real photographed pinna from fern_scan.jpg, rotate upright, strip neutral grey bg,
    and rectify each horizontal scanline [x_left(y)..x_right(y)] edge-to-edge so the dark central
    vein & scalloped pinnules map cleanly onto the 3D tapered pinna mesh with zero grey bleed."""
    patch = scan_img.crop(crop_box).rotate(rot_deg, resample=Image.Resampling.BICUBIC, expand=True, fillcolor=(85, 85, 85))
    arr = np.asarray(patch, dtype=np.float32) / 255.0
    # Foreground is real fern tissue (green/olive/brown chroma, excluding neutral grey backdrop ~RGB(85,85,85))
    sat = arr.max(axis=-1) - arr.min(axis=-1)
    is_grey_bg = (sat < 0.045) & (np.abs(arr[..., 0] - 0.335) < 0.08) & (np.abs(arr[..., 1] - 0.335) < 0.08)
    fg = (~is_grey_bg) & ((arr[..., 1] - arr[..., 2] > 0.032) | (arr[..., 0] < 0.24) | (sat > 0.055))
    # Isolate ONLY the single largest connected pinna (eliminates neighboring pinna tips poking into crop corners)
    from scipy.ndimage import label as cc_label
    lbl, n_cc = cc_label(fg)
    if n_cc > 1:
        counts = np.bincount(lbl.ravel())
        counts[0] = 0
        fg = lbl == int(np.argmax(counts))
    ys, xs = np.nonzero(fg)
    if len(ys) < 100:
        return np.asarray(patch.resize((w_out, h_out), Image.Resampling.LANCZOS), dtype=np.float32) / 255.0

    y0, y1 = int(ys.min()), int(ys.max()) + 1
    arr = arr[y0:y1]
    fg  = fg[y0:y1]
    # Replace internal grey notches between pinnule sub-lobes with shadowed olive-moss clefts (zero grey!)
    dil = _dilate_rgb(arr, fg, iters=32)
    cleft_tint = np.array([0.74, 0.80, 0.66], dtype=np.float32)
    dil = np.where(fg[..., None], arr, dil * cleft_tint)

    # Rectify each row's foreground span [xl..xr] to full width w_out so 100% of UV space is real photographed leaf!
    h_in = arr.shape[0]
    rect = np.zeros((h_in, w_out, 3), dtype=np.float32)
    last_row = None
    for r in range(h_in):
        cols = np.nonzero(fg[r])[0]
        if len(cols) >= 14:
            xl, xr = int(cols[0]), int(cols[-1]) + 1
            row_img = Image.fromarray((np.clip(dil[r:r+1, xl:xr], 0, 1) * 255).astype(np.uint8)).resize((w_out, 1), Image.Resampling.BILINEAR)
            last_row = np.asarray(row_img, dtype=np.float32)[0] / 255.0
            rect[r] = last_row
        elif last_row is not None:
            rect[r] = last_row
    # Fill any leading empty rows from first valid row
    for r in range(h_in - 1, -1, -1):
        if rect[r].sum() > 0:
            last_row = rect[r]
        elif last_row is not None:
            rect[r] = last_row

    pil_out = Image.fromarray((np.clip(rect, 0, 1) * 255).astype(np.uint8)).resize((w_out, h_out), Image.Resampling.LANCZOS)
    return np.asarray(pil_out, dtype=np.float32) / 255.0


def bake_fern_textures(size: int, scans_dir: Path | None) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Assemble 1024/512 Megascans photographic PBR tile for fern from fern_scan.jpg."""
    scan_p = (scans_dir / "fern_scan.jpg") if scans_dir else None
    if scan_p is None or not scan_p.is_file():
        raise FileNotFoundError(f"Missing fern macro scan: {scan_p}")
    scan = Image.open(scan_p).convert("RGB")
    sw, sh = scan.size  # 1024 x 1024

    alb = np.zeros((size, size, 3), dtype=np.float32)
    sss = np.full((size, size), 0.80, dtype=np.float32)
    # Low harmony (0.34) preserves the authentic muted olive-moss & brown weathering of Khorinis ferns
    harm = np.full((size, size), 0.34, dtype=np.float32)

    # Extract 4 distinct real photographed pinnae from fern_scan.jpg, rotated strictly upright (base=bottom, tip=top)
    pinna_crops = [
        ((int(0.05*sw), int(0.64*sh), int(0.49*sw), int(0.84*sh)), -86.0),  # lower-left lush weathered pinna
        ((int(0.08*sw), int(0.48*sh), int(0.49*sw), int(0.67*sh)), -81.0),  # mid-left deeply veined pinna
        ((int(0.51*sw), int(0.64*sh), int(0.95*sw), int(0.84*sh)),  86.0),  # lower-right mottled pinna
        ((int(0.51*sw), int(0.48*sh), int(0.92*sw), int(0.67*sh)),  81.0),  # mid-right spore-speckled pinna
    ]
    strip_w = int(round(0.18 * size))
    for i, (box, deg) in enumerate(pinna_crops):
        x0 = i * strip_w
        x1 = min(x0 + strip_w, int(round(0.72 * size)))
        patch = _extract_fern_pinna_strip(scan, box, deg, x1 - x0, size)
        alb[:, x0:x1] = patch

    # Tightly cropped real dark-brown fibrous rachis stem (x in 0.495..0.505 -> zero grey backdrop!)
    rx0, rx1 = int(round(0.72 * size)), int(round(0.87 * size))
    rachis_crop = scan.crop((int(0.495*sw), int(0.28*sh), int(0.506*sw), int(0.99*sh))).resize((rx1 - rx0, size), Image.Resampling.LANCZOS)
    alb[:, rx0:rx1] = np.asarray(rachis_crop, dtype=np.float32) / 255.0
    sss[:, rx0:rx1] = 0.28
    harm[:, rx0:rx1] = 0.15

    # Weathered chestnut-brown fiddlehead/crown strip (tight rachis bark warmed to chestnut)
    fx0 = rx1
    fid_arr = np.asarray(rachis_crop.resize((size - fx0, size), Image.Resampling.LANCZOS), dtype=np.float32) / 255.0
    fid_arr[..., 0] = np.clip(fid_arr[..., 0] * 1.45 + 0.04, 0, 1)
    fid_arr[..., 1] = np.clip(fid_arr[..., 1] * 1.15 + 0.02, 0, 1)
    fid_arr[..., 2] = np.clip(fid_arr[..., 2] * 0.85, 0, 1)
    alb[:, fx0:] = fid_arr
    sss[:, fx0:] = 0.22
    harm[:, fx0:] = 0.10

    # Calibrate unlit PBR diffuse reflectance (~0.48 sRGB olive-moss) so fronds read clearly in deep pine shade
    # while keeping dark central veins & brown spore specks crisp (zero neon shift).
    luma_f = 0.25 * alb[..., 0] + 0.60 * alb[..., 1] + 0.15 * alb[..., 2]
    # Preserve dark crevices/veins while lifting mid-leaf foliage to physically accurate diffuse albedo
    lift = 1.18 + 0.42 * np.clip((luma_f - 0.12) / 0.28, 0.0, 1.0)
    alb = np.clip(alb * lift[..., None], 0.0, 0.88)
    return _photo_to_pbr(alb, strength=5.0 * (size / 512.0), base_rough=0.42, rough_span=0.22,
                         ao_floor=0.62, sss_map=sss, harm_map=harm)


# ---------------------------------------------------------------------------
# Species 7: Sleek Connected 3D Meadow Grass Spike / Panicle (real Megascans glumes!)
# ---------------------------------------------------------------------------
# UV atlas layout inside panicle tile (all cropped from real glume_scan.jpg!):
#   Grass blades:  u in [0.01..0.33] (2 distinct photographed ribbed olive-green blade strips)
#   Culm stalks:   u in [0.35..0.47] (real weathered golden-olive fibrous culm)
#   Seed glumes:   u in [0.49..0.99] (4 distinct photographed golden-wheat / sage chaff strips!)
PANICLE_BLADE_STRIPS = [(0.015, 0.160), (0.175, 0.320)]
PANICLE_GLUME_STRIPS = [(0.495, 0.610), (0.625, 0.740), (0.755, 0.870), (0.885, 0.985)]


def build_panicle_mesh(lod: int) -> tuple[BotMesh, float]:
    rng = np.random.default_rng(707 + lod * 19)
    bm = BotMesh()

    if lod == 0:
        n_blades = 24
        blade_segs = 5
        stalk_specs = [
            # (yaw_deg, lean, height, head_len, head_r, n_glumes) — sleek wild meadow grass plumes
            ( 12.0, 0.28, 1.04, 0.34, 0.022, 58),
            ( 95.0, 0.32, 0.95, 0.31, 0.021, 52),
            (178.0, 0.29, 0.99, 0.32, 0.022, 54),
            (256.0, 0.34, 0.89, 0.28, 0.020, 46),
            (322.0, 0.24, 0.83, 0.27, 0.020, 44),
        ]
        stalk_segs = 9
        stalk_sides = 4
    else:
        n_blades = 12
        blade_segs = 4
        stalk_specs = [
            ( 15.0, 0.28, 1.04, 0.34, 0.024, 26),
            (115.0, 0.32, 0.95, 0.31, 0.023, 24),
            (225.0, 0.29, 0.97, 0.32, 0.023, 26),
            (315.0, 0.27, 0.87, 0.28, 0.022, 22),
        ]
        stalk_segs = 6
        stalk_sides = 3

    for bi in range(n_blades):
        ang = (bi / n_blades) * 2.0 * math.pi + float(rng.uniform(-0.18, 0.18))
        d_rad = np.array([math.cos(ang), 0.0, math.sin(ang)], dtype=np.float32)
        b_len = float(rng.uniform(0.36, 0.62))
        b_arch = float(rng.uniform(0.38, 0.74))
        b_w = float(rng.uniform(0.014, 0.022))
        root = d_rad * float(rng.uniform(0.01, 0.055)) + np.array([0.0, -0.025, 0.0], dtype=np.float32)

        pts, wds, ups = [], [], []
        for k in range(blade_segs + 1):
            u = k / blade_segs
            r = b_len * (0.28 * u + 0.72 * (u ** 1.35)) * b_arch
            y = b_len * math.sin(u * 0.58 * math.pi) - (u ** 2.2) * b_len * 0.26 * b_arch
            pts.append(root + d_rad * r + np.array([0.0, y, 0.0], dtype=np.float32))
            wds.append(b_w * (1.0 - 0.88 * (u ** 1.25)) if k < blade_segs else 0.0)
            ups.append(_norm(np.array([0.0, 1.0, 0.0], dtype=np.float32) - d_rad * (0.45 * u)))
        bm.add_v_blade(np.stack(pts), np.array(wds, dtype=np.float32), np.stack(ups),
                       keel_depth=0.45, u_range=PANICLE_BLADE_STRIPS[bi % 2], v_range=(0.04, 0.96),
                       ao_range=(0.22, 0.94))

    golden_angle = 2.39996323
    for si_idx, (yaw_deg, lean, height, head_len, head_r, n_glumes) in enumerate(stalk_specs):
        yaw = math.radians(yaw_deg + float(rng.uniform(-6.0, 6.0)))
        d_rad = np.array([math.cos(yaw), 0.0, math.sin(yaw)], dtype=np.float32)
        root = d_rad * 0.025 + np.array([0.0, -0.025, 0.0], dtype=np.float32)

        def culm_pt(t: float) -> np.ndarray:
            # Graceful natural droop in the top third under seedhead weight
            r = lean * (t ** 1.75)
            y = height * t - 0.14 * lean * (t ** 3.2)
            return root + d_rad * r + np.array([0.0, y, 0.0], dtype=np.float32)

        ts_s = np.linspace(0.0, 0.99, stalk_segs)
        s_pts = np.stack([culm_pt(float(t)) for t in ts_s], axis=0)
        s_rad = np.linspace(0.0095, 0.0032, stalk_segs).astype(np.float32)
        bm.add_tube(s_pts, s_rad, stalk_sides, (0.36, 0.46), (0.04, 0.96), ao_range=(0.24, 0.88), cap_tip=True)

        t_sh = float(rng.uniform(0.32, 0.48))
        sh_root = culm_pt(t_sh)
        sh_ang = yaw + float(rng.uniform(0.8, 2.4))
        sh_dir = np.array([math.cos(sh_ang), 0.0, math.sin(sh_ang)], dtype=np.float32)
        sh_pts = np.stack([sh_root + sh_dir * (0.19 * u) + np.array([0.0, 0.13 * math.sin(u * 0.65 * math.pi), 0.0], dtype=np.float32)
                           for u in np.linspace(0.0, 1.0, 4)])
        sh_w = np.array([0.011, 0.012, 0.007, 0.0], dtype=np.float32)
        bm.add_v_blade(sh_pts, sh_w, np.tile(np.array([0.0, 1.0, 0.0], dtype=np.float32), (4, 1)),
                       keel_depth=0.40, u_range=PANICLE_BLADE_STRIPS[si_idx % 2], v_range=(0.12, 0.94), ao_range=(0.45, 0.92))

        t_start = max(0.58, 1.0 - head_len / height)
        for gi in range(n_glumes):
            u = gi / max(n_glumes - 1, 1)
            t_g = t_start + (0.985 - t_start) * u
            c = culm_pt(t_g)
            tg = _norm(culm_pt(min(t_g + 0.02, 1.0)) - culm_pt(max(t_g - 0.02, 0.0)))
            ref = np.array([1.0, 0.0, 0.0], dtype=np.float32) if abs(float(tg[0])) < 0.85 else np.array([0.0, 0.0, 1.0], dtype=np.float32)
            r_ax = _norm(np.cross(ref, tg))
            f_ax = _norm(np.cross(tg, r_ax))

            phi = gi * golden_angle + float(rng.uniform(-0.22, 0.22))
            out_dir = _norm(r_ax * math.cos(phi) + f_ax * math.sin(phi))
            side_g  = _norm(np.cross(tg, out_dir))

            # Organic varied lanceolate spikelet glumes (sleeker, narrower, pointed with subtle natural irregularity!)
            env = math.sin(math.pow(max(u, 0.04), 0.68) * math.pi)
            jit = float(rng.uniform(0.82, 1.20))
            g_len = head_r * (1.75 + 2.15 * env) * jit
            g_w   = head_r * (0.24 + 0.28 * env) * float(rng.uniform(0.85, 1.15))
            g_th  = g_w * 0.62

            spread = float(rng.uniform(0.32, 0.52)) * (1.0 - 0.35 * u)
            g_axis = _norm(tg * (0.90 + 0.06 * u) + out_dir * spread)
            g_up   = _norm(np.cross(side_g, g_axis))

            p_base = c + out_dir * 0.0015
            p_mid  = p_base + g_axis * (g_len * 0.38)
            p_tip  = p_base + g_axis * g_len + out_dir * (g_len * 0.09)
            ao_b   = 0.44 + 0.22 * u
            ao_t   = 0.84 + 0.16 * u

            u0, u1 = PANICLE_GLUME_STRIPS[(si_idx * 3 + gi) % 4]
            um = 0.5 * (u0 + u1)
            v_shift = float(rng.uniform(0.0, 0.42))
            vb = bm.add_vert(p_base,               um, v_shift + 0.02, ao_b)
            v0 = bm.add_vert(p_mid + g_up * g_th,  um, v_shift + 0.28, ao_t)
            v1 = bm.add_vert(p_mid + side_g * g_w, u1, v_shift + 0.28, 0.5 * (ao_b + ao_t))
            v2 = bm.add_vert(p_mid - g_up * g_th,  um, v_shift + 0.28, ao_b)
            v3 = bm.add_vert(p_mid - side_g * g_w, u0, v_shift + 0.28, 0.5 * (ao_b + ao_t))
            vt = bm.add_vert(p_tip,                um, v_shift + 0.54, ao_t)

            bm.add_tri(vb, v0, v1); bm.add_tri(vb, v1, v2); bm.add_tri(vb, v2, v3); bm.add_tri(vb, v3, v0)
            bm.add_tri(v0, vt, v1); bm.add_tri(v1, vt, v2); bm.add_tri(v2, vt, v3); bm.add_tri(v3, vt, v0)

    return bm, 1.02


def bake_panicle_textures(size: int, scans_dir: Path | None) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Assemble 1024/512 Megascans photographic PBR tile for panicle from glume_scan.jpg."""
    scan_p = (scans_dir / "glume_scan.jpg") if scans_dir else None
    if scan_p is None or not scan_p.is_file():
        raise FileNotFoundError(f"Missing grass glume macro scan: {scan_p}")
    scan = Image.open(scan_p).convert("RGB")
    sw, sh = scan.size  # 1024 x 1024

    alb = np.zeros((size, size, 3), dtype=np.float32)
    sss = np.full((size, size), 0.72, dtype=np.float32)
    harm = np.full((size, size), 0.22, dtype=np.float32)

    # 2 real photographed ribbed olive-green grass blade strips (from vertical green stalks in glume_scan.jpg)
    blade_crops = [
        (int(0.112*sw), 0, int(0.168*sw), sh),  # left ribbed olive grass blade
        (int(0.896*sw), 0, int(0.952*sw), sh),  # right ribbed sage-green grass blade
    ]
    b_w = int(round(0.17 * size))
    for i, box in enumerate(blade_crops):
        x0, x1 = i * b_w, (i + 1) * b_w
        patch = scan.crop(box).resize((x1 - x0, size), Image.Resampling.LANCZOS)
        alb[:, x0:x1] = np.asarray(patch, dtype=np.float32) / 255.0
        sss[:, x0:x1] = 0.76
        harm[:, x0:x1] = 0.55

    # Real weathered golden-olive fibrous culm stalk strip
    sx0, sx1 = 2 * b_w, int(round(0.48 * size))
    stalk_patch = scan.crop((int(0.625*sw), 0, int(0.668*sw), sh)).resize((sx1 - sx0, size), Image.Resampling.LANCZOS)
    alb[:, sx0:sx1] = np.asarray(stalk_patch, dtype=np.float32) / 255.0
    sss[:, sx0:sx1] = 0.45
    harm[:, sx0:sx1] = 0.35

    # 4 distinct real photographed golden-wheat & olive-sage chaff glume strips (with dark grooves & weathering flecks!)
    glume_crops = [
        (int(0.175*sw), 0, int(0.320*sw), sh),  # olive-green & golden mixed glumes
        (int(0.385*sw), 0, int(0.530*sw), sh),  # warm golden weathered glumes with brown flecks
        (int(0.515*sw), 0, int(0.635*sw), sh),  # sunlit papery chaff glumes
        (int(0.735*sw), 0, int(0.875*sw), sh),  # crisp ribbed oat-straw glumes
    ]
    g_start = sx1
    g_w = (size - g_start) // 4
    for i, box in enumerate(glume_crops):
        x0 = g_start + i * g_w
        x1 = size if i == 3 else (x0 + g_w)
        patch = scan.crop(box).resize((x1 - x0, size), Image.Resampling.LANCZOS)
        alb[:, x0:x1] = np.asarray(patch, dtype=np.float32) / 255.0
        sss[:, x0:x1] = 0.68
        harm[:, x0:x1] = 0.18

    alb = np.clip(alb * 1.08, 0.0, 0.96)
    return _photo_to_pbr(alb, strength=5.4 * (size / 512.0), base_rough=0.52, rough_span=0.28,
                         ao_floor=0.54, sss_map=sss, harm_map=harm)


def export_species(out_dir: Path, name: str, builder, tex_baker, scans_dir: Path | None):
    for lod, tsize in [(0, 1024), (1, 512)]:
        bm, max_y = builder(lod)
        v, f, vn, vt, tsign, uv, ao_v = bm.finalize()
        alb, nrm, orm = tex_baker(tsize, scans_dir)

        hfrac = np.clip(v[:, 1] / max(max_y, 1e-4), 0.0, 1.0)
        rad = np.sqrt(v[:, 0] * v[:, 0] + v[:, 2] * v[:, 2])
        root_lock = np.clip((hfrac - 0.03) / 0.14, 0.0, 1.0)
        wflex = np.clip(root_lock * (np.power(hfrac, 1.18) + 0.18 * rad), 0.0, 1.25).astype(np.float32)

        sd = out_dir / f"{name}_lod{lod}"
        sd.mkdir(parents=True, exist_ok=True)
        np.savez(sd / "override.npz",
                 v=v, f=f, n=vn, t=vt, tsign=tsign, uv=uv,
                 wflex=wflex, hfrac=hfrac.astype(np.float32), ao_v=ao_v,
                 alb=alb, nrm=nrm, orm=orm)
        if lod == 0:
            Image.fromarray((np.clip(alb, 0, 1) * 255).astype(np.uint8)).save(sd / "tile_albedo.png")
            Image.fromarray((np.clip(nrm, 0, 1) * 255).astype(np.uint8)).save(sd / "tile_normal.png")
        print(f"  built {name} LOD{lod}: {len(v)} v, {len(f)} tris, tile {tsize}x{tsize}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--scans-dir", type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    export_species(args.out_dir, "fern",    build_fern_mesh,    bake_fern_textures,    args.scans_dir)
    export_species(args.out_dir, "panicle", build_panicle_mesh, bake_panicle_textures, args.scans_dir)


if __name__ == "__main__":
    main()
