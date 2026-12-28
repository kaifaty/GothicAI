"""Export Kimodo SOMA (.npz), BVH (100STYLE/LAFAN1), or .parkourclips directly to native X-SOMA (.json / .glb).

Zero BIP01 retargeting: writes local joint tracks directly on HUM_RIG_SOMA.MDH so Jivat's
XsomaSidecar loader consumes them natively via animations/xsoma/*.json.

Examples:
    python3 scripts/content/anim/xsoma_export.py input.npz \\
        ~/.local/share/gothic-ai/content/models/HUM_RIG_SOMA.MDH.json \\
        out/T_1HROLLF.json --name T_1HROLLF --fps 60

    python3 scripts/content/anim/xsoma_export.py input.npz \\
        HUM_RIG_SOMA.MDH.json out/T_DIALOGGESTURE_01.json \\
        --name T_DIALOGGESTURE_01 --mask upper_body --mask-root Spine1 --fps 30
"""
from __future__ import annotations

import argparse
import json
import math
import struct
import sys
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

import numpy as np

if __package__:
    from . import bvh_to_soma as bvh_mod
    from . import finish as finish_mod
    from . import gothic_anim as ga
    from . import retarget_soma as rs
else:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import bvh_to_soma as bvh_mod
    import finish as finish_mod
    import gothic_anim as ga
    import retarget_soma as rs

F_MIRROR_X = np.diag([-1.0, 1.0, 1.0])

# Canonical Left/Right arm T-pose frames in HUM_RIG_SOMA LH Y-up space (same as scripts/locomatch_db.py).
R_CANON_LEFT_ARM = np.column_stack([[1.0, 0.0, 0.0], [0.0, 0.0, 1.0], [0.0, -1.0, 0.0]])
R_CANON_RIGHT_ARM = np.column_stack([[1.0, 0.0, 0.0], [0.0, 0.0, -1.0], [0.0, 1.0, 0.0]])

# LAFAN1 BVH joint name -> SOMA30 joint name (same mapping as scripts/locomatch_db.py).
LAFAN1_TO_SOMA30: Dict[str, str] = {
    "Hips": "Hips",
    "Spine": "Spine1", "Spine1": "Spine2", "Spine2": "Chest",
    "Neck": "Neck1", "Head": "Head",
    "LeftShoulder": "LeftShoulder", "LeftArm": "LeftArm", "LeftForeArm": "LeftForeArm", "LeftHand": "LeftHand",
    "RightShoulder": "RightShoulder", "RightArm": "RightArm", "RightForeArm": "RightForeArm", "RightHand": "RightHand",
    "LeftUpLeg": "LeftLeg", "LeftLeg": "LeftShin", "LeftFoot": "LeftFoot", "LeftToeBase": "LeftToeBase",
    "RightUpLeg": "RightLeg", "RightLeg": "RightShin", "RightFoot": "RightFoot", "RightToeBase": "RightToeBase",
}

# Exact 65 articulated X-SOMA joints (excluding Root and *Twist* helper nodes).
BONE_NAMES_65: List[str] = (
    ["Hips", "Spine1", "Spine2", "Chest", "Neck1", "Neck2", "Head", "HeadEnd", "Jaw"]
    + [
        "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand",
        "LeftHandThumb1", "LeftHandThumb2", "LeftHandThumb3",
        "LeftHandIndex1", "LeftHandIndex2", "LeftHandIndex3", "LeftHandIndex4",
        "LeftHandMiddle1", "LeftHandMiddle2", "LeftHandMiddle3", "LeftHandMiddle4",
        "LeftHandRing1", "LeftHandRing2", "LeftHandRing3", "LeftHandRing4",
        "LeftHandPinky1", "LeftHandPinky2", "LeftHandPinky3", "LeftHandPinky4",
    ]
    + [
        "RightShoulder", "RightArm", "RightForeArm", "RightHand",
        "RightHandThumb1", "RightHandThumb2", "RightHandThumb3",
        "RightHandIndex1", "RightHandIndex2", "RightHandIndex3", "RightHandIndex4",
        "RightHandMiddle1", "RightHandMiddle2", "RightHandMiddle3", "RightHandMiddle4",
        "RightHandRing1", "RightHandRing2", "RightHandRing3", "RightHandRing4",
        "RightHandPinky1", "RightHandPinky2", "RightHandPinky3", "RightHandPinky4",
    ]
    + [
        "LeftLeg", "LeftShin", "LeftFoot", "LeftToeBase", "LeftToeEnd",
        "RightLeg", "RightShin", "RightFoot", "RightToeBase", "RightToeEnd",
    ]
)


def _mat_to_asset_quat(R_col: np.ndarray) -> np.ndarray:
    """Convert column-vector 3x3 rotation matrix to Jivat asset::Quat (conjugate w, x, y, z)."""
    q = rs.mat_to_quat(R_col.T)
    if q[0] < 0.0:
        q = -q
    return q.astype(np.float64)


def _asset_quat_to_gltf_xyzw(q_wxyz: np.ndarray) -> np.ndarray:
    """Exact inverse of gltf_skin_internal::gltfTrsToSample:
    gltfTrsToSample(t, q_xyzw) -> asset::Quat(qw, -qx, qy, qz).
    Therefore q_xyzw = [-ax, ay, az, aw].
    """
    aw, ax, ay, az = q_wxyz[..., 0], q_wxyz[..., 1], q_wxyz[..., 2], q_wxyz[..., 3]
    out = np.stack([-ax, ay, az, aw], axis=-1)
    norms = np.linalg.norm(out, axis=-1, keepdims=True)
    norms = np.where(norms > 1e-12, norms, 1.0)
    return out / norms


def _gothic_cm_to_gltf_m(pos_cm: np.ndarray) -> np.ndarray:
    """Exact inverse of gltf_skin_internal::gltfTrsToSample:
    sample.position = (-t[0]*100, t[1]*100, t[2]*100) -> t = (-px/100, py/100, pz/100).
    """
    return np.stack([-pos_cm[..., 0] / 100.0, pos_cm[..., 1] / 100.0, pos_cm[..., 2] / 100.0], axis=-1)


def _ensure_quat_continuity(q_seq: np.ndarray) -> np.ndarray:
    """Keep consecutive quaternion frames in the same hemisphere so linear slerp takes the short arc."""
    q = q_seq.copy()
    for t in range(1, q.shape[0]):
        dots = np.sum(q[t] * q[t - 1], axis=-1)
        flip = dots < 0.0
        q[t, flip] *= -1.0
    return q


def _load_rig(rig_mdh_path: Path) -> Tuple[ga.Skeleton, Dict[str, int], np.ndarray]:
    skel = ga.read_skeleton(rig_mdh_path)
    ni = {n.name: i for i, n in enumerate(skel.nodes)}
    W_bind = ga.world_pose(skel, None, 0)
    return skel, ni, W_bind


def _compute_soma_tpose_bases(
    skel: ga.Skeleton,
    ni: Dict[str, int],
    W_bind: np.ndarray,
    pos0: np.ndarray,
    rot0: np.ndarray,
    soma_names: List[str],
) -> Dict[str, np.ndarray]:
    si = {n: i for i, n in enumerate(soma_names)}
    par_map: Dict[str, Optional[str]] = {}
    for n in soma_names:
        if n not in ni:
            par_map[n] = None
            continue
        p = skel.nodes[ni[n]].parent
        pn = skel.nodes[p].name if p >= 0 else None
        par_map[n] = pn if (pn and pn != "Root" and pn in si) else None

    off = {
        n: (rot0[si[par_map[n]]].T @ (pos0[si[n]] - pos0[si[par_map[n]]]) if par_map[n] else np.zeros(3))
        for n in soma_names
    }
    child_pref = {
        "Spine1": "Spine2", "Spine2": "Chest", "Chest": "Neck1", "Neck1": "Head",
        "LeftShoulder": "LeftArm", "RightShoulder": "RightArm",
        "LeftLeg": "LeftShin", "LeftShin": "LeftFoot", "LeftFoot": "LeftToeBase", "LeftToeBase": "LeftToeEnd",
        "RightLeg": "RightShin", "RightShin": "RightFoot", "RightFoot": "RightToeBase", "RightToeBase": "RightToeEnd",
    }

    R_tpose: Dict[str, np.ndarray] = {}
    for n in soma_names:
        if n not in ni:
            continue
        r = W_bind[ni[n], :3, :3].copy()
        if n in ("LeftArm", "LeftForeArm", "LeftHand"):
            r = R_CANON_LEFT_ARM.copy()
        elif n in ("RightArm", "RightForeArm", "RightHand"):
            r = R_CANON_RIGHT_ARM.copy()
        elif n.startswith("LeftHand"):
            r = R_CANON_LEFT_ARM @ W_bind[ni["LeftHand"], :3, :3].T @ W_bind[ni[n], :3, :3]
        elif n.startswith("RightHand"):
            r = R_CANON_RIGHT_ARM @ W_bind[ni["RightHand"], :3, :3].T @ W_bind[ni[n], :3, :3]
        elif n in child_pref:
            c = child_pref[n]
            if c in ni and c in si:
                v_bind = W_bind[ni[c], :3, 3] - W_bind[ni[n], :3, 3]
                v_tpose = F_MIRROR_X @ off[c]
                if np.linalg.norm(v_bind) > 1e-6 and np.linalg.norm(v_tpose) > 1e-6:
                    r = rs.shortest_arc(v_bind, v_tpose) @ r
        R_tpose[n] = r
    return R_tpose


