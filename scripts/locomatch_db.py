#!/usr/bin/env python3
"""Build, synthesize fixtures for, and inspect X-SOMA `locomatch.v1` Motion Matching DBs.

Binary format: `SmallNet::TensorFile` (`SNET0001` single-line JSON header + contiguous IEEE-754 float32
tensors) with `format = "locomatch.v1"` and `meta_magic = 0x4C4D5431` ("LMT1").

Joint quaternion convention:
  `joint_quats` stores unit quaternions `(w, x, y, z)` in OpenGothic `asset::Quat` convention
  (the conjugate of the usual column-vector local rotation so `AnimMath::mkMatrix(sample)` yields
  the exact parent-to-child transform matrix in column-major `Tempest::Matrix4x4`).

Subcommands:
  fixture <out_path>
      Generate a deterministic offline 65-joint X-SOMA `locomatch.v1` DB for CTest without external data.

  build [--out <path>] [--kimodo <dir>] [--bvh <dir>] ...
      Build a real 65-joint X-SOMA `locomatch.parkourclips` from Kimodo `somaskel77` `.npz` clips,
      retargeted `HUMANS*.MAN.json` clips (idle, starts, stops, turns, strafes, recover), and
      optional LAFAN1 / 100STYLE `.bvh` files.

  inspect <path>
      Validate tensor shapes, quaternion norms, finiteness, AABB bounds, and clip flag coverage.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import sys
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Tuple

import numpy as np

REPO_ROOT = Path(__file__).resolve().parents[1]
CHAR_TOOL_SRC = REPO_ROOT / "character-tool" / "src"
if str(CHAR_TOOL_SRC) not in sys.path:
    sys.path.insert(0, str(CHAR_TOOL_SRC))

from character_tool.anim import bvh_to_soma as bvh_mod
from character_tool.anim import gothic_anim as ga
from character_tool.anim import retarget_soma as rs

FORMAT_LOCOMATCH = "locomatch.v1"
META_MAGIC = 0x4C4D5431  # "LMT1"
TARGET_FPS = 60.0
FEAT_DIM = 27
BLOCK_SIZE = 16

FLAG_LOOP = 1 << 0
FLAG_IDLE = 1 << 1
FLAG_WALK = 1 << 2
FLAG_RUN = 1 << 3
FLAG_TURN = 1 << 4
FLAG_STOP = 1 << 5
FLAG_STRAFE = 1 << 6
FLAG_RECOVER = 1 << 7
FLAG_TRAVERSAL = 1 << 8

FLAG_NAMES = [
    ("Loop", FLAG_LOOP),
    ("Idle", FLAG_IDLE),
    ("Walk", FLAG_WALK),
    ("Run", FLAG_RUN),
    ("Turn", FLAG_TURN),
    ("Stop", FLAG_STOP),
    ("Strafe", FLAG_STRAFE),
    ("Recover", FLAG_RECOVER),
    ("Traversal", FLAG_TRAVERSAL),
]

# Exact 65 articulated X-SOMA joints matching HUM_RIG_SOMA.MDH.json (and somaskel77).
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
assert len(BONE_NAMES_65) == 65

# Canonical Left/Right arm T-pose frames in HUM_RIG_SOMA LH Y-up space (verified <= 0.31 deg elbow plane error).
R_CANON_LEFT_ARM = np.column_stack([[1.0, 0.0, 0.0], [0.0, 0.0, 1.0], [0.0, -1.0, 0.0]])
R_CANON_RIGHT_ARM = np.column_stack([[1.0, 0.0, 0.0], [0.0, 0.0, -1.0], [0.0, 1.0, 0.0]])

F_MIRROR_X = np.diag([-1.0, 1.0, 1.0])


def _wrap_pi(a: float) -> float:
    return (a + math.pi) % (2.0 * math.pi) - math.pi


def _yaw_matrix_y(yaw_rad: float) -> np.ndarray:
    """LH Y-up rotation around +Y turning +Z forward toward +X right by +yaw_rad."""
    c, s = math.cos(yaw_rad), math.sin(yaw_rad)
    return np.array([
        [c, 0.0, s],
        [0.0, 1.0, 0.0],
        [-s, 0.0, c],
    ], dtype=np.float64)


def _to_actor_xz(vx: np.ndarray, vz: np.ndarray, yaw: np.ndarray) -> Tuple[np.ndarray, np.ndarray]:
    """Rotate world XZ delta into actor-local XZ (+X=right, +Z=forward)."""
    c = np.cos(yaw)
    s = np.sin(yaw)
    lx = c * vx - s * vz
    lz = s * vx + c * vz
    return lx, lz


def _mat_to_asset_quat(R_col: np.ndarray) -> np.ndarray:
    """Convert column-vector 3x3 rotation matrix to OpenGothic asset::Quat (conjugate w, x, y, z)."""
    q = rs.mat_to_quat(R_col.T)
    if q[0] < 0.0:
        q = -q
    return q.astype(np.float64)


def _quat_slerp_seq(q0: np.ndarray, q1: np.ndarray, u: float) -> np.ndarray:
    """Vectorized spherical lerp for [J, 4] quaternions."""
    out = np.empty_like(q0)
    for j in range(q0.shape[0]):
        out[j] = rs.slerp(q0[j], q1[j], u)
    return out


def _ensure_quat_continuity(q_seq: np.ndarray) -> np.ndarray:
    """Flip sign along time axis so adjacent frames stay in same quaternion hemisphere."""
    q = q_seq.copy()
    for t in range(1, q.shape[0]):
        dots = np.sum(q[t] * q[t - 1], axis=-1)
        flip = dots < 0.0
        q[t, flip] *= -1.0
    return q


def _write_tensor_file(
    path: Path,
    metadata: Dict[str, object],
    tensors: Sequence[Tuple[str, np.ndarray]],
) -> str:
    path.parent.mkdir(parents=True, exist_ok=True)
    entries = []
    chunks: List[bytes] = []
    offset = 0
    for name, arr in tensors:
        a = np.ascontiguousarray(arr, dtype="<f4")
        if not np.all(np.isfinite(a)):
            raise ValueError(f"non-finite values in tensor {name}")
        raw = a.tobytes()
        entries.append({
            "name": name,
            "dtype": "float32",
            "shape": [int(d) for d in a.shape],
            "offset": offset,
            "nbytes": len(raw),
        })
        chunks.append(raw)
        offset += len(raw)

    payload = b"".join(chunks)
    digest = hashlib.sha256(payload).hexdigest()
    header = dict(metadata)
    header.update({
        "byte_order": "little",
        "offset_origin": "first byte after JSON header newline",
        "data_nbytes": len(payload),
        "payload_sha256": digest,
        "tensors": entries,
    })
    header_bytes = (json.dumps(header, separators=(",", ":"), sort_keys=False) + "\n").encode("utf-8")
    with open(path, "wb") as f:
        f.write(header_bytes)
        f.write(payload)
    return digest


def _compute_clip_features(
    root_xz: np.ndarray,      # [T, 2] world XZ (cm)
    root_yaw: np.ndarray,     # [T] unwrapped yaw rad (0 -> +Z forward, +yaw -> +X right)
    hips_world: np.ndarray,   # [T, 3] world pelvis pos (cm)
    lfoot_world: np.ndarray,  # [T, 3] world LeftFoot pos (cm)
    rfoot_world: np.ndarray,  # [T, 3] world RightFoot pos (cm)
    fps: float,
    is_loop: bool,
) -> Tuple[np.ndarray, np.ndarray]:
    """Compute root_delta [T, 4] and raw features [T, 27] for a single clip."""
    T = root_xz.shape[0]
    dt = 1.0 / fps

    # Root delta (frame t -> t+1 in frame t's actor-local frame)
    rd = np.zeros((T, 4), dtype=np.float32)
    if T >= 2:
        dx_w = root_xz[1:, 0] - root_xz[:-1, 0]
        dz_w = root_xz[1:, 1] - root_xz[:-1, 1]
        dyaw = np.array([_wrap_pi(float(root_yaw[t + 1] - root_yaw[t])) for t in range(T - 1)], dtype=np.float64)
        lx, lz = _to_actor_xz(dx_w, dz_w, root_yaw[:-1])
        rd[:-1, 0] = lx
        rd[:-1, 1] = 0.0
        rd[:-1, 2] = lz
        rd[:-1, 3] = dyaw
        rd[-1] = rd[-2]

    # Precompute loop total displacement for wrapping future trajectory on looping clips
    loop_disp_local = np.zeros(2, dtype=np.float64)
    loop_dyaw = 0.0
    if is_loop and T >= 2:
        # Total cycle advance including wrap step (approximated by rd[-1])
        total_dx_w = (root_xz[-1, 0] - root_xz[0, 0]) + math.cos(root_yaw[-1]) * rd[-1, 0] + math.sin(root_yaw[-1]) * rd[-1, 2]
        total_dz_w = (root_xz[-1, 1] - root_xz[0, 1]) - math.sin(root_yaw[-1]) * rd[-1, 0] + math.cos(root_yaw[-1]) * rd[-1, 2]
        # Express total displacement in frame-0 frame:
        c0, s0 = math.cos(root_yaw[0]), math.sin(root_yaw[0])
        loop_disp_local[0] = c0 * total_dx_w - s0 * total_dz_w
        loop_disp_local[1] = s0 * total_dx_w + c0 * total_dz_w
        loop_dyaw = _wrap_pi(float(root_yaw[-1] - root_yaw[0] + rd[-1, 3]))

    def sample_future_world(t: int, offset_frames: int) -> Tuple[float, float, float]:
        if is_loop and T >= 2:
            k_tot = t + offset_frames
            cycles = k_tot // T
            idx = k_tot % T
            # Accumulate cycle offsets in frame 0 orientation
            if cycles == 0:
                return float(root_xz[idx, 0]), float(root_xz[idx, 1]), float(root_yaw[idx])
            # Rotate loop_disp_local by yaw[0] + c * loop_dyaw
            px, pz = float(root_xz[idx, 0]), float(root_xz[idx, 1])
            pyaw = float(root_yaw[idx])
            for c_i in range(cycles):
                ang = float(root_yaw[0]) + c_i * loop_dyaw
                ca, sa = math.cos(ang), math.sin(ang)
                px += ca * loop_disp_local[0] + sa * loop_disp_local[1]
                pz += -sa * loop_disp_local[0] + ca * loop_disp_local[1]
                pyaw += loop_dyaw
            return px, pz, pyaw
        else:
            if t + offset_frames < T:
                idx = t + offset_frames
                return float(root_xz[idx, 0]), float(root_xz[idx, 1]), float(root_yaw[idx])
            extra = (t + offset_frames) - (T - 1)
            # Linear extrapolation using terminal local velocity (clamped if stop/recover)
            vx_end = float(root_xz[-1, 0] - root_xz[max(0, T - 4), 0]) / max(1, min(3, T - 1))
            vz_end = float(root_xz[-1, 1] - root_xz[max(0, T - 4), 1]) / max(1, min(3, T - 1))
            dy_end = float(root_yaw[-1] - root_yaw[max(0, T - 4)]) / max(1, min(3, T - 1))
            return (
                float(root_xz[-1, 0]) + vx_end * extra,
                float(root_xz[-1, 1]) + vz_end * extra,
                float(root_yaw[-1]) + dy_end * extra,
            )

    # Central-difference world velocities for pelvis & feet
    def central_vel(arr: np.ndarray) -> np.ndarray:
        v = np.zeros_like(arr, dtype=np.float64)
        if T >= 3:
            v[1:-1] = (arr[2:] - arr[:-2]) / (2.0 * dt)
            v[0] = (arr[1] - arr[0]) / dt
            v[-1] = (arr[-1] - arr[-2]) / dt
        elif T == 2:
            v[0] = v[1] = (arr[1] - arr[0]) / dt
        return v

    lfoot_vel_w = central_vel(lfoot_world)
    rfoot_vel_w = central_vel(rfoot_world)

    off_12 = max(1, int(round(0.20 * fps)))
    off_24 = max(2, int(round(0.40 * fps)))
    off_36 = max(3, int(round(0.60 * fps)))

    feats = np.zeros((T, FEAT_DIM), dtype=np.float32)
    for t in range(T):
        yaw_t = float(root_yaw[t])
        ct, st = math.cos(yaw_t), math.sin(yaw_t)

        def to_loc_xz(dx: float, dz: float) -> Tuple[float, float]:
            return ct * dx - st * dz, st * dx + ct * dz

        # [0..5] Future root pos (x, z) at +0.2, +0.4, +0.6s
        # [6..11] Future root dir (fx, fz) at +0.2, +0.4, +0.6s
        for k, off in enumerate((off_12, off_24, off_36)):
            fx, fz, fyaw = sample_future_world(t, off)
            lx, lz = to_loc_xz(fx - float(root_xz[t, 0]), fz - float(root_xz[t, 1]))
            dy = _wrap_pi(fyaw - yaw_t)
            feats[t, k * 2 + 0] = lx
            feats[t, k * 2 + 1] = lz
            feats[t, 6 + k * 2 + 0] = math.sin(dy)
            feats[t, 6 + k * 2 + 1] = math.cos(dy)

        # [12..14] Current pelvis vel (vx, vz, yawRate)
        feats[t, 12] = float(rd[t, 0]) * fps
        feats[t, 13] = float(rd[t, 2]) * fps
        feats[t, 14] = float(rd[t, 3]) * fps

        # [15..20] L/R foot pos relative to pelvis in actor frame
        lrel = lfoot_world[t] - hips_world[t]
        rrel = rfoot_world[t] - hips_world[t]
        lpx, lpz = to_loc_xz(float(lrel[0]), float(lrel[2]))
        rpx, rpz = to_loc_xz(float(rrel[0]), float(rrel[2]))
        feats[t, 15:18] = [lpx, float(lrel[1]), lpz]
        feats[t, 18:21] = [rpx, float(rrel[1]), rpz]

        # [21..26] L/R foot vel in actor frame
        lvx, lvz = to_loc_xz(float(lfoot_vel_w[t, 0]), float(lfoot_vel_w[t, 2]))
        rvx, rvz = to_loc_xz(float(rfoot_vel_w[t, 0]), float(rfoot_vel_w[t, 2]))
        feats[t, 21:24] = [lvx, float(lfoot_vel_w[t, 1]), lvz]
        feats[t, 24:27] = [rvx, float(rfoot_vel_w[t, 1]), rvz]

    return rd, feats


def _finalize_and_write_db(
    out_path: Path,
    bone_names: List[str],
    clip_records: List[dict],
) -> Dict[str, object]:
    """Assemble concatenated clip records, compute Z-score & 16-frame AABBs, and write locomatch.v1."""
    if not clip_records:
        raise RuntimeError("No clips to write to locomatch.v1")

    clip_names: List[str] = []
    clip_ranges = []
    clip_flags = []
    rd_list = []
    hips_list = []
    quats_list = []
    contacts_list = []
    feats_list = []

    cursor = 0
    for rec in clip_records:
        T = int(rec["hips_local_pos"].shape[0])
        clip_names.append(rec["name"])
        clip_ranges.append([float(cursor), float(T)])
        clip_flags.append(float(rec["flags"]))
        rd_list.append(rec["root_delta"].astype(np.float32))
        hips_list.append(rec["hips_local_pos"].astype(np.float32))
        q = _ensure_quat_continuity(rec["joint_quats"]).astype(np.float32)
        norms = np.linalg.norm(q, axis=-1, keepdims=True)
        q = q / np.maximum(norms, 1e-8)
        quats_list.append(q)
        contacts_list.append(rec["foot_contacts"].astype(np.float32))
        feats_list.append(rec["features"].astype(np.float32))
        cursor += T

    N = cursor
    J = len(bone_names)
    C = len(clip_names)
    B = (N + BLOCK_SIZE - 1) // BLOCK_SIZE

    rd_all = np.concatenate(rd_list, axis=0)
    hips_all = np.concatenate(hips_list, axis=0)
    quats_all = np.concatenate(quats_list, axis=0)
    contacts_all = np.concatenate(contacts_list, axis=0)
    feats_raw = np.concatenate(feats_list, axis=0)

    feat_mean = feats_raw.mean(axis=0).astype(np.float32)
    feat_std = np.maximum(feats_raw.std(axis=0), 1e-2).astype(np.float32)
    feats_norm = ((feats_raw - feat_mean[None, :]) / feat_std[None, :]).astype(np.float32)

    block_min = np.zeros((B, FEAT_DIM), dtype=np.float32)
    block_max = np.zeros((B, FEAT_DIM), dtype=np.float32)
    for b in range(B):
        f0 = b * BLOCK_SIZE
        f1 = min(N, f0 + BLOCK_SIZE)
        block_min[b] = feats_norm[f0:f1].min(axis=0)
        block_max[b] = feats_norm[f0:f1].max(axis=0)

    meta_fps = np.array([TARGET_FPS], dtype=np.float32)
    clip_ranges_arr = np.array(clip_ranges, dtype=np.float32)
    clip_flags_arr = np.array(clip_flags, dtype=np.float32)

    digest = _write_tensor_file(
        out_path,
        metadata={
            "format": FORMAT_LOCOMATCH,
            "meta_magic": META_MAGIC,
            "fps": TARGET_FPS,
            "num_clips": C,
            "num_frames": N,
            "num_joints": J,
            "block_size": BLOCK_SIZE,
            "bone_names": bone_names,
            "clip_names": clip_names,
        },
        tensors=[
            ("meta_fps", meta_fps),
            ("clip_ranges", clip_ranges_arr),
            ("clip_flags", clip_flags_arr),
            ("root_delta", rd_all),
            ("hips_local_pos", hips_all),
            ("joint_quats", quats_all),
            ("foot_contacts", contacts_all),
            ("features", feats_norm),
            ("feat_mean", feat_mean),
            ("feat_std", feat_std),
            ("block_min", block_min),
            ("block_max", block_max),
        ],
    )
    return {"clips": C, "frames": N, "joints": J, "blocks": B, "sha256": digest}


# ---------------------------------------------------------------------------
# X-SOMA Rig Model & Solvers (Kimodo somaskel77, HUMANS*.MAN, LAFAN1 BVH)
# ---------------------------------------------------------------------------

class XSomaRigInfo:
    def __init__(self, soma_mdh_path: Path):
        self.skel = ga.read_skeleton(soma_mdh_path)
        self.ni = {n.name: i for i, n in enumerate(self.skel.nodes)}
        self.W_bind = ga.world_pose(self.skel, None, 0)
        self.root_bind_pos = self.W_bind[self.ni["Root"], :3, 3].copy()
        self.bind_foot_y = float(min(
            self.W_bind[self.ni["LeftFoot"], 1, 3],
            self.W_bind[self.ni["RightFoot"], 1, 3],
        ))
        self.bind_toe_y = float(min(
            self.W_bind[self.ni["LeftToeBase"], 1, 3],
            self.W_bind[self.ni["RightToeBase"], 1, 3],
        ))
        self.leg_length = float(
            np.linalg.norm(self.W_bind[self.ni["LeftShin"], :3, 3] - self.W_bind[self.ni["LeftLeg"], :3, 3])
            + np.linalg.norm(self.W_bind[self.ni["LeftFoot"], :3, 3] - self.W_bind[self.ni["LeftShin"], :3, 3])
        )
        self.j_idx = [self.ni[n] for n in BONE_NAMES_65]
        self.j_parent_in_skel = [self.skel.nodes[idx].parent for idx in self.j_idx]

    def extract_local_quats(self, W_rot_110: np.ndarray) -> np.ndarray:
        """From [T, 110, 3, 3] world rotations, extract [T, 65, 4] asset::Quat local rotations."""
        T = W_rot_110.shape[0]
        out = np.zeros((T, len(BONE_NAMES_65), 4), dtype=np.float64)
        for j, (si, pi) in enumerate(zip(self.j_idx, self.j_parent_in_skel)):
            for t in range(T):
                if pi < 0:
                    R_loc = W_rot_110[t, si]
                else:
                    R_loc = W_rot_110[t, pi].T @ W_rot_110[t, si]
                out[t, j] = _mat_to_asset_quat(R_loc)
        return out


def _compute_soma77_tpose_bases(rig: XSomaRigInfo, pos0: np.ndarray, rot0: np.ndarray, s77_names: List[str]) -> Dict[str, np.ndarray]:
    """Compute canonical T-pose world orientation R_tpose[j] for every somaskel77 joint on HUM_RIG_SOMA."""
    si = {n: i for i, n in enumerate(s77_names)}
    ni = rig.ni
    W = rig.W_bind
    par77 = {}
    for n in s77_names:
        p = rig.skel.nodes[ni[n]].parent
        pn = rig.skel.nodes[p].name if p >= 0 else None
        par77[n] = None if pn == "Root" else pn

    off = {
        n: (rot0[si[par77[n]]].T @ (pos0[si[n]] - pos0[si[par77[n]]]) if par77[n] else np.zeros(3))
        for n in s77_names
    }
    child_pref = {
        "Spine1": "Spine2", "Spine2": "Chest", "Chest": "Neck1", "Neck1": "Head",
        "LeftShoulder": "LeftArm", "RightShoulder": "RightArm",
        "LeftLeg": "LeftShin", "LeftShin": "LeftFoot", "LeftFoot": "LeftToeBase", "LeftToeBase": "LeftToeEnd",
        "RightLeg": "RightShin", "RightShin": "RightFoot", "RightFoot": "RightToeBase", "RightToeBase": "RightToeEnd",
    }

    R_tpose: Dict[str, np.ndarray] = {}
    for n in s77_names:
        r = W[ni[n], :3, :3].copy()
        if n in ("LeftArm", "LeftForeArm", "LeftHand"):
            r = R_CANON_LEFT_ARM.copy()
        elif n in ("RightArm", "RightForeArm", "RightHand"):
            r = R_CANON_RIGHT_ARM.copy()
        elif n.startswith("LeftHand"):
            r = R_CANON_LEFT_ARM @ W[ni["LeftHand"], :3, :3].T @ W[ni[n], :3, :3]
        elif n.startswith("RightHand"):
            r = R_CANON_RIGHT_ARM @ W[ni["RightHand"], :3, :3].T @ W[ni[n], :3, :3]
        elif n in child_pref:
            c = child_pref[n]
            v_bind = W[ni[c], :3, 3] - W[ni[n], :3, 3]
            v_tpose = F_MIRROR_X @ off[c]
            if np.linalg.norm(v_bind) > 1e-6 and np.linalg.norm(v_tpose) > 1e-6:
                r = rs.shortest_arc(v_bind, v_tpose) @ r
        R_tpose[n] = r
    return R_tpose


def _convert_soma77_sequence(
    rig: XSomaRigInfo,
    pos: np.ndarray,           # [T_src, 77, 3] m (RH Y-up)
    rot: np.ndarray,           # [T_src, 77, 3, 3] global rot mats (RH Y-up)
    contacts_raw: Optional[np.ndarray],  # [T_src, 6] or [T_src, 4] or None
    s77_names: List[str],
    src_fps: float,
    clip_name: str,
    flags: int,
    mirror_x: bool = False,
    add_yaw_rad: float = 0.0,
    fixed_heading: bool = False,
) -> dict:
    """Convert a somaskel77 motion sequence into a 60 fps HUM_RIG_SOMA locomatch.v1 clip record."""
    si = {n: i for i, n in enumerate(s77_names)}
    ni = rig.ni
    T_src = pos.shape[0]
    pos = pos.astype(np.float64).copy()
    rot = rot.astype(np.float64).copy()

    if mirror_x:
        # Mirror across X=0 in RH SOMA coordinates before F_MIRROR_X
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

        pos[:, :, 0] *= -1.0
        rot = F_MIRROR_X @ rot @ F_MIRROR_X
        for ln, rn in swap_pairs:
            li, ri_idx = si[ln], si[rn]
            pos[:, [li, ri_idx]] = pos[:, [ri_idx, li]]
            rot[:, [li, ri_idx]] = rot[:, [ri_idx, li]]
        if contacts_raw is not None:
            contacts_raw = contacts_raw.copy()
            if contacts_raw.shape[1] == 6:
                contacts_raw = contacts_raw[:, [3, 4, 5, 0, 1, 2]]
            elif contacts_raw.shape[1] == 4:
                contacts_raw = contacts_raw[:, [2, 3, 0, 1]]

    R_tpose = _compute_soma77_tpose_bases(rig, pos[0], rot[0], s77_names)

    # Scale from Kimodo meters to HUM_RIG_SOMA cm using leg length ratio
    soma_leg = float(
        np.linalg.norm(pos[0, si["LeftShin"]] - pos[0, si["LeftLeg"]])
        + np.linalg.norm(pos[0, si["LeftFoot"]] - pos[0, si["LeftShin"]])
    )
    scale = rig.leg_length / max(soma_leg, 1e-4)

    # First pass at source fps: solve HUM_RIG_SOMA world transforms + leg 2-bone IK + grounding
    n_nodes = len(rig.skel.nodes)
    W_rot_src = np.zeros((T_src, n_nodes, 3, 3), dtype=np.float64)
    root_pos_src = np.zeros((T_src, 3), dtype=np.float64)

    thigh_off = 0.5 * (
        rig.skel.nodes[ni["LeftLeg"]].rest[:3, 3]
        + rig.skel.nodes[ni["RightLeg"]].rest[:3, 3]
    )
    hips_local_in_root = rig.skel.nodes[ni["Hips"]].rest[:3, 3]

    # Ankles in Gothic LH cm
    l_ankles = np.array([F_MIRROR_X @ p * scale for p in pos[:, si["LeftFoot"]]])
    r_ankles = np.array([F_MIRROR_X @ p * scale for p in pos[:, si["RightFoot"]]])
    low_y = np.minimum(l_ankles[:, 1], r_ankles[:, 1])
    root_offset_y = rig.bind_foot_y - float(np.percentile(low_y, 10))

    # Grounded ankle targets with toe-roll lock
    l_heel, l_toe = rs.toe_contacts(contacts_raw, "L", T_src)
    r_heel, r_toe = rs.toe_contacts(contacts_raw, "R", T_src)

    # Build a synthetic Skeleton wrapper with Root=(0,0,0) for rs.two_bone_ik
    nodes_zero_root = [ga.Node(n.name, n.parent, n.rest.copy()) for n in rig.skel.nodes]
    nodes_zero_root[ni["Root"]].rest[:3, 3] = 0.0
    skel_zero_root = ga.Skeleton(nodes_zero_root, np.zeros(3))

    for t in range(T_src):
        # Start with bind pose rotations for non-77 nodes (Root, twists)
        for i, n in enumerate(rig.skel.nodes):
            W_rot_src[t, i] = np.eye(3) if n.parent < 0 else W_rot_src[t, n.parent] @ n.rest[:3, :3]
        for jn in s77_names:
            idx = ni[jn]
            if jn.startswith(("LeftHand", "RightHand")) and jn not in ("LeftHand", "RightHand"):
                # Keep natural HUM_RIG_SOMA relaxed fingers riding the solved Hand orientation
                p = rig.skel.nodes[idx].parent
                W_rot_src[t, idx] = W_rot_src[t, p] @ rig.skel.nodes[idx].rest[:3, :3]
            else:
                W_rot_src[t, idx] = F_MIRROR_X @ rot[t, si[jn]] @ F_MIRROR_X @ R_tpose[jn]

        # Place Hips so leg-midpoint matches scaled SOMA leg midpoint + root_offset_y
        legmid = F_MIRROR_X @ (0.5 * (pos[t, si["LeftLeg"]] + pos[t, si["RightLeg"]])) * scale
        legmid[1] += root_offset_y
        hips_w = legmid - W_rot_src[t, ni["Hips"]] @ thigh_off
        root_pos_src[t] = hips_w - hips_local_in_root

        # Two-bone leg IK onto grounded ankles
        for side, ankles, heel_f, toe_f in (
            ("Left", l_ankles, l_heel, l_toe),
            ("Right", r_ankles, r_heel, r_toe),
        ):
            chain = (ni[f"{side}Leg"], ni[f"{side}Shin"], ni[f"{side}Foot"])
            tgt = ankles[t] + np.array([0.0, root_offset_y, 0.0])
            rs.two_bone_ik(W_rot_src[t], root_pos_src[t], skel_zero_root, chain, tgt)

        # Keep ToeBase/ToeEnd children aligned after Foot
        for side in ("Left", "Right"):
            f_i = ni[f"{side}Foot"]
            tb_i = ni[f"{side}ToeBase"]
            te_i = ni[f"{side}ToeEnd"]
            # ToeBase & ToeEnd already have world rotations from R_tpose; update only if needed
            _ = (f_i, tb_i, te_i)

    # Apply optional smooth yaw rotation (for 90/180 deg turning clips!)
    if abs(add_yaw_rad) > 1e-6 and T_src >= 2:
        p0 = root_pos_src[0].copy()
        for t in range(T_src):
            u = t / (T_src - 1)
            ang = add_yaw_rad * u
            Ry = _yaw_matrix_y(ang)
            W_rot_src[t] = Ry @ W_rot_src[t]
            rel = root_pos_src[t] - p0
            # Note: since we want the clip to turn around its current path, rotate step deltas!
            _ = rel
        # Re-integrate rotated step deltas
        new_root = np.zeros_like(root_pos_src)
        new_root[0] = root_pos_src[0]
        for t in range(1, T_src):
            ang = add_yaw_rad * (t / (T_src - 1))
            Ry = _yaw_matrix_y(ang)
            step = root_pos_src[t] - root_pos_src[t - 1]
            new_root[t] = new_root[t - 1] + Ry @ step
        root_pos_src = new_root

    # Extract Hips world position & Foot world positions at source fps
    hips_w_src = root_pos_src + hips_local_in_root[None, :]
    lfoot_w_src = np.zeros((T_src, 3), dtype=np.float64)
    rfoot_w_src = np.zeros((T_src, 3), dtype=np.float64)
    ltoe_w_src = np.zeros((T_src, 3), dtype=np.float64)
    rtoe_w_src = np.zeros((T_src, 3), dtype=np.float64)
    for t in range(T_src):
        P_t = rs.world_positions(skel_zero_root, W_rot_src[t], root_pos_src[t])
        hips_w_src[t] = P_t[ni["Hips"]]
        lfoot_w_src[t] = P_t[ni["LeftFoot"]]
        rfoot_w_src[t] = P_t[ni["RightFoot"]]
        ltoe_w_src[t] = P_t[ni["LeftToeBase"]]
        rtoe_w_src[t] = P_t[ni["RightToeBase"]]

    # Actor heading yaw from Hips local +Y axis (which points +Z forward in HUM_RIG_SOMA).
    # Traversal / roll maneuvers keep the initial approach heading so 360 deg pitch rolls never flip yaw.
    hips_fwd = W_rot_src[:, ni["Hips"], :, 1]
    if fixed_heading:
        yaw0 = float(np.arctan2(hips_fwd[0, 0], hips_fwd[0, 2]))
        yaw_src = np.full(T_src, yaw0, dtype=np.float64)
    else:
        yaw_src = np.unwrap(np.arctan2(hips_fwd[:, 0], hips_fwd[:, 2]))

    # Actor-local Hips pos & actor-local joint quaternions at source fps
    # Make Hips world XZ the actor root XZ:
    root_xz_src = hips_w_src[:, [0, 2]].copy()
    # Local Hips position in actor frame (centered at actor XZ, relative to Root bind pos)
    hips_loc_src = np.zeros((T_src, 3), dtype=np.float64)
    hips_loc_src[:, 1] = hips_w_src[:, 1]
    hips_loc_src -= rig.root_bind_pos[None, :]

    # Remove actor yaw from W_rot_src[t] so Hips quaternion is actor-local
    W_rot_actor_src = W_rot_src.copy()
    for t in range(T_src):
        Ry_inv = _yaw_matrix_y(-float(yaw_src[t]))
        W_rot_actor_src[t] = Ry_inv @ W_rot_src[t]

    quats_src = _ensure_quat_continuity(rig.extract_local_quats(W_rot_actor_src))

    # Extract 4-channel foot contacts [L_HEEL, L_TOE, R_HEEL, R_TOE]
    if contacts_raw is not None:
        c_arr = np.asarray(contacts_raw, dtype=np.float32)
        if c_arr.shape[1] == 6:
            c4_src = c_arr[:, [0, 1, 3, 4]]
        else:
            c4_src = c_arr[:, :4]
    else:
        c4_src = _infer_foot_contacts(lfoot_w_src, ltoe_w_src, rfoot_w_src, rtoe_w_src, src_fps)

    # Resample from src_fps -> TARGET_FPS (60 fps)
    return _resample_and_pack_clip(
        clip_name=clip_name,
        flags=flags,
        src_fps=src_fps,
        root_xz_src=root_xz_src,
        yaw_src=yaw_src,
        hips_w_src=hips_w_src,
        hips_loc_src=hips_loc_src,
        quats_src=quats_src,
        lfoot_w_src=lfoot_w_src,
        rfoot_w_src=rfoot_w_src,
        c4_src=c4_src,
    )


def _infer_foot_contacts(
    lfoot: np.ndarray,
    ltoe: np.ndarray,
    rfoot: np.ndarray,
    rtoe: np.ndarray,
    fps: float,
) -> np.ndarray:
    """Infer 4-channel foot contacts {L_HEEL, L_TOE, R_HEEL, R_TOE} from height & speed."""
    T = lfoot.shape[0]
    dt = 1.0 / fps
    out = np.zeros((T, 4), dtype=np.float32)

    def speed_xz(arr: np.ndarray) -> np.ndarray:
        v = np.zeros(T, dtype=np.float64)
        if T >= 3:
            v[1:-1] = np.linalg.norm(arr[2:, [0, 2]] - arr[:-2, [0, 2]], axis=-1) / (2.0 * dt)
            v[0] = np.linalg.norm(arr[1, [0, 2]] - arr[0, [0, 2]]) / dt
            v[-1] = np.linalg.norm(arr[-1, [0, 2]] - arr[-2, [0, 2]]) / dt
        return v

    l_f_h = lfoot[:, 1] - float(np.percentile(lfoot[:, 1], 10))
    l_t_h = ltoe[:, 1] - float(np.percentile(ltoe[:, 1], 10))
    r_f_h = rfoot[:, 1] - float(np.percentile(rfoot[:, 1], 10))
    r_t_h = rtoe[:, 1] - float(np.percentile(rtoe[:, 1], 10))

    l_spd = speed_xz(lfoot)
    r_spd = speed_xz(rfoot)
    out[:, 0] = ((l_f_h < 5.5) & (l_spd < 45.0)).astype(np.float32)
    out[:, 1] = ((l_t_h < 4.5) & (l_spd < 55.0)).astype(np.float32)
    out[:, 2] = ((r_f_h < 5.5) & (r_spd < 45.0)).astype(np.float32)
    out[:, 3] = ((r_t_h < 4.5) & (r_spd < 55.0)).astype(np.float32)
    return out


def _resample_and_pack_clip(
    clip_name: str,
    flags: int,
    src_fps: float,
    root_xz_src: np.ndarray,
    yaw_src: np.ndarray,
    hips_w_src: np.ndarray,
    hips_loc_src: np.ndarray,
    quats_src: np.ndarray,
    lfoot_w_src: np.ndarray,
    rfoot_w_src: np.ndarray,
    c4_src: np.ndarray,
) -> dict:
    T_src = root_xz_src.shape[0]
    if abs(src_fps - TARGET_FPS) < 0.05 or T_src < 2:
        root_xz = root_xz_src
        yaw = yaw_src
        hips_w = hips_w_src
        hips_loc = hips_loc_src
        quats = quats_src
        lfoot_w = lfoot_w_src
        rfoot_w = rfoot_w_src
        c4 = (c4_src >= 0.5).astype(np.float32)
    else:
        duration = (T_src - 1) / src_fps
        T = max(2, int(round(duration * TARGET_FPS)) + 1)
        root_xz = np.zeros((T, 2), dtype=np.float64)
        yaw = np.zeros(T, dtype=np.float64)
        hips_w = np.zeros((T, 3), dtype=np.float64)
        hips_loc = np.zeros((T, 3), dtype=np.float64)
        quats = np.zeros((T, quats_src.shape[1], 4), dtype=np.float64)
        lfoot_w = np.zeros((T, 3), dtype=np.float64)
        rfoot_w = np.zeros((T, 3), dtype=np.float64)
        c4 = np.zeros((T, 4), dtype=np.float32)

        for k in range(T):
            x = min(k / TARGET_FPS * src_fps, float(T_src - 1))
            a = int(math.floor(x))
            b = min(a + 1, T_src - 1)
            u = x - a
            root_xz[k] = root_xz_src[a] * (1.0 - u) + root_xz_src[b] * u
            yaw[k] = yaw_src[a] * (1.0 - u) + yaw_src[b] * u
            hips_w[k] = hips_w_src[a] * (1.0 - u) + hips_w_src[b] * u
            hips_loc[k] = hips_loc_src[a] * (1.0 - u) + hips_loc_src[b] * u
            lfoot_w[k] = lfoot_w_src[a] * (1.0 - u) + lfoot_w_src[b] * u
            rfoot_w[k] = rfoot_w_src[a] * (1.0 - u) + rfoot_w_src[b] * u
            quats[k] = _quat_slerp_seq(quats_src[a], quats_src[b], u)
            c4[k] = (c4_src[a if u < 0.5 else b] >= 0.5).astype(np.float32)

    is_loop = bool(flags & FLAG_LOOP)
    rd, feats = _compute_clip_features(root_xz, yaw, hips_w, lfoot_w, rfoot_w, TARGET_FPS, is_loop)
    return {
        "name": clip_name,
        "flags": flags,
        "root_delta": rd,
        "hips_local_pos": hips_loc.astype(np.float32),
        "joint_quats": quats.astype(np.float32),
        "foot_contacts": c4.astype(np.float32),
        "features": feats,
    }


# ---------------------------------------------------------------------------
# HUMANS*.MAN.json Retargeting via RenderRig ("HUM_RIG_SOMA")
# ---------------------------------------------------------------------------

class RenderRigSolver:
    """Pure Python/NumPy replica of OpenGothic's RenderRig::solve for HUM_RIG_SOMA."""

    def __init__(self, humans_mdh: Path, soma_mdh: Path, render_rigs_json: Path, rig_name: str = "HUM_RIG_SOMA"):
        self.src = ga.read_skeleton(humans_mdh)
        self.rig = XSomaRigInfo(soma_mdh)
        spec = json.loads(render_rigs_json.read_text())["rigs"][rig_name]

        self.gi = {n.name: i for i, n in enumerate(self.src.nodes)}
        self.ri = self.rig.ni
        self.Sb = ga.world_pose(self.src, None, 0)
        self.Rb = self.rig.W_bind

        n = len(self.rig.skel.nodes)
        self.parent = [nd.parent for nd in self.rig.skel.nodes]
        self.source_root = next(i for i, nd in enumerate(self.src.nodes) if nd.parent < 0)
        self.local = [
            np.linalg.inv(self.Rb[p]) @ self.Rb[i] if p >= 0 else np.linalg.inv(self.Sb[self.source_root]) @ self.Rb[i]
            for i, p in enumerate(self.parent)
        ]
        self.source: List[Optional[int]] = [None] * n
        self.turn: List[Optional[np.ndarray]] = [None] * n
        for b in spec["bones"]:
            if b.get("source"):
                i = self.ri[b["name"]]
                s = self.gi[b["source"]]
                align = np.array(b.get("align", [1.0, 0.0, 0.0, 0.0]), dtype=np.float64)
                align /= np.linalg.norm(align)
                self.source[i] = s
                self.turn[i] = self.Sb[s][:3, :3].T @ ga.quat_matrix(align) @ self.Rb[i][:3, :3]

        self.root_b = self.ri[spec["root"]["bone"]]
        self.root_s = self.gi[spec["root"]["source"]]
        self.root_local = (np.linalg.inv(self.Sb[self.root_s]) @ np.r_[self.Rb[self.root_b][:3, 3], 1.0])[:3]

        self.legs = []
        for l in spec["legs"]:
            self.legs.append({
                "thigh": self.ri[l["thigh"]],
                "calf": self.ri[l["calf"]],
                "foot": self.ri[l["foot"]],
                "ball": self.ri[l["ball"]],
                "sf": self.gi[l["source_foot"]],
                "sk": self.gi[l["source_knee"]],
                "ankle": np.array(l["ankle"], dtype=np.float64),
                "front": self.Rb[self.ri[l["thigh"]]][:3, :3].T @ np.array([0.0, 0.0, 1.0]),
                "soft": float(l.get("soft", 0.0)),
            })

        self.fingers = []
        for f in spec.get("fingers", []):
            sh = self.gi[f["source_hand"]]
            sf = self.gi[f["source_finger"]]
            bind = self.Sb[sf][:3, :3].T @ self.Sb[sh][:3, :3]
            chains = [[self.ri[bn] for bn in ch] for ch in f["chains"]]
            self.fingers.append({
                "hand": sh, "finger": sf, "bind": bind,
                "chains": chains, "shares": [float(x) for x in f["shares"]],
            })

        depth = lambda i: 0 if self.parent[i] < 0 else 1 + depth(self.parent[i])
        self.order = sorted(range(n), key=depth)

    def solve_frame(self, W: np.ndarray) -> np.ndarray:
        """Solve one frame from HUMANS world poses W[56, 4, 4] -> HUM_RIG_SOMA M[110, 4, 4]."""
        out = np.zeros((len(self.parent), 4, 4), dtype=np.float64)
        for i in self.order:
            p = self.parent[i]
            m = (out[p] if p >= 0 else W[self.source_root]) @ self.local[i]
            if self.source[i] is not None:
                m = m.copy()
                m[:3, :3] = W[self.source[i]][:3, :3] @ self.turn[i]
            if i == self.root_b:
                m[:3, 3] = (W[self.root_s] @ np.r_[self.root_local, 1.0])[:3]
            out[i] = m

        # Two-bone leg IK onto Gothic's ankles (same as RenderRig::solveLeg)
        for L in self.legs:
            th, ca, fo = L["thigh"], L["calf"], L["foot"]
            hip = out[th][:3, 3].copy()
            to_calf = self.local[ca][:3, 3]
            to_foot = self.local[fo][:3, 3]
            l1 = float(np.linalg.norm(to_calf))
            l2 = float(np.linalg.norm(to_foot))
            target = (W[L["sf"]] @ np.r_[L["ankle"], 1.0])[:3]
            tt = target - hip
            dist = float(np.linalg.norm(tt))
            if dist > 1e-4 and l1 > 1e-4 and l2 > 1e-4:
                u = tt / dist
                d = min(max(dist, abs(l1 - l2) + 1e-4), (l1 + l2) * 0.999)
                if L["soft"] > 0.0:
                    ds = l1 + l2 - L["soft"]
                    if dist > ds:
                        d = min(ds + L["soft"] * (1.0 - math.exp(-(dist - ds) / L["soft"])), (l1 + l2) * 0.999)
                along = (l1 * l1 - l2 * l2 + d * d) / (2.0 * d)
                up = math.sqrt(max(l1 * l1 - along * along, 0.0))
                end = hip + u * d
                front = out[th][:3, :3] @ L["front"]
                side = front - u * float(front @ u)
                if np.linalg.norm(side) < 1e-4:
                    a1 = out[th][:3, :3] @ to_calf
                    side = a1 - u * float(a1 @ u)
                side /= max(np.linalg.norm(side), 1e-9)
                knee = hip + u * along + side * up
                a1 = out[th][:3, :3] @ to_calf
                out[th][:3, :3] = rs.shortest_arc(a1, knee - hip) @ out[th][:3, :3]
                out[ca][:3, 3] = knee
                out[ca][:3, :3] = rs.shortest_arc(out[ca][:3, :3] @ to_foot, end - knee) @ out[ca][:3, :3]
                out[fo][:3, 3] = end
                # Update ball/toe children
                for ch_idx in (L["ball"], L["ball"] + 1):
                    if ch_idx < len(self.parent) and self.parent[ch_idx] >= 0:
                        p = self.parent[ch_idx]
                        m = out[p] @ self.local[ch_idx]
                        if self.source[ch_idx] is not None:
                            m[:3, :3] = W[self.source[ch_idx]][:3, :3] @ self.turn[ch_idx]
                        out[ch_idx] = m
        return out

    def convert_man(self, man_path: Path, clip_name: str, flags: int, add_yaw_rad: float = 0.0) -> dict:
        anim = ga.read_animation(man_path)
        T_src = anim.frame_count
        n_nodes = len(self.rig.skel.nodes)
        M_all = np.zeros((T_src, n_nodes, 4, 4), dtype=np.float64)
        for t in range(T_src):
            W_hum = ga.world_pose(self.src, anim, t)
            M_all[t] = self.solve_frame(W_hum)

        # Ground the clip vertically so lowest foot percentile matches HUM_RIG_SOMA bind foot height
        hips_i = self.ri["Hips"]
        lf_i = self.ri["LeftFoot"]
        rf_i = self.ri["RightFoot"]
        lt_i = self.ri["LeftToeBase"]
        rt_i = self.ri["RightToeBase"]

        if (flags & FLAG_RECOVER) == 0:
            low_foot = np.minimum(M_all[:, lf_i, 1, 3], M_all[:, rf_i, 1, 3])
            dy_ground = self.rig.bind_foot_y - float(np.percentile(low_foot, 10))
            M_all[:, :, 1, 3] += dy_ground

        # Apply optional smooth yaw rotation (for 90°/180° turning clips)
        if abs(add_yaw_rad) > 1e-6 and T_src >= 2:
            p0 = M_all[0, hips_i, :3, 3].copy()
            new_hips_xz = np.zeros((T_src, 2), dtype=np.float64)
            new_hips_xz[0] = p0[[0, 2]]
            for t in range(T_src):
                ang = add_yaw_rad * (t / (T_src - 1))
                Ry = _yaw_matrix_y(ang)
                if t > 0:
                    step = M_all[t, hips_i, :3, 3] - M_all[t - 1, hips_i, :3, 3]
                    step_rot = Ry @ step
                    new_hips_xz[t] = new_hips_xz[t - 1] + step_rot[[0, 2]]
                M_all[t, :, :3, :3] = Ry @ M_all[t, :, :3, :3]
            for t in range(T_src):
                shift_xz = new_hips_xz[t] - M_all[t, hips_i, [0, 2], 3]
                M_all[t, :, 0, 3] += shift_xz[0]
                M_all[t, :, 2, 3] += shift_xz[1]

        hips_w_src = M_all[:, hips_i, :3, 3].copy()
        lfoot_w_src = M_all[:, lf_i, :3, 3].copy()
        rfoot_w_src = M_all[:, rf_i, :3, 3].copy()
        ltoe_w_src = M_all[:, lt_i, :3, 3].copy()
        rtoe_w_src = M_all[:, rt_i, :3, 3].copy()

        # Actor yaw from Hips +Y axis (which points +Z forward in HUM_RIG_SOMA)
        hips_fwd = M_all[:, hips_i, :3, 1]
        yaw_src = np.unwrap(np.arctan2(hips_fwd[:, 0], hips_fwd[:, 2]))
        if (flags & FLAG_IDLE) != 0 and abs(add_yaw_rad) < 1e-6:
            yaw_src[:] = float(yaw_src[0])

        root_xz_src = hips_w_src[:, [0, 2]].copy()
        hips_loc_src = np.zeros((T_src, 3), dtype=np.float64)
        hips_loc_src[:, 1] = hips_w_src[:, 1]
        hips_loc_src -= self.rig.root_bind_pos[None, :]

        W_rot_actor_src = M_all[:, :, :3, :3].copy()
        for t in range(T_src):
            Ry_inv = _yaw_matrix_y(-float(yaw_src[t]))
            W_rot_actor_src[t] = Ry_inv @ W_rot_actor_src[t]

        quats_src = _ensure_quat_continuity(self.rig.extract_local_quats(W_rot_actor_src))
        c4_src = _infer_foot_contacts(lfoot_w_src, ltoe_w_src, rfoot_w_src, rtoe_w_src, anim.fps)

        return _resample_and_pack_clip(
            clip_name=clip_name,
            flags=flags,
            src_fps=float(anim.fps),
            root_xz_src=root_xz_src,
            yaw_src=yaw_src,
            hips_w_src=hips_w_src,
            hips_loc_src=hips_loc_src,
            quats_src=quats_src,
            lfoot_w_src=lfoot_w_src,
            rfoot_w_src=rfoot_w_src,
            c4_src=c4_src,
        )


