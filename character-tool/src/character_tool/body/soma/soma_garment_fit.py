"""Automated multi-stage garment fitting pipeline for NVIDIA SOMA-X bodies (any archetype / armor layer).

Replaces ad-hoc axis-aligned garment heuristics with a deterministic 4-stage geometric pipeline:
1. **BodySurfaceSDF:** oriented outward-normal signed-distance field over any SOMA-X body mesh.
2. **Layer Profiles (KCD2-style) + Rigid Hardware Lock:** per-layer clearance envelopes
   (`cloth`, `leather`, `armor`) and connected metallic-cluster rigid-translation locking
   (belt buckles, clasps, rivets, plate armor never squash or shear).
3. **Detail-Preserving Tailoring & SDF Projection (`fit_garment_to_body`):**
   - Optional smooth k-NN 3D cage warp (`body_src_co -> body_dst_co`) for transferring garments
     across archetypes (`gothic_male_hero`, `standard`, `heavy`, etc.).
   - High-frequency sculpted fold separation via sparse topology Laplacian (100% of stitches,
     lacing, belt embossing, and cloth folds preserved).
   - Signed-distance push-out (`d < c_min`), balloon deflation (`d > c_max` on torso/ribs),
     and continuous shoulder/collar draping over the trapezius and nape without hovering flaps.
   - Rigid cluster translation lock + Laplacian displacement relaxation.
4. **Optional Blender Cloth/XPBD Gravity Drape (`drape_garment_blender`):**
   opt-in headless Blender pass for loose cloaks, tabards, and flowing hems.
"""
from __future__ import annotations

import shutil
import subprocess
import tempfile
from collections import deque
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

from .soma_skin_transfer import (
    _build_smoothing_matrix,
    _estimate_vertex_normals,
    _sample_vertex_metallic,
)


@dataclass(frozen=True)
class LayerProfile:
    """Clearance and relaxation parameters for a KCD2-style medieval clothing/armor layer."""

    name: str
    min_clearance_cm: float     # minimum skin-to-garment outward clearance
    max_clearance_cm: float     # target upper envelope on chest/hips (deflates Tripo balloons)
    waist_clearance_cm: float   # snugger waist envelope preserving athletic V-taper
    limb_clearance_cm: float    # fitted sleeve/bracer envelope around upper arm & forearm
    leg_clearance_cm: float     # fitted trouser/boot-shaft envelope around thigh & calf
    collar_clearance_cm: float  # snug collar/trapezius drape clearance
    balloon_pull: float         # [0..1] strength of over-inflated torso/waist deflation
    limb_pull: float            # [0..1] strength of over-inflated sleeve/leg deflation
    smooth_iters: int           # Laplacian relaxation iterations on correction field
    detail_iters: int           # Laplacian iterations used to separate high-frequency sculpted folds


GARMENT_LAYERS: dict[str, LayerProfile] = {
    "cloth": LayerProfile(
        name="cloth",
        min_clearance_cm=0.35,
        max_clearance_cm=1.75,
        waist_clearance_cm=1.15,
        limb_clearance_cm=1.20,
        leg_clearance_cm=1.25,
        collar_clearance_cm=0.75,
        balloon_pull=0.80,
        limb_pull=0.75,
        smooth_iters=6,
        detail_iters=5,
    ),
    "leather": LayerProfile(
        name="leather",
        min_clearance_cm=0.55,
        max_clearance_cm=1.60,
        waist_clearance_cm=1.00,
        limb_clearance_cm=1.20,
        leg_clearance_cm=1.30,
        collar_clearance_cm=0.85,
        balloon_pull=0.82,
        limb_pull=0.80,
        smooth_iters=6,
        detail_iters=5,
    ),
    "armor": LayerProfile(
        name="armor",
        min_clearance_cm=0.85,
        max_clearance_cm=2.70,
        waist_clearance_cm=2.20,
        limb_clearance_cm=2.20,
        leg_clearance_cm=2.30,
        collar_clearance_cm=1.15,
        balloon_pull=0.55,
        limb_pull=0.50,
        smooth_iters=4,
        detail_iters=4,
    ),
}


def get_layer_profile(name: str = "leather") -> LayerProfile:
    key = name.lower()
    if key not in GARMENT_LAYERS:
        raise ValueError(f"Unknown garment layer {name!r}; expected one of {sorted(GARMENT_LAYERS)}")
    return GARMENT_LAYERS[key]


