"""Automated 6-pose extreme deformation validator & multi-pose dynamic skin-tuck for SOMA-X bodies.

Evaluates both body skin and garment meshes through exact 110-joint FK + 33-twist + Dual-Quaternion
Skinning (matching OpenGothic's ``skin_dqs.glsl``) across 6 extreme Gothic combat/locomotion poses:
    1. ``Idle``           (relaxed arms-down stance with clavicle drop)
    2. ``HeadTurn60``     (60 deg yaw head turn with Neck2 50% twist)
    3. ``ArmsUp2H``       (overhead two-handed swing, clavicles elevated)
    4. ``CombatHunch1H``  (hunched 1H sword guard, tight left sleeve & collar stress test)
    5. ``DeepCrouchSit``  (95 deg hip flex + 105 deg knee flex)
    6. ``FullSprint``     (full stride + opposite arm swing + torso counter-twist)

Measures per-pose skin-through-cloth penetration (mm) and triangle edge stretch ratios, and can
automatically tuck covered skin vertices along their rest inward normal across the worst-case
envelope of all 6 poses so ZERO skin pokes through sleeves, collars, or bracers in motion.
"""
from __future__ import annotations

import json
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree


def _rot_xyz_deg(rx: float, ry: float, rz: float) -> np.ndarray:
    """Intrinsic Z * Y * X Euler rotation matrix (degrees, right-handed)."""
    ax, ay, az = np.deg2rad([rx, ry, rz])
    cx, sx = np.cos(ax), np.sin(ax)
    cy, sy = np.cos(ay), np.sin(ay)
    cz, sz = np.cos(az), np.sin(az)
    Rx = np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]], dtype=np.float64)
    Ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]], dtype=np.float64)
    Rz = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]], dtype=np.float64)
    return Rz @ Ry @ Rx


def _axis_angle(axis: np.ndarray, rad: float) -> np.ndarray:
    a = np.asarray(axis, dtype=np.float64)
    n = float(np.linalg.norm(a))
    if n < 1e-9 or abs(rad) < 1e-9:
        return np.eye(3, dtype=np.float64)
    x, y, z = a / n
    c, s = float(np.cos(rad)), float(np.sin(rad))
    K = np.array([[0.0, -z, y], [z, 0.0, -x], [-y, x, 0.0]], dtype=np.float64)
    return np.eye(3) + s * K + (1.0 - c) * (K @ K)


def _mat_to_quat_xyzw(R: np.ndarray) -> np.ndarray:
    """3x3 orthonormal rotation matrix -> unit quaternion (x, y, z, w) with w >= 0."""
    tr = float(R[0, 0] + R[1, 1] + R[2, 2])
    if tr > 0.0:
        s = np.sqrt(tr + 1.0) * 2.0
        w = 0.25 * s
        x = (R[2, 1] - R[1, 2]) / s
        y = (R[0, 2] - R[2, 0]) / s
        z = (R[1, 0] - R[0, 1]) / s
    elif R[0, 0] > R[1, 1] and R[0, 0] > R[2, 2]:
        s = np.sqrt(max(1.0 + R[0, 0] - R[1, 1] - R[2, 2], 1e-12)) * 2.0
        w = (R[2, 1] - R[1, 2]) / s
        x = 0.25 * s
        y = (R[0, 1] + R[1, 0]) / s
        z = (R[0, 2] + R[2, 0]) / s
    elif R[1, 1] > R[2, 2]:
        s = np.sqrt(max(1.0 + R[1, 1] - R[0, 0] - R[2, 2], 1e-12)) * 2.0
        w = (R[0, 2] - R[2, 0]) / s
        x = (R[0, 1] + R[1, 0]) / s
        y = 0.25 * s
        z = (R[1, 2] + R[2, 1]) / s
    else:
        s = np.sqrt(max(1.0 + R[2, 2] - R[0, 0] - R[1, 1], 1e-12)) * 2.0
        w = (R[1, 0] - R[0, 1]) / s
        x = (R[0, 2] + R[2, 0]) / s
        y = (R[1, 2] + R[2, 1]) / s
        z = 0.25 * s
    q = np.array([x, y, z, w], dtype=np.float64)
    n = float(np.linalg.norm(q))
    if n > 1e-12:
        q /= n
    if q[3] < 0.0:
        q = -q
    return q