# ---------------------------------------------------------------------------
# LAFAN1 / 100STYLE BVH Ingestion
# ---------------------------------------------------------------------------

LAFAN1_TO_SOMA30 = {
    "Hips": "Hips",
    "Spine": "Spine1", "Spine1": "Spine2", "Spine2": "Chest",
    "Neck": "Neck1", "Head": "Head",
    "LeftShoulder": "LeftShoulder", "LeftArm": "LeftArm", "LeftForeArm": "LeftForeArm", "LeftHand": "LeftHand",
    "RightShoulder": "RightShoulder", "RightArm": "RightArm", "RightForeArm": "RightForeArm", "RightHand": "RightHand",
    "LeftUpLeg": "LeftLeg", "LeftLeg": "LeftShin", "LeftFoot": "LeftFoot", "LeftToeBase": "LeftToeBase",
    "RightUpLeg": "RightLeg", "RightLeg": "RightShin", "RightFoot": "RightFoot", "RightToeBase": "RightToeBase",
}


def _expand_soma30_to_soma77(pos30: np.ndarray, rot30: np.ndarray) -> Tuple[np.ndarray, np.ndarray]:
    """Expand 30-joint SOMA (somaskel30) pose arrays to 77-joint SOMA layout."""
    s30_idx = {n: i for i, n in enumerate(rs.SOMA30)}
    s77 = rs.soma77_names()
    T = pos30.shape[0]
    pos77 = np.zeros((T, 77, 3), dtype=np.float64)
    rot77 = np.zeros((T, 77, 3, 3), dtype=np.float64)
    for j, name in enumerate(s77):
        src_name = (
            name if name in s30_idx
            else ("LeftHand" if name.startswith("LeftHand")
                  else ("RightHand" if name.startswith("RightHand")
                        else ("Head" if name == "HeadEnd"
                              else ("LeftToeBase" if name == "LeftToeEnd"
                                    else ("RightToeBase" if name == "RightToeEnd" else "Hips")))))
        )
        k = s30_idx[src_name]
        pos77[:, j] = pos30[:, k]
        rot77[:, j] = rot30[:, k]
    return pos77, rot77