def _smoothstep(x: np.ndarray, a: float, b: float) -> np.ndarray:
    denom = b - a
    if abs(denom) < 1e-9:
        return np.zeros_like(x, dtype=np.float64)
    u = np.clip((x - a) / denom, 0.0, 1.0)
    return u * u * (3.0 - 2.0 * u)


class BodySurfaceSDF:
    """Fast smoothed outward-normal signed-distance query over any SOMA-X body mesh (cm)."""

    def __init__(self, body_co: np.ndarray, body_tris: np.ndarray | None = None) -> None:
        self.co = np.asarray(body_co, dtype=np.float64)
        self.tree = cKDTree(self.co)
        if body_tris is not None and len(body_tris) > 0:
            vn = _estimate_vertex_normals(self.co, np.asarray(body_tris, dtype=np.int64))
            # Verify global outward orientation: body vertices point away from centroid
            ctr = np.median(self.co, axis=0)
            out_score = float(np.mean(np.sum((self.co - ctr) * vn, axis=1)))
            if out_score < 0.0:
                vn = -vn
            self.normals = vn
        else:
            # Fallback radial outward normals when triangles are unavailable
            ctr = np.median(self.co, axis=0)
            radial = self.co - np.stack([np.zeros(len(self.co)), self.co[:, 1], np.full(len(self.co), ctr[2])], axis=1)
            self.normals = radial / np.maximum(np.linalg.norm(radial, axis=1, keepdims=True), 1e-6)

    def query(self, points: np.ndarray, k: int = 4) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """Query smoothed signed distance (cm), nearest surface point, and unit outward normal."""
        pts = np.asarray(points, dtype=np.float64)
        kk = min(max(int(k), 1), len(self.co))
        dists, idxs = self.tree.query(pts, k=kk)
        if kk == 1:
            dists = dists[:, None]
            idxs = idxs[:, None]
        w = 1.0 / np.maximum(dists, 0.05) ** 2
        w /= np.maximum(w.sum(axis=1, keepdims=True), 1e-12)
        p_near = np.sum(self.co[idxs] * w[..., None], axis=1)
        n_near = np.sum(self.normals[idxs] * w[..., None], axis=1)
        n_near /= np.maximum(np.linalg.norm(n_near, axis=1, keepdims=True), 1e-9)
        signed_d = np.sum((pts - p_near) * n_near, axis=1)
        return signed_d, p_near, n_near


def find_rigid_clusters(
    n_verts: int,
    tri_v: np.ndarray,
    co: np.ndarray,
    *,
    tri_l: np.ndarray | None = None,
    uv: np.ndarray | None = None,
    metallic_path: Path | None = None,
    metallic_img: np.ndarray | None = None,
    metallic_threshold: float = 0.45,
    min_cluster_verts: int = 6,
) -> list[np.ndarray]:
    """Detect connected metallic hardware clusters (buckles, clasps, plates) on a garment mesh."""
    if tri_l is None or uv is None:
        return []
    m_img = metallic_img
    if m_img is None and metallic_path is not None and metallic_path.is_file():
        m_img = np.asarray(Image.open(metallic_path).convert("L"), dtype=np.float32) / 255.0
    if m_img is None:
        return []

    v_met = _sample_vertex_metallic(n_verts, tri_v, tri_l, uv, m_img)
    met_verts = set(np.where(v_met >= metallic_threshold)[0].tolist())
    if len(met_verts) < min_cluster_verts:
        return []

    _, adj = _build_smoothing_matrix(n_verts, tri_v, co)
    visited: set[int] = set()
    clusters: list[np.ndarray] = []
    for seed in sorted(met_verts):
        if seed in visited:
            continue
        comp: list[int] = []
        q = deque([seed])
        visited.add(seed)
        while q:
            cur = q.popleft()
            comp.append(cur)
            for nb in adj[cur]:
                if nb in met_verts and nb not in visited:
                    visited.add(nb)
                    q.append(nb)
        if len(comp) >= min_cluster_verts:
            clusters.append(np.array(sorted(comp), dtype=np.int64))
    return clusters


