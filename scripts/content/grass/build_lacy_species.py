#!/usr/bin/env python3
"""Generate true 3D lacy woodland fern (Dryopteris filix-mas) and solid connected 3D meadow grass spike/panicle
for the 2-LOD 4K PBR grass flora mesh pack (species 7: panicle, species 8: fern).

Unlike single-view AI reconstruction on ultra-fine openwork foliage (which merges ~350 fern pinnae into a
solid sheet or detaches hair-thin oat pedicels into floating shards), these procedural botanical meshes
construct every pinna, rachis, fiddlehead, V-trough grass blade, stalk, and overlapping spikelet glume as
100% connected, watertight-free 3D solid geometry with real empty air gaps between leaflets and zero discard.

Writes per-LOD ready-to-pack NPZ + PBR tile maps (albedo sRGB, OpenGL tangent-space normal, ORM RGBA) into
--out-dir/{fern,panicle}_lod{0,1}/ so build_flora_mesh_pack.py can drop them straight into the 4K atlas.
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


def _linear_to_srgb(c: np.ndarray) -> np.ndarray:
    c = np.clip(c, 0.0, 1.0)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * np.power(np.maximum(c, 1e-8), 1.0 / 2.4) - 0.055)


class BotMesh:
    """Compact Y-up botanical 3D mesh builder with analytic UVs, vertex normals, and tangents."""

    def __init__(self) -> None:
        self.pos: list[tuple[float, float, float]] = []
        self.uv:  list[tuple[float, float]] = []
        self.col_hint: list[float] = []  # extra per-vert AO multiplier (e.g. heart occlusion)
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
        """3-vertex-wide physical V-trough leaf/blade terminating in a sharp pointed tip."""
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
            ao_c = (ao_range[0] + (ao_range[1] - ao_range[0]) * t) * 0.84  # recessed midrib slightly darker
            ao_e = (ao_range[0] + (ao_range[1] - ao_range[0]) * t)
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

        # Compute smooth vertex normals
        v0, v1, v2 = v[f[:, 0]], v[f[:, 1]], v[f[:, 2]]
        fn = np.cross(v1 - v0, v2 - v0)
        vn = np.zeros_like(v)
        np.add.at(vn, f[:, 0], fn)
        np.add.at(vn, f[:, 1], fn)
        np.add.at(vn, f[:, 2], fn)
        vn = _norm(vn)

        # Compute vertex tangents & bitangent sign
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
# Species 8: True 3D Lacy Woodland Fern (Dryopteris filix-mas)
# ---------------------------------------------------------------------------
# UV atlas layout inside the fern tile (u in [0,1], v in [0,1] bottom-to-top):
#   u in [0.02..0.52]: Pinnate leaflet (pinna) — central midrib at u=0.27, scalloped/serrated sub-lobes + lateral veins
#   u in [0.56..0.78]: Fibrous dark olive-brown rachis / frond stem
#   u in [0.82..0.98]: Fuzzy chestnut-brown coiled fiddlehead (crozier)

def build_fern_mesh(lod: int) -> tuple[BotMesh, float]:
    rng = np.random.default_rng(801 + lod * 17)
    bm = BotMesh()

    if lod == 0:
        # 8 lush arching fronds (5 outer sweeping + 3 inner upright) = ~4,950 tris
        frond_specs = [
            # (yaw_deg, reach, height, droop, max_pinna, pairs, is_inner)
            (  5.0, 1.24, 0.86, 0.30, 0.255, 21, False),
            ( 77.0, 1.28, 0.84, 0.34, 0.265, 21, False),
            (148.0, 1.20, 0.88, 0.28, 0.248, 21, False),
            (221.0, 1.26, 0.82, 0.33, 0.260, 21, False),
            (294.0, 1.22, 0.86, 0.30, 0.252, 21, False),
            ( 42.0, 0.84, 0.96, 0.17, 0.195, 17, True),
            (165.0, 0.88, 0.94, 0.19, 0.200, 17, True),
            (282.0, 0.82, 0.98, 0.16, 0.190, 17, True),
        ]
        pinna_segs = 4   # 3-wide V-trough x 4 segs = 14 tris per pinna!
        rachis_segs = 10
        rachis_sides = 4
        n_fiddle = 3
    else:
        # LOD1: 6 graceful fronds x 13 pairs = ~2,080 tris (still 100% lacy separated 3D pinnae!)
        frond_specs = [
            ( 10.0, 1.24, 0.85, 0.31, 0.265, 13, False),
            (100.0, 1.28, 0.83, 0.33, 0.270, 13, False),
            (190.0, 1.22, 0.87, 0.29, 0.258, 13, False),
            (280.0, 1.26, 0.84, 0.32, 0.264, 13, False),
            ( 55.0, 0.86, 0.95, 0.18, 0.205, 11, True),
            (235.0, 0.84, 0.96, 0.17, 0.200, 11, True),
        ]
        pinna_segs = 3   # 10 tris per pinna
        rachis_segs = 7
        rachis_sides = 3
        n_fiddle = 0

    for yaw_deg, reach, height, droop, max_pinna, pairs, is_inner in frond_specs:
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

        # 1. Real 3D tapered cylindrical rachis stalk
        ts_r = np.linspace(0.0, 0.97, rachis_segs)
        r_pts = np.stack([spine_pt(float(t)) for t in ts_r], axis=0)
        r_rad = np.linspace(0.014 if not is_inner else 0.011, 0.0022, rachis_segs).astype(np.float32)
        bm.add_tube(r_pts, r_rad, rachis_sides, (0.58, 0.76), (0.04, 0.96), ao_range=(0.18, 0.85), cap_tip=True)

        # 2. Separated 3D V-folded serrated pinnae (leaflets) with real air gaps between every single pair!
        for pi in range(pairs):
            t = 0.13 + 0.83 * (pi / max(pairs - 1, 1))
            c = spine_pt(t)
            tg = _norm(spine_pt(min(t + 0.025, 1.0)) - spine_pt(max(t - 0.025, 0.0)))
            # Gentle organic twist along frond
            tw = twist_max * (t - 0.2)
            s_loc = _norm(side_dir * math.cos(tw) + np.array([0.0, math.sin(tw), 0.0], dtype=np.float32))
            up_loc = _norm(np.cross(s_loc, tg))
            if up_loc[1] < 0.0:
                up_loc = -up_loc

            # Classic Dryopteris lanceolate envelope: narrow at base, broadest at t~0.36, long tapered tip
            env = math.sin(math.pow(max(t, 0.01), 0.70) * math.pi)
            p_len = max_pinna * (0.18 + 0.82 * env) * float(rng.uniform(0.95, 1.05))
            # Keep pinna half-width strictly below 0.39 * inter-pair spacing so crisp AIR GAPS show between leaflets!
            spacing = (reach * 0.83) / max(pairs, 1)
            p_half_w = min(spacing * 0.38, 0.024 * (0.45 + 0.65 * env))

            # Deep natural shuttlecock AO: dark inside base (0.20..0.38), bright on arching outer tips (0.85..1.0)
            ao_base = (0.22 + 0.50 * (t ** 0.85)) * (0.78 if is_inner else 0.96)
            ao_tip  = min(1.0, ao_base + 0.30)

            for sg in (-1.0, 1.0):
                # Alternate pinnae slightly along rachis like real ferns
                c_p = c + tg * (spacing * 0.16 * sg)
                # Sweep forward along frond + slight V-dihedral upward cup + graceful tip droop
                p_dir = _norm(s_loc * sg + tg * (0.26 + 0.24 * t) + up_loc * (0.18 - 0.08 * t))
                pts_p = []
                wds_p = []
                ups_p = []
                for k in range(pinna_segs + 1):
                    u_k = k / pinna_segs
                    # Gentle arch + natural droop at pinna tip
                    arc_y = math.sin(u_k * math.pi) * (p_len * 0.08) - (u_k ** 2.2) * (p_len * 0.16)
                    p_k = c_p + p_dir * (p_len * u_k) + up_loc * arc_y
                    # Scalloped botanical leaflet profile (broad base lobes tapering to pointed tip)
                    w_env = math.sin(math.pow(max(u_k, 0.04), 0.55) * math.pi)
                    scallop = 1.0 + 0.18 * math.sin(u_k * 3.0 * math.pi) if k > 0 and k < pinna_segs else 1.0
                    w_k = p_half_w * (0.35 + 0.72 * w_env) * scallop if k < pinna_segs else 0.0
                    pts_p.append(p_k)
                    wds_p.append(w_k)
                    ups_p.append(_norm(up_loc + s_loc * (sg * 0.22)))
                v_lo = 0.04 + 0.18 * t  # maps young tip pinnae slightly brighter in the texture tile
                v_hi = min(0.96, v_lo + 0.72)
                bm.add_v_blade(np.stack(pts_p, axis=0), np.array(wds_p, dtype=np.float32),
                               np.stack(ups_p, axis=0), keel_depth=0.42,
                               u_range=(0.04, 0.50), v_range=(v_lo, v_hi),
                               ao_range=(ao_base, ao_tip))

        # Terminal apical leaflet at frond tip
        c_end = spine_pt(0.94)
        tg_end = _norm(spine_pt(1.0) - spine_pt(0.90))
        up_end = _norm(np.cross(side_dir, tg_end))
        if up_end[1] < 0.0:
            up_end = -up_end
        tip_pts = np.stack([c_end + tg_end * (0.09 * k / 3.0) - up_end * (0.015 * (k / 3.0) ** 2) for k in range(4)])
        tip_w = np.array([0.014, 0.012, 0.006, 0.0], dtype=np.float32)
        bm.add_v_blade(tip_pts, tip_w, np.tile(up_end, (4, 1)), keel_depth=0.38,
                       u_range=(0.04, 0.50), v_range=(0.25, 0.96), ao_range=(0.75, 1.0))

    # 3. Central coiled brown fiddleheads (croziers) emerging from the crown
    for fi in range(n_fiddle):
        ang = math.radians(fi * 120.0 + 25.0)
        fd = np.array([math.cos(ang), 0.0, math.sin(ang)], dtype=np.float32)
        pts = []
        rads = []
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
                    (0.84, 0.96), (0.06, 0.94), ao_range=(0.20, 0.58), cap_tip=True)

    return bm, 0.95


def bake_fern_textures(size: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Synthesize crisp botanical 1024/512 PBR tile maps (sRGB albedo, OpenGL TS normal, ORM RGBA) for fern."""
    yy, xx = np.meshgrid(np.linspace(0.0, 1.0, size, dtype=np.float32),
                         np.linspace(0.0, 1.0, size, dtype=np.float32), indexing="ij")
    u = xx
    v = 1.0 - yy  # v=0 base, v=1 tip

    alb = np.zeros((size, size, 3), dtype=np.float32)
    hmap = np.zeros((size, size), dtype=np.float32)
    rough = np.full((size, size), 0.44, dtype=np.float32)
    sss = np.full((size, size), 0.74, dtype=np.float32)
    harm = np.full((size, size), 0.94, dtype=np.float32)

    # Organic chlorophyll noise (multi-octave deterministic sin-hash)
    n1 = 0.5 + 0.5 * np.sin(u * 37.0 + np.sin(v * 29.0) * 1.7) * np.cos(v * 41.0 - u * 19.0)
    n2 = 0.5 + 0.5 * np.sin(u * 93.0 - v * 71.0) * np.cos(u * 61.0 + v * 83.0)

    # Region A: Pinna leaflet (u < 0.54)
    u_p = np.clip((u - 0.04) / 0.46, 0.0, 1.0)
    du = np.abs(u_p - 0.5) * 2.0  # 0 at center midrib, 1 at serrated margin
    midrib = np.exp(-((du / 0.08) ** 2))
    # Paired lateral pinnule lobes & secondary veins curving forward toward tip
    vein_phase = (v * 14.0 - du * 1.45) * (2.0 * math.pi)
    lobe_ridge = 0.5 + 0.5 * np.sin(vein_phase)
    fine_vein = np.power(np.maximum(0.0, np.cos(vein_phase * 2.0)), 6.0) * (1.0 - midrib)

    # Rich deep forest-fern green -> fresh luminous olive-emerald tips
    col_base = np.array([0.055, 0.135, 0.026], dtype=np.float32)
    col_mid  = np.array([0.110, 0.255, 0.042], dtype=np.float32)
    col_tip  = np.array([0.195, 0.355, 0.068], dtype=np.float32)
    col_rib  = np.array([0.140, 0.215, 0.055], dtype=np.float32)

    t_col = np.clip(v * 0.85 + 0.15 * du, 0.0, 1.0)[..., None]
    pin_col = np.where(t_col < 0.5,
                       col_base + (col_mid - col_base) * (t_col * 2.0),
                       col_mid + (col_tip - col_mid) * ((t_col - 0.5) * 2.0))
    pin_col = pin_col * (0.86 + 0.24 * lobe_ridge[..., None] + 0.08 * (n1[..., None] - 0.5))
    pin_col = pin_col * (1.0 - 0.55 * midrib[..., None]) + col_rib * (0.55 * midrib[..., None])
    pin_col = pin_col * (1.0 + 0.14 * fine_vein[..., None])

    pin_h = 0.35 * midrib + 0.45 * lobe_ridge * (1.0 - 0.3 * du) + 0.18 * fine_vein + 0.05 * n2
    pin_r = 0.38 + 0.14 * (1.0 - lobe_ridge) + 0.06 * midrib + 0.05 * (n1 - 0.5)
    pin_s = 0.72 + 0.14 * v - 0.25 * midrib

    # Region B: Fibrous olive-brown rachis stem (0.54 <= u < 0.80)
    u_r = np.clip((u - 0.56) / 0.22, 0.0, 1.0)
    fib = 0.5 + 0.5 * np.sin(u_r * 50.0 + n1 * 2.0)
    stem_lo = np.array([0.075, 0.060, 0.028], dtype=np.float32)
    stem_hi = np.array([0.135, 0.215, 0.052], dtype=np.float32)
    stem_col = stem_lo + (stem_hi - stem_lo) * (v[..., None] ** 0.7)
    stem_col *= (0.85 + 0.25 * fib[..., None])
    stem_h = 0.25 * fib
    stem_r = np.full((size, size), 0.62, dtype=np.float32)
    stem_s = np.full((size, size), 0.35, dtype=np.float32)

    # Region C: Chestnut-brown coiled fiddleheads (u >= 0.80)
    fid_lo = np.array([0.110, 0.065, 0.030], dtype=np.float32)
    fid_hi = np.array([0.210, 0.140, 0.062], dtype=np.float32)
    fid_col = (fid_lo + (fid_hi - fid_lo) * n1[..., None]) * (0.82 + 0.30 * n2[..., None])
    fid_h = 0.35 * n2
    fid_r = np.full((size, size), 0.78, dtype=np.float32)
    fid_s = np.full((size, size), 0.22, dtype=np.float32)

    m_pin = u < 0.54
    m_st  = (u >= 0.54) & (u < 0.80)
    m_fid = u >= 0.80

    alb[m_pin] = pin_col[m_pin]
    alb[m_st]  = stem_col[m_st]
    alb[m_fid] = fid_col[m_fid]
    hmap[m_pin] = pin_h[m_pin]
    hmap[m_st]  = stem_h[m_st]
    hmap[m_fid] = fid_h[m_fid]
    rough[m_pin] = pin_r[m_pin]
    rough[m_st]  = stem_r[m_st]
    rough[m_fid] = fid_r[m_fid]
    sss[m_pin]   = pin_s[m_pin]
    sss[m_st]    = stem_s[m_st]
    sss[m_fid]   = fid_s[m_fid]
    harm[m_fid]  = 0.15

    # Sharp botanical tangent-space normal map from heightfield (OpenGL +Y)
    strength = 4.2 * (size / 512.0)
    dh_du = (np.roll(hmap, -1, axis=1) - np.roll(hmap, 1, axis=1)) * 0.5 * strength
    dh_dv = (np.roll(hmap, 1, axis=0) - np.roll(hmap, -1, axis=0)) * 0.5 * strength
    nx = -dh_du
    ny = -dh_dv
    nz = np.ones_like(nx)
    nlen = np.sqrt(nx * nx + ny * ny + nz * nz)
    nrm = np.stack([nx / nlen, ny / nlen, nz / nlen], axis=-1) * 0.5 + 0.5

    # Tile-level base AO (vertex AO is multiplied in during vertex-to-tile or per-pixel bake)
    ao_tex = np.ones((size, size), dtype=np.float32)
    ao_tex[m_pin] = np.clip(0.76 + 0.24 * lobe_ridge[m_pin] - 0.12 * midrib[m_pin], 0.55, 1.0)
    ao_tex[m_st]  = 0.72 + 0.20 * v[m_st]
    ao_tex[m_fid] = 0.65 + 0.25 * n1[m_fid]

    orm = np.stack([ao_tex, np.clip(rough, 0.28, 0.90), np.clip(sss, 0.15, 0.90), np.clip(harm, 0.0, 1.0)], axis=-1)
    return _linear_to_srgb(alb).astype(np.float32), nrm.astype(np.float32), orm.astype(np.float32)