def _convert_lafan1_bvh(
    bvh: dict, a: int = 0, b: Optional[int] = None, straighten_sec: float = 0.0
) -> Tuple[np.ndarray, np.ndarray]:
    """Convert LAFAN1-layout BVH (LeftUpLeg/LeftLeg/LeftFoot/Spine/Spine1/Spine2/...) to SOMA30."""
    ni = {n: i for i, n in enumerate(bvh["names"])}
    missing = sorted(k for k in LAFAN1_TO_SOMA30 if k not in ni)
    if missing:
        raise ValueError(
            f"unsupported BVH skeleton (neither 100STYLE nor LAFAN1); missing LAFAN1 joints: {missing}"
        )
    R, P = bvh_mod.fk(bvh, a, b)
    rest = np.zeros((len(bvh["names"]), 3), dtype=np.float64)
    for j, p in enumerate(bvh["parents"]):
        rest[j] = bvh["offsets"][j] + (rest[p] if p >= 0 else 0.0)
    left = rest[ni["LeftUpLeg"]] - rest[ni["RightUpLeg"]]
    B = bvh_mod.yaw(float(np.degrees(np.arctan2(left[2], left[0]))))
    R = R @ B.T

    if straighten_sec > 0.0:
        c, head, gone = bvh_mod.path_of(bvh, straighten_sec)
        c, head, gone = c[a:b], head[a:b], gone[a:b]
        H = bvh_mod.axis_rot("Y", -np.degrees(head))[:, None]
        R = H @ R
        P = P.copy()
        P[:, :, 0] -= c[:, None, 0]
        P[:, :, 2] -= c[:, None, 1]
        P = np.einsum("tij,tkj->tki", H[:, 0], P)
        P[:, :, 0] -= P[:, 0, 0].mean()
        P[:, :, 2] += (gone - gone[0])[:, None]
    else:
        way = P[-1, 0] - P[0, 0]
        H = bvh_mod.yaw(float(-np.degrees(np.arctan2(way[0], way[2])))) if np.hypot(way[0], way[2]) > 1e-6 else np.eye(3)
        R = H @ R
        P = (P - P[0, 0] * np.array([1.0, 0.0, 1.0])) @ H.T

    if float(np.median(P[:, 0, 1])) > 10.0:
        P = P * 0.01

    T = P.shape[0]
    pos30 = np.zeros((T, 30, 3), dtype=np.float64)
    rot30 = np.zeros((T, 30, 3, 3), dtype=np.float64)
    rev_map = {v: k for k, v in LAFAN1_TO_SOMA30.items()}
    for k, s_name in enumerate(rs.SOMA30):
        b_name = rev_map.get(s_name)
        if b_name is None:
            p_name = rs.SOMA30_PARENT.get(s_name)
            while p_name and p_name not in rev_map:
                p_name = rs.SOMA30_PARENT.get(p_name)
            b_name = rev_map.get(p_name, "Hips")
        j = ni[b_name]
        pos30[:, k] = P[:, j]
        rot30[:, k] = R[:, j]
    return pos30, rot30


def _rot_axis(axis: str, deg: float) -> np.ndarray:
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    if axis == "X":
        return np.array([[1.0, 0.0, 0.0], [0.0, c, -s], [0.0, s, c]], dtype=np.float64)
    if axis == "Y":
        return np.array([[c, 0.0, s], [0.0, 1.0, 0.0], [-s, 0.0, c]], dtype=np.float64)
    if axis == "Z":
        return np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]], dtype=np.float64)
    raise ValueError(f"unsupported axis '{axis}'")


def _load_gemx_soma(
    path: Path,
    src_fps: float,
    trim: Optional[Tuple[int, int]] = None,
) -> Tuple[np.ndarray, np.ndarray, List[str], Optional[np.ndarray], float]:
    """Load RGB MoCap GEM-X native77 output (directory or soma-world.npy) into canonical somaskel77."""
    if path.is_dir():
        world_path = path / "soma-world.npy"
        rig_path = path / "soma-rig.npz"
        result_path = path / "soma-result.json"
    else:
        world_path = path
        rig_path = path.parent / "soma-rig.npz"
        result_path = path.parent / "soma-result.json"
        # Corrected GEM-X takes live in a child folder while soma-rig.npz stays in the project dir.
        if not rig_path.is_file():
            for anc in path.parents:
                cand = anc / "soma-rig.npz"
                if cand.is_file():
                    rig_path = cand
                    if not result_path.is_file() and (anc / "soma-result.json").is_file():
                        result_path = anc / "soma-result.json"
                    break
    if not world_path.is_file() or not rig_path.is_file():
        raise FileNotFoundError(f"GEM-X SOMA input requires soma-world.npy and soma-rig.npz near {path}")

    with np.load(rig_path, allow_pickle=False) as rig:
        names = [str(n) for n in rig["names"].tolist()]
        basis = np.asarray(rig["rest"][:, :3, :3], dtype=np.float64)
    world = np.asarray(np.load(world_path, allow_pickle=False), dtype=np.float64)
    if world.ndim != 4 or world.shape[1:] != (77, 4, 4):
        raise ValueError(f"expected GEM-X soma-world.npy shape (T, 77, 4, 4), got {world.shape}")
    if trim is not None:
        a, b = trim
        world = world[a:b]
        if world.shape[0] < 2:
            raise ValueError(f"GEM-X trim range {a}:{b} yields fewer than 2 frames")

    pos = world[:, :, :3, 3].copy()
    rot = world[:, :, :3, :3] @ basis.transpose(0, 2, 1)

    canonical = rs.soma77_names()
    if names != canonical:
        idx_map = {n: i for i, n in enumerate(names)}
        missing = [n for n in canonical if n not in idx_map]
        if missing:
            raise ValueError(f"GEM-X rig missing SOMA77 joints: {missing[:5]}")
        order = [idx_map[n] for n in canonical]
        pos = pos[:, order]
        rot = rot[:, order]
        names = canonical

    # Center starting horizontal root at (0, 0) while preserving world height and travel.
    pos -= np.array([pos[0, 0, 0], 0.0, pos[0, 0, 2]], dtype=np.float64)

    fps = float(src_fps)
    if result_path.is_file():
        try:
            meta = json.loads(result_path.read_text(encoding="utf-8"))
            if "fps" in meta and float(meta["fps"]) > 0.0:
                fps = float(meta["fps"])
        except Exception:
            pass
    return pos, rot, names, None, fps


def stabilize_stance_feet(pos: np.ndarray, soma_names: List[str]) -> np.ndarray:
    """Remove monocular rigid-body XZ drift while preserving planted-foot ground contact.

    On every frame step where one or both feet are within 4.5 cm of the floor at both
    endpoints, subtracts the contact-weighted planted-foot XZ displacement from all joints
    so support feet stay anchored on the ground without pops when a foot lifts or plants.
    """
    if pos.shape[0] < 2 or "LeftFoot" not in soma_names or "RightFoot" not in soma_names:
        return pos
    out = pos.copy()
    lf_i = soma_names.index("LeftFoot")
    rf_i = soma_names.index("RightFoot")
    floor_y = float(np.percentile(np.minimum(out[:, lf_i, 1], out[:, rf_i, 1]), 10))
    w_l = np.clip((floor_y + 0.045 - out[:, lf_i, 1]) / 0.035, 0.0, 1.0)
    w_r = np.clip((floor_y + 0.045 - out[:, rf_i, 1]) / 0.035, 0.0, 1.0)
    wl = np.minimum(w_l[:-1], w_l[1:])
    wr = np.minimum(w_r[:-1], w_r[1:])
    wsum = wl + wr
    dv_l = np.diff(out[:, lf_i, [0, 2]], axis=0)
    dv_r = np.diff(out[:, rf_i, [0, 2]], axis=0)
    v_drift = np.zeros_like(dv_l)
    mask = wsum > 1e-3
    v_drift[mask] = (wl[mask, None] * dv_l[mask] + wr[mask, None] * dv_r[mask]) / wsum[mask, None]
    drift = np.vstack([np.zeros((1, 2), dtype=np.float64), np.cumsum(v_drift, axis=0)])
    out[:, :, 0] -= drift[:, None, 0]
    out[:, :, 2] -= drift[:, None, 1]
    return out


def _rotate_soma_yaw(pos: np.ndarray, rot: np.ndarray, yaw_deg: float) -> Tuple[np.ndarray, np.ndarray]:
    """Rotate SOMA sequence around global +Y around frame-0 hips XZ."""
    if abs(yaw_deg) < 1e-6:
        return pos, rot
    R_yaw = _rot_axis("Y", yaw_deg)
    origin = np.array([pos[0, 0, 0], 0.0, pos[0, 0, 2]], dtype=np.float64)
    pos_out = (pos - origin) @ R_yaw.T + origin
    rot_out = np.einsum("ij,tkjm->tkim", R_yaw, rot)
    return pos_out, rot_out