def cage_warp_garment(
    outfit_co: np.ndarray,
    body_src_co: np.ndarray,
    body_dst_co: np.ndarray,
    *,
    k: int = 12,
    sigma_cm: float = 4.5,
) -> np.ndarray:
    """Transfer any smooth 3D body-shape change (`body_src_co -> body_dst_co`) onto a garment via k-NN cage."""
    out = np.asarray(outfit_co, dtype=np.float64)
    src = np.asarray(body_src_co, dtype=np.float64)
    dst = np.asarray(body_dst_co, dtype=np.float64)
    if len(src) != len(dst) or len(src) < 4:
        return out.copy()
    disp_body = dst - src
    if float(np.max(np.abs(disp_body))) < 1e-6:
        return out.copy()

    tree = cKDTree(src)
    kk = min(int(k), len(src))
    dists, idxs = tree.query(out, k=kk)
    if kk == 1:
        dists = dists[:, None]
        idxs = idxs[:, None]
    w = np.exp(-0.5 * np.square(dists / max(sigma_cm, 0.5))) + 1e-6
    w /= np.maximum(w.sum(axis=1, keepdims=True), 1e-12)
    disp_g = np.sum(disp_body[idxs] * w[..., None], axis=1)
    return (out + disp_g).astype(np.float64)


def _laplacian_smooth(M, arr: np.ndarray, iters: int, lam: float = 0.5) -> np.ndarray:
    cur = np.asarray(arr, dtype=np.float64).copy()
    for _ in range(max(int(iters), 0)):
        cur = (1.0 - lam) * cur + lam * (M @ cur)
    return cur


def _enforce_rigid_clusters(
    co_before: np.ndarray,
    co_after: np.ndarray,
    clusters: list[np.ndarray],
) -> np.ndarray:
    """Replace per-vertex deformation on each metallic cluster with its best-fit Kabsch rigid transform (R, t)."""
    if not clusters:
        return co_after
    out = co_after.copy()
    for idx in clusters:
        p = co_before[idx]
        q = out[idx]
        p_ctr = np.mean(p, axis=0)
        q_ctr = np.mean(q, axis=0)
        if len(idx) >= 3:
            P = p - p_ctr
            Q = q - q_ctr
            U, _, Vt = np.linalg.svd(P.T @ Q)
            d = 1.0 if np.linalg.det(Vt.T @ U.T) >= 0.0 else -1.0
            R = Vt.T @ np.diag([1.0, 1.0, d]) @ U.T
            out[idx] = (P @ R.T) + q_ctr
        else:
            out[idx] = p + (q_ctr - p_ctr)[None, :]
    return out


def measure_rigid_cluster_strain(
    co_before: np.ndarray,
    co_after: np.ndarray,
    tri_v: np.ndarray,
    clusters: list[np.ndarray],
) -> float:
    """Measure maximum edge-length distortion (%) across all detected rigid metallic clusters."""
    if not clusters:
        return 0.0
    t = np.asarray(tri_v, dtype=np.int64)
    edges = np.vstack([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]])
    max_strain = 0.0
    for idx in clusters:
        cset = set(idx.tolist())
        keep = np.array([(int(a) in cset and int(b) in cset) for a, b in edges], dtype=bool)
        if not np.any(keep):
            continue
        ce = edges[keep]
        l0 = np.linalg.norm(co_before[ce[:, 0]] - co_before[ce[:, 1]], axis=1)
        l1 = np.linalg.norm(co_after[ce[:, 0]] - co_after[ce[:, 1]], axis=1)
        valid = l0 > 1e-4
        if np.any(valid):
            strain = float(np.max(np.abs(l1[valid] - l0[valid]) / l0[valid]) * 100.0)
            max_strain = max(max_strain, strain)
    return round(max_strain, 3)