def _load_bvh_as_soma77(bvh_path: Path) -> Tuple[np.ndarray, np.ndarray, float]:
    """Load either 100STYLE Xsens BVH or LAFAN1 BVH and expand to 77-joint SOMA format."""
    bvh = bvh_mod.read_bvh(bvh_path)
    ni = {n: i for i, n in enumerate(bvh["names"])}

    if all(v in ni for v in bvh_mod.JOINTS.values()):
        d = bvh_mod.convert(bvh)
        pos30, rot30 = d["posed_joints"], d["global_rot_mats"]
        # Scale BVH cm -> m if hips height > 30
        if float(np.median(pos30[:, 0, 1])) > 10.0:
            pos30 = pos30 * 0.01
    else:
        # Generic LAFAN1 BVH mapping
        R, P = bvh_mod.fk(bvh)
        B = bvh_mod.yaw(0.0)
        if "LeftUpLeg" in ni and "RightUpLeg" in ni:
            rest = np.zeros((len(bvh["names"]), 3))
            for j, p in enumerate(bvh["parents"]):
                rest[j] = bvh["offsets"][j] + (rest[p] if p >= 0 else 0.0)
            left = rest[ni["LeftUpLeg"]] - rest[ni["RightUpLeg"]]
            B = bvh_mod.yaw(float(np.degrees(np.arctan2(left[2], left[0]))))
        R = R @ B.T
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
            j = ni.get(b_name, 0)
            pos30[:, k] = P[:, j]
            rot30[:, k] = R[:, j]

    pos77, rot77 = _expand_soma30_to_soma77(pos30, rot30)
    return pos77, rot77, 1.0 / float(bvh["dt"])