def apply_right_hand_grip(
    skel: ga.Skeleton,
    bone_names: List[str],
    local_quat_wxyz: np.ndarray,
) -> np.ndarray:
    """Close right-hand phalanges into a natural sword-hilt grip directly on HUM_RIG_SOMA."""
    ni = {n.name: i for i, n in enumerate(skel.nodes)}
    bi = {b: i for i, b in enumerate(bone_names)}
    deltas: Dict[str, np.ndarray] = {
        "RightHandThumb1": _rot_axis("Y", 12.0) @ _rot_axis("Z", -10.0),
        "RightHandThumb2": _rot_axis("Y", 22.0) @ _rot_axis("Z", 10.0),
        "RightHandThumb3": _rot_axis("Y", 25.0) @ _rot_axis("Z", 15.0),
    }
    for finger, (d2, d3, d4) in (
        ("Index", (70.0, 80.0, 45.0)),
        ("Middle", (75.0, 85.0, 45.0)),
        ("Ring", (78.0, 85.0, 45.0)),
        ("Pinky", (80.0, 80.0, 40.0)),
    ):
        deltas[f"RightHand{finger}2"] = _rot_axis("Y", d2)
        deltas[f"RightHand{finger}3"] = _rot_axis("Y", d3)
        deltas[f"RightHand{finger}4"] = _rot_axis("Y", d4)

    out = local_quat_wxyz.copy()
    for name, R_delta in deltas.items():
        if name not in bi or name not in ni:
            continue
        R_grip = skel.nodes[ni[name]].rest[:3, :3] @ R_delta
        q_grip = _mat_to_asset_quat(R_grip)
        out[:, bi[name], :] = q_grip
    return out


def _axis_angle_mat(axis: np.ndarray, rad: float) -> np.ndarray:
    u = np.asarray(axis, dtype=np.float64)
    n = float(np.linalg.norm(u))
    if n < 1e-12 or abs(rad) < 1e-12:
        return np.eye(3, dtype=np.float64)
    x, y, z = u / n
    c, s = math.cos(rad), math.sin(rad)
    C = 1.0 - c
    return np.array([
        [c + x * x * C,     x * y * C - z * s, x * z * C + y * s],
        [y * x * C + z * s, c + y * y * C,     y * z * C - x * s],
        [z * x * C - y * s, z * y * C + x * s, c + z * z * C],
    ], dtype=np.float64)


def _asset_quat_to_mat(q_wxyz: np.ndarray) -> np.ndarray:
    """Inverse of _mat_to_asset_quat: Jivat conjugate asset::Quat (w, x, y, z) -> column-vector 3x3 R."""
    w, x, y, z = [float(v) for v in q_wxyz]
    R_conj = np.array([
        [1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - w * z),       2.0 * (x * z + w * y)],
        [2.0 * (x * y + w * z),       1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - w * x)],
        [2.0 * (x * z - w * y),       2.0 * (y * z + w * x),       1.0 - 2.0 * (x * x + y * y)],
    ], dtype=np.float64)
    return R_conj.T


def _slerp_quat(q0: np.ndarray, q1: np.ndarray, alpha: float) -> np.ndarray:
    q0 = q0 / max(float(np.linalg.norm(q0)), 1e-12)
    q1 = q1 / max(float(np.linalg.norm(q1)), 1e-12)
    dot = float(np.dot(q0, q1))
    if dot < 0.0:
        q1 = -q1
        dot = -dot
    if dot > 0.9995:
        out = (1.0 - alpha) * q0 + alpha * q1
        return out / max(float(np.linalg.norm(out)), 1e-12)
    theta = math.acos(min(1.0, max(-1.0, dot)))
    s = math.sin(theta)
    out = (math.sin((1.0 - alpha) * theta) / s) * q0 + (math.sin(alpha * theta) / s) * q1
    return out / max(float(np.linalg.norm(out)), 1e-12)


def apply_left_hand_relax(
    skel: ga.Skeleton,
    bone_names: List[str],
    local_quat_wxyz: np.ndarray,
) -> np.ndarray:
    """Curl left-hand phalanges into a natural relaxed combat semi-fist on HUM_RIG_SOMA."""
    ni = {n.name: i for i, n in enumerate(skel.nodes)}
    bi = {b: i for i, b in enumerate(bone_names)}
    deltas: Dict[str, np.ndarray] = {
        "LeftHandThumb1": _rot_axis("Y", 8.0) @ _rot_axis("Z", 8.0),
        "LeftHandThumb2": _rot_axis("Y", 16.0) @ _rot_axis("Z", -8.0),
        "LeftHandThumb3": _rot_axis("Y", 20.0) @ _rot_axis("Z", -10.0),
    }
    for finger, (d2, d3, d4) in (
        ("Index", (38.0, 48.0, 28.0)),
        ("Middle", (44.0, 54.0, 32.0)),
        ("Ring", (50.0, 58.0, 34.0)),
        ("Pinky", (54.0, 60.0, 34.0)),
    ):
        deltas[f"LeftHand{finger}2"] = _rot_axis("Y", d2)
        deltas[f"LeftHand{finger}3"] = _rot_axis("Y", d3)
        deltas[f"LeftHand{finger}4"] = _rot_axis("Y", d4)

    out = local_quat_wxyz.copy()
    for name, R_delta in deltas.items():
        if name not in bi or name not in ni:
            continue
        R_grip = skel.nodes[ni[name]].rest[:3, :3] @ R_delta
        out[:, bi[name], :] = _mat_to_asset_quat(R_grip)
    return out


def match_weapon_socket_ref(
    skel: ga.Skeleton,
    bone_names: List[str],
    local_pos_cm: np.ndarray,
    local_quat_wxyz: np.ndarray,
    ref_man_path: Path,
    ref_mdh_path: Path,
    render_rigs_path: Path,
    *,
    socket_name: str = "ZS_RIGHTHAND",
    rig_name: str = "HUM_RIG_SOMA",
    forearm_twist_share: float = 0.65,
    src_fps: float = 30.0,
) -> np.ndarray:
    """Align RightHand (+ pronation twist split onto RightForeArm) to exact Gothic weapon socket orientation.

    Preserves 100% of the SOMA body, elbow, and wrist positions while locking the sword blade orientation
    (ZS_RIGHTHAND) to the reference Gothic .MAN.json clip at offline export time (zero BIP01 at runtime).
    """
    ni = {n.name: i for i, n in enumerate(skel.nodes)}
    bi = {b: i for i, b in enumerate(bone_names)}
    if "RightForeArm" not in bi or "RightHand" not in bi:
        return local_quat_wxyz

    rr = json.loads(render_rigs_path.read_text(encoding="utf-8"))
    sock_entry = rr["rigs"][rig_name]["sockets"][socket_name]
    M_off = np.array(sock_entry["offset"], dtype=np.float64).reshape(4, 4).T
    R_off = M_off[:3, :3]

    ref_skel = ga.read_skeleton(ref_mdh_path)
    ref_ni = {n.name: i for i, n in enumerate(ref_skel.nodes)}
    if socket_name not in ref_ni:
        raise ValueError(f"socket '{socket_name}' not found in reference skeleton {ref_mdh_path}")
    ref_anim = ga.read_animation(ref_man_path)
    K = max(1, int(ref_anim.frame_count))
    zs_idx = ref_ni[socket_name]

    q_ref = np.zeros((K, 4), dtype=np.float64)
    for k in range(K):
        W_ref = ga.world_pose(ref_skel, ref_anim, k)
        q_ref[k] = _mat_to_asset_quat(W_ref[zs_idx, :3, :3])
    q_ref = _ensure_quat_continuity(q_ref)

    T = local_quat_wxyz.shape[0]
    out = local_quat_wxyz.copy()
    fa_b = bi["RightForeArm"]
    rh_b = bi["RightHand"]
    fa_n = ni["RightForeArm"]
    rh_n = ni["RightHand"]
    arm_n = skel.nodes[fa_n].parent

    R_rest_rh = skel.nodes[rh_n].rest[:3, :3]
    u_fa = skel.nodes[rh_n].rest[:3, 3].astype(np.float64)
    u_fa_norm = float(np.linalg.norm(u_fa))
    u_fa = u_fa / u_fa_norm if u_fa_norm > 1e-9 else np.array([1.0, 0.0, 0.0])

    # If the reference .MAN is much longer than the captured clip (e.g. a 10 s prefix of 30 s T_1HSFREE),
    # sample in real time rather than time-compressing the entire .MAN.
    fps_in = max(float(src_fps), 1e-3)
    ref_dur = K / max(float(ref_anim.fps), 1e-3)
    clip_dur = T / fps_in
    use_realtime = (ref_dur > clip_dur * 1.25) and (K > 1)

    # Precompute chain from root to RightArm for fast FK
    chain_to_arm: List[int] = []
    cur = arm_n
    while cur >= 0:
        chain_to_arm.append(cur)
        cur = skel.nodes[cur].parent
    chain_to_arm.reverse()

    for f in range(T):
        if use_realtime:
            u = min(float(K - 1), (f / fps_in) * float(ref_anim.fps))
        else:
            u = (f / max(T - 1, 1)) * max(K - 1, 0)
        k0 = min(K - 1, int(math.floor(u)))
        k1 = min(K - 1, k0 + 1)
        alpha = u - k0
        q_zs = _slerp_quat(q_ref[k0], q_ref[k1], alpha)
        R_zs_tgt = _asset_quat_to_mat(q_zs)
        R_rh_tgt = R_zs_tgt @ R_off.T

        R_arm_world = np.eye(3, dtype=np.float64)
        for nid in chain_to_arm:
            nm = skel.nodes[nid].name
            if nm in bi:
                R_loc = _asset_quat_to_mat(out[f, bi[nm]])
            else:
                R_loc = skel.nodes[nid].rest[:3, :3]
            R_arm_world = R_arm_world @ R_loc

        R_fa_loc = _asset_quat_to_mat(out[f, fa_b])
        R_fa_world = R_arm_world @ R_fa_loc
        R_rh_loc_tgt = R_fa_world.T @ R_rh_tgt
        R_delta = R_rh_loc_tgt @ R_rest_rh.T

        # Twist angle of R_delta around forearm axis u_fa (leaves wrist 3D position invariant).
        q_d = rs.mat_to_quat(R_delta)
        if q_d[0] < 0.0:
            q_d = -q_d
        twist_rad = 2.0 * math.atan2(float(np.dot(q_d[1:], u_fa)), float(q_d[0]))
        if twist_rad > math.pi:
            twist_rad -= 2.0 * math.pi
        elif twist_rad < -math.pi:
            twist_rad += 2.0 * math.pi

        R_twist = _axis_angle_mat(u_fa, forearm_twist_share * twist_rad)
        R_fa_loc_new = R_fa_loc @ R_twist
        R_fa_world_new = R_arm_world @ R_fa_loc_new
        R_rh_loc_new = R_fa_world_new.T @ R_rh_tgt

        out[f, fa_b] = _mat_to_asset_quat(R_fa_loc_new)
        out[f, rh_b] = _mat_to_asset_quat(R_rh_loc_new)

    out[:, fa_b] = _ensure_quat_continuity(out[:, fa_b])
    out[:, rh_b] = _ensure_quat_continuity(out[:, rh_b])
    return out