# ---------------------------------------------------------------------------
# Species 7: Solid Connected 3D Meadow Grass Spike / Panicle (Alopecurus / Phleum / Wild Grass)
# ---------------------------------------------------------------------------
# UV atlas layout inside the panicle tile:
#   u in [0.02..0.44]: Arching green grass blades & stem sheaths (parallel venation)
#   u in [0.48..0.64]: Smooth slender golden-green grass culm stalks
#   u in [0.68..0.98]: Plump overlapping golden-amber / warm sage seedhead glumes & awns

def build_panicle_mesh(lod: int) -> tuple[BotMesh, float]:
    rng = np.random.default_rng(707 + lod * 19)
    bm = BotMesh()

    if lod == 0:
        n_blades = 24
        blade_segs = 5
        stalk_specs = [
            # (yaw_deg, lean, height, head_len, head_r, n_glumes) — sleek graceful wild meadow grass spikes
            ( 12.0, 0.24, 1.04, 0.32, 0.028, 56),
            ( 95.0, 0.28, 0.96, 0.30, 0.027, 52),
            (178.0, 0.25, 1.00, 0.31, 0.028, 54),
            (256.0, 0.30, 0.90, 0.27, 0.026, 46),
            (322.0, 0.20, 0.84, 0.26, 0.025, 44),
        ]
        stalk_segs = 8
        stalk_sides = 4
    else:
        n_blades = 12
        blade_segs = 4
        stalk_specs = [
            ( 15.0, 0.24, 1.04, 0.32, 0.030, 26),
            (115.0, 0.28, 0.96, 0.30, 0.029, 24),
            (225.0, 0.25, 0.98, 0.31, 0.029, 26),
            (315.0, 0.24, 0.88, 0.27, 0.028, 22),
        ]
        stalk_segs = 6
        stalk_sides = 3

    # 1. Dense fountain tussock of 3D V-trough arching grass blades rooted cleanly in ground
    for bi in range(n_blades):
        ang = (bi / n_blades) * 2.0 * math.pi + float(rng.uniform(-0.18, 0.18))
        d_rad = np.array([math.cos(ang), 0.0, math.sin(ang)], dtype=np.float32)
        b_len = float(rng.uniform(0.36, 0.62))
        b_arch = float(rng.uniform(0.35, 0.72))
        b_w = float(rng.uniform(0.015, 0.024))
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
                       keel_depth=0.45, u_range=(0.04, 0.42), v_range=(0.04, 0.96),
                       ao_range=(0.20, 0.94))

    # 2. Sturdy continuous 3D stalks + tightly attached overlapping 3D seedhead glumes (ZERO floating shards!)
    golden_angle = 2.39996323
    for yaw_deg, lean, height, head_len, head_r, n_glumes in stalk_specs:
        yaw = math.radians(yaw_deg + float(rng.uniform(-6.0, 6.0)))
        d_rad = np.array([math.cos(yaw), 0.0, math.sin(yaw)], dtype=np.float32)
        root = d_rad * 0.025 + np.array([0.0, -0.025, 0.0], dtype=np.float32)

        def culm_pt(t: float) -> np.ndarray:
            r = lean * (t ** 1.65)
            y = height * t - 0.08 * lean * (t ** 3.0)
            return root + d_rad * r + np.array([0.0, y, 0.0], dtype=np.float32)

        # Continuous cylindrical stalk running all the way through the seedhead core!
        ts_s = np.linspace(0.0, 0.98, stalk_segs)
        s_pts = np.stack([culm_pt(float(t)) for t in ts_s], axis=0)
        s_rad = np.linspace(0.011, 0.0045, stalk_segs).astype(np.float32)
        bm.add_tube(s_pts, s_rad, stalk_sides, (0.50, 0.62), (0.04, 0.96), ao_range=(0.22, 0.88), cap_tip=True)

        # One stem-sheath leaf halfway up each stalk
        t_sh = float(rng.uniform(0.32, 0.48))
        sh_root = culm_pt(t_sh)
        sh_ang = yaw + float(rng.uniform(0.8, 2.4))
        sh_dir = np.array([math.cos(sh_ang), 0.0, math.sin(sh_ang)], dtype=np.float32)
        sh_pts = np.stack([sh_root + sh_dir * (0.20 * u) + np.array([0.0, 0.14 * math.sin(u * 0.65 * math.pi), 0.0], dtype=np.float32)
                           for u in np.linspace(0.0, 1.0, 4)])
        sh_w = np.array([0.013, 0.014, 0.008, 0.0], dtype=np.float32)
        bm.add_v_blade(sh_pts, sh_w, np.tile(np.array([0.0, 1.0, 0.0], dtype=np.float32), (4, 1)),
                       keel_depth=0.40, u_range=(0.04, 0.42), v_range=(0.12, 0.94), ao_range=(0.45, 0.92))

        # Plush, tightly overlapping 3D wheat/meadow-foxtail/brome spikehead physically anchored to the culm!
        t_start = max(0.62, 1.0 - head_len / height)
        for gi in range(n_glumes):
            u = gi / max(n_glumes - 1, 1)
            t_g = t_start + (0.98 - t_start) * u
            c = culm_pt(t_g)
            tg = _norm(culm_pt(min(t_g + 0.02, 1.0)) - culm_pt(max(t_g - 0.02, 0.0)))
            ref = np.array([1.0, 0.0, 0.0], dtype=np.float32) if abs(float(tg[0])) < 0.85 else np.array([0.0, 0.0, 1.0], dtype=np.float32)
            r_ax = _norm(np.cross(ref, tg))
            f_ax = _norm(np.cross(tg, r_ax))

            phi = gi * golden_angle + float(rng.uniform(-0.15, 0.15))
            out_dir = _norm(r_ax * math.cos(phi) + f_ax * math.sin(phi))
            side_g  = _norm(np.cross(tg, out_dir))

            # Full spindle envelope: fuller in lower-middle, tapering to pointed plume tip
            env = math.sin(math.pow(max(u, 0.04), 0.72) * math.pi)
            g_len = head_r * (1.25 + 1.55 * env)
            g_w   = head_r * (0.28 + 0.34 * env)
            g_th  = g_w * 0.65  # TRUE 3D plump grain thickness (NEVER a flat paper diamond!)

            # Glume grows directly FROM the stalk surface sleekly upward & outward at ~26 deg
            g_axis = _norm(tg * (0.86 + 0.09 * u) + out_dir * (0.48 - 0.14 * u))
            g_up   = _norm(np.cross(side_g, g_axis))

            # 3D 4-sided faceted plump grain (8 tris per glume, rooted right inside the culm!)
            p_base = c + out_dir * 0.002
            p_mid  = p_base + g_axis * (g_len * 0.44)
            p_tip  = p_base + g_axis * g_len + out_dir * (g_len * 0.12)
            ao_b   = 0.28 + 0.25 * u  # deep occlusion tucked against central rachis
            ao_t   = 0.78 + 0.22 * u

            vb = bm.add_vert(p_base, 0.83, 0.06, ao_b)
            v0 = bm.add_vert(p_mid + g_up * g_th,    0.83, 0.52, ao_t)
            v1 = bm.add_vert(p_mid + side_g * g_w,   0.96, 0.52, 0.5 * (ao_b + ao_t))
            v2 = bm.add_vert(p_mid - g_up * g_th,    0.83, 0.52, ao_b)
            v3 = bm.add_vert(p_mid - side_g * g_w,   0.70, 0.52, 0.5 * (ao_b + ao_t))
            vt = bm.add_vert(p_tip,                  0.83, 0.96, ao_t)

            bm.add_tri(vb, v0, v1); bm.add_tri(vb, v1, v2); bm.add_tri(vb, v2, v3); bm.add_tri(vb, v3, v0)
            bm.add_tri(v0, vt, v1); bm.add_tri(v1, vt, v2); bm.add_tri(v2, vt, v3); bm.add_tri(v3, vt, v0)

    return bm, 1.02