def _infer_flags_from_name(name: str) -> int:
    lo = name.lower()
    flags = 0
    if "idle" in lo or "stand" in lo:
        flags |= FLAG_IDLE | FLAG_LOOP
    if "walk" in lo:
        flags |= FLAG_WALK | FLAG_LOOP
    if "run" in lo or "sprint" in lo or "jog" in lo:
        flags |= FLAG_RUN | FLAG_LOOP
    if "turn" in lo:
        flags = (flags & ~FLAG_LOOP) | FLAG_TURN
    if "stop" in lo:
        flags = (flags & ~FLAG_LOOP) | FLAG_STOP
    if "strafe" in lo or "side" in lo:
        flags |= FLAG_STRAFE
    if "recover" in lo or "getup" in lo or "wounded" in lo:
        flags = FLAG_RECOVER
    if flags == 0:
        flags = FLAG_WALK | FLAG_LOOP
    return flags


# ---------------------------------------------------------------------------
# Subcommand: fixture (deterministic offline 65-joint X-SOMA DB for CTest)
# ---------------------------------------------------------------------------

def generate_fixture(out_path: Path) -> Dict[str, object]:
    """Generate deterministic offline 65-joint X-SOMA locomatch.v1 DB covering all modes."""
    J = len(BONE_NAMES_65)
    ji = {n: i for i, n in enumerate(BONE_NAMES_65)}

    def make_clip(name: str, length: int, flags: int, vx_cm_s: float, vz_cm_s: float, yaw_rate_rad_s: float, crouch: bool = False) -> dict:
        dt = 1.0 / TARGET_FPS
        t = np.arange(length, dtype=np.float64) * dt
        root_xz = np.zeros((length, 2), dtype=np.float64)
        yaw = np.zeros(length, dtype=np.float64)
        for k in range(1, length):
            yaw[k] = yaw[k - 1] + yaw_rate_rad_s * dt
            cy, sy = math.cos(yaw[k - 1]), math.sin(yaw[k - 1])
            dx_w = (cy * vx_cm_s + sy * vz_cm_s) * dt
            dz_w = (-sy * vx_cm_s + cy * vz_cm_s) * dt
            root_xz[k, 0] = root_xz[k - 1, 0] + dx_w
            root_xz[k, 1] = root_xz[k - 1, 1] + dz_w

        hips_y = np.full(length, 102.0, dtype=np.float64)
        if crouch:
            # Rise smoothly from crouched 58 cm pelvis up to 102 cm upright
            u = np.linspace(0.0, 1.0, length)
            hips_y = 58.0 + 44.0 * (3.0 * u * u - 2.0 * u * u * u)
        elif abs(vz_cm_s) > 10.0:
            hips_y += 2.5 * np.sin(2.0 * math.pi * 2.0 * t)

        hips_w = np.column_stack([root_xz[:, 0], hips_y, root_xz[:, 1]])
        # HUM_RIG_SOMA Root bind offset is [-7.38, 0, 5.79]; keep fixture hips_local_pos clean relative to (0,0,0) or standard bind
        hips_loc = np.column_stack([np.full(length, 7.38), hips_y, np.full(length, -5.79)])

        # Identity asset::Quat with gentle leg swing proportional to speed
        quats = np.zeros((length, J, 4), dtype=np.float64)
        quats[:, :, 0] = 1.0
        swing_amp = min(0.45, math.hypot(vx_cm_s, vz_cm_s) / 900.0)
        freq = 1.6 if abs(vz_cm_s) < 250.0 else 2.6
        phase = 2.0 * math.pi * freq * t
        for k in range(length):
            ang_l = swing_amp * math.sin(phase[k])
            ang_r = -swing_amp * math.sin(phase[k])
            if crouch:
                crouch_bend = 0.85 * (1.0 - k / max(1, length - 1))
                ang_l += crouch_bend
                ang_r += crouch_bend
            quats[k, ji["LeftLeg"]] = [math.cos(0.5 * ang_l), 0.0, 0.0, math.sin(0.5 * ang_l)]
            quats[k, ji["RightLeg"]] = [math.cos(0.5 * ang_r), 0.0, 0.0, math.sin(0.5 * ang_r)]

        lfoot_w = np.zeros((length, 3), dtype=np.float64)
        rfoot_w = np.zeros((length, 3), dtype=np.float64)
        c4 = np.zeros((length, 4), dtype=np.float32)
        for k in range(length):
            cy, sy = math.cos(yaw[k]), math.sin(yaw[k])
            stride = 28.0 * swing_amp / 0.45 if swing_amp > 0.0 else 0.0
            lz_loc = stride * math.sin(phase[k])
            rz_loc = -stride * math.sin(phase[k])
            ly = max(7.8, 7.8 + 10.0 * max(0.0, math.cos(phase[k]))) if swing_amp > 0 else 7.8
            ry = max(7.8, 7.8 + 10.0 * max(0.0, -math.cos(phase[k]))) if swing_amp > 0 else 7.8
            lfoot_w[k] = [root_xz[k, 0] + cy * (-11.0) + sy * lz_loc, ly, root_xz[k, 1] - sy * (-11.0) + cy * lz_loc]
            rfoot_w[k] = [root_xz[k, 0] + cy * (+11.0) + sy * rz_loc, ry, root_xz[k, 1] - sy * (+11.0) + cy * rz_loc]
            l_plant = 1.0 if ly < 9.5 else 0.0
            r_plant = 1.0 if ry < 9.5 else 0.0
            c4[k] = [l_plant, l_plant, r_plant, r_plant]

        rd, feats = _compute_clip_features(root_xz, yaw, hips_w, lfoot_w, rfoot_w, TARGET_FPS, bool(flags & FLAG_LOOP))
        return {
            "name": name,
            "flags": flags,
            "root_delta": rd,
            "hips_local_pos": hips_loc.astype(np.float32),
            "joint_quats": quats.astype(np.float32),
            "foot_contacts": c4,
            "features": feats,
        }

    records = [
        make_clip("loco_idle", 60, FLAG_LOOP | FLAG_IDLE, 0.0, 0.0, 0.0),
        make_clip("loco_walk_start", 30, FLAG_WALK, 0.0, 110.0, 0.0),
        make_clip("loco_walk_loop", 60, FLAG_LOOP | FLAG_WALK, 0.0, 145.0, 0.0),
        make_clip("loco_run_loop", 48, FLAG_LOOP | FLAG_RUN, 0.0, 420.0, 0.0),
        make_clip("loco_turn_left_90", 36, FLAG_TURN, 0.0, 40.0, -math.radians(150.0)),
        make_clip("loco_turn_right_180", 48, FLAG_TURN, 0.0, 25.0, math.radians(225.0)),
        make_clip("loco_stop_left", 30, FLAG_STOP | FLAG_WALK, 0.0, 35.0, 0.0),
        make_clip("loco_stop_right", 30, FLAG_STOP | FLAG_RUN, 0.0, 80.0, 0.0),
        make_clip("loco_strafe_left", 48, FLAG_LOOP | FLAG_STRAFE | FLAG_WALK, -125.0, 0.0, 0.0),
        make_clip("loco_strafe_right", 48, FLAG_LOOP | FLAG_STRAFE | FLAG_WALK, 125.0, 0.0, 0.0),
        make_clip("loco_recover_stand", 36, FLAG_RECOVER, 0.0, 10.0, 0.0, crouch=True),
        make_clip("T_VAULT_L", 36, FLAG_TRAVERSAL, 0.0, 260.0, 0.0),
    ]
    return _finalize_and_write_db(out_path, BONE_NAMES_65, records)