def match_root_xz_ref(
    bone_names: List[str],
    local_pos_cm: np.ndarray,
    ref_man_path: Path,
    ref_mdh_path: Path,
) -> np.ndarray:
    """Align Root horizontal XZ travel to the reference Gothic .MAN.json BIP01 trajectory.

    Preserves 100% of SOMA body kinematics and vertical bounce while guaranteeing exact Gothic
    combat reach and dodge spacing (e.g. T_1HJUMPB -125 cm, T_1HRUNSTRAFE +-265 cm, S_1HATTACK).
    """
    if "Root" not in bone_names:
        return local_pos_cm
    root_bi = bone_names.index("Root")
    ref_skel = ga.read_skeleton(ref_mdh_path)
    ref_anim = ga.read_animation(ref_man_path)
    K = max(1, int(ref_anim.frame_count))
    # Resolve BIP01 by name (matching Gothic HUMANS.MDH and Animation::AnimData::setupMoveTr),
    # falling back to node 0 when no BIP01 node exists.
    bip_idx = next(
        (i for i, n in enumerate(ref_skel.nodes) if n.name.strip().upper() == "BIP01"),
        0,
    )
    xz_ref = np.zeros((K, 2), dtype=np.float64)
    for k in range(K):
        W_ref = ga.world_pose(ref_skel, ref_anim, k)
        xz_ref[k, 0] = W_ref[bip_idx, 0, 3]
        xz_ref[k, 1] = W_ref[bip_idx, 2, 3]
    xz_ref -= xz_ref[0]

    T = local_pos_cm.shape[0]
    out = local_pos_cm.copy()
    src_t = np.linspace(0.0, 1.0, K)
    dst_t = np.linspace(0.0, 1.0, T)
    out[:, root_bi, 0] = np.interp(dst_t, src_t, xz_ref[:, 0])
    out[:, root_bi, 2] = np.interp(dst_t, src_t, xz_ref[:, 1])
    return out


def _load_soma_input(
    path: Path,
    src_fps: float,
    straighten_sec: float = 0.0,
    trim: Optional[Tuple[int, int]] = None,
) -> Tuple[np.ndarray, np.ndarray, List[str], Optional[np.ndarray], float]:
    """Load Kimodo somaskel77/somaskel30 .npz, GEM-X native77 dir/.npy, or 100STYLE/LAFAN1 .bvh -> (pos [T,J,3], rot [T,J,3,3], names, contacts, fps)."""
    if path.is_dir() or path.suffix.lower() == ".npy":
        return _load_gemx_soma(path, src_fps, trim=trim)
    suf = path.suffix.lower()
    if suf == ".bvh":
        bvh = bvh_mod.read_bvh(path)
        a, b = (trim[0], trim[1]) if trim is not None else (0, None)
        ni = {n: i for i, n in enumerate(bvh["names"])}
        if all(v in ni for v in bvh_mod.JOINTS.values()):
            conv = bvh_mod.convert(bvh, a=a, b=b, straighten=straighten_sec)
            pos = np.asarray(conv["posed_joints"], dtype=np.float64)
            rot = np.asarray(conv["global_rot_mats"], dtype=np.float64)
        else:
            pos, rot = _convert_lafan1_bvh(bvh, a=a, b=b, straighten_sec=straighten_sec)
        if pos.shape[0] < 2:
            raise ValueError(f"BVH trim range {a}:{b} yields fewer than 2 frames")
        bvh_fps = 1.0 / float(bvh["dt"]) if float(bvh["dt"]) > 0.0 else float(src_fps)
        return pos, rot, list(rs.SOMA30), None, bvh_fps

    d = np.load(path)
    pos = np.asarray(d["posed_joints"], dtype=np.float64)
    rot = np.asarray(d["global_rot_mats"], dtype=np.float64)
    if pos.ndim == 4:
        pos = pos[0]
    if rot.ndim == 5:
        rot = rot[0]
    if trim is not None:
        a, b = trim
        pos = pos[a:b]
        rot = rot[a:b]
        if pos.shape[0] < 2:
            raise ValueError(f"trim range {a}:{b} yields fewer than 2 frames")
    if pos.shape[1] == 77:
        soma_names = rs.soma77_names()
    elif pos.shape[1] == 30:
        soma_names = list(rs.SOMA30)
    else:
        raise ValueError(f"expected somaskel77 (77 joints) or somaskel30 (30 joints) in {path}, got {pos.shape[1]}")
    contacts = None
    if "foot_contacts" in d:
        contacts = np.asarray(d["foot_contacts"], dtype=np.float64)
        if contacts.ndim == 3:
            contacts = contacts[0]
        if trim is not None:
            contacts = contacts[trim[0]:trim[1]]
    fps = float(d["fps"]) if "fps" in d else float(src_fps)
    return pos, rot, soma_names, contacts, fps


def _mirror_soma(pos: np.ndarray, rot: np.ndarray, soma_names: List[str]) -> Tuple[np.ndarray, np.ndarray]:
    si = {n: i for i, n in enumerate(soma_names)}
    swap_pairs = [
        ("LeftEye", "RightEye"),
        ("LeftShoulder", "RightShoulder"), ("LeftArm", "RightArm"),
        ("LeftForeArm", "RightForeArm"), ("LeftHand", "RightHand"),
        ("LeftLeg", "RightLeg"), ("LeftShin", "RightShin"),
        ("LeftFoot", "RightFoot"), ("LeftToeBase", "RightToeBase"), ("LeftToeEnd", "RightToeEnd"),
    ]
    for fn in ("Thumb1", "Thumb2", "Thumb3", "ThumbEnd"):
        swap_pairs.append((f"LeftHand{fn}", f"RightHand{fn}"))
    for f in ("Index", "Middle", "Ring", "Pinky"):
        for k in ("1", "2", "3", "4", "End"):
            swap_pairs.append((f"LeftHand{f}{k}", f"RightHand{f}{k}"))

    pos = pos.copy()
    rot = rot.copy()
    pos[:, :, 0] *= -1.0
    rot = F_MIRROR_X @ rot @ F_MIRROR_X
    for ln, rn in swap_pairs:
        if ln not in si or rn not in si:
            continue
        li, ri = si[ln], si[rn]
        pos[:, [li, ri]] = pos[:, [ri, li]]
        rot[:, [li, ri]] = rot[:, [ri, li]]
    return pos, rot