def fit_garment_to_body(
    outfit_co: np.ndarray,
    outfit_tri_v: np.ndarray,
    body_dst_co: np.ndarray,
    *,
    body_tris: np.ndarray | None = None,
    body_src_co: np.ndarray | None = None,
    layer: str = "leather",
    tri_l: np.ndarray | None = None,
    uv: np.ndarray | None = None,
    metallic_path: Path | None = None,
    metallic_img: np.ndarray | None = None,
) -> tuple[np.ndarray, dict[str, float]]:
    """Run the complete detail-preserving automated garment fitting pipeline on a SOMA-X body.

    Returns ``(fitted_outfit_co_float32, fit_report)``.
    """
    prof = get_layer_profile(layer)
    co_orig = np.asarray(outfit_co, dtype=np.float64)
    tri_v = np.asarray(outfit_tri_v, dtype=np.int64)
    body = np.asarray(body_dst_co, dtype=np.float64)
    if len(co_orig) < 32 or len(body) < 32:
        return co_orig.astype(np.float32), {"layer": prof.name, "adjusted_verts": 0.0}

    # 1. Detect rigid metallic clusters before any deformation
    rigid_clusters = find_rigid_clusters(
        len(co_orig),
        tri_v,
        co_orig,
        tri_l=tri_l,
        uv=uv,
        metallic_path=metallic_path,
        metallic_img=metallic_img,
    )

    # 2. Optional smooth 3D cage warp from pre-sculpt source body -> target archetype body
    co_work = (
        cage_warp_garment(co_orig, body_src_co, body)
        if body_src_co is not None and len(body_src_co) == len(body)
        else co_orig.copy()
    )
    co_work = _enforce_rigid_clusters(co_orig, co_work, rigid_clusters)

    # 3. Separate high-frequency sculpted cloth folds/lacing from the smooth garment envelope
    M, _ = _build_smoothing_matrix(len(co_work), tri_v, co_work)
    co_base = _laplacian_smooth(M, co_work, iters=prof.detail_iters, lam=0.45)
    hf_detail = co_work - co_base

    # 4. Evaluate signed distance on the target SOMA-X body
    sdf = BodySurfaceSDF(body, body_tris)
    d_before, p_near, n_near = sdf.query(co_base, k=4)

    # Body landmarks derived dynamically from body bbox (works for any character height!)
    y_min_b = float(body[:, 1].min())
    y_max_b = float(body[:, 1].max())
    b_h = max(y_max_b - y_min_b, 50.0)
    # Normalized vertical coordinate along body height (0 = soles, ~0.88 = neck base / shoulders)
    y_norm = (co_base[:, 1] - y_min_b) / b_h
    ax = np.abs(co_base[:, 0])
    z_ctr = float(np.median(body[:, 2]))

    delta = np.zeros_like(co_base)

    # 4a. Push-out pass: guarantee minimum clearance over skin everywhere (zero poke-through)
    penetrating = d_before < prof.min_clearance_cm
    # Exclude far-away vertices (e.g., dangling tunic hem below hips > 8 cm from nearest leg)
    near_surface = np.linalg.norm(co_base - p_near, axis=1) < 8.5
    push_mask = penetrating & near_surface
    if np.any(push_mask):
        push_amt = np.clip(prof.min_clearance_cm - d_before[push_mask], 0.0, 3.5)
        delta[push_mask] += n_near[push_mask] * push_amt[:, None]

    # 4b. Full-body zoned radial tailoring: deflate Tripo-inflated pockets across chest, V-tapered waist,
    # hips/tassets, sleeves/bracers, trousers, and boot shafts while keeping boot soles (y_norm < 0.06) untouched
    # and preserving 100% of high-frequency sculpted folds/rivets/lacing in hf_detail.
    w_arm = _smoothstep(ax, 19.0, 24.0) * _smoothstep(y_norm, 0.44, 0.50)
    w_leg = (1.0 - _smoothstep(y_norm, 0.44, 0.50)) * _smoothstep(y_norm, 0.055, 0.095)
    w_torso_y = _smoothstep(y_norm, 0.47, 0.53) * (1.0 - _smoothstep(y_norm, 0.83, 0.89))
    w_torso = w_torso_y * (1.0 - w_arm)
    # Waist band (y_norm ~ 0.55..0.69) gets a snugger athletic V-taper clearance than chest/hips
    w_waist = _smoothstep(y_norm, 0.53, 0.59) * (1.0 - _smoothstep(y_norm, 0.66, 0.72)) * (1.0 - w_arm)
    # Hips/tassets (y_norm ~ 0.47..0.56) keep slightly more room for layered hip leather plates
    w_hips = _smoothstep(y_norm, 0.46, 0.51) * (1.0 - _smoothstep(y_norm, 0.55, 0.60)) * (1.0 - w_arm)
    # Armpit mobility gusset (|x| ~ 13..21 cm, y_norm ~ 0.71..0.78) prevents deep-crouch arm binding
    w_armpit = (
        _smoothstep(ax, 12.5, 15.0)
        * (1.0 - _smoothstep(ax, 18.5, 22.0))
        * _smoothstep(y_norm, 0.70, 0.73)
        * (1.0 - _smoothstep(y_norm, 0.77, 0.80))
    )

    zone_max = (
        prof.max_clearance_cm
        + (prof.waist_clearance_cm - prof.max_clearance_cm) * w_waist
        + 0.25 * w_hips
        + 0.45 * w_armpit
    )
    zone_max = zone_max * (1.0 - w_arm) + prof.limb_clearance_cm * w_arm
    zone_max = zone_max * (1.0 - w_leg) + prof.leg_clearance_cm * w_leg

    # Combine zone pull weights smoothly (torso/waist + sleeves + legs, zero on boot soles & neck opening)
    pull_weight = np.maximum(
        w_torso * prof.balloon_pull,
        np.maximum(w_arm * prof.limb_pull, w_leg * prof.limb_pull),
    )
    # Only deflate vertices genuinely associated with the body shell (avoid yanking dangling hem corners > 7 cm away)
    tailor_near = np.linalg.norm(co_base - p_near, axis=1) < 7.5
    balloon_excess = np.maximum(0.0, d_before - zone_max)
    balloon_pull = np.minimum(balloon_excess * pull_weight, 4.2) * tailor_near
    pull_mask = balloon_pull > 1e-4
    if np.any(pull_mask):
        delta[pull_mask] -= n_near[pull_mask] * balloon_pull[pull_mask, None]

    # 4c. Continuous shoulder & rear collar tailoring:
    # - Lift flat-clipped shoulder seams cleanly over the trapezius ridge
    # - Gently settle hovering rear collar flaps (Z < z_ctr near upper neckline) down to collar_clearance_cm
    w_shoulder_y = _smoothstep(y_norm, 0.77, 0.83) * (1.0 - _smoothstep(y_norm, 0.90, 0.94))
    w_shoulder_x = 1.0 - _smoothstep(ax, 17.5, 21.0)
    is_rear = 1.0 - _smoothstep(co_base[:, 2] - z_ctr, -2.0, 2.0)
    w_front_strap = _smoothstep(ax, 8.2, 11.0)
    w_collar = w_shoulder_y * w_shoulder_x * np.maximum(w_front_strap, is_rear)
    collar_mask = (w_collar > 1e-3) & near_surface
    if np.any(collar_mask):
        # Pull hovering rear collar (> collar_clearance + 0.6 cm) snugly toward the nape/trapezius curve
        hover_excess = np.maximum(0.0, d_before[collar_mask] - (prof.collar_clearance_cm + 0.55))
        hover_pull = np.minimum(hover_excess * 0.65, 2.2) * w_collar[collar_mask] * is_rear[collar_mask]
        delta[collar_mask] -= n_near[collar_mask] * hover_pull[:, None]
        # Lift undershot shoulder/collar vertices (< collar_clearance) cleanly over the trapezius ridge
        under_def = np.maximum(0.0, prof.collar_clearance_cm - d_before[collar_mask])
        delta[collar_mask] += n_near[collar_mask] * (under_def * w_collar[collar_mask])[:, None]

    # 5. Smooth correction field along garment mesh topology so transitions stay C1-continuous
    delta_smooth = _laplacian_smooth(M, delta, iters=prof.smooth_iters, lam=0.5)
    co_fitted = co_base + delta_smooth + hf_detail

    # 6. Hard safety clearance pass after re-applying high-frequency folds (prevents deep fold poke-through)
    d_post, p_post, n_post = sdf.query(co_fitted, k=4)
    min_hard = prof.min_clearance_cm * 0.80
    hard_pen = (d_post < min_hard) & (np.linalg.norm(co_fitted - p_post, axis=1) < 6.0)
    if np.any(hard_pen):
        corr = np.clip(min_hard - d_post[hard_pen], 0.0, 2.0)
        hard_delta = np.zeros_like(co_fitted)
        hard_delta[hard_pen] = n_post[hard_pen] * corr[:, None]
        co_fitted = co_fitted + _laplacian_smooth(M, hard_delta, iters=2, lam=0.4)

    # 7. Enforce strict rigid translation on metallic hardware clusters (0% buckle/plate distortion!)
    co_fitted = _enforce_rigid_clusters(co_orig, co_fitted, rigid_clusters)

    # Diagnostics
    d_final, _, _ = sdf.query(co_fitted, k=4)
    mc = (y_norm >= 0.69) & (y_norm <= 0.81) & (ax <= 18.0)
    depth_before = float(np.percentile(co_orig[mc, 2], 98.0) - np.percentile(co_orig[mc, 2], 2.0)) if mc.any() else 0.0
    depth_after = float(np.percentile(co_fitted[mc, 2], 98.0) - np.percentile(co_fitted[mc, 2], 2.0)) if mc.any() else 0.0
    rigid_strain = measure_rigid_cluster_strain(co_orig, co_fitted, tri_v, rigid_clusters)
    moved = np.linalg.norm(co_fitted - co_orig, axis=1)
    report: dict[str, float] = {
        "adjusted_verts": float(int((moved > 0.05).sum())),
        "max_disp_cm": round(float(moved.max()), 2),
        "chest_depth_before_cm": round(depth_before, 2),
        "chest_depth_after_cm": round(depth_after, 2),
        "penetrating_before": float(int((d_before < 0.0).sum())),
        "penetrating_after": float(int((d_final < 0.0).sum())),
        "min_clearance_mm": round(float(np.percentile(d_final[near_surface], 1.0) * 10.0) if near_surface.any() else 0.0, 2),
        "rigid_clusters": float(len(rigid_clusters)),
        "rigid_max_strain_pct": rigid_strain,
    }
    return co_fitted.astype(np.float32), report