# ---------------------------------------------------------------------------
# Subcommand: build (Kimodo somaskel77 + HUMANS*.MAN.json + optional BVH)
# ---------------------------------------------------------------------------

def build_real_db(args: argparse.Namespace) -> Dict[str, object]:
    soma_mdh = Path(args.rig).expanduser().resolve()
    render_rigs_json = Path(args.render_rigs).expanduser().resolve()
    content_models = Path(args.content_models).expanduser().resolve()
    base_models = Path(args.base_models).expanduser().resolve()
    humans_mdh = Path(args.humans_mdh).expanduser().resolve() if args.humans_mdh else (base_models / "HUMANS.MDH.json")
    kimodo_dir = Path(args.kimodo).expanduser().resolve()
    out_path = Path(args.out).expanduser().resolve()

    rig = XSomaRigInfo(soma_mdh)
    s77_names = rs.soma77_names()
    records: List[dict] = []

    # 1. Kimodo somaskel77 .npz directories
    kimodo_specs = [
        ("walk_steady", FLAG_LOOP | FLAG_WALK, True),
        ("run_steady", FLAG_LOOP | FLAG_RUN, True),
        ("run_heavy", FLAG_LOOP | FLAG_RUN, True),
        ("run_soldier", FLAG_LOOP | FLAG_RUN, True),
        ("charge", FLAG_RUN, True),
        ("dash_back", FLAG_STRAFE | FLAG_STOP, True),
    ]
    for folder, flags, do_mirror in kimodo_specs:
        d = kimodo_dir / folder
        if not d.is_dir():
            print(f"WARN: Kimodo dir missing, skipping: {d}")
            continue
        npz_files = sorted(d.glob("*.npz"))
        for npz_p in npz_files:
            z = np.load(npz_p)
            pos = z["posed_joints"]
            rot = z["global_rot_mats"]
            contacts = z["foot_contacts"] if "foot_contacts" in z.files else None
            stem = f"kimodo_{folder}_{npz_p.stem}"
            records.append(_convert_soma77_sequence(rig, pos, rot, contacts, s77_names, 30.0, stem, flags, mirror_x=False))
            if do_mirror:
                records.append(_convert_soma77_sequence(rig, pos, rot, contacts, s77_names, 30.0, f"{stem}_m", flags, mirror_x=True))

    # Add Kimodo-derived curved 90° left/right walk & run turns from out_00 so turning while moving is smooth
    for folder, flags in (("walk_steady", FLAG_TURN | FLAG_WALK), ("run_steady", FLAG_TURN | FLAG_RUN)):
        p0 = kimodo_dir / folder / "out_00.npz"
        if p0.exists():
            z = np.load(p0)
            # Take first 45 source frames (1.5 s) -> 90° left/right turn
            pos = z["posed_joints"][:45]
            rot = z["global_rot_mats"][:45]
            contacts = z["foot_contacts"][:45] if "foot_contacts" in z.files else None
            records.append(_convert_soma77_sequence(rig, pos, rot, contacts, s77_names, 30.0, f"kimodo_{folder}_turn_l90", flags, mirror_x=False, add_yaw_rad=-math.pi * 0.5))
            records.append(_convert_soma77_sequence(rig, pos, rot, contacts, s77_names, 30.0, f"kimodo_{folder}_turn_r90", flags, mirror_x=True, add_yaw_rad=math.pi * 0.5))

    # 2. Retargeted HUMANS*.MAN.json clips via RenderRig ("HUM_RIG_SOMA")
    solver = RenderRigSolver(humans_mdh, soma_mdh, render_rigs_json, "HUM_RIG_SOMA")
    humans_specs: List[Tuple[str, int, float]] = [
        # Idle / stand & loops
        ("S_RUN", FLAG_LOOP | FLAG_IDLE, 0.0),
        ("S_WALKL", FLAG_LOOP | FLAG_WALK, 0.0),
        ("S_RUNL", FLAG_LOOP | FLAG_RUN, 0.0),
        ("S_SNEAKL", FLAG_LOOP | FLAG_WALK, 0.0),
        # Starts
        ("T_WALK_2_WALKL", FLAG_WALK, 0.0),
        ("T_RUN_2_RUNL", FLAG_RUN, 0.0),
        # L/R Stops
        ("T_WALKL_2_WALK", FLAG_STOP | FLAG_WALK, 0.0),
        ("T_WALKR_2_WALK", FLAG_STOP | FLAG_WALK, 0.0),
        ("T_RUNL_2_RUN", FLAG_STOP | FLAG_RUN, 0.0),
        ("T_RUNR_2_RUN", FLAG_STOP | FLAG_RUN, 0.0),
        # Turns (in-place Gothic turn clips augmented with smooth 90° and 180° yaw!)
        ("T_RUNTURNL", FLAG_TURN, -math.pi * 0.5),
        ("T_RUNTURNR", FLAG_TURN, math.pi * 0.5),
        ("T_WALKWTURNL", FLAG_TURN, -math.pi * 0.5),
        ("T_WALKWTURNR", FLAG_TURN, math.pi * 0.5),
        # Strafes
        ("T_WALKSTRAFEL", FLAG_STRAFE | FLAG_WALK, 0.0),
        ("T_WALKSTRAFER", FLAG_STRAFE | FLAG_WALK, 0.0),
        ("T_RUNSTRAFEL", FLAG_STRAFE | FLAG_RUN, 0.0),
        ("T_RUNSTRAFER", FLAG_STRAFE | FLAG_RUN, 0.0),
        # Recover (Step 3 readiness)
        ("T_WOUNDED_2_STAND", FLAG_RECOVER, 0.0),
        ("T_WOUNDEDB_2_STAND", FLAG_RECOVER, 0.0),
    ]

    for man_name, flags, add_yaw in humans_specs:
        fn = f"HUMANS-{man_name}.MAN.json"
        man_p = content_models / fn
        if not man_p.exists():
            man_p = base_models / fn
        if not man_p.exists():
            print(f"WARN: MAN clip missing, skipping: {fn}")
            continue
        suffix = "_90" if abs(abs(add_yaw) - math.pi * 0.5) < 1e-3 else ""
        records.append(solver.convert_man(man_p, f"humans_{man_name}{suffix}", flags, add_yaw_rad=add_yaw))

    # Also synthesize clean 180° turns from T_RUNTURNL/R (repeated twice smoothly)
    for man_name, yaw180 in (("T_RUNTURNL", -math.pi), ("T_RUNTURNR", math.pi)):
        fn = f"HUMANS-{man_name}.MAN.json"
        man_p = content_models / fn if (content_models / fn).exists() else (base_models / fn)
        if man_p.exists():
            records.append(solver.convert_man(man_p, f"humans_{man_name}_180", FLAG_TURN, add_yaw_rad=yaw180))

    # 3. Optional LAFAN1 / 100STYLE .bvh ingestion
    for bvh_root in args.bvh or []:
        bvh_dir = Path(bvh_root).expanduser().resolve()
        if not bvh_dir.exists():
            print(f"WARN: BVH path missing, skipping: {bvh_dir}")
            continue
        bvh_files = [bvh_dir] if bvh_dir.is_file() else sorted(bvh_dir.rglob("*.bvh"))
        for bp in bvh_files:
            pos77, rot77, src_fps = _load_bvh_as_soma77(bp)
            bflags = _infer_flags_from_name(bp.stem)
            records.append(_convert_soma77_sequence(rig, pos77, rot77, None, s77_names, src_fps, f"bvh_{bp.stem}", bflags))

    return _finalize_and_write_db(out_path, BONE_NAMES_65, records)