def solve_soma_to_xsoma(
    rig_mdh_path: Path,
    pos: np.ndarray,
    rot: np.ndarray,
    src_fps: float,
    soma_names: Optional[List[str]] = None,
    mirror_x: bool = False,
    foot_ik: bool = True,
    root_motion: str = "keep",
) -> Tuple[ga.Skeleton, List[str], np.ndarray, np.ndarray, dict]:
    """Solve somaskel77 or somaskel30 motion directly onto HUM_RIG_SOMA.MDH without any BIP01 intermediate.

    Returns:
        skel: HUM_RIG_SOMA Skeleton
        bone_names: ordered list of exported node names ["Root", ...BONE_NAMES_65]
        local_pos_cm: [T, B, 3] local translations in Gothic LH cm
        local_quat_wxyz: [T, B, 4] local rotations in Jivat asset::Quat (conjugate w, x, y, z)
        stats: dict of quality diagnostics
    """
    skel, ni, W_bind = _load_rig(rig_mdh_path)
    if soma_names is None:
        soma_names = rs.soma77_names() if pos.shape[1] == 77 else list(rs.SOMA30)
    si = {n: i for i, n in enumerate(soma_names)}

    if mirror_x:
        pos, rot = _mirror_soma(pos, rot, soma_names)

    T = pos.shape[0]
    R_tpose = _compute_soma_tpose_bases(skel, ni, W_bind, pos[0], rot[0], soma_names)

    rig_leg = float(
        np.linalg.norm(W_bind[ni["LeftShin"], :3, 3] - W_bind[ni["LeftLeg"], :3, 3])
        + np.linalg.norm(W_bind[ni["LeftFoot"], :3, 3] - W_bind[ni["LeftShin"], :3, 3])
    )
    soma_leg = float(
        np.linalg.norm(pos[0, si["LeftShin"]] - pos[0, si["LeftLeg"]])
        + np.linalg.norm(pos[0, si["LeftFoot"]] - pos[0, si["LeftShin"]])
    )
    scale = rig_leg / max(soma_leg, 1e-4)

    bind_foot_y = float(min(W_bind[ni["LeftFoot"], 1, 3], W_bind[ni["RightFoot"], 1, 3]))
    l_ankles = np.array([F_MIRROR_X @ p * scale for p in pos[:, si["LeftFoot"]]])
    r_ankles = np.array([F_MIRROR_X @ p * scale for p in pos[:, si["RightFoot"]]])
    low_y = np.minimum(l_ankles[:, 1], r_ankles[:, 1])
    root_offset_y = bind_foot_y - float(np.percentile(low_y, 10))

    thigh_off = 0.5 * (skel.nodes[ni["LeftLeg"]].rest[:3, 3] + skel.nodes[ni["RightLeg"]].rest[:3, 3])
    hips_local_in_root = skel.nodes[ni["Hips"]].rest[:3, 3]

    nodes_zero_root = [ga.Node(n.name, n.parent, n.rest.copy()) for n in skel.nodes]
    nodes_zero_root[ni["Root"]].rest[:3, 3] = 0.0
    skel_zero_root = ga.Skeleton(nodes_zero_root, np.zeros(3))

    n_nodes = len(skel.nodes)
    W_rot = np.zeros((T, n_nodes, 3, 3), dtype=np.float64)
    root_pos = np.zeros((T, 3), dtype=np.float64)

    for t in range(T):
        # Compute FK rotations in topological order; driven SOMA joints overwrite their world orientation
        # while unmapped leaf/finger/twist nodes automatically inherit their bind relative offset.
        for i, n in enumerate(skel.nodes):
            jn = n.name
            is_finger = jn.startswith(("LeftHand", "RightHand")) and jn not in ("LeftHand", "RightHand")
            if jn in R_tpose and not is_finger:
                W_rot[t, i] = F_MIRROR_X @ rot[t, si[jn]] @ F_MIRROR_X @ R_tpose[jn]
            else:
                W_rot[t, i] = np.eye(3) if n.parent < 0 else W_rot[t, n.parent] @ n.rest[:3, :3]

        legmid = F_MIRROR_X @ (0.5 * (pos[t, si["LeftLeg"]] + pos[t, si["RightLeg"]])) * scale
        legmid[1] += root_offset_y
        hips_w = legmid - W_rot[t, ni["Hips"]] @ thigh_off
        root_pos[t] = hips_w - hips_local_in_root

        if foot_ik:
            for side, ankles in (("Left", l_ankles), ("Right", r_ankles)):
                chain = (ni[f"{side}Leg"], ni[f"{side}Shin"], ni[f"{side}Foot"])
                tgt = ankles[t] + np.array([0.0, root_offset_y, 0.0])
                rs.two_bone_ik(W_rot[t], root_pos[t], skel_zero_root, chain, tgt)

    # Normalize only horizontal XZ root travel so Root starts at (0, 0, 0) while Hips preserves
    # the solved absolute grounded pelvis height (hips_w[:, 1] = hips_local_in_root[1] + root_pos[:, 1]),
    # keeping crouched/seated start poses grounded on frame 0.
    root_origin = root_pos[0].copy()
    root_delta_xz = root_pos[:, [0, 2]] - root_origin[[0, 2]]
    hips_local_y = hips_local_in_root[1] + root_pos[:, 1]

    bone_names = ["Root"] + [b for b in BONE_NAMES_65 if b in ni]
    B = len(bone_names)
    local_pos = np.zeros((T, B, 3), dtype=np.float64)
    local_quat = np.zeros((T, B, 4), dtype=np.float64)

    for bi, bname in enumerate(bone_names):
        si_node = ni[bname]
        pi_node = skel.nodes[si_node].parent
        rest_t = skel.nodes[si_node].rest[:3, 3]
        local_pos[:, bi] = rest_t
        if bname == "Root":
            if root_motion == "keep":
                local_pos[:, bi, 0] = root_delta_xz[:, 0]
                local_pos[:, bi, 1] = 0.0
                local_pos[:, bi, 2] = root_delta_xz[:, 1]
            else:
                local_pos[:, bi] = 0.0
            local_quat[:, bi] = np.array([1.0, 0.0, 0.0, 0.0])
        else:
            if bname == "Hips":
                if root_motion == "hips":
                    local_pos[:, bi, 0] = rest_t[0] + root_delta_xz[:, 0]
                    local_pos[:, bi, 1] = hips_local_y
                    local_pos[:, bi, 2] = rest_t[2] + root_delta_xz[:, 1]
                else:
                    local_pos[:, bi, 0] = rest_t[0]
                    local_pos[:, bi, 1] = hips_local_y
                    local_pos[:, bi, 2] = rest_t[2]
            for t in range(T):
                R_loc = W_rot[t, si_node] if pi_node < 0 else W_rot[t, pi_node].T @ W_rot[t, si_node]
                local_quat[t, bi] = _mat_to_asset_quat(R_loc)

    local_quat = _ensure_quat_continuity(local_quat)

    # Diagnostics
    path_xz = float(np.linalg.norm(root_delta_xz[-1])) if T > 1 else 0.0
    max_deg = 0.0
    if T > 1:
        dots = np.clip(np.abs(np.sum(local_quat[1:] * local_quat[:-1], axis=-1)), 0.0, 1.0)
        angles = np.degrees(2.0 * np.arccos(dots))
        max_deg = float(np.max(angles))
    min_foot_y = float(np.min(low_y) + root_offset_y)
    stats = {
        "frames": T,
        "fps": float(src_fps),
        "duration_sec": (T - 1) / float(src_fps) if T > 1 else 0.0,
        "bones": B,
        "scale_cm_per_m": round(scale, 2),
        "root_path_cm": round(path_xz, 2),
        "min_ankle_y_cm": round(min_foot_y, 2),
        "max_joint_step_deg": round(max_deg, 2),
    }
    return skel, bone_names, local_pos, local_quat, stats


def parse_warp_keys(spec: str) -> List[Tuple[float, float]]:
    keys: List[Tuple[float, float]] = []
    for pair in spec.split(","):
        pair = pair.strip()
        if not pair:
            continue
        s, d = pair.split(":")
        keys.append((float(s), float(d)))
    if len(keys) < 2:
        raise ValueError("--warp requires at least 2 src:dst pairs")
    return keys


def retime_xsoma(
    local_pos: np.ndarray,
    local_quat: np.ndarray,
    src_fps: float,
    dst_fps: float,
    warp_keys: Optional[List[Tuple[float, float]]] = None,
) -> Tuple[np.ndarray, np.ndarray, float]:
    """Resample / time-warp [T, B, 3] + [T, B, 4] to dst_fps using Fritsch-Carlson monotone cubic."""
    T_src, B, _ = local_pos.shape
    if T_src <= 1:
        return local_pos.copy(), local_quat.copy(), dst_fps

    if warp_keys is not None:
        src_frames = np.array([k[0] for k in warp_keys], dtype=np.float64) * src_fps
        dst_sec = np.array([k[1] for k in warp_keys], dtype=np.float64)
        T_dst = max(2, int(round(dst_sec[-1] * dst_fps)) + 1)
        dst_sec = dst_sec * ((T_dst - 1) / dst_fps / dst_sec[-1])
        s = finish_mod.monotone_cubic(dst_sec, src_frames, np.arange(T_dst) / dst_fps).clip(0.0, T_src - 1.0)
    elif abs(dst_fps - src_fps) < 1e-4:
        return local_pos.copy(), local_quat.copy(), dst_fps
    else:
        dur = (T_src - 1) / src_fps
        T_dst = max(2, int(round(dur * dst_fps)) + 1)
        s = np.linspace(0.0, float(T_src - 1), T_dst)

    i0 = np.floor(s).astype(int).clip(0, T_src - 2)
    f = s - i0
    pos_out = local_pos[i0] * (1.0 - f)[:, None, None] + local_pos[i0 + 1] * f[:, None, None]
    quat_out = finish_mod.slerp(
        local_quat[i0],
        local_quat[i0 + 1],
        np.broadcast_to(f[:, None], (len(s), B)),
    )
    quat_out = _ensure_quat_continuity(quat_out)
    return pos_out, quat_out, dst_fps