# 6 standardized extreme Gothic poses in SOMA-X space (+Y up, +Z front, +X character-left).
# SOMA-X's bind pose already has arms angled ~45 deg below horizontal, so -22 deg Z roll on LeftArm
# (+22 deg on RightArm) brings the arms cleanly to Gothic's relaxed side hang without intersecting the hips.
EXTREME_POSES: dict[str, dict[str, tuple[float, float, float]]] = {
    "Idle": {
        "LeftShoulder": (0.0, 0.0, -6.0),
        "RightShoulder": (0.0, 0.0, 6.0),
        "LeftArm": (0.0, 0.0, -22.0),
        "RightArm": (0.0, 0.0, 22.0),
        "LeftForeArm": (-12.0, 0.0, 0.0),
        "RightForeArm": (-12.0, 0.0, 0.0),
    },
    "HeadTurn60": {
        "LeftShoulder": (0.0, 0.0, -6.0),
        "RightShoulder": (0.0, 0.0, 6.0),
        "LeftArm": (0.0, 0.0, -22.0),
        "RightArm": (0.0, 0.0, 22.0),
        "Neck1": (0.0, 26.0, 0.0),
        "Head": (0.0, 34.0, 0.0),
    },
    "ArmsUp2H": {
        "Spine2": (-8.0, 0.0, 0.0),
        "LeftShoulder": (0.0, 0.0, 22.0),
        "RightShoulder": (0.0, 0.0, -22.0),
        "LeftArm": (-35.0, 0.0, 82.0),
        "RightArm": (-35.0, 0.0, -82.0),
        "LeftForeArm": (-45.0, 0.0, 0.0),
        "RightForeArm": (-45.0, 0.0, 0.0),
    },
    "CombatHunch1H": {
        "Spine1": (14.0, 10.0, 0.0),
        "Spine2": (12.0, 10.0, 0.0),
        "Chest": (10.0, 8.0, 0.0),
        "LeftShoulder": (8.0, -10.0, -6.0),
        "RightShoulder": (10.0, 14.0, 6.0),
        "LeftArm": (22.0, -25.0, -18.0),
        "LeftForeArm": (-75.0, 0.0, 0.0),
        "RightArm": (-35.0, 25.0, 14.0),
        "RightForeArm": (-85.0, 0.0, 0.0),
        "Neck1": (-14.0, -18.0, 0.0),
        "Head": (-10.0, -10.0, 0.0),
    },
    "DeepCrouchSit": {
        "Spine1": (18.0, 0.0, 0.0),
        "Spine2": (12.0, 0.0, 0.0),
        "LeftLeg": (-92.0, 8.0, 6.0),
        "RightLeg": (-92.0, -8.0, -6.0),
        "LeftShin": (102.0, 0.0, 0.0),
        "RightShin": (102.0, 0.0, 0.0),
        "LeftArm": (-28.0, 0.0, -16.0),
        "RightArm": (-28.0, 0.0, 16.0),
        "LeftForeArm": (-62.0, 0.0, 0.0),
        "RightForeArm": (-62.0, 0.0, 0.0),
    },
    "FullSprint": {
        "Spine1": (16.0, 12.0, 0.0),
        "Chest": (8.0, 14.0, 0.0),
        "LeftLeg": (-52.0, 0.0, 0.0),
        "LeftShin": (30.0, 0.0, 0.0),
        "RightLeg": (42.0, 0.0, 0.0),
        "RightShin": (68.0, 0.0, 0.0),
        "LeftArm": (38.0, 0.0, -18.0),
        "LeftForeArm": (-70.0, 0.0, 0.0),
        "RightArm": (-45.0, 0.0, 18.0),
        "RightForeArm": (-80.0, 0.0, 0.0),
    },
}