def build_traversal_db(args: argparse.Namespace) -> Dict[str, object]:
    """Build native X-SOMA Stage 4 traversal pack (zero BIP01 dependency)."""
    soma_mdh = Path(args.rig).expanduser().resolve()
    npz_dir = Path(args.npz_dir).expanduser().resolve()
    out_path = Path(args.out).expanduser().resolve()

    rig = XSomaRigInfo(soma_mdh)
    s77_names = rs.soma77_names()

    def load_npz_77(path: Path) -> Tuple[np.ndarray, np.ndarray, Optional[np.ndarray], float]:
        z = np.load(path)
        pos = z["posed_joints"].astype(np.float64)
        rot = z["global_rot_mats"].astype(np.float64)
        contacts = z["foot_contacts"] if "foot_contacts" in z.files else None
        fps = float(z["fps"]) if "fps" in z.files else 30.0
        if pos.shape[1] == 30:
            pos, rot = _expand_soma30_to_soma77(pos, rot)
        elif pos.shape[1] != 77:
            raise ValueError(f"Unsupported SOMA joint count {pos.shape[1]} in {path}")
        return pos, rot, contacts, fps

    specs = [
        ("T_VAULT_R", args.vault_r, False),
        ("T_VAULT_L", args.vault_r, True),
        ("T_MANTLE_LOW", args.mantle_low, False),
        ("T_MANTLE_MID", args.mantle_mid, False),
        ("T_ROLL_FORWARD", args.roll_forward, False),
    ]
    records: List[dict] = []
    for clip_name, rel_name, do_mirror in specs:
        p = Path(rel_name)
        if not p.is_absolute():
            p = npz_dir / p
        if not p.is_file():
            raise FileNotFoundError(f"Missing SOMA traversal source for {clip_name}: {p}")
        pos77, rot77, contacts, src_fps = load_npz_77(p)
        records.append(
            _convert_soma77_sequence(
                rig,
                pos77,
                rot77,
                contacts,
                s77_names,
                src_fps,
                clip_name,
                FLAG_TRAVERSAL,
                mirror_x=do_mirror,
                fixed_heading=True,
            )
        )
    return _finalize_and_write_db(out_path, BONE_NAMES_65, records)