def _quat_mul(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """Hamilton product for wxyz quaternions of shape (..., 4)."""
    aw, ax, ay, az = a[..., 0], a[..., 1], a[..., 2], a[..., 3]
    bw, bx, by, bz = b[..., 0], b[..., 1], b[..., 2], b[..., 3]
    return np.stack([
        aw * bw - ax * bx - ay * by - az * bz,
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
    ], axis=-1)


def _quat_conj(q: np.ndarray) -> np.ndarray:
    out = q.copy()
    out[..., 1:] *= -1.0
    return out


def _quat_log_vec(q: np.ndarray) -> np.ndarray:
    """Log map for unit wxyz quaternions (..., 4) -> rotation vector (axis * angle_rad) (..., 3)."""
    qn = q / np.maximum(np.linalg.norm(q, axis=-1, keepdims=True), 1e-12)
    neg = qn[..., 0] < 0.0
    qn = np.where(neg[..., None], -qn, qn)
    v = qn[..., 1:]
    vnorm = np.linalg.norm(v, axis=-1)
    angle = 2.0 * np.arctan2(vnorm, np.clip(qn[..., 0], -1.0, 1.0))
    scale = np.where(vnorm > 1e-10, angle / np.maximum(vnorm, 1e-10), 2.0)
    return v * scale[..., None]


def _quat_exp_vec(rotvec: np.ndarray) -> np.ndarray:
    """Exp map from rotation vector (..., 3) -> unit wxyz quaternion (..., 4)."""
    theta = np.linalg.norm(rotvec, axis=-1)
    half = 0.5 * theta
    s = np.where(theta > 1e-10, np.sin(half) / np.maximum(theta, 1e-10), 0.5)
    out = np.empty(rotvec.shape[:-1] + (4,), dtype=np.float64)
    out[..., 0] = np.cos(half)
    out[..., 1:] = rotvec * s[..., None]
    return out


def _seam_metrics(local_pos: np.ndarray, local_quat: np.ndarray) -> Tuple[float, float, float]:
    """Return (max_seam_angle_deg, max_seam_pos_cm, max_seam_vel_deg_per_frame) across loop wrap."""
    if local_quat.shape[0] <= 1:
        return 0.0, 0.0, 0.0
    dots = np.clip(np.abs(np.sum(local_quat[0] * local_quat[-1], axis=-1)), 0.0, 1.0)
    seam_deg = float(np.max(np.degrees(2.0 * np.arccos(dots))))
    seam_pos = float(np.max(np.linalg.norm(local_pos[-1] - local_pos[0], axis=-1)))
    if local_quat.shape[0] <= 2:
        return seam_deg, seam_pos, 0.0
    w_start = _quat_log_vec(_quat_mul(_quat_conj(local_quat[0]), local_quat[1]))
    w_end = _quat_log_vec(_quat_mul(_quat_conj(local_quat[-2]), local_quat[-1]))
    vel_diff_deg = float(np.max(np.degrees(np.linalg.norm(w_start - w_end, axis=-1))))
    return seam_deg, seam_pos, vel_diff_deg


def find_quietest_loop_window(
    local_pos: np.ndarray,
    local_quat: np.ndarray,
    fps: float,
    loop_sec: float,
) -> Tuple[int, int]:
    """Find the [start, end) frame slice of duration loop_sec with minimum pose + velocity seam."""
    T = local_quat.shape[0]
    win = max(3, int(round(loop_sec * fps)) + 1)
    if win >= T:
        return 0, T
    best_a = 0
    best_cost = float("inf")
    for a in range(0, T - win + 1):
        b = a + win - 1
        dots = np.clip(np.abs(np.sum(local_quat[a] * local_quat[b], axis=-1)), 0.0, 1.0)
        rot_cost = float(np.mean(1.0 - dots))
        pos_cost = float(np.max(np.linalg.norm(local_pos[b] - local_pos[a], axis=-1))) / 100.0
        vel_cost = 0.0
        if win >= 4:
            ws = _quat_log_vec(_quat_mul(_quat_conj(local_quat[a]), local_quat[a + 1]))
            we = _quat_log_vec(_quat_mul(_quat_conj(local_quat[b - 1]), local_quat[b]))
            vel_cost = float(np.mean(np.linalg.norm(ws - we, axis=-1)))
        cost = rot_cost + 0.1 * pos_cost + 0.25 * vel_cost
        if cost < best_cost:
            best_cost = cost
            best_a = a
    return best_a, best_a + win


def _cyclic_wrap_kink_deg(local_quat: np.ndarray) -> Tuple[float, float]:
    """Measure stationary cyclic playback wrap continuity (0 -> 1 -> ... -> N-1 -> 0).

    Returns (max_wrap_step_deg, max_wrap_vel_kink_deg_per_frame), where wrap_step is the
    rotation across the engine's cyclic wrap interval (N-1 -> 0) and wrap_vel_kink compares
    (N-1 -> 0) against both adjacent steps (N-2 -> N-1) and (0 -> 1).
    """
    N = local_quat.shape[0]
    if N <= 1:
        return 0.0, 0.0
    w_wrap = _quat_log_vec(_quat_mul(_quat_conj(local_quat[-1]), local_quat[0]))
    wrap_deg = float(np.max(np.degrees(np.linalg.norm(w_wrap, axis=-1))))
    if N <= 2:
        return wrap_deg, 0.0
    w_prev = _quat_log_vec(_quat_mul(_quat_conj(local_quat[-2]), local_quat[-1]))
    w_next = _quat_log_vec(_quat_mul(_quat_conj(local_quat[0]), local_quat[1]))
    kink_in = float(np.max(np.degrees(np.linalg.norm(w_wrap - w_prev, axis=-1))))
    kink_out = float(np.max(np.degrees(np.linalg.norm(w_next - w_wrap, axis=-1))))
    return wrap_deg, max(kink_in, kink_out)


def close_loop_seam(
    local_pos: np.ndarray,
    local_quat: np.ndarray,
    *,
    drop_duplicate_end: bool = True,
) -> Tuple[np.ndarray, np.ndarray]:
    """Close stationary idle loop seam with C0 pose equality and C1 endpoint velocity matching.

    1) Raised-cosine pose closure matches frame T-1 to frame 0 (0 deg pose seam).
    2) Symmetric Hermite boundary tangent reconciliation s(u) = u*(1-u)^p + (1-u)*u^p
       (s(0)=s(1)=0, s[1]=s[-2]) matches wrap velocities [T-2->T-1] and [0->1] smoothly
       without disturbing the interior of the clip.
    3) When `drop_duplicate_end=True` (default for stationary Jivat loops where
       `Animation::AnimData::loopFrames()` returns `numFrames`), removes the duplicate final
       keyframe `T-1` so the engine's cyclic wrap interval `(N-1 -> 0)` reproduces `[T-2 -> T-1]`
       directly with no 1-frame pause at wrap.
    """
    T, B, _ = local_pos.shape
    if T <= 2:
        return local_pos.copy(), local_quat.copy()

    pos_out = local_pos.copy()
    q_in = _ensure_quat_continuity(local_quat)
    u = np.linspace(0.0, 1.0, T)
    alpha = 0.5 * (1.0 - np.cos(np.pi * u))

    # Stage 1 (C0): Pose closure via raised-cosine ramp
    dp = pos_out[0] - pos_out[-1]
    pos_out = pos_out + alpha[:, None, None] * dp[None, :, :]

    q_start = q_in[0].copy()
    q_end = q_in[-1].copy()
    flip = np.sum(q_start * q_end, axis=-1) < 0.0
    q_start[flip] *= -1.0
    q_err = _quat_mul(_quat_conj(q_end), q_start)
    err_vec = _quat_log_vec(q_err)
    q_corr = _quat_exp_vec(alpha[:, None, None] * err_vec[None, :, :])
    q_out = _quat_mul(q_in, q_corr)
    q_out /= np.maximum(np.linalg.norm(q_out, axis=-1, keepdims=True), 1e-12)
    q_out = _ensure_quat_continuity(q_out)

    # Stage 2 (C1): Reconcile endpoint velocities across wrap boundary using symmetric boundary bump
    if T >= 4:
        p = max(2, min(6, (T - 1) // 5))
        s = u * np.power(1.0 - u, p) + (1.0 - u) * np.power(u, p)
        s_scale = float(s[1])
        if s_scale > 1e-12:
            bump = s / s_scale  # bump[0] = bump[-1] = 0, bump[1] = bump[-2] = 1
            # Position endpoint velocities: new_v0 = v0 + c, new_v1 = v1 - c -> c = -0.5 * (v0 - v1)
            v0 = pos_out[1] - pos_out[0]
            v1 = pos_out[-1] - pos_out[-2]
            pos_out = pos_out + bump[:, None, None] * (-0.5 * (v0 - v1))[None, :, :]

            # Rotation endpoint velocities (2 iterations handle non-commutative Baker-Campbell-Hausdorff terms)
            for _ in range(2):
                w0 = _quat_log_vec(_quat_mul(_quat_conj(q_out[0]), q_out[1]))
                w1 = _quat_log_vec(_quat_mul(_quat_conj(q_out[-2]), q_out[-1]))
                dw = w0 - w1
                if float(np.max(np.abs(dw))) < 1e-9:
                    break
                q_tan = _quat_exp_vec(bump[:, None, None] * (-0.5 * dw)[None, :, :])
                q_out = _quat_mul(q_out, q_tan)
                q_out /= np.maximum(np.linalg.norm(q_out, axis=-1, keepdims=True), 1e-12)
            q_out = _ensure_quat_continuity(q_out)

    if drop_duplicate_end:
        return pos_out[:-1], q_out[:-1]
    return pos_out, q_out


def filter_subtree_mask(
    skel: ga.Skeleton,
    bone_names: List[str],
    local_pos: np.ndarray,
    local_quat: np.ndarray,
    mask_root: str,
) -> Tuple[List[str], np.ndarray, np.ndarray]:
    """Keep only bones in the subtree rooted at mask_root (for upper_body / partial overlays)."""
    ni = {n.name: i for i, n in enumerate(skel.nodes)}
    if mask_root not in ni:
        raise ValueError(f"mask root bone '{mask_root}' not found in skeleton")
    root_idx = ni[mask_root]

    keep_indices: List[int] = []
    for bi, bname in enumerate(bone_names):
        cur = ni[bname]
        in_sub = False
        while cur >= 0:
            if cur == root_idx:
                in_sub = True
                break
            cur = skel.nodes[cur].parent
        if in_sub:
            keep_indices.append(bi)
    if not keep_indices:
        raise ValueError(f"no exported bones under mask root '{mask_root}'")

    names_out = [bone_names[i] for i in keep_indices]
    return names_out, local_pos[:, keep_indices], local_quat[:, keep_indices]


def _frame_timestamps(num_frames: int, fps: float) -> List[float]:
    """Build monotonic timestamps so ceil(duration * fps) + 1 == num_frames in AnimRetarget::loadLibrary."""
    if num_frames <= 1:
        return [0.0]
    times = [float(f) / fps for f in range(num_frames)]
    # Nudge the final timestamp slightly below (N-1)/fps so float32 rounding never bumps ceil() to N+1.
    times[-1] = max(times[-2] + 1e-5, (float(num_frames - 1) - 1e-3) / fps)
    return times


def _build_export_skeleton(skel: ga.Skeleton, bone_names: List[str]) -> List[dict]:
    """Build compact skeleton descriptor array in glTF meters for exported bones."""
    ni = {n.name: i for i, n in enumerate(skel.nodes)}
    export_idx = {b: i for i, b in enumerate(bone_names)}
    out: List[dict] = []
    for bname in bone_names:
        node = skel.nodes[ni[bname]]
        # Walk up parents until finding the closest exported ancestor (or -1 if root of partial mask).
        p = node.parent
        parent_export = -1
        while p >= 0:
            pname = skel.nodes[p].name
            if pname in export_idx:
                parent_export = export_idx[pname]
                break
            p = skel.nodes[p].parent
        t_m = _gothic_cm_to_gltf_m(node.rest[:3, 3])
        q_wxyz = _mat_to_asset_quat(node.rest[:3, :3])
        q_xyzw = _asset_quat_to_gltf_xyzw(q_wxyz)
        entry: dict = {
            "name": bname,
            "parent": parent_export,
            "translation": [round(float(v), 6) for v in t_m],
        }
        if abs(q_xyzw[0]) > 1e-6 or abs(q_xyzw[1]) > 1e-6 or abs(q_xyzw[2]) > 1e-6 or abs(q_xyzw[3] - 1.0) > 1e-6:
            entry["rotation"] = [round(float(v), 6) for v in q_xyzw]
        out.append(entry)
    return out


def write_xsoma_json(
    out_path: Path,
    skel: ga.Skeleton,
    clip_name: str,
    bone_names: List[str],
    local_pos_cm: np.ndarray,
    local_quat_wxyz: np.ndarray,
    fps: float,
) -> None:
    """Write AnimRetarget format-1 JSON animation library on X-SOMA bones."""
    T = local_pos_cm.shape[0]
    times = [round(t, 6) for t in _frame_timestamps(T, fps)]
    skel_desc = _build_export_skeleton(skel, bone_names)

    tracks: List[dict] = []
    for bi, bname in enumerate(bone_names):
        if bname.upper().startswith("BIP01"):
            raise ValueError(f"refusing to export BIP01 track '{bname}'")
        q_xyzw = _asset_quat_to_gltf_xyzw(local_quat_wxyz[:, bi])
        t_m = _gothic_cm_to_gltf_m(local_pos_cm[:, bi])
        track: dict = {
            "bone": bname,
            "times": times,
            "rotation": [[round(float(v), 6) for v in row] for row in q_xyzw],
        }
        # Always include translation on Root and Hips; omit constant bind translation elsewhere to keep JSON compact.
        if bname in ("Root", "Hips") or float(np.max(np.abs(t_m - t_m[0]))) > 1e-5:
            track["translation"] = [[round(float(v), 6) for v in row] for row in t_m]
        tracks.append(track)

    doc = {
        "format": 1,
        "fps": round(float(fps), 4),
        "skeleton": skel_desc,
        "clips": [{
            "name": clip_name.upper(),
            "fps": round(float(fps), 4),
            "tracks": tracks,
        }],
    }
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(doc, separators=(",", ":")), encoding="utf-8")


def write_xsoma_glb(
    out_path: Path,
    skel: ga.Skeleton,
    clip_name: str,
    bone_names: List[str],
    local_pos_cm: np.ndarray,
    local_quat_wxyz: np.ndarray,
    fps: float,
) -> None:
    """Write animation-only glTF 2.0 binary (.glb) directly consumable by AnimRetarget::loadLibrary."""
    T = local_pos_cm.shape[0]
    times_arr = np.asarray(_frame_timestamps(T, fps), dtype="<f4")
    skel_desc = _build_export_skeleton(skel, bone_names)

    children_map: Dict[int, List[int]] = {i: [] for i in range(len(skel_desc))}
    roots: List[int] = []
    for i, node in enumerate(skel_desc):
        p = int(node["parent"])
        if p < 0:
            roots.append(i)
        else:
            children_map[p].append(i)

    nodes_json: List[dict] = []
    for i, node in enumerate(skel_desc):
        if node["name"].upper().startswith("BIP01"):
            raise ValueError(f"refusing to export BIP01 node '{node['name']}'")
        n: dict = {"name": node["name"], "translation": node["translation"]}
        if "rotation" in node:
            n["rotation"] = node["rotation"]
        if children_map[i]:
            n["children"] = children_map[i]
        nodes_json.append(n)

    bin_chunks = bytearray()
    buffer_views: List[dict] = []
    accessors: List[dict] = []

    def add_accessor(arr: np.ndarray, acc_type: str, include_minmax: bool = False) -> int:
        raw = np.ascontiguousarray(arr, dtype="<f4").tobytes()
        while len(bin_chunks) % 4 != 0:
            bin_chunks.append(0)
        offset = len(bin_chunks)
        bin_chunks.extend(raw)
        bv_idx = len(buffer_views)
        buffer_views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(raw)})
        acc: dict = {
            "bufferView": bv_idx,
            "componentType": 5126,
            "count": int(arr.shape[0]),
            "type": acc_type,
        }
        if include_minmax:
            acc["min"] = [float(np.min(arr))]
            acc["max"] = [float(np.max(arr))]
        acc_idx = len(accessors)
        accessors.append(acc)
        return acc_idx

    time_acc = add_accessor(times_arr, "SCALAR", include_minmax=True)
    samplers: List[dict] = []
    channels: List[dict] = []

    for bi, bname in enumerate(bone_names):
        q_xyzw = _asset_quat_to_gltf_xyzw(local_quat_wxyz[:, bi]).astype("<f4")
        q_acc = add_accessor(q_xyzw, "VEC4")
        s_idx = len(samplers)
        samplers.append({"input": time_acc, "output": q_acc, "interpolation": "LINEAR"})
        channels.append({"sampler": s_idx, "target": {"node": bi, "path": "rotation"}})

        t_m = _gothic_cm_to_gltf_m(local_pos_cm[:, bi]).astype("<f4")
        if bname in ("Root", "Hips") or float(np.max(np.abs(t_m - t_m[0]))) > 1e-5:
            t_acc = add_accessor(t_m, "VEC3")
            ts_idx = len(samplers)
            samplers.append({"input": time_acc, "output": t_acc, "interpolation": "LINEAR"})
            channels.append({"sampler": ts_idx, "target": {"node": bi, "path": "translation"}})

    while len(bin_chunks) % 4 != 0:
        bin_chunks.append(0)

    gltf_doc = {
        "asset": {"version": "2.0", "generator": "character_tool.anim.xsoma_export"},
        "scene": 0,
        "scenes": [{"nodes": roots}],
        "nodes": nodes_json,
        "animations": [{
            "name": clip_name.upper(),
            "samplers": samplers,
            "channels": channels,
        }],
        "accessors": accessors,
        "bufferViews": buffer_views,
        "buffers": [{"byteLength": len(bin_chunks)}],
    }

    json_bytes = json.dumps(gltf_doc, separators=(",", ":")).encode("utf-8")
    while len(json_bytes) % 4 != 0:
        json_bytes += b" "

    total_len = 12 + 8 + len(json_bytes) + 8 + len(bin_chunks)
    header = struct.pack("<III", 0x46546C67, 2, total_len)
    json_hdr = struct.pack("<II", len(json_bytes), 0x4E4F534A)
    bin_hdr = struct.pack("<II", len(bin_chunks), 0x004E4942)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(header)
        f.write(json_hdr)
        f.write(json_bytes)
        f.write(bin_hdr)
        f.write(bin_chunks)