def bake_panicle_textures(size: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Synthesize crisp botanical PBR tile maps for the solid 3D meadow grass spike/panicle."""
    yy, xx = np.meshgrid(np.linspace(0.0, 1.0, size, dtype=np.float32),
                         np.linspace(0.0, 1.0, size, dtype=np.float32), indexing="ij")
    u = xx
    v = 1.0 - yy

    alb = np.zeros((size, size, 3), dtype=np.float32)
    hmap = np.zeros((size, size), dtype=np.float32)
    rough = np.full((size, size), 0.54, dtype=np.float32)
    sss = np.full((size, size), 0.72, dtype=np.float32)
    harm = np.full((size, size), 0.85, dtype=np.float32)

    n1 = 0.5 + 0.5 * np.sin(u * 43.0 + np.sin(v * 31.0) * 1.5) * np.cos(v * 37.0 - u * 23.0)

    # Region A: Grass blades (u < 0.46) — parallel longitudinal veins
    u_b = np.clip((u - 0.04) / 0.38, 0.0, 1.0)
    veins = 0.5 + 0.5 * np.cos(u_b * 11.0 * 2.0 * math.pi)
    b_lo = np.array([0.070, 0.155, 0.032], dtype=np.float32)
    b_hi = np.array([0.210, 0.320, 0.068], dtype=np.float32)
    b_col = (b_lo + (b_hi - b_lo) * (v[..., None] ** 0.8)) * (0.88 + 0.22 * veins[..., None])

    # Region B: Culm stalks (0.46 <= u < 0.66) — smooth green-to-straw culm
    s_lo = np.array([0.095, 0.175, 0.038], dtype=np.float32)
    s_hi = np.array([0.340, 0.310, 0.095], dtype=np.float32)
    s_col = s_lo + (s_hi - s_lo) * (v[..., None] ** 1.1)

    # Region C: Plump seedhead glumes (u >= 0.66) — warm sage-green base to sunlit golden-wheat husks
    u_g = np.clip((u - 0.68) / 0.30, 0.0, 1.0)
    g_rib = 0.5 + 0.5 * np.cos((u_g - 0.5) * 8.0 * math.pi)
    g_lo = np.array([0.165, 0.225, 0.055], dtype=np.float32)  # fresh sage-green husk base
    g_md = np.array([0.420, 0.355, 0.105], dtype=np.float32)  # warm golden wheat glume
    g_hi = np.array([0.560, 0.455, 0.145], dtype=np.float32)  # sunlit chaff tip
    tv = v[..., None]
    g_col = np.where(tv < 0.55,
                     g_lo + (g_md - g_lo) * (tv / 0.55),
                     g_md + (g_hi - g_md) * ((tv - 0.55) / 0.45))
    g_col *= (0.86 + 0.22 * g_rib[..., None] + 0.08 * (n1[..., None] - 0.5))

    m_b = u < 0.46
    m_s = (u >= 0.46) & (u < 0.66)
    m_g = u >= 0.66

    alb[m_b] = b_col[m_b]
    alb[m_s] = s_col[m_s]
    alb[m_g] = g_col[m_g]

    hmap[m_b] = 0.35 * veins[m_b]
    hmap[m_s] = 0.12 * n1[m_s]
    hmap[m_g] = 0.48 * g_rib[m_g] + 0.25 * np.sin(v[m_g] * math.pi)

    rough[m_b] = 0.46
    rough[m_s] = 0.52
    rough[m_g] = 0.66
    sss[m_b]   = 0.76
    sss[m_s]   = 0.50
    sss[m_g]   = 0.72
    harm[m_b]  = 0.95
    harm[m_s]  = 0.80
    harm[m_g]  = 0.28  # keep golden wheat-chaff heads warm and recognizable!

    strength = 3.6 * (size / 512.0)
    dh_du = (np.roll(hmap, -1, axis=1) - np.roll(hmap, 1, axis=1)) * 0.5 * strength
    dh_dv = (np.roll(hmap, 1, axis=0) - np.roll(hmap, -1, axis=0)) * 0.5 * strength
    nx, ny, nz = -dh_du, -dh_dv, np.ones_like(dh_du)
    nlen = np.sqrt(nx * nx + ny * ny + nz * nz)
    nrm = np.stack([nx / nlen, ny / nlen, nz / nlen], axis=-1) * 0.5 + 0.5

    ao_tex = np.ones((size, size), dtype=np.float32)
    ao_tex[m_b] = 0.75 + 0.25 * v[m_b]
    ao_tex[m_s] = 0.72 + 0.28 * v[m_s]
    ao_tex[m_g] = 0.62 + 0.38 * v[m_g]

    orm = np.stack([ao_tex, rough, sss, harm], axis=-1)
    return _linear_to_srgb(alb).astype(np.float32), nrm.astype(np.float32), orm.astype(np.float32)


def export_species(out_dir: Path, name: str, builder, tex_baker, sss_base: float):
    for lod, tsize in [(0, 1024), (1, 512)]:
        bm, max_y = builder(lod)
        v, f, vn, vt, tsign, uv, ao_v = bm.finalize()
        alb, nrm, orm = tex_baker(tsize)

        # Bake vertex-level deep cavity/heart AO cleanly into the tile's ORM.R via quick barycentric blend?
        # Even better: keep clean analytic UV tile + apply smooth radial/height heart AO directly in vertex or
        # bake 3D self-occlusion AO on dev-ubuntu via cuBVH! Saving ao_v lets build_flora_mesh_pack combine them!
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
        print(f"  built {name} LOD{lod}: {len(v)} v, {len(f)} tris, tile {tsize}x{tsize}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out-dir", type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    export_species(args.out_dir, "fern",    build_fern_mesh,    bake_fern_textures,    0.76)
    export_species(args.out_dir, "panicle", build_panicle_mesh, bake_panicle_textures, 0.72)


if __name__ == "__main__":
    main()