def solve_fk_pose(
    bind_transforms: np.ndarray,
    joint_names: list[str],
    parent_indices: list[int],
    joint_euler_deg: dict[str, tuple[float, float, float]],
    twist_specs: list[tuple[str, str, str, str, float]] | None = None,
) -> np.ndarray:
    """Forward kinematics of a pose (model-space delta rotations per joint) + procedural twist bones."""
    nj = len(joint_names)
    sidx = {n: i for i, n in enumerate(joint_names)}
    bt = np.asarray(bind_transforms, dtype=np.float64)

    # Precompute bind-pose local transforms
    inv_bt = np.linalg.inv(bt)
    local_bind = np.zeros_like(bt)
    for j, par in enumerate(parent_indices):
        local_bind[j] = bt[j] if par < 0 else (inv_bt[par] @ bt[j])

    # Topological order (parents before children)
    order: list[int] = []
    visited = [False] * nj

    def visit(i: int) -> None:
        if visited[i]:
            return
        p = parent_indices[i]
        if p >= 0:
            visit(p)
        visited[i] = True
        order.append(i)

    for i in range(nj):
        visit(i)

    world = np.zeros_like(bt)
    for j in order:
        par = parent_indices[j]
        base = local_bind[j].copy() if par < 0 else (world[par] @ local_bind[j])
        jname = joint_names[j]
        if jname in joint_euler_deg:
            rx, ry, rz = joint_euler_deg[jname]
            R_delta = _rot_xyz_deg(rx, ry, rz)
            # Apply model-space delta rotation around the joint's current pivot
            base[:3, :3] = R_delta @ base[:3, :3]
        world[j] = base

    # Solve procedural twists (matches RenderRig::solveTwist)
    if twist_specs:
        for tj, of_j, ag_j, ax_j, share in twist_specs:
            if tj not in sidx or of_j not in sidx or ag_j not in sidx or ax_j not in sidx:
                continue
            ti, oi, ai, xi = sidx[tj], sidx[of_j], sidx[ag_j], sidx[ax_j]
            pi = parent_indices[ti]
            if pi < 0:
                continue
            dir_bind = bt[xi, :3, 3] - bt[pi, :3, 3]
            nrm = float(np.linalg.norm(dir_bind))
            if nrm < 1e-6:
                continue
            dir_bind /= nrm
            axis_against = bt[ai, :3, :3].T @ dir_bind
            axis_parent = bt[pi, :3, :3].T @ dir_bind
            bind_rel = bt[ai, :3, :3].T @ bt[oi, :3, :3]
            rel = world[ai, :3, :3].T @ world[oi, :3, :3] @ bind_rel.T
            q = _mat_to_quat_xyzw(rel)
            along = float(np.dot(q[:3], axis_against))
            twist = 2.0 * float(np.arctan2(along, q[3]))
            axis_world = world[pi, :3, :3] @ axis_parent
            m = world[pi] @ local_bind[ti]
            m[:3, :3] = _axis_angle(axis_world, float(share) * twist) @ m[:3, :3]
            world[ti] = m

    return world