def export_clip(
    src_path: Path,
    rig_mdh_path: Path,
    out_path: Path,
    clip_name: str,
    *,
    src_fps: float = 30.0,
    dst_fps: Optional[float] = None,
    trim: Optional[Tuple[int, int]] = None,
    warp_keys: Optional[List[Tuple[float, float]]] = None,
    mirror_x: bool = False,
    foot_ik: bool = True,
    mask: str = "full_body",
    mask_root: str = "Spine1",
    root_motion: str = "keep",
    straighten_sec: float = 0.0,
    loop: bool = False,
    loop_sec: Optional[float] = None,
    yaw_deg: float = 0.0,
    grip_right_hand: bool = False,
    relax_left_hand: bool = False,
    match_weapon_ref: Optional[Path] = None,
    match_root_ref: bool = False,
    ref_mdh: Optional[Path] = None,
    render_rigs: Optional[Path] = None,
    stabilize_stance: bool = False,
) -> dict:
    pos, rot, soma_names, _contacts, detected_fps = _load_soma_input(
        src_path, src_fps, straighten_sec=straighten_sec, trim=trim,
    )
    if abs(yaw_deg) >= 1e-6:
        pos, rot = _rotate_soma_yaw(pos, rot, yaw_deg)
    if stabilize_stance:
        names_for_stab = soma_names if soma_names is not None else (
            rs.soma77_names() if pos.shape[1] == 77 else list(rs.SOMA30)
        )
        pos = stabilize_stance_feet(pos, names_for_stab)

    if mask == "upper_body":
        effective_root = "zero"
    elif loop:
        effective_root = "hips" if root_motion == "hips" else "zero"
    else:
        effective_root = root_motion
    skel, bone_names, local_pos, local_quat, stats = solve_soma_to_xsoma(
        rig_mdh_path, pos, rot, detected_fps,
        soma_names=soma_names, mirror_x=mirror_x, foot_ik=foot_ik, root_motion=effective_root,
    )
    if match_weapon_ref is not None:
        if ref_mdh is None or render_rigs is None:
            raise ValueError("--match-weapon-ref requires --ref-mdh and --render-rigs")
        local_quat = match_weapon_socket_ref(
            skel, bone_names, local_pos, local_quat,
            match_weapon_ref, ref_mdh, render_rigs,
            src_fps=detected_fps,
        )
        if match_root_ref and effective_root == "keep":
            local_pos = match_root_xz_ref(bone_names, local_pos, match_weapon_ref, ref_mdh)
            if "Root" in bone_names:
                ri = bone_names.index("Root")
                stats["root_path_cm"] = round(float(np.linalg.norm(local_pos[-1, ri, [0, 2]] - local_pos[0, ri, [0, 2]])), 2)
    if grip_right_hand:
        local_quat = apply_right_hand_grip(skel, bone_names, local_quat)
    if relax_left_hand:
        local_quat = apply_left_hand_relax(skel, bone_names, local_quat)

    is_glb = out_path.suffix.lower() == ".glb"
    target_fps = float(dst_fps) if dst_fps is not None else (30.0 if is_glb else detected_fps)
    local_pos, local_quat, final_fps = retime_xsoma(local_pos, local_quat, detected_fps, target_fps, warp_keys)

    if mask == "upper_body":
        bone_names, local_pos, local_quat = filter_subtree_mask(skel, bone_names, local_pos, local_quat, mask_root)
    elif mask != "full_body":
        raise ValueError(f"unsupported mask '{mask}' (expected full_body or upper_body)")

    seam_before_deg, _, _ = _seam_metrics(local_pos, local_quat)
    if loop:
        if loop_sec is not None:
            if loop_sec <= 0.0:
                raise ValueError(f"--loop-sec must be positive, got {loop_sec}")
            la, lb = find_quietest_loop_window(local_pos, local_quat, final_fps, loop_sec)
            local_pos = local_pos[la:lb]
            local_quat = local_quat[la:lb]
            seam_before_deg, _, _ = _seam_metrics(local_pos, local_quat)
        # Close on full T-frame curve and drop duplicate final key for stationary cyclic playback
        closed_full_pos, closed_full_q = close_loop_seam(local_pos, local_quat, drop_duplicate_end=False)
        seam_deg, seam_pos_cm, seam_vel_deg = _seam_metrics(closed_full_pos, closed_full_q)
        local_pos, local_quat = closed_full_pos[:-1], closed_full_q[:-1]
        _, cyclic_kink_deg = _cyclic_wrap_kink_deg(local_quat)
    else:
        seam_deg, seam_pos_cm, seam_vel_deg = _seam_metrics(local_pos, local_quat)
        cyclic_kink_deg = seam_vel_deg

    if is_glb:
        write_xsoma_glb(out_path, skel, clip_name, bone_names, local_pos, local_quat, final_fps)
    elif out_path.suffix.lower() == ".json":
        write_xsoma_json(out_path, skel, clip_name, bone_names, local_pos, local_quat, final_fps)
    else:
        raise ValueError(f"unsupported output extension '{out_path.suffix}' (expected .json or .glb)")

    stats.update({
        "clip": clip_name.upper(),
        "output": str(out_path),
        "frames": int(local_pos.shape[0]),
        "fps": round(final_fps, 4),
        "duration_sec": (
            round(local_pos.shape[0] / final_fps, 4)
            if loop
            else (round((local_pos.shape[0] - 1) / final_fps, 4) if local_pos.shape[0] > 1 else 0.0)
        ),
        "bones": len(bone_names),
        "mask": mask,
        "loop": bool(loop),
        "seam_before_deg": round(seam_before_deg, 2),
        "seam_max_deg": round(seam_deg, 3),
        "seam_pos_cm": round(seam_pos_cm, 3),
        "seam_vel_deg_per_frame": round(seam_vel_deg, 3),
        "cyclic_wrap_kink_deg": round(cyclic_kink_deg, 3),
    })
    return stats


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Export Kimodo SOMA (.npz) or BVH directly to native X-SOMA (.json/.glb)")
    ap.add_argument("input", type=Path, help="Input somaskel77/somaskel30 .npz or 100STYLE/LAFAN1 .bvh")
    ap.add_argument("rig", type=Path, help="Target HUM_RIG_SOMA.MDH.json")
    ap.add_argument("output", type=Path, help="Output .json (format 1) or .glb (glTF 2.0)")
    ap.add_argument("--name", required=True, help="Clip name (e.g. T_1HROLLF, T_DIALOGGESTURE_01)")
    ap.add_argument("--src-fps", type=float, default=30.0, help="Source fps when absent from .npz (default: 30)")
    ap.add_argument("--fps", type=float, default=None, help="Output fps (default: source fps for .json, 30 for .glb)")
    ap.add_argument("--trim", default=None, help="Source frame slice start:end (Python slice)")
    ap.add_argument("--warp", default=None, help="Phase time-warp keys src_s:dst_s,... (monotone cubic)")
    ap.add_argument("--mirror", action="store_true", help="Mirror left/right across X=0")
    ap.add_argument("--no-foot-ik", action="store_true", help="Disable 2-bone ankle IK")
    ap.add_argument("--mask", choices=("full_body", "upper_body"), default="full_body")
    ap.add_argument("--mask-root", default="Spine1", help="Root bone for upper_body mask (default: Spine1)")
    ap.add_argument("--root-motion", choices=("keep", "zero", "hips"), default="keep")
    ap.add_argument("--stabilize-stance", action="store_true", help="Remove monocular planted-foot XZ drift before solving onto HUM_RIG_SOMA")
    ap.add_argument("--straighten", type=float, default=0.0, help="BVH path straightening window in seconds")
    ap.add_argument("--loop", action="store_true", help="Close loop seam smoothly (zeroes root XZ and matches end to start)")
    ap.add_argument("--loop-sec", type=float, default=None, help="With --loop, auto-pick quietest-seam window of this duration (s)")
    ap.add_argument("--yaw-deg", type=float, default=0.0, help="Global Y rotation (deg) before solving onto HUM_RIG_SOMA (e.g. fixed-camera GEM-X azimuth)")
    ap.add_argument("--grip-right-hand", action="store_true", help="Close right-hand fingers into a 1H sword grip on HUM_RIG_SOMA")
    ap.add_argument("--relax-left-hand", action="store_true", help="Curl left-hand fingers into a natural combat semi-fist on HUM_RIG_SOMA")
    ap.add_argument("--match-weapon-ref", type=Path, default=None, help="Reference Gothic .MAN.json to match ZS_RIGHTHAND blade orientation on RightHand/RightForeArm")
    ap.add_argument("--match-root-ref", action="store_true", help="With --match-weapon-ref, also match Root horizontal XZ travel to the reference .MAN.json")
    ap.add_argument("--ref-mdh", type=Path, default=None, help="Reference Gothic HUMANS.MDH.json for --match-weapon-ref")
    ap.add_argument("--render-rigs", type=Path, default=None, help="render-rigs.json containing HUM_RIG_SOMA ZS_RIGHTHAND socket offset")
    args = ap.parse_args(argv)

    trim = None
    if args.trim:
        a_s, b_s = args.trim.split(":")
        trim = (int(a_s), int(b_s))
    warp = parse_warp_keys(args.warp) if args.warp else None

    if args.output.suffix.lower() == ".glb" and args.fps is not None and abs(args.fps - 30.0) > 1e-3:
        print(
            f"warning: AnimRetarget::loadLibrary bakes .glb at 30 fps; use .json for native {args.fps} fps",
            file=sys.stderr,
        )

    stats = export_clip(
        args.input,
        args.rig,
        args.output,
        args.name,
        src_fps=args.src_fps,
        dst_fps=args.fps,
        trim=trim,
        warp_keys=warp,
        mirror_x=args.mirror,
        foot_ik=not args.no_foot_ik,
        mask=args.mask,
        mask_root=args.mask_root,
        root_motion=args.root_motion,
        straighten_sec=args.straighten,
        loop=args.loop,
        loop_sec=args.loop_sec,
        yaw_deg=args.yaw_deg,
        grip_right_hand=args.grip_right_hand,
        relax_left_hand=args.relax_left_hand,
        match_weapon_ref=args.match_weapon_ref,
        match_root_ref=args.match_root_ref,
        ref_mdh=args.ref_mdh,
        render_rigs=args.render_rigs,
        stabilize_stance=args.stabilize_stance,
    )
    print(json.dumps(stats, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