# ---------------------------------------------------------------------------
# Subcommand: inspect
# ---------------------------------------------------------------------------

def inspect_db(path: Path) -> None:
    raw = path.read_bytes()
    nl = raw.index(b"\n")
    hdr = json.loads(raw[:nl].decode("utf-8"))
    payload = raw[nl + 1:]
    assert hdr.get("format") == FORMAT_LOCOMATCH, f"unexpected format: {hdr.get('format')}"
    assert hdr.get("meta_magic") == META_MAGIC, f"unexpected magic: {hdr.get('meta_magic')}"
    assert len(payload) == hdr["data_nbytes"], "payload length mismatch"

    tensors: Dict[str, np.ndarray] = {}
    for entry in hdr["tensors"]:
        arr = np.frombuffer(payload, dtype="<f4", count=entry["nbytes"] // 4, offset=entry["offset"]).reshape(entry["shape"])
        assert np.all(np.isfinite(arr)), f"non-finite values in {entry['name']}"
        tensors[entry["name"]] = arr

    bone_names = hdr["bone_names"]
    clip_names = hdr["clip_names"]
    N = int(hdr["num_frames"])
    C = int(hdr["num_clips"])
    J = int(hdr["num_joints"])
    assert J >= 60 and len(bone_names) == J, f"joint count {J} < 60"
    assert len(clip_names) == C

    quats = tensors["joint_quats"]
    norms = np.linalg.norm(quats, axis=-1)
    max_norm_err = float(np.max(np.abs(norms - 1.0)))
    assert max_norm_err < 1e-3, f"quaternion norm error too high: {max_norm_err}"

    bmin = tensors["block_min"]
    bmax = tensors["block_max"]
    assert np.all(bmin <= bmax + 1e-5), "invalid block AABB bounds"

    ranges = tensors["clip_ranges"]
    flags = tensors["clip_flags"].astype(np.uint32)
    for c in range(C):
        st, ln = int(ranges[c, 0]), int(ranges[c, 1])
        assert st >= 0 and ln >= 1 and st + ln <= N, f"clip {c} range out of bounds"

    print(f"locomatch.v1 OK: {path}")
    print(f"  clips={C}, frames={N} ({N / float(tensors['meta_fps'][0]):.1f} s @ {float(tensors['meta_fps'][0]):g} fps), joints={J}, blocks={bmin.shape[0]}")
    print(f"  max quat norm err = {max_norm_err:.2e}")
    print("  flags coverage:")
    for fname, bit in FLAG_NAMES:
        c_cnt = int(np.sum((flags & bit) != 0))
        f_cnt = int(np.sum([int(ranges[i, 1]) for i in range(C) if (flags[i] & bit) != 0]))
        print(f"    {fname:<10}: {c_cnt:3d} clips, {f_cnt:6d} frames")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_fix = sub.add_parser("fixture", help="generate deterministic offline 65-joint fixture DB")
    p_fix.add_argument("out", type=Path)

    default_hero = Path.home() / ".local/share/gothic-ai/content-tests/hero-soma-v1/models"
    default_base = Path("/Volumes/DevSSD/Dev/cache/gothic-ai/parkour-skillpacks/cache/a784e016881db96554431cc5e9561b16b050afa65a99377420d04c45d6098a2a/models")
    default_kimodo = Path("/Volumes/DevSSD/Dev/local-share/gothic-ai/research/hymotion-probe/kimodo")
    default_out = Path.home() / ".local/share/gothic-ai/parkour/locomatch.parkourclips"

    p_bld = sub.add_parser("build", help="build real X-SOMA locomatch.parkourclips")
    p_bld.add_argument("--out", type=Path, default=default_out)
    p_bld.add_argument("--rig", type=Path, default=default_hero / "HUM_RIG_SOMA.MDH.json")
    p_bld.add_argument("--render-rigs", type=Path, default=default_hero / "render-rigs.json")
    p_bld.add_argument("--content-models", type=Path, default=default_hero)
    p_bld.add_argument("--base-models", type=Path, default=default_base)
    p_bld.add_argument("--humans-mdh", type=Path, default=None)
    p_bld.add_argument("--kimodo", type=Path, default=default_kimodo)
    p_bld.add_argument("--bvh", type=Path, action="append", default=[])

    p_tr = sub.add_parser("build-traversal", help="build native X-SOMA Stage 4 traversal_xsoma.parkourclips")
    p_tr.add_argument("--out", type=Path, default=Path.home() / ".local/share/gothic-ai/parkour/traversal_xsoma.parkourclips")
    p_tr.add_argument("--rig", type=Path, default=default_hero / "HUM_RIG_SOMA.MDH.json")
    p_tr.add_argument("--npz-dir", type=Path, default=Path.home() / ".local/share/gothic-ai/parkour/stage4_npz")
    p_tr.add_argument("--vault-r", type=str, default="vault_r_b_out_03_none.npz")
    p_tr.add_argument("--mantle-low", type=str, default="mantle_low_a_out_09_platform.npz")
    p_tr.add_argument("--mantle-mid", type=str, default="mantle_mid_b_out_03_platform.npz")
    p_tr.add_argument("--roll-forward", type=str, default="roll_forward_o00_k19_u4_t67.npz")

    p_ins = sub.add_parser("inspect", help="validate and inspect a locomatch.v1 file")
    p_ins.add_argument("path", type=Path)

    args = ap.parse_args()
    if args.cmd == "fixture":
        res = generate_fixture(args.out)
        print(f"Generated fixture: {args.out} ({res})")
    elif args.cmd == "build":
        res = build_real_db(args)
        print(f"Built real DB: {args.out} ({res})")
        inspect_db(args.out)
    elif args.cmd == "build-traversal":
        res = build_traversal_db(args)
        print(f"Built X-SOMA traversal DB: {args.out} ({res})")
        inspect_db(args.out)
    elif args.cmd == "inspect":
        inspect_db(args.path)


if __name__ == "__main__":
    main()