def drape_garment_blender(
    outfit_co: np.ndarray,
    outfit_tri_v: np.ndarray,
    body_co: np.ndarray,
    body_tris: np.ndarray,
    *,
    pin_mask: np.ndarray | None = None,
    frames: int = 12,
    collision_thickness_cm: float = 0.35,
    blender_bin: str | None = None,
) -> np.ndarray:
    """Optional headless Blender Cloth/XPBD gravity drape pass for loose collars, capes, and skirts."""
    exe = blender_bin or shutil.which("blender")
    if exe is None:
        raise FileNotFoundError("Blender executable not found on PATH; install Blender or omit --cloth-drape.")

    with tempfile.TemporaryDirectory(prefix="soma_drape_") as tmp:
        tdir = Path(tmp)
        in_npz = tdir / "drape_in.npz"
        out_npz = tdir / "drape_out.npz"
        script_py = tdir / "run_drape.py"
        pin = np.zeros(len(outfit_co), dtype=np.float32) if pin_mask is None else np.asarray(pin_mask, dtype=np.float32)
        np.savez(
            in_npz,
            outfit_co=np.asarray(outfit_co, dtype=np.float32),
            outfit_tri_v=np.asarray(outfit_tri_v, dtype=np.int32),
            body_co=np.asarray(body_co, dtype=np.float32),
            body_tris=np.asarray(body_tris, dtype=np.int32),
            pin=pin,
        )
        script_py.write_text(
            f"""import bpy, numpy as np
d = np.load({str(in_npz)!r})
bpy.ops.wm.read_factory_settings(use_empty=True)
def soma_to_blender(co_cm):
    # SOMA-X is Y-up (+Z front); Blender is Z-up (-Y front), matching soma_blender_bake.py!
    c = np.asarray(co_cm, dtype=np.float64) * 0.01
    return np.stack([c[:, 0], -c[:, 2], c[:, 1]], axis=1)
def blender_to_soma(co_m):
    c = np.asarray(co_m, dtype=np.float64) * 100.0
    return np.stack([c[:, 0], c[:, 2], -c[:, 1]], axis=1)
def make_obj(name, co, tris):
    me = bpy.data.meshes.new(name)
    me.from_pydata(soma_to_blender(co).tolist(), [], tris.tolist())
    me.update()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob
body = make_obj("Body", d["body_co"], d["body_tris"])
col = body.modifiers.new("Col", "COLLISION")
body.collision.thickness_outer = {float(collision_thickness_cm) * 0.01:.5f}
gar = make_obj("Garment", d["outfit_co"], d["outfit_tri_v"])
vg = gar.vertex_groups.new(name="Pin")
for i, w in enumerate(d["pin"].tolist()):
    if w > 0.01:
        vg.add([i], float(w), "REPLACE")
cm = gar.modifiers.new("Cloth", "CLOTH")
cm.settings.vertex_group_mass = "Pin"
cm.settings.quality = 5
cm.collision_settings.distance_min = {float(collision_thickness_cm) * 0.01:.5f}
bpy.context.scene.frame_start = 1
bpy.context.scene.frame_end = {int(frames)}
for f in range(1, {int(frames)} + 1):
    bpy.context.scene.frame_set(f)
deps = bpy.context.evaluated_depsgraph_get()
ev = gar.evaluated_get(deps)
me_ev = ev.to_mesh()
out_co = blender_to_soma(np.array([v.co[:] for v in me_ev.vertices], dtype=np.float64)).astype(np.float32)
ev.to_mesh_clear()
np.savez({str(out_npz)!r}, outfit_co=out_co)
""",
            encoding="utf-8",
        )
        subprocess.run([exe, "-b", "--python", str(script_py)], check=True)
        return np.load(out_npz)["outfit_co"].astype(np.float32)