def eval_dqs_mesh(
    verts_rest: np.ndarray,
    j4: np.ndarray,
    w4: np.ndarray,
    bind_transforms: np.ndarray,
    pose_transforms: np.ndarray,
) -> np.ndarray:
    """Evaluate exact Kavan (2008) vertex-origin-shifted Dual-Quaternion Skinning (matches skin_dqs.glsl)."""
    V = np.asarray(verts_rest, dtype=np.float64)
    nv = len(V)
    nj = len(bind_transforms)
    bt = np.asarray(bind_transforms, dtype=np.float64)
    pt = np.asarray(pose_transforms, dtype=np.float64)

    # Delta skinning matrices M_k = P_k * B_k^{-1} and unit delta rotation quaternions q_k
    inv_bt = np.linalg.inv(bt)
    M_delta = pt @ inv_bt  # (nj, 4, 4)
    Q = np.zeros((nj, 4), dtype=np.float64)
    for j in range(nj):
        dR = pt[j, :3, :3] @ bt[j, :3, :3].T
        Q[j] = _mat_to_quat_xyzw(dR)

    Vh = np.c_[V, np.ones(nv, dtype=np.float64)]  # (nv, 4)
    # Transform vertex by each of its 4 influences: t_k = (M_delta[j_k] @ Vh)[:3]
    T = np.empty((nv, 4, 3), dtype=np.float64)
    for k in range(4):
        Mk = M_delta[j4[:, k]]  # (nv, 4, 4)
        T[:, k, :] = np.einsum("nij,nj->ni", Mk[:, :3, :], Vh)

    q0 = Q[j4[:, 0]]
    q1 = Q[j4[:, 1]]
    q2 = Q[j4[:, 2]]
    q3 = Q[j4[:, 3]]

    w0 = w4[:, 0].astype(np.float64)
    w1 = np.where(np.sum(q0 * q1, axis=1) < 0.0, -w4[:, 1], w4[:, 1]).astype(np.float64)
    w2 = np.where(np.sum(q0 * q2, axis=1) < 0.0, -w4[:, 2], w4[:, 2]).astype(np.float64)
    w3 = np.where(np.sum(q0 * q3, axis=1) < 0.0, -w4[:, 3], w4[:, 3]).astype(np.float64)

    qr = q0 * w0[:, None] + q1 * w1[:, None] + q2 * w2[:, None] + q3 * w3[:, None]

    def dual_part(v: np.ndarray, q: np.ndarray) -> np.ndarray:
        out = np.empty_like(q)
        out[:, 0] = 0.5 * (v[:, 0] * q[:, 3] + v[:, 1] * q[:, 2] - v[:, 2] * q[:, 1])
        out[:, 1] = 0.5 * (v[:, 1] * q[:, 3] + v[:, 2] * q[:, 0] - v[:, 0] * q[:, 2])
        out[:, 2] = 0.5 * (v[:, 2] * q[:, 3] + v[:, 0] * q[:, 1] - v[:, 1] * q[:, 0])
        out[:, 3] = -0.5 * np.sum(v * q[:, :3], axis=1)
        return out

    t0 = T[:, 0, :]
    qd = (
        dual_part(T[:, 1, :] - t0, q1) * w1[:, None]
        + dual_part(T[:, 2, :] - t0, q2) * w2[:, None]
        + dual_part(T[:, 3, :] - t0, q3) * w3[:, None]
    )
    qlen2 = np.maximum(np.sum(qr * qr, axis=1, keepdims=True), 1e-12)
    off = 2.0 * (qd[:, :3] * qr[:, 3:4] - qr[:, :3] * qd[:, 3:4] + np.cross(qr[:, :3], qd[:, :3])) / qlen2
    return t0 + off


def _vertex_normals(co: np.ndarray, tri_v: np.ndarray) -> np.ndarray:
    v0 = co[tri_v[:, 0]]
    v1 = co[tri_v[:, 1]]
    v2 = co[tri_v[:, 2]]
    fn = np.cross(v1 - v0, v2 - v0)
    vn = np.zeros_like(co, dtype=np.float64)
    np.add.at(vn, tri_v[:, 0], fn)
    np.add.at(vn, tri_v[:, 1], fn)
    np.add.at(vn, tri_v[:, 2], fn)
    vn /= np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 1e-9)
    return vn


def _garment_boundary_verts(n_verts: int, tri_v: np.ndarray) -> np.ndarray:
    """Return boolean mask of vertices lying on open garment boundary edges (collars/cuffs/hems)."""
    counts: dict[tuple[int, int], int] = {}
    t = np.asarray(tri_v, dtype=np.int64)
    for a, b in ((t[:, 0], t[:, 1]), (t[:, 1], t[:, 2]), (t[:, 2], t[:, 0])):
        lo = np.minimum(a, b)
        hi = np.maximum(a, b)
        for u, v in zip(lo.tolist(), hi.tolist()):
            if u != v:
                counts[(u, v)] = counts.get((u, v), 0) + 1
    bmask = np.zeros(n_verts, dtype=bool)
    for (u, v), c in counts.items():
        if c == 1:
            bmask[u] = True
            bmask[v] = True
    return bmask


def _edge_stretch_stats(co_rest: np.ndarray, co_posed: np.ndarray, tri_v: np.ndarray) -> dict[str, float]:
    t = np.asarray(tri_v, dtype=np.int64)
    u = np.concatenate([t[:, 0], t[:, 1], t[:, 2]])
    v = np.concatenate([t[:, 1], t[:, 2], t[:, 0]])
    l0 = np.linalg.norm(co_rest[u] - co_rest[v], axis=1)
    l1 = np.linalg.norm(co_posed[u] - co_posed[v], axis=1)
    valid = l0 > 0.05  # ignore sub-0.5 mm micro-edges
    if not np.any(valid):
        return {"p99": 1.0, "max": 1.0}
    ratio = l1[valid] / l0[valid]
    return {
        "p99": round(float(np.percentile(ratio, 99.0)), 3),
        "max": round(float(np.max(ratio)), 3),
    }


