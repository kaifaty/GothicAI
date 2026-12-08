"""Align Tripo 3.5 Hero body/outfit scans and fit NVIDIA SOMA-X PCA + arm-pose LBS.

Outputs two pose-matched SOMA-X vertex configurations sharing identical topology & UVs:
- ``verts_naked``: SOMA-X fitted & arm-posed to Tripo 3.5 ``naked/model.glb`` (for 4K Cycles skin bake)
- ``verts_outfit`` + ``bind_transforms``: SOMA-X fitted & arm-posed to Tripo 3.5 ``outfit_v9/model.glb``
  (for clean clothing weight transfer, hidden-skin culling, and OpenGothic MDM/MDH export).

Usage:
    uv run --with numpy --with scipy --with trimesh python3 -m character_tool.body.soma.soma_fit \
        --naked <naked/model.glb> --outfit <outfit_v9/model.glb> --out <work_dir>
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

from .soma_io import DEFAULT_SOMA_DIR, SomaAsset, load_soma


def _sample_glb_points(glb_path: Path, n_samples: int = 220_000, seed: int = 42) -> np.ndarray:
    """Load GLB scene and return sampled world-space vertices (N, 3)."""
    import trimesh
    scene = trimesh.load(glb_path, force="scene")
    meshes = []
    for node_name in scene.graph.nodes_geometry:
        transform, geom_name = scene.graph[node_name]
        m = scene.geometry[geom_name].copy()
        m.apply_transform(transform)
        meshes.append(m)
    mesh = meshes[0] if len(meshes) == 1 else trimesh.util.concatenate(meshes)
    v = np.asarray(mesh.vertices, dtype=np.float64)
    rng = np.random.default_rng(seed)
    if len(v) > n_samples:
        v = v[rng.choice(len(v), size=n_samples, replace=False)]
    return v


def _detect_rotation_to_soma(pts: np.ndarray) -> np.ndarray:
    """Return 3x3 Y-axis rotation mapping Tripo scan into SOMA (+Y up, +Z forward, +X character-left).

    Cross-checks both feet/ankle offset and head/nose protrusion so thick or flipped
    boots in a turnaround side view cannot silently rotate the entire torso 180°.
    """
    ext = pts.max(axis=0) - pts.min(axis=0)
    ymin, ymax = pts[:, 1].min(), pts[:, 1].max()
    h = max(float(ymax - ymin), 1e-6)
    ax = 0 if ext[2] > ext[0] else 2

    feet = pts[pts[:, 1] < ymin + 0.06 * h, ax]
    ankle = pts[(pts[:, 1] > ymin + 0.08 * h) & (pts[:, 1] < ymin + 0.14 * h), ax]
    feet_sig = float(feet.mean() - ankle.mean()) if (len(feet) >= 10 and len(ankle) >= 10) else 0.0

    head = pts[(pts[:, 1] >= ymin + 0.87 * h) & (pts[:, 1] <= ymin + 0.96 * h), ax]
    nose = pts[(pts[:, 1] >= ymin + 0.89 * h) & (pts[:, 1] <= ymin + 0.94 * h), ax]
    if len(head) >= 20 and len(nose) >= 20:
        nose_sig = float(np.percentile(nose, 99) + np.percentile(nose, 1) - 2.0 * np.median(head))
    else:
        nose_sig = 0.0

    eps = 0.005 * h
    if abs(feet_sig) > eps and abs(nose_sig) > eps and (feet_sig * nose_sig) < 0.0:
        print(
            f"[soma-fit] WARNING: scan feet ({feet_sig:+.4f}) and head/nose ({nose_sig:+.4f}) "
            f"point in opposite directions along axis {ax}! Using head/nose orientation; "
            f"check turnaround side-view boots."
        )
        forward = nose_sig
    elif abs(feet_sig) > eps:
        forward = feet_sig
    else:
        forward = nose_sig

    if ax == 0:
        if forward >= 0.0:
            return np.array([[0.0, 0.0, -1.0],
                             [0.0, 1.0,  0.0],
                             [1.0, 0.0,  0.0]], dtype=np.float64)
        return np.array([[ 0.0, 0.0, 1.0],
                         [ 0.0, 1.0, 0.0],
                         [-1.0, 0.0, 0.0]], dtype=np.float64)
    if forward >= 0.0:
        return np.eye(3, dtype=np.float64)
    return np.array([[-1.0, 0.0,  0.0],
                     [ 0.0, 1.0,  0.0],
                     [ 0.0, 0.0, -1.0]], dtype=np.float64)


def _torso_core(pts: np.ndarray, h: float, ymin: float) -> np.ndarray:
    """Select strict torso core (height 52%..78%, |x| < 15 cm) with zero arm/hand contamination."""
    y = pts[:, 1] - ymin
    m = (y >= 0.52 * h) & (y <= 0.78 * h) & (np.abs(pts[:, 0]) < 15.0)
    if m.sum() < 100:
        m = (y >= 0.52 * h) & (y <= 0.78 * h)
    return pts[m]


def compute_rigid_alignment(scan_pts: np.ndarray, soma_verts_scaled: np.ndarray, target_height_cm: float) -> np.ndarray:
    """Compute 4x4 similarity transform (Tripo scan -> scaled SOMA cm space with floor at y=0)."""
    R = _detect_rotation_to_soma(scan_pts)
    rot_pts = scan_pts @ R.T

    scan_ymin = float(rot_pts[:, 1].min())
    scan_h = float(rot_pts[:, 1].max() - scan_ymin)
    scale = target_height_cm / scan_h

    scaled = rot_pts * scale
    # Shift floor to y=0 and center X first so |x| < 15 cm selects the true ribcage
    t_ymin = float(scaled[:, 1].min())
    t_xmid = float(0.5 * (scaled[:, 0].min() + scaled[:, 0].max()))
    tmp = scaled.copy()
    tmp[:, 0] -= t_xmid
    tmp[:, 1] -= t_ymin

    soma_core = _torso_core(soma_verts_scaled, target_height_cm, 0.0)
    scan_core = _torso_core(tmp, target_height_cm, 0.0)

    tx = float(soma_core[:, 0].mean() - scan_core[:, 0].mean()) - t_xmid
    ty = -t_ymin
    tz = float(soma_core[:, 2].mean() - scan_core[:, 2].mean())

    M = np.eye(4, dtype=np.float64)
    M[:3, :3] = R * scale
    M[:3, 3] = [tx, ty, tz]
    return M


def _rodrigues(axis: np.ndarray, angle_rad: float) -> np.ndarray:
    axis = axis / max(np.linalg.norm(axis), 1e-12)
    x, y, z = axis
    K = np.array([[0.0, -z, y], [z, 0.0, -x], [-y, x, 0.0]], dtype=np.float64)
    c, s = np.cos(angle_rad), np.sin(angle_rad)
    return np.eye(3) + s * K + (1.0 - c) * (K @ K)


def _rot_between(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    a = a / max(np.linalg.norm(a), 1e-12)
    b = b / max(np.linalg.norm(b), 1e-12)
    v = np.cross(a, b)
    c = float(np.clip(a @ b, -1.0, 1.0))
    nv = float(np.linalg.norm(v))
    if nv < 1e-9:
        return np.eye(3, dtype=np.float64)
    return _rodrigues(v / nv, float(np.arctan2(nv, c)))


def _estimate_scan_arm_dir(scan_pts: np.ndarray, shoulder_pos: np.ndarray, side: int) -> np.ndarray:
    """Estimate frontal-plane unit arm direction (shoulder -> wrist) in aligned scan (side=+1 left/+X, -1 right/-X)."""
    # Strict upper-arm/forearm band: |x| >= 25 cm (outside torso/tunic hem) and y in [96..150] cm.
    x = scan_pts[:, 0] * side
    y = scan_pts[:, 1]
    arm_pts = scan_pts[(x >= 25.0) & (x <= 58.0) & (y >= 96.0) & (y <= 150.0)]
    if len(arm_pts) < 50:
        return np.array([side * 0.707, -0.707, 0.0], dtype=np.float64)
    # Use distal half of arm points (forearm/wrist) to avoid shoulder/sleeve bulk
    x_arm = arm_pts[:, 0] * side
    distal = arm_pts[x_arm >= np.percentile(x_arm, 60)]
    vec = distal.mean(axis=0) - shoulder_pos
    # Project cleanly onto frontal XY plane (keep Z alignment subtle, clamped to +-10 deg) so arms never swing back
    xy_len = max(float(np.hypot(vec[0], vec[1])), 1e-6)
    vec[2] = float(np.clip(vec[2], -0.15 * xy_len, 0.15 * xy_len))
    return vec / max(np.linalg.norm(vec), 1e-12)


def _estimate_scan_leg_dir(scan_pts: np.ndarray, hip_pos: np.ndarray, side: int) -> np.ndarray:
    """Estimate unit leg direction (hip -> ankle/calf) in aligned scan (side=+1 left/+X, -1 right/-X)."""
    x = scan_pts[:, 0] * side
    y = scan_pts[:, 1]
    # Mid-calf / ankle band (y in [16..42] cm, strictly on this side of midline)
    calf_pts = scan_pts[(x >= 3.0) & (x <= 32.0) & (y >= 16.0) & (y <= 42.0)]
    if len(calf_pts) < 50:
        return np.array([0.0, -1.0, 0.0], dtype=np.float64)
    vec = calf_pts.mean(axis=0) - hip_pos
    return vec / max(np.linalg.norm(vec), 1e-12)


def lbs_pose_arms(
    verts: np.ndarray,
    bind_transforms: np.ndarray,
    joint_names: list[str],
    parent_indices: list[int],
    joint_indices: np.ndarray,
    joint_weights: np.ndarray,
    scan_pts: np.ndarray,
    *,
    include_legs: bool = False,
) -> tuple[np.ndarray, np.ndarray]:
    """Rotate LeftArm / RightArm (and optionally LeftLeg / RightLeg) subtrees via SOMA LBS to match scan pose."""
    n_j = len(joint_names)
    idx = {n: i for i, n in enumerate(joint_names)}

    # Build local transforms from world bind_transforms
    local = np.zeros_like(bind_transforms)
    for j in range(n_j):
        p = parent_indices[j]
        local[j] = bind_transforms[j] if p < 0 else np.linalg.inv(bind_transforms[p]) @ bind_transforms[j]

    # Compute world-space rotation delta for LeftArm & RightArm to match scan arm axis
    world_delta = {}
    for side, arm_name, hand_name in ((+1, "LeftArm", "LeftHand"), (-1, "RightArm", "RightHand")):
        ja, jh = idx[arm_name], idx[hand_name]
        sh_pos = bind_transforms[ja, :3, 3]
        soma_dir = bind_transforms[jh, :3, 3] - sh_pos
        scan_dir = _estimate_scan_arm_dir(scan_pts, sh_pos, side)
        # Keep rotation clean in the XY/Z plane (no wild roll!)
        R_delta = _rot_between(soma_dir, scan_dir)
        world_delta[ja] = R_delta

    if include_legs:
        for side, leg_name, foot_name in ((+1, "LeftLeg", "LeftFoot"), (-1, "RightLeg", "RightFoot")):
            if leg_name in idx and foot_name in idx:
                jl, jf = idx[leg_name], idx[foot_name]
                hip_pos = bind_transforms[jl, :3, 3]
                soma_dir = bind_transforms[jf, :3, 3] - hip_pos
                scan_dir = _estimate_scan_leg_dir(scan_pts, hip_pos, side)
                world_delta[jl] = _rot_between(soma_dir, scan_dir)

    # Forward kinematics with applied shoulder deltas
    posed_bt = np.zeros_like(bind_transforms)
    for j in range(n_j):
        p = parent_indices[j]
        W = local[j] if p < 0 else posed_bt[p] @ local[j]
        if j in world_delta:
            # Apply R_delta in world space around joint pivot W[:3, 3]
            W = W.copy()
            W[:3, :3] = world_delta[j] @ W[:3, :3]
        posed_bt[j] = W

    # Skin transforms: M_skin[j] = posed_bt[j] @ inv(bind_transforms[j])
    skin_mats = np.einsum("nij,njk->nik", posed_bt, np.linalg.inv(bind_transforms))
    v_h = np.c_[verts.astype(np.float64), np.ones(len(verts), dtype=np.float64)]
    out_v = np.zeros((len(verts), 3), dtype=np.float64)
    for k in range(joint_indices.shape[1]):
        ji = joint_indices[:, k]
        jw = joint_weights[:, k].astype(np.float64)
        nz = jw > 0.0
        if not np.any(nz):
            continue
        M_k = skin_mats[ji[nz]]
        p_k = np.einsum("nij,nj->ni", M_k[:, :3, :], v_h[nz])
        out_v[nz] += jw[nz, None] * p_k
    return out_v.astype(np.float32), posed_bt


def fit_soma_pca(
    base_verts: np.ndarray,
    shapedirs: np.ndarray,
    eigenvalues: np.ndarray,
    soma: SomaAsset,
    aligned_naked_pts: np.ndarray,
    n_pca: int = 48,
    iters: int = 12,
    reg_weight: float = 0.25,
) -> tuple[np.ndarray, np.ndarray, dict[str, float]]:
    """Fit SOMA-X PCA shape basis onto aligned naked scan points (torso + limbs, excluding head/digits)."""
    base = base_verts.astype(np.float64)
    n_verts = base.shape[0]
    k = min(n_pca, shapedirs.shape[0])
    dirs = shapedirs[:k].astype(np.float64)
    eigs = np.maximum(eigenvalues[:k].astype(np.float64), 1e-6)

    exclude = set()
    for seg_name in ("head", "mouth_bag", "eye_bags", "hair", "haircap", "between_toes", "armpits"):
        if seg_name in soma.segments:
            exclude.update(soma.segments[seg_name].tolist())
    # Exclude hands/feet & outer wrists so slight pose differences don't fight torso/limb proportion PCA
    for vi in range(n_verts):
        if abs(base[vi, 0]) > 46.0 or base[vi, 1] < 10.0 or base[vi, 1] > 152.0:
            exclude.add(vi)

    fit_mask = np.ones(n_verts, dtype=bool)
    fit_mask[list(exclude)] = False
    fit_idx = np.where(fit_mask)[0]

    tree = cKDTree(aligned_naked_pts)
    beta = np.zeros(k, dtype=np.float64)
    B_fit = dirs[:, fit_idx, :].reshape(k, -1).T
    sigma = np.sqrt(eigs)
    prior_diag = (reg_weight * len(fit_idx)) / eigs

    cur = base.copy()
    stats: dict[str, float] = {}
    for it in range(iters):
        dists, nn = tree.query(cur[fit_idx], workers=-1)
        max_d = 4.0 if it < 4 else (2.5 if it < 8 else 1.8)
        inlier = dists < max_d
        if inlier.sum() < 500:
            inlier = dists < np.percentile(dists, 75)

        targets = aligned_naked_pts[nn]
        rhs_pts = targets - base[fit_idx]
        w = np.where(inlier, 1.0, 0.0)
        huber = np.where(dists > 0.8, 0.8 / np.maximum(dists, 1e-6), 1.0)
        w3 = np.repeat(w * huber, 3)

        Bw = B_fit * w3[:, None]
        H = B_fit.T @ Bw + np.diag(prior_diag)
        g = Bw.T @ rhs_pts.reshape(-1)
        beta_new = np.clip(np.linalg.solve(H, g), -3.0 * sigma, 3.0 * sigma)
        beta = 0.65 * beta_new + 0.35 * beta
        cur = base + np.tensordot(beta, dirs, axes=([0], [0]))

        if it == iters - 1:
            final_d, _ = tree.query(cur[fit_idx], workers=-1)
            stats = {
                "fit_verts": int(len(fit_idx)),
                "inliers": int(inlier.sum()),
                "median_err_mm": round(float(np.median(final_d) * 10.0), 2),
                "p90_err_mm": round(float(np.percentile(final_d, 90) * 10.0), 2),
                "max_beta_sigma": round(float(np.max(np.abs(beta) / sigma)), 2),
            }

    return cur.astype(np.float32), beta.astype(np.float32), stats


def update_bind_transforms(
    base_verts: np.ndarray,
    fitted_verts: np.ndarray,
    base_bt: np.ndarray,
    soma: SomaAsset,
) -> np.ndarray:
    """Shift SOMA-X 110 joint bind positions smoothly by local PCA vertex displacement."""
    delta_v = (fitted_verts - base_verts).astype(np.float64)
    new_bt = base_bt.copy()
    n_joints = len(soma.joint_names)
    w_sum = np.zeros(n_joints, dtype=np.float64)
    d_sum = np.zeros((n_joints, 3), dtype=np.float64)
    for k in range(soma.joint_indices.shape[1]):
        ji = soma.joint_indices[:, k]
        jw = soma.joint_weights[:, k].astype(np.float64)
        np.add.at(w_sum, ji, jw)
        np.add.at(d_sum, ji, delta_v * jw[:, None])
    midline = {"Hips", "Spine1", "Spine2", "Chest", "Neck1", "Neck2", "Head", "HeadEnd", "Jaw"}
    for j in range(1, n_joints):
        if w_sum[j] > 1.0:
            shift = d_sum[j] / w_sum[j]
            if soma.joint_names[j] in midline:
                shift[0] = 0.0
            new_bt[j, :3, 3] += shift
        else:
            p = soma.parent_indices[j]
            if p >= 0:
                new_bt[j, :3, 3] += (new_bt[p, :3, 3] - base_bt[p, :3, 3])
    return new_bt


def run_fit(
    naked_glb: Path,
    outfit_glb: Path,
    out_dir: Path,
    soma_dir: Path = DEFAULT_SOMA_DIR,
    target_height_cm: float = 183.0,
    archetype_name: str = "gothic_male_hero",
    include_legs: bool = False,
) -> Path:
    out_dir.mkdir(parents=True, exist_ok=True)
    soma = load_soma(soma_dir)

    # 1. Uniformly scale SOMA-X mesh, PCA basis, and 110 joint bind positions to exact target_height_cm with floor y=0.
    raw_v = soma.bind_verts.astype(np.float64)
    raw_ymin = float(raw_v[:, 1].min())
    raw_h = float(raw_v[:, 1].max() - raw_ymin)
    s_soma = target_height_cm / raw_h

    base_v = (raw_v - np.array([0.0, raw_ymin, 0.0])) * s_soma
    shapedirs_s = soma.shapedirs.astype(np.float64) * s_soma
    base_bt = soma.bind_transforms.copy()
    base_bt[1:, :3, 3] = (base_bt[1:, :3, 3] - np.array([0.0, raw_ymin, 0.0])) * s_soma

    # 2. Align BOTH Tripo 3.5 scans cleanly onto scaled SOMA-X using torso core (|x| < 15 cm).
    naked_pts = _sample_glb_points(naked_glb, n_samples=220_000, seed=42)
    M_naked = compute_rigid_alignment(naked_pts, base_v, target_height_cm)
    aligned_naked = (naked_pts @ M_naked[:3, :3].T) + M_naked[:3, 3]

    outfit_pts = _sample_glb_points(outfit_glb, n_samples=220_000, seed=43)
    M_outfit = compute_rigid_alignment(outfit_pts, base_v, target_height_cm)
    aligned_outfit = (outfit_pts @ M_outfit[:3, :3].T) + M_outfit[:3, 3]

    # 3. Fit SOMA-X 48-D PCA shape basis onto aligned naked scan (athletic hero torso/limbs).
    fitted_v, beta, fit_stats = fit_soma_pca(base_v, shapedirs_s, soma.eigenvalues, soma, aligned_naked)
    fitted_bt = update_bind_transforms(base_v, fitted_v, base_bt, soma)

    # Re-zero floor after PCA
    floor_y = float(fitted_v[:, 1].min())
    fitted_v[:, 1] -= floor_y
    fitted_bt[1:, 1, 3] -= floor_y

    # 4. Pose SOMA-X arms cleanly via its own 110-joint LBS to match (a) naked scan and (b) outfit_v9 scan!
    verts_naked_pose, bt_naked = lbs_pose_arms(
        fitted_v, fitted_bt, soma.joint_names, soma.parent_indices,
        soma.joint_indices, soma.joint_weights, aligned_naked,
    )
    verts_outfit_pose, bt_outfit = lbs_pose_arms(
        fitted_v, fitted_bt, soma.joint_names, soma.parent_indices,
        soma.joint_indices, soma.joint_weights, aligned_outfit,
        include_legs=include_legs,
    )

    # Measure final naked-pose surface accuracy across whole body (including forearms!)
    tree_n = cKDTree(aligned_naked)
    body_mask = np.ones(len(fitted_v), dtype=bool)
    for seg in ("head", "mouth_bag", "eye_bags", "hair", "haircap", "between_toes"):
        if seg in soma.segments:
            body_mask[soma.segments[seg]] = False
    d_all, _ = tree_n.query(verts_naked_pose[body_mask], workers=-1)
    fit_stats["full_body_median_err_mm"] = round(float(np.median(d_all) * 10.0), 2)
    fit_stats["full_body_p90_err_mm"] = round(float(np.percentile(d_all, 90) * 10.0), 2)

    j4, w4 = soma.top4_skinning()
    out_npz = out_dir / "fitted_soma.npz"
    backup_npz = out_dir / "fitted_soma_pre_sculpt.npz"
    if backup_npz.exists():
        backup_npz.unlink()
    np.savez_compressed(
        out_npz,
        verts_naked=verts_naked_pose,
        verts_outfit=verts_outfit_pose,
        verts_base=fitted_v,
        quads=soma.quads,
        triangles=soma.triangles,
        uv_coords=soma.uv_coords,
        uv_quad_indices=soma.uv_quad_indices,
        joint_names=np.array(soma.joint_names),
        parent_indices=np.array(soma.parent_indices, dtype=np.int32),
        bind_transforms=bt_outfit,
        bind_transforms_naked=bt_naked,
        joint_indices=j4,
        joint_weights=w4,
        pca_beta=beta,
        segment_head=soma.segments.get("head", np.array([], dtype=np.int32)),
        segment_mouth_bag=soma.segments.get("mouth_bag", np.array([], dtype=np.int32)),
        segment_eye_bags=soma.segments.get("eye_bags", np.array([], dtype=np.int32)),
        segment_hair=soma.segments.get("hair", np.array([], dtype=np.int32)),
        segment_haircap=soma.segments.get("haircap", np.array([], dtype=np.int32)),
    )

    if archetype_name and archetype_name.lower() != "none":
        from .soma_archetype import apply_archetype_to_run

        arch_res = apply_archetype_to_run(out_dir, archetype_name)
        print("Applied Gothic archetype:", json.dumps(arch_res["metrics"]))

    meta = {
        "naked_glb": str(naked_glb),
        "outfit_glb": str(outfit_glb),
        "target_height_cm": target_height_cm,
        "archetype": archetype_name,
        "soma_scale": round(s_soma, 5),
        "M_naked_cm": M_naked.tolist(),
        "M_outfit_cm": M_outfit.tolist(),
        "fit_stats": fit_stats,
        "fitted_bbox_cm": [verts_outfit_pose.min(axis=0).round(2).tolist(), verts_outfit_pose.max(axis=0).round(2).tolist()],
        "naked_bbox_cm": [aligned_naked.min(axis=0).round(2).tolist(), aligned_naked.max(axis=0).round(2).tolist()],
        "outfit_bbox_cm": [aligned_outfit.min(axis=0).round(2).tolist(), aligned_outfit.max(axis=0).round(2).tolist()],
        "twist_specs": [list(t) for t in soma.twist_specs],
    }
    (out_dir / "alignment.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(meta["fit_stats"], indent=2))
    print("SOMA outfit-pose bbox:", meta["fitted_bbox_cm"])
    print("Tripo naked bbox:     ", meta["naked_bbox_cm"])
    print("Tripo outfit bbox:    ", meta["outfit_bbox_cm"])
    return out_npz


def fit_armor_to_canonical(
    canonical_run: Path,
    outfit_glb: Path,
    out_dir: Path,
    *,
    include_legs: bool = True,
) -> Path:
    """Align a new armor GLB against an installed canonical SOMA-X run without changing its rig.

    Copies canonical ``fitted_soma.npz`` (preserving ``HUM_RIG_SOMA.MDH``) and generates a
    scan-posed ``fitted_soma_pre_sculpt.npz`` (arms + legs matched to ``outfit_glb``) so
    ``soma_garment_fit.fit_garment_to_body`` warps sleeves, trousers, and boots dead-center
    onto the canonical skeleton.
    """
    import shutil

    out_dir.mkdir(parents=True, exist_ok=True)
    canon_fit_path = canonical_run / "fitted_soma.npz"
    canon_pre_path = canonical_run / "fitted_soma_pre_sculpt.npz"
    canon_meta_path = canonical_run / "alignment.json"
    if not canon_pre_path.is_file():
        canon_pre_path = canon_fit_path

    canon_pre = np.load(canon_pre_path, allow_pickle=True)
    pre_verts = canon_pre["verts_outfit"].astype(np.float64)
    target_h = float(pre_verts[:, 1].max() - pre_verts[:, 1].min())

    outfit_pts = _sample_glb_points(outfit_glb, n_samples=220_000, seed=43)
    M_outfit = compute_rigid_alignment(outfit_pts, pre_verts, target_h)
    aligned_outfit = (outfit_pts @ M_outfit[:3, :3].T) + M_outfit[:3, 3]

    verts_scan, bt_scan = lbs_pose_arms(
        canon_pre["verts_outfit"],
        canon_pre["bind_transforms"],
        [str(x) for x in canon_pre["joint_names"]],
        canon_pre["parent_indices"].astype(int).tolist(),
        canon_pre["joint_indices"],
        canon_pre["joint_weights"],
        aligned_outfit,
        include_legs=include_legs,
    )

    out_fit = out_dir / "fitted_soma.npz"
    if canon_fit_path.resolve() != out_fit.resolve():
        shutil.copy2(canon_fit_path, out_fit)
    pre_dict = {k: canon_pre[k] for k in canon_pre.files}
    pre_dict["verts_outfit"] = verts_scan
    pre_dict["bind_transforms"] = bt_scan
    np.savez_compressed(out_dir / "fitted_soma_pre_sculpt.npz", **pre_dict)

    meta = json.loads(canon_meta_path.read_text(encoding="utf-8")) if canon_meta_path.is_file() else {}
    meta["outfit_glb"] = str(outfit_glb)
    meta["M_outfit_cm"] = M_outfit.tolist()
    meta["outfit_bbox_cm"] = [aligned_outfit.min(axis=0).round(2).tolist(), aligned_outfit.max(axis=0).round(2).tolist()]
    meta["canonical_run"] = str(canonical_run)
    meta["include_legs"] = bool(include_legs)
    (out_dir / "alignment.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    return out_fit


def main() -> None:
    ap = argparse.ArgumentParser(description="Fit SOMA-X PCA + arm/leg LBS to Tripo 3.5 Hero scans.")
    ap.add_argument("--naked", type=Path, default=None, help="Naked body GLB (required unless --canonical-run is given)")
    ap.add_argument("--outfit", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--canonical-run", type=Path, default=None,
                    help="Reuse canonical fitted_soma.npz from this run and pose only the scan-matching pre-sculpt cage")
    ap.add_argument("--soma-dir", type=Path, default=DEFAULT_SOMA_DIR)
    ap.add_argument("--height-cm", type=float, default=183.0)
    ap.add_argument("--archetype", default="gothic_male_hero",
                    help="Gothic SOMA-X archetype preset applied after fitting (or 'none' to skip)")
    ap.add_argument("--include-legs", action="store_true",
                    help="Also rotate LeftLeg/RightLeg subtrees to match scan stance (default True for --canonical-run)")
    args = ap.parse_args()
    if args.canonical_run is not None:
        fit_armor_to_canonical(args.canonical_run, args.outfit, args.out, include_legs=True)
    else:
        if args.naked is None:
            ap.error("--naked is required unless --canonical-run is specified")
        run_fit(
            args.naked, args.outfit, args.out, args.soma_dir, args.height_cm,
            archetype_name=args.archetype, include_legs=args.include_legs,
        )


if __name__ == "__main__":
    main()