def _nearest_outer_garment(
    skin_pts: np.ndarray,
    skin_norms: np.ndarray,
    gar_pts: np.ndarray,
    gar_norms: np.ndarray,
    gar_tree: cKDTree,
    *,
    k: int = 16,
    min_ndot: float = 0.35,
    max_dist: float = 2.6,
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Query nearest outer-shell garment surface point aligned with each skin vertex's outward normal.

    Ignores watertight garment inner lining (dot < 0) and perpendicular thick collar/cuff rims (dot ~ 0).
    Returns ``(has_match, signed_cm, dist_cm)`` where ``signed_cm > 0`` means skin pokes outside garment.
    """
    k_eff = min(k, len(gar_pts))
    dists, idxs = gar_tree.query(skin_pts, k=k_eff)
    if k_eff == 1:
        dists = dists[:, None]
        idxs = idxs[:, None]

    # (N, k, 3)
    gn = gar_norms[idxs]
    ndot = np.sum(skin_norms[:, None, :] * gn, axis=2)
    valid = (dists < max_dist) & (ndot >= min_ndot)
    # Pick closest valid outer-shell garment vertex per skin vertex
    masked_d = np.where(valid, dists, 1e9)
    best_slot = np.argmin(masked_d, axis=1)
    rows = np.arange(len(skin_pts))
    best_d = masked_d[rows, best_slot]
    has_match = best_d < max_dist
    best_gi = idxs[rows, best_slot]
    signed = np.sum((skin_pts - gar_pts[best_gi]) * gar_norms[best_gi], axis=1)
    signed = np.where(has_match, signed, -99.0)
    return has_match, signed, np.where(has_match, best_d, 99.0)


def _identify_covered_skin_candidates(
    skin_co: np.ndarray,
    skin_tri_v: np.ndarray,
    garment_co: np.ndarray,
    garment_tri_v: np.ndarray,
) -> tuple[np.ndarray, np.ndarray]:
    """Find skin vertices covered by the outer garment shell and their rest-pose local garment anchors.

    Tracking each covered skin vertex against its own rest-pose outer-shell garment neighborhood prevents
    cross-part false matches (e.g., a forearm swinging near the waist matching the belt).
    """
    s_norm = _vertex_normals(skin_co, skin_tri_v)
    g_norm = _vertex_normals(garment_co, garment_tri_v)
    g_tree = cKDTree(garment_co)

    has_match, signed_rest, dist_g = _nearest_outer_garment(
        skin_co, s_norm, garment_co, g_norm, g_tree, max_dist=2.2
    )

    sx, sy, sz = skin_co[:, 0], skin_co[:, 1], skin_co[:, 2]
    # Protect the visible neck cylinder rising out of collars/lapels so auto-tuck never
    # crushes bare throat/neck skin inward near the collar rim.
    in_upper_neck = ((sy > 156.5) & (np.abs(sx) < 12.0)) | ((sy > 151.5) & (np.abs(sx) < 9.5))
    # Only exempt bare V-neck chest skin (not already behind a high collar/lacing/gorget in rest pose).
    in_open_vneck = (np.abs(sx) < 5.0) & (sz > 2.0) & (sy > 144.0) & (signed_rest > -0.15)
    # Torso/shoulder skin under the tunic (|x| < 26 cm) can start up to 1.8 cm above a tight collar/shoulder
    # seam before auto-tuck; above y=150 cm near the collar opening require true coverage (signed_rest < 0.05)
    # so exposed neck/trapezius skin beside a collar rim is never pulled inward.
    max_rest_poke = np.where(
        (sy > 150.0) & (np.abs(sx) < 13.0),
        0.05,
        np.where(np.abs(sx) < 26.0, 1.80, 0.60),
    )
    covered = (
        has_match
        & (dist_g < 2.4)
        & (signed_rest < max_rest_poke)
        & (~in_upper_neck)
        & (~in_open_vneck)
    )
    # Precompute K=12 nearest outer-shell garment indices in REST pose for every covered skin vertex
    cidx = np.where(covered)[0]
    k_loc = min(12, len(garment_co))
    anchors = np.zeros((len(cidx), k_loc), dtype=np.int64)
    if len(cidx) > 0:
        k_q = min(32, len(garment_co))
        _, idxs = g_tree.query(skin_co[cidx], k=k_q)
        if k_q == 1:
            idxs = idxs[:, None]
        for row_i, vi in enumerate(cidx):
            cand = idxs[row_i]
            nd = g_norm[cand] @ s_norm[vi]
            good = cand[nd >= 0.35]
            if len(good) == 0:
                good = cand
            if len(good) >= k_loc:
                anchors[row_i] = good[:k_loc]
            else:
                anchors[row_i, :len(good)] = good
                anchors[row_i, len(good):] = good[-1]
    return covered, anchors


def audit_and_tuck_poses(
    skin_co: np.ndarray,
    skin_tri_v: np.ndarray,
    skin_j4: np.ndarray,
    skin_w4: np.ndarray,
    garment_co: np.ndarray,
    garment_tri_v: np.ndarray,
    garment_j4: np.ndarray,
    garment_w4: np.ndarray,
    bind_transforms: np.ndarray,
    joint_names: list[str],
    parent_indices: list[int],
    twist_specs: list[tuple[str, str, str, str, float]] | None = None,
    *,
    auto_tuck: bool = True,
    target_clearance_cm: float = 0.30,
    max_tuck_cm: float = 2.00,
    poses: dict[str, dict[str, tuple[float, float, float]]] | None = None,
) -> tuple[np.ndarray, dict]:
    """Run 6-pose extreme DQS deformation audit and optionally tuck penetrating covered skin vertices.

    Returns ``(updated_skin_co, audit_report)``.
    """
    pose_set = poses if poses is not None else EXTREME_POSES
    co_s = np.asarray(skin_co, dtype=np.float64).copy()
    co_g = np.asarray(garment_co, dtype=np.float64)
    covered, rest_anchors = _identify_covered_skin_candidates(co_s, skin_tri_v, co_g, garment_tri_v)
    covered_idx = np.where(covered)[0]

    # Solve FK once per pose
    solved_poses = {
        pname: solve_fk_pose(bind_transforms, joint_names, parent_indices, euler_map, twist_specs)
        for pname, euler_map in pose_set.items()
    }
    # Pre-evaluate posed garment meshes (garment doesn't move during skin tuck)
    posed_garments = {
        pname: eval_dqs_mesh(co_g, garment_j4, garment_w4, bind_transforms, pt)
        for pname, pt in solved_poses.items()
    }
    posed_gnorms = {
        pname: _vertex_normals(pg, garment_tri_v) for pname, pg in posed_garments.items()
    }

    def measure_all(cur_skin_co: np.ndarray) -> tuple[dict, np.ndarray]:
        worst_pen = np.full(len(cur_skin_co), -99.0, dtype=np.float64)
        per_pose: dict[str, dict] = {}
        for pname, pt in solved_poses.items():
            ps = eval_dqs_mesh(cur_skin_co, skin_j4, skin_w4, bind_transforms, pt)
            pg = posed_garments[pname]
            gn = posed_gnorms[pname]
            pen_mm = 0.0
            n_poke = 0
            n_oob = 0
            if len(covered_idx) > 0:
                p_sub = ps[covered_idx]                  # (M, 3)
                g_pts = pg[rest_anchors]                 # (M, K, 3)
                g_nrm = gn[rest_anchors]                 # (M, K, 3)
                diffs = p_sub[:, None, :] - g_pts        # (M, K, 3)
                dists = np.linalg.norm(diffs, axis=2)    # (M, K)
                best = np.argmin(dists, axis=1)
                rows = np.arange(len(covered_idx))
                best_d = dists[rows, best]
                # Keep exact signed distance against rest-anchored garment neighbors even when best_d >= 3.0 cm
                # so severe deformation escapes are always surfaced and reported rather than masked as -99.0.
                signed_near = np.sum(diffs[rows, best] * g_nrm[rows, best], axis=1)
                oob = best_d >= 3.0
                n_oob = int(np.sum(oob))
                worst_pen[covered_idx] = np.maximum(worst_pen[covered_idx], signed_near)
                poking = (signed_near > 0.0) | oob
                n_poke = int(np.sum(poking))
                pen_mm = float(np.max(np.where(poking, np.maximum(signed_near, 0.0), 0.0)) * 10.0) if n_poke > 0 else 0.0
            per_pose[pname] = {
                "max_penetration_mm": round(pen_mm, 2),
                "penetrating_verts": n_poke,
                "out_of_range_verts": n_oob,
                "skin_stretch": _edge_stretch_stats(cur_skin_co, ps, skin_tri_v),
                "garment_stretch": _edge_stretch_stats(co_g, pg, garment_tri_v),
            }
        return per_pose, worst_pen

    before_report, worst_pen = measure_all(co_s)
    tucked_verts = 0
    max_applied_mm = 0.0

    if auto_tuck and len(covered_idx) > 0:
        # Tuck direction: normalized blend of skin outward normal and matched rest garment outward normal
        # so curved sleeve/collar edges move strictly inward through the garment shell.
        s_norm = _vertex_normals(co_s, skin_tri_v)
        g_norm_rest = _vertex_normals(co_g, garment_tri_v)
        tuck_dir = s_norm.copy()
        g_avg = g_norm_rest[rest_anchors[:, 0]]
        blend = s_norm[covered_idx] + g_avg
        blen = np.linalg.norm(blend, axis=1, keepdims=True)
        tuck_dir[covered_idx] = np.where(blen > 1e-6, blend / np.maximum(blen, 1e-6), s_norm[covered_idx])

        # Build 1-ring adjacency on skin mesh for smooth tuck feathering
        adj: list[list[int]] = [[] for _ in range(len(co_s))]
        for a, b, c in skin_tri_v:
            adj[a].extend((b, c))
            adj[b].extend((a, c))
            adj[c].extend((a, b))

        total_tuck = np.zeros(len(co_s), dtype=np.float64)
        frozen = np.zeros(len(co_s), dtype=bool)
        fallback_stage = np.zeros(len(co_s), dtype=np.int32)
        g_dir = np.zeros_like(s_norm)
        g_dir[covered_idx] = g_avg
        cur_pen = worst_pen
        for _ in range(5):
            need = np.where((cur_pen > -target_clearance_cm) & ~frozen, cur_pen + target_clearance_cm, 0.0)
            need[~covered] = 0.0
            if float(np.max(need)) <= 1e-4:
                break
            feathered = need.copy()
            # 2-ring smooth feathering so tucked shoulder/collar skin transitions seamlessly with zero facets
            for decay in (0.65, 0.45):
                nxt = feathered.copy()
                for vi in np.where(feathered > 1e-4)[0]:
                    for nb in adj[vi]:
                        if covered[nb] and not frozen[nb]:
                            nxt[nb] = max(nxt[nb], feathered[vi] * decay)
                feathered = nxt
            step = np.minimum(feathered, np.minimum(0.85, np.maximum(0.0, max_tuck_cm - total_tuck)))
            prev_co = co_s.copy()
            prev_tuck = total_tuck.copy()
            prev_pen = cur_pen.copy()
            co_s -= tuck_dir * step[:, None]
            total_tuck += step
            _, cur_pen = measure_all(co_s)
            # Monotonic guard: if blended tuck direction worsens an armpit/cuff fold, fall back to
            # pure -s_norm, then pure -g_norm, before freezing.
            worse = (step > 1e-4) & (cur_pen > prev_pen + 0.02)
            if np.any(worse):
                co_s[worse] = prev_co[worse]
                total_tuck[worse] = prev_tuck[worse]
                cur_pen[worse] = prev_pen[worse]
                s1 = worse & (fallback_stage == 0)
                s2 = worse & (fallback_stage == 1)
                tuck_dir[s1] = s_norm[s1]
                tuck_dir[s2] = g_dir[s2]
                fallback_stage[s1] = 1
                fallback_stage[s2] = 2
                frozen[worse & ~(s1 | s2)] = True

        tucked_verts = int(np.sum(total_tuck > 1e-4))
        max_applied_mm = round(float(np.max(total_tuck) * 10.0), 2)

    after_report, _ = measure_all(co_s)
    report = {
        "covered_skin_candidates": int(len(covered_idx)),
        "auto_tuck": auto_tuck,
        "tucked_verts": tucked_verts,
        "max_tuck_mm": max_applied_mm,
        "before": before_report,
        "after": after_report,
    }
    return co_s.astype(np.float32), report


def write_pose_audit(report: dict, out_path: Path) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
