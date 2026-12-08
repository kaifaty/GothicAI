#!/usr/bin/env python3
"""Export and verify OpenGothic modular Parkour Skill Packs (.parkournet / .parkourclips).

Uses the engine's SmallNet::TensorFile layout: one bounded JSON header line followed by
contiguous little-endian IEEE-754 float32 tensors.

Subcommands:
  fixture <out_dir>
      Generate deterministic synthetic skill packs, clip banks and golden reference outputs
      using NumPy only (no PyTorch required) for fast C++ contract tests.

  export --loco <pt> --acrobatics <pt> --climb <pt> --loco-npz <npz> --parkour-npz <npz> --out <dir>
      Export real trained PyTorch checkpoints and motion-matching / parkour clip banks
      to the engine's runtime directory (~/.local/share/gothic-ai/parkour/) and write
      exact PyTorch reference outputs (golden.json) for C++ parity verification.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import sys
from pathlib import Path
from typing import Dict, List, Mapping, Optional, Sequence, Tuple

import numpy as np

FORMAT_NET = "parkournet.v1"
FORMAT_CLIPS = "parkourclips.v1"
VEC_DIM = 436
ACT_DIM = 28
HF_SIZE = 21

REQUIRED_TENSOR_SHAPES: Dict[str, Tuple[int, ...]] = {
    "vec_norm.mean": (VEC_DIM,),
    "vec_norm.var": (VEC_DIM,),
    "hf_cnn.conv.0.weight": (16, 1, 3, 3),
    "hf_cnn.conv.0.bias": (16,),
    "hf_cnn.conv.2.weight": (32, 16, 3, 3),
    "hf_cnn.conv.2.bias": (32,),
    "hf_cnn.conv.4.weight": (32, 32, 3, 3),
    "hf_cnn.conv.4.bias": (32,),
    "hf_cnn.fc.weight": (64, 288),
    "hf_cnn.fc.bias": (64,),
    "trunk.0.weight": (512, VEC_DIM + 64),
    "trunk.0.bias": (512,),
    "trunk.2.weight": (512, 512),
    "trunk.2.bias": (512,),
    "trunk.4.weight": (256, 512),
    "trunk.4.bias": (256,),
    "mu.weight": (ACT_DIM, 256),
    "mu.bias": (ACT_DIM,),
}

# Exact MotionMatchingDB feature weights and excluded clips from Phase 1 (motion_matcher.py).
FEAT_WEIGHTS = np.array([
    3.2, 3.2,
    4.2, 4.2,
    3.0, 3.0,
    4.0, 4.0,
    4.0, 5.0,
    2.0, 2.0,
    3.0, 3.0, 2.0,
    3.0, 3.0, 2.0,
    1.1, 1.1,
    1.1, 1.1,
    3.8, 3.2, 3.0, 3.0, 3.0, 3.0,
], dtype=np.float32)

KIND_TO_ID: Dict[str, int] = {
    "stand": 0,
    "start_walk": 1,
    "walk": 2,
    "stop_walk": 3,
    "start_run": 4,
    "run": 5,
    "stop_run": 6,
    "step_back": 7,
    "push_rec": 8,
}

PARKOUR_KIND_TO_DOMAIN: Dict[str, Tuple[int, int]] = {
    # (domain_id / skill_bit, scenario_id)
    "roll_forward": (1, 0),
    "fence_1hand": (1, 1),
    "fence_2hand": (1, 1),
    "table78_mantle": (2, 2),
    "crate105_mantle": (2, 3),
}

# Curated Motion Matching exclusions matching Phase 1 motion_matcher.py
EXCLUDED_LOCO_CLIPS = {
    "sprint1_subject4_stand_3415",
    "sprint1_subject4_stand_2180",
    "sprint1_subject4_stand_1800",
    "sprint1_subject4_stand_1660",
    "run2_subject1_stand_10",
    "sprint1_subject2_stand_4525",
    "sprint1_subject4_start_run_5950",
    "sprint1_subject4_start_run_5440",
    "run2_subject4_start_run_2410",
    "run2_subject4_run_2470",
    "run2_subject4_run_7150",
    "run2_subject4_run_355",
    "run2_subject1_stop_run_1840",
    "walk2_subject1_stop_run_4690",
    "walk2_subject1_stop_walk_6790",
    "walk2_subject4_walk_4705",
    "walk2_subject4_walk_4985",
    "pushAndStumble1_subject5_step_back_2550",
    "pushAndStumble1_subject2_step_back_2775",
    "pushAndStumble1_subject5_step_back_1335",
    "pushAndStumble1_subject5_step_back_925",
    "pushAndStumble1_subject5_step_back_660",
    "pushAndStumble1_subject5_step_back_1050",
    "pushAndStumble1_subject5_step_back_330",
    "pushAndStumble1_subject5_step_back_1620",
    "pushAndStumble1_subject5_step_back_2195",
    "pushAndStumble1_subject5_step_back_3095",
    "pushAndStumble1_subject2_step_back_460",
    "pushAndStumble1_subject2_step_back_1055",
    "pushAndStumble1_subject2_step_back_1880",
    "pushAndStumble1_subject2_step_back_6675",
    "walk3_subject2_start_walk_6320",
    "walk3_subject2_start_walk_770",
    "run1_subject2_walk_6115",
    "walk1_subject2_walk_1675",
    "walk3_subject2_walk_3020",
    "walk1_subject2_walk_1835",
    "run1_subject5_walk_6820",
    "walk1_subject1_walk_2880",
    "walk3_subject2_walk_2545",
    "walk1_subject2_stop_walk_5800",
    "walk1_subject2_start_run_5890",
    "sprint1_subject2_start_run_800",
    "sprint1_subject2_start_run_4190",
    "sprint1_subject2_start_run_4620",
    "run1_subject2_start_run_4600",
    "run2_subject1_run_6970",
    "walk3_subject2_run_7150",
    "walk3_subject2_stop_run_7240",
    "run1_subject2_stop_run_4910",
    "walk1_subject2_stop_run_6250",
}

# Mirror sign tables matching Phase 1 teacher_env.CleanMotionBank
MIRROR_DOF_PERM = [
    0, 1, 2,      # abdomen x, y, z
    3, 4, 5,      # neck x, y, z
    10, 11, 12, 13,  # right arm <- left arm
    6, 7, 8, 9,      # left arm  <- right arm
    21, 22, 23, 24, 25, 26, 27,  # right leg <- left leg
    14, 15, 16, 17, 18, 19, 20,  # left leg  <- right leg
]
MIRROR_DOF_SIGN = np.array([
    -1, 1, -1,
    -1, 1, -1,
    -1, 1, -1, -1,
    -1, 1, -1, -1,
    -1, 1, -1, 1, -1, 1, -1,
    -1, 1, -1, 1, -1, 1, -1,
], dtype=np.float32)

KEY_MIRROR_PERM = [0, 1, 3, 2, 5, 4]


def _wrap_pi(a: float) -> float:
    return (a + math.pi) % (2.0 * math.pi) - math.pi


def _elu_np(x: np.ndarray) -> np.ndarray:
    return np.where(x >= 0.0, x, np.expm1(x)).astype(np.float32)


def _conv2d_s2_p1_np(x: np.ndarray, w: np.ndarray, b: np.ndarray) -> np.ndarray:
    """Exact Conv2d(kernel=3, stride=2, padding=1) matching PyTorch on CHW float32."""
    cin, h, wi = x.shape
    cout, wcin, kh, kw = w.shape
    assert cin == wcin and kh == 3 and kw == 3
    oh = (h + 2 - 3) // 2 + 1
    ow = (wi + 2 - 3) // 2 + 1
    padded = np.pad(x, ((0, 0), (1, 1), (1, 1)), mode="constant")
    out = np.empty((cout, oh, ow), dtype=np.float32)
    for oy in range(oh):
        iy = oy * 2
        for ox in range(ow):
            ix = ox * 2
            patch = padded[:, iy:iy + 3, ix:ix + 3]  # [cin, 3, 3]
            out[:, oy, ox] = np.tensordot(w, patch, axes=([1, 2, 3], [0, 1, 2])) + b
    return out


def eval_parkour_actor_np(
    tensors: Mapping[str, np.ndarray],
    vec_obs: np.ndarray,
    hf_21x21: np.ndarray,
) -> np.ndarray:
    """Exact NumPy forward pass of ParkourActor.forward_mean."""
    mean = tensors["vec_norm.mean"].astype(np.float32)
    var = tensors["vec_norm.var"].astype(np.float32)
    vn = np.clip((vec_obs.astype(np.float32) - mean) / np.sqrt(np.maximum(var, 0.01) + 1e-5), -5.0, 5.0)

    h = hf_21x21.astype(np.float32).reshape(1, HF_SIZE, HF_SIZE)
    h = _elu_np(_conv2d_s2_p1_np(h, tensors["hf_cnn.conv.0.weight"], tensors["hf_cnn.conv.0.bias"]))
    h = _elu_np(_conv2d_s2_p1_np(h, tensors["hf_cnn.conv.2.weight"], tensors["hf_cnn.conv.2.bias"]))
    h = _elu_np(_conv2d_s2_p1_np(h, tensors["hf_cnn.conv.4.weight"], tensors["hf_cnn.conv.4.bias"]))
    he = h.reshape(-1) @ tensors["hf_cnn.fc.weight"].T + tensors["hf_cnn.fc.bias"]

    x = np.concatenate([vn, he], axis=0).astype(np.float32)
    x = _elu_np(x @ tensors["trunk.0.weight"].T + tensors["trunk.0.bias"])
    x = _elu_np(x @ tensors["trunk.2.weight"].T + tensors["trunk.2.bias"])
    x = _elu_np(x @ tensors["trunk.4.weight"].T + tensors["trunk.4.bias"])
    mu = x @ tensors["mu.weight"].T + tensors["mu.bias"]
    return np.tanh(mu).astype(np.float32)


def write_tensor_file(
    path: Path,
    metadata: Mapping[str, object],
    tensors: Sequence[Tuple[str, np.ndarray]],
) -> str:
    """Write a SmallNet::TensorFile (JSON header line + contiguous little-endian float32)."""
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


KEY_BODY_IDS = [1, 2, 5, 8, 11, 14]
MIRROR_BODY_PERM = [
    0, 1, 2,
    6, 7, 8,
    3, 4, 5,
    12, 13, 14,
    9, 10, 11,
]


def _extract_clip_arrays(
    rp_all: np.ndarray,
    rr_wxyz_all: np.ndarray,
    dp_all: np.ndarray,
    bp_all: np.ndarray,
    start: int,
    length: int,
    mirror: bool,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    rp = rp_all[start:start + length].copy()
    rr = rr_wxyz_all[start:start + length].copy()
    dp = dp_all[start:start + length].copy()
    bp = bp_all[start:start + length].copy()
    if mirror:
        rp[:, 1] *= -1.0
        rr[:, 1] *= -1.0
        rr[:, 3] *= -1.0
        dp = dp[:, MIRROR_DOF_PERM] * MIRROR_DOF_SIGN[None, :]
        bp = bp[:, MIRROR_BODY_PERM, :]
        bp[:, :, 1] *= -1.0
    dt = 1.0 / 30.0
    lv = np.zeros_like(rp)
    if length >= 2:
        lv[:-1] = (rp[1:] - rp[:-1]) / dt
        lv[-1] = lv[-2]
    # Heading-local key body positions [L, 6, 3] -> [L, 18]
    w, x, y, z = rr[:, 0], rr[:, 1], rr[:, 2], rr[:, 3]
    yaw = np.arctan2(2.0 * (x * y + w * z), 1.0 - 2.0 * (y * y + z * z))
    cy = np.cos(-yaw)[:, None]
    sy = np.sin(-yaw)[:, None]
    rel = bp[:, KEY_BODY_IDS, :] - rp[:, None, :]
    kl = np.empty_like(rel, dtype=np.float32)
    kl[:, :, 0] = cy * rel[:, :, 0] - sy * rel[:, :, 1]
    kl[:, :, 1] = sy * rel[:, :, 0] + cy * rel[:, :, 1]
    kl[:, :, 2] = rel[:, :, 2]
    return (
        rp.astype(np.float32),
        rr.astype(np.float32),
        lv.astype(np.float32),
        dp.astype(np.float32),
        kl.reshape(length, 18).astype(np.float32),
    )


def build_loco_clip_bank(npz_path: Path, meta_path: Path, out_path: Path) -> Dict[str, int]:
    """Export curated LAFAN1 locomotion clips + 28-D Motion Matching index to .parkourclips."""
    meta = json.loads(meta_path.read_text())
    npz = np.load(npz_path)
    stand_pz = float(meta.get("stand_pz", 0.8789))

    rp_all = npz["root_pos"].astype(np.float32)
    rr_xyzw = npz["root_rot_xyzw"].astype(np.float32)
    rr_wxyz_all = np.concatenate([rr_xyzw[:, 3:4], rr_xyzw[:, 0:3]], axis=-1)
    dp_all = npz["dof_pos"].astype(np.float32)
    bp_all = npz["body_pos"].astype(np.float32)

    f_rp_list, f_rr_list, f_lv_list, f_dp_list, f_kl_list = [], [], [], [], []
    c_meta_list = []  # [start, len, kind_id, active_flag]
    clip_kinds: List[str] = []
    cursor = 0

    for i, c in enumerate(meta["clips"]):
        nm = c.get("name", f"clip_{i}")
        kind = c.get("sub_kind", "walk")
        kid = KIND_TO_ID.get(kind, 2)
        if nm in EXCLUDED_LOCO_CLIPS:
            continue
        start, length = int(c["start"]), int(c["length"])
        if length < 12:
            continue
        for do_mirror in (False, True):
            rp, rr, lv, dp, kl = _extract_clip_arrays(rp_all, rr_wxyz_all, dp_all, bp_all, start, length, do_mirror)
            f_rp_list.append(rp)
            f_rr_list.append(rr)
            f_lv_list.append(lv)
            f_dp_list.append(dp)
            f_kl_list.append(kl)
            c_meta_list.append([float(cursor), float(length), float(kid), 0.0])
            clip_kinds.append(kind)
            cursor += length

    f_rp = np.concatenate(f_rp_list, axis=0)
    f_rr = np.concatenate(f_rr_list, axis=0)
    f_lv = np.concatenate(f_lv_list, axis=0)
    f_dp = np.concatenate(f_dp_list, axis=0)
    f_kl = np.concatenate(f_kl_list, axis=0)
    c_meta = np.array(c_meta_list, dtype=np.float32)

    w, x, y, z = f_rr[:, 0], f_rr[:, 1], f_rr[:, 2], f_rr[:, 3]
    yaws = np.arctan2(2.0 * (x * y + w * z), 1.0 - 2.0 * (y * y + z * z)).astype(np.float32)

    feats = []
    q_meta = []  # [cid, frame, kind_id, spd, stop_dist, dy12, dy24, clip_end_spd, vx0, lat12]
    for cid, kind in enumerate(clip_kinds):
        s = int(c_meta[cid, 0])
        L = int(c_meta[cid, 1])
        kid = int(c_meta[cid, 2])
        margin = 32 if (kind in ("walk", "run") and L > 50) else 14
        max_f = L - margin
        if max_f <= 1:
            continue
        min_f = 1
        stop_f = L - 1
        if kind in ("stop_walk", "stop_run"):
            spds = np.linalg.norm(f_lv[s:s + L, :2], axis=-1)
            low = np.where(spds < 0.20)[0]
            stop_f = int(low[0]) if len(low) > 0 else (L - 15)
            min_f = max(1, stop_f - 45)
            max_f = min(max_f, max(min_f + 4, stop_f - 4))
        elif kind in ("start_walk", "start_run"):
            spds = np.linalg.norm(f_lv[s:s + L, :2], axis=-1)
            mov = np.where(spds > 0.25)[0]
            if len(mov) > 0:
                min_f = max(1, int(mov[0]) - 8)
                max_f = max(min_f + 4, max_f)

        end_spd = float(np.linalg.norm(f_lv[s + max(0, L - 10):s + L, :2], axis=-1).mean())
        for f in range(min_f, max_f):
            gi = s + f
            yaw = float(yaws[gi])
            c_, sn_ = math.cos(-yaw), math.sin(-yaw)

            def to_loc(v2: np.ndarray) -> np.ndarray:
                return np.array([c_ * v2[0] - sn_ * v2[1], sn_ * v2[0] + c_ * v2[1]], dtype=np.float32)

            d6 = to_loc(f_rp[gi + 6, :2] - f_rp[gi, :2])
            d12 = to_loc(f_rp[gi + 12, :2] - f_rp[gi, :2])
            if kind == "step_back" and float(d12[0]) > -0.15:
                continue
            v6 = to_loc(f_lv[gi + 6, :2])
            v0 = to_loc(f_lv[gi, :2])
            dy6 = _wrap_pi(float(yaws[gi + 6]) - yaw)
            dy12 = _wrap_pi(float(yaws[gi + 12]) - yaw)
            dy_feat = np.array([dy6, dy12, math.sin(dy12), math.cos(dy12) - 1.0], dtype=np.float32)

            rf_p = f_kl[gi, 12:15]
            lf_p = f_kl[gi, 15:18]
            rf_v = (rf_p[:2] - f_kl[gi - 1, 12:15][:2]) * 30.0
            lf_v = (lf_p[:2] - f_kl[gi - 1, 15:18][:2]) * 30.0

            qw, qx, qy, qz = f_rr[gi]
            pitch = math.asin(max(-1.0, min(1.0, 2.0 * (qw * qy - qz * qx))))
            roll = math.atan2(2.0 * (qw * qx + qy * qz), 1.0 - 2.0 * (qx * qx + qy * qy))
            dp_i = f_dp[gi]
            posture = np.array([pitch, roll, dp_i[15], dp_i[17], dp_i[22], dp_i[24]], dtype=np.float32)

            feat = np.concatenate([d6, d12, v6, v0, dy_feat, rf_p, lf_p, rf_v, lf_v, posture]).astype(np.float32)
            feats.append(feat)
            sdist = float(np.linalg.norm(f_rp[s + stop_f, :2] - f_rp[gi, :2])) if kind in ("stop_walk", "stop_run", "step_back") else 0.0
            gi24 = s + min(f + 24, L - 1)
            dy24 = abs(_wrap_pi(float(yaws[gi24]) - yaw))
            q_meta.append([
                float(cid), float(f), float(kid), float(np.linalg.norm(v0)),
                sdist, abs(dy12), dy24, end_spd, float(v0[0]), abs(float(d12[1])),
            ])

    feats_raw = np.stack(feats, axis=0).astype(np.float32)
    feat_std = np.maximum(feats_raw.std(axis=0), 0.08).astype(np.float32)
    feat_scale = (FEAT_WEIGHTS / feat_std).astype(np.float32)
    feats_scaled = (feats_raw * feat_scale[None, :]).astype(np.float32)
    feats_sq = np.sum(feats_scaled ** 2, axis=1).astype(np.float32)
    q_meta_arr = np.array(q_meta, dtype=np.float32)

    write_tensor_file(
        out_path,
        metadata={
            "format": FORMAT_CLIPS,
            "bank_kind": "loco",
            "stand_pz": stand_pz,
            "num_clips": int(c_meta.shape[0]),
            "num_frames": int(f_rp.shape[0]),
            "num_queries": int(q_meta_arr.shape[0]),
        },
        tensors=[
            ("c_meta", c_meta),
            ("f_rp", f_rp),
            ("f_rr", f_rr),
            ("f_lv", f_lv),
            ("f_dp", f_dp),
            ("f_kl", f_kl),
            ("feat_scale", feat_scale),
            ("q_feats_scaled", feats_scaled),
            ("q_feats_sq", feats_sq),
            ("q_meta", q_meta_arr),
        ],
    )
    return {"clips": int(c_meta.shape[0]), "frames": int(f_rp.shape[0]), "queries": int(q_meta_arr.shape[0])}


def build_parkour_clip_bank(npz_path: Path, meta_path: Path, out_path: Path) -> Dict[str, int]:
    """Export clean parkour specialist clips (acrobatics + climb) to .parkourclips."""
    meta = json.loads(meta_path.read_text())
    npz = np.load(npz_path)
    stand_pz = float(meta.get("stand_pz", 0.8789))

    rp_all = npz["root_pos"].astype(np.float32)
    rr_xyzw = npz["root_rot_xyzw"].astype(np.float32)
    rr_wxyz_all = np.concatenate([rr_xyzw[:, 3:4], rr_xyzw[:, 0:3]], axis=-1)
    dp_all = npz["dof_pos"].astype(np.float32)
    bp_all = npz["body_pos"].astype(np.float32)

    f_rp_list, f_rr_list, f_lv_list, f_dp_list, f_kl_list = [], [], [], [], []
    # c_meta rows: [start, len, skill_bit, scenario_id, obstacle_height_m, maneuver_kind_id]
    c_meta_list = []
    maneuver_names: List[str] = []
    kind_ids = {
        "roll_forward": 0,
        "fence_1hand": 1,
        "fence_2hand": 2,
        "table78_mantle": 3,
        "crate105_mantle": 4,
    }
    cursor = 0
    for i, c in enumerate(meta["clips"]):
        sub_kind = c.get("sub_kind", c.get("style", "roll_forward"))
        if sub_kind == "vault_1hand":
            sub_kind = "fence_1hand"
        elif sub_kind == "vault_2hand":
            sub_kind = "fence_2hand"
        elif sub_kind == "mantle":
            sub_kind = "table78_mantle" if float(c.get("obsh", 0.0)) < 0.9 else "crate105_mantle"
        skill_bit, default_scen = PARKOUR_KIND_TO_DOMAIN.get(sub_kind, (1, 0))
        scen = int(c.get("scen", default_scen))
        obsh = float(c.get("obsh", 0.0))
        mkid = kind_ids.get(sub_kind, 0)
        start, length = int(c["start"]), int(c["length"])
        if length < 12:
            continue
        rp, rr, lv, dp, kl = _extract_clip_arrays(rp_all, rr_wxyz_all, dp_all, bp_all, start, length, mirror=False)
        f_rp_list.append(rp)
        f_rr_list.append(rr)
        f_lv_list.append(lv)
        f_dp_list.append(dp)
        f_kl_list.append(kl)
        c_meta_list.append([float(cursor), float(length), float(skill_bit), float(scen), obsh, float(mkid)])
        maneuver_names.append(c.get("name", f"pk_{i}"))
        cursor += length

    f_rp = np.concatenate(f_rp_list, axis=0)
    f_rr = np.concatenate(f_rr_list, axis=0)
    f_lv = np.concatenate(f_lv_list, axis=0)
    f_dp = np.concatenate(f_dp_list, axis=0)
    f_kl = np.concatenate(f_kl_list, axis=0)
    c_meta = np.array(c_meta_list, dtype=np.float32)

    write_tensor_file(
        out_path,
        metadata={
            "format": FORMAT_CLIPS,
            "bank_kind": "parkour",
            "stand_pz": stand_pz,
            "num_clips": int(c_meta.shape[0]),
            "num_frames": int(f_rp.shape[0]),
            "clip_names": maneuver_names,
        },
        tensors=[
            ("c_meta", c_meta),
            ("f_rp", f_rp),
            ("f_rr", f_rr),
            ("f_lv", f_lv),
            ("f_dp", f_dp),
            ("f_kl", f_kl),
        ],
    )
    return {"clips": int(c_meta.shape[0]), "frames": int(f_rp.shape[0])}


def generate_fixture(out_dir: Path) -> None:
    """Create deterministic synthetic skill packs + clip banks + golden outputs (NumPy only)."""
    out_dir.mkdir(parents=True, exist_ok=True)
    golden_packs = {}

    specs = [
        ("loco", 0, 0.85, 101),
        ("acrobatics", 1, 1.0, 202),
        ("climb", 2, 1.0, 303),
    ]
    for domain, skill_bit, action_scale, seed in specs:
        rng = np.random.default_rng(seed)
        tensors: Dict[str, np.ndarray] = {}
        ordered: List[Tuple[str, np.ndarray]] = []
        for name, shape in REQUIRED_TENSOR_SHAPES.items():
            if name == "vec_norm.mean":
                arr = rng.normal(0.0, 0.25, size=shape).astype(np.float32)
            elif name == "vec_norm.var":
                arr = rng.uniform(0.002, 2.0, size=shape).astype(np.float32)  # tests min=0.01 clamp!
            elif name.endswith(".bias"):
                arr = rng.normal(0.0, 0.08, size=shape).astype(np.float32)
            else:
                fan_in = int(np.prod(shape[1:]))
                arr = rng.normal(0.0, 1.0 / math.sqrt(max(fan_in, 1)), size=shape).astype(np.float32)
            tensors[name] = arr
            ordered.append((name, arr))

        net_path = out_dir / f"{domain}.parkournet"
        digest = write_tensor_file(
            net_path,
            metadata={
                "format": FORMAT_NET,
                "domain": domain,
                "skill_bit": skill_bit,
                "vec_dim": VEC_DIM,
                "act_dim": ACT_DIM,
                "hf_size": HF_SIZE,
                "action_scale": action_scale,
                "checkpoint_sha256": f"fixture-{domain}-{digest_seed(seed)}",
            },
            tensors=ordered,
        )

        # Generate 3 deterministic input cases (including extremes that exercise ELU<0 and RunningNorm clamp)
        cases = []
        case_rng = np.random.default_rng(seed + 1000)
        for ci in range(3):
            if ci == 0:
                vec = np.zeros(VEC_DIM, dtype=np.float32)
                hf = np.full((HF_SIZE, HF_SIZE), -0.88, dtype=np.float32)
            elif ci == 1:
                vec = case_rng.normal(0.0, 1.5, size=(VEC_DIM,)).astype(np.float32)
                hf = case_rng.uniform(-1.5, 1.5, size=(HF_SIZE, HF_SIZE)).astype(np.float32)
            else:
                vec = case_rng.normal(0.0, 6.0, size=(VEC_DIM,)).astype(np.float32)  # triggers [-5, 5] clamp
                hf = np.linspace(-2.0, 2.5, HF_SIZE * HF_SIZE, dtype=np.float32).reshape(HF_SIZE, HF_SIZE)
            act = eval_parkour_actor_np(tensors, vec, hf)
            cases.append({
                "vec_obs": vec.tolist(),
                "hf": hf.reshape(-1).tolist(),
                "expected_action": act.tolist(),
            })
        golden_packs[domain] = {
            "path": str(net_path),
            "skill_bit": skill_bit,
            "action_scale": action_scale,
            "payload_sha256": digest,
            "cases": cases,
        }

    # Tiny deterministic loco & parkour clip banks for C++ router / handoff contract tests
    _write_fixture_clips(out_dir)

    golden_path = out_dir / "golden.json"
    golden_path.write_text(json.dumps({"format": FORMAT_NET, "packs": golden_packs}, separators=(",", ":")))


def digest_seed(seed: int) -> str:
    return hashlib.sha256(str(seed).encode("ascii")).hexdigest()[:16]


def _write_fixture_clips(out_dir: Path) -> None:
    # 2 synthetic loco clips: clip 0 = calm stand (60f), clip 1 = steady forward walk 1.35 m/s (60f)
    n_f = 60
    stand_rp = np.tile(np.array([0.0, 0.0, 0.8789], dtype=np.float32), (n_f, 1))
    stand_rr = np.tile(np.array([1.0, 0.0, 0.0, 0.0], dtype=np.float32), (n_f, 1))
    stand_lv = np.zeros((n_f, 3), dtype=np.float32)
    stand_dp = np.zeros((n_f, ACT_DIM), dtype=np.float32)
    stand_dp[:, 6] = 1.35
    stand_dp[:, 10] = -1.35
    stand_kl = np.tile(np.array([
        0.0, 0.0, 0.35, 0.0, 0.0, 0.72,
        0.05, -0.25, 0.0, 0.05, 0.25, 0.0,
        0.0, -0.11, -0.84, 0.0, 0.11, -0.84,
    ], dtype=np.float32), (n_f, 1))

    t = np.arange(n_f, dtype=np.float32) / 30.0
    walk_rp = np.stack([1.35 * t, np.zeros_like(t), np.full_like(t, 0.87)], axis=-1).astype(np.float32)
    walk_rr = stand_rr.copy()
    walk_lv = np.tile(np.array([1.35, 0.0, 0.0], dtype=np.float32), (n_f, 1))
    walk_dp = stand_dp.copy()
    walk_dp[:, 15] = -0.35 * np.sin(2.0 * math.pi * t * 1.6)
    walk_dp[:, 22] = 0.35 * np.sin(2.0 * math.pi * t * 1.6)
    walk_kl = stand_kl.copy()

    c_meta = np.array([
        [0.0, float(n_f), 0.0, 0.0],     # stand
        [float(n_f), float(n_f), 2.0, 0.0],  # walk
    ], dtype=np.float32)
    f_rp = np.concatenate([stand_rp, walk_rp], axis=0)
    f_rr = np.concatenate([stand_rr, walk_rr], axis=0)
    f_lv = np.concatenate([stand_lv, walk_lv], axis=0)
    f_dp = np.concatenate([stand_dp, walk_dp], axis=0)
    f_kl = np.concatenate([stand_kl, walk_kl], axis=0)

    # 2 query entries (1 stand frame, 1 walk frame)
    q_feats = np.zeros((2, 28), dtype=np.float32)
    q_feats[0, 12:18] = stand_kl[0, 12:18]
    q_feats[1, 0:2] = [1.35 * 0.20, 0.0]
    q_feats[1, 2:4] = [1.35 * 0.40, 0.0]
    q_feats[1, 4:6] = [1.35, 0.0]
    q_feats[1, 6:8] = [1.35, 0.0]
    q_feats[1, 12:18] = walk_kl[0, 12:18]
    feat_scale = np.ones(28, dtype=np.float32)
    q_feats_scaled = q_feats * feat_scale[None, :]
    q_feats_sq = np.sum(q_feats_scaled ** 2, axis=1).astype(np.float32)
    q_meta = np.array([
        [0.0, 5.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0],
        [1.0, 5.0, 2.0, 1.35, 0.0, 0.0, 0.0, 1.35, 1.35, 0.0],
    ], dtype=np.float32)

    write_tensor_file(
        out_dir / "loco.parkourclips",
        metadata={
            "format": FORMAT_CLIPS,
            "bank_kind": "loco",
            "stand_pz": 0.8789,
            "num_clips": 2,
            "num_frames": int(f_rp.shape[0]),
            "num_queries": 2,
        },
        tensors=[
            ("c_meta", c_meta),
            ("f_rp", f_rp),
            ("f_rr", f_rr),
            ("f_lv", f_lv),
            ("f_dp", f_dp),
            ("f_kl", f_kl),
            ("feat_scale", feat_scale),
            ("q_feats_scaled", q_feats_scaled),
            ("q_feats_sq", q_feats_sq),
            ("q_meta", q_meta),
        ],
    )

    # 3 synthetic parkour clips: roll_forward (skill 1, scen 0), fence_1hand (skill 1, scen 1), crate105 (skill 2, scen 3)
    pk_len = 45
    pk_t = np.linspace(0.0, 1.0, pk_len, dtype=np.float32)
    roll_rp = np.stack([2.0 * pk_t, np.zeros_like(pk_t), 0.88 - 0.35 * np.sin(math.pi * pk_t)], axis=-1).astype(np.float32)
    fence_rp = np.stack([-1.0 + 2.5 * pk_t, np.zeros_like(pk_t), 0.88 + 0.45 * np.sin(math.pi * pk_t)], axis=-1).astype(np.float32)
    crate_rp = np.stack([-0.6 + 1.1 * pk_t, np.zeros_like(pk_t), 0.88 + 1.05 * pk_t], axis=-1).astype(np.float32)
    pk_rp = np.concatenate([roll_rp, fence_rp, crate_rp], axis=0)
    pk_rr = np.tile(np.array([1.0, 0.0, 0.0, 0.0], dtype=np.float32), (3 * pk_len, 1))
    pk_lv = np.zeros((3 * pk_len, 3), dtype=np.float32)
    pk_dp = np.tile(stand_dp[0], (3 * pk_len, 1))
    pk_kl = np.tile(stand_kl[0], (3 * pk_len, 1))
    pk_cmeta = np.array([
        [0.0, float(pk_len), 1.0, 0.0, 0.0, 0.0],
        [float(pk_len), float(pk_len), 1.0, 1.0, 0.90, 1.0],
        [float(2 * pk_len), float(pk_len), 2.0, 3.0, 1.05, 4.0],
    ], dtype=np.float32)
    write_tensor_file(
        out_dir / "parkour.parkourclips",
        metadata={
            "format": FORMAT_CLIPS,
            "bank_kind": "parkour",
            "stand_pz": 0.8789,
            "num_clips": 3,
            "num_frames": int(pk_rp.shape[0]),
            "clip_names": ["fixture_roll", "fixture_fence_1h", "fixture_crate105"],
        },
        tensors=[
            ("c_meta", pk_cmeta),
            ("f_rp", pk_rp),
            ("f_rr", pk_rr),
            ("f_lv", pk_lv),
            ("f_dp", pk_dp),
            ("f_kl", pk_kl),
        ],
    )


def export_real(args: argparse.Namespace) -> None:
    import torch

    out_dir = Path(args.out).expanduser().resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    pack_specs = [
        ("loco", 0, 0.85, Path(args.loco)),
        ("acrobatics", 1, 1.0, Path(args.acrobatics)),
        ("climb", 2, 1.0, Path(args.climb)),
    ]

    golden_packs = {}
    for domain, skill_bit, action_scale, ckpt_path in pack_specs:
        raw_bytes = ckpt_path.read_bytes()
        ckpt_sha = hashlib.sha256(raw_bytes).hexdigest()
        ck = torch.load(ckpt_path, map_location="cpu", weights_only=False)
        sd = ck["actor_state"]

        tensors: Dict[str, np.ndarray] = {}
        ordered: List[Tuple[str, np.ndarray]] = []
        for name, expected_shape in REQUIRED_TENSOR_SHAPES.items():
            if name not in sd:
                raise KeyError(f"{ckpt_path}: missing tensor {name}")
            arr = sd[name].detach().cpu().float().numpy()
            if tuple(arr.shape) != expected_shape:
                raise ValueError(f"{ckpt_path}: tensor {name} shape {arr.shape} != {expected_shape}")
            tensors[name] = arr
            ordered.append((name, arr))

        net_path = out_dir / f"{domain}.parkournet"
        payload_sha = write_tensor_file(
            net_path,
            metadata={
                "format": FORMAT_NET,
                "domain": domain,
                "skill_bit": skill_bit,
                "vec_dim": VEC_DIM,
                "act_dim": ACT_DIM,
                "hf_size": HF_SIZE,
                "action_scale": action_scale,
                "checkpoint_sha256": ckpt_sha,
            },
            tensors=ordered,
        )

        # Verify NumPy vs PyTorch exact parity and save golden reference vectors
        rng = np.random.default_rng(7000 + skill_bit)
        cases = []
        max_pt_err = 0.0
        for ci in range(3):
            if ci == 0:
                vec = np.zeros(VEC_DIM, dtype=np.float32)
                hf = np.full((HF_SIZE, HF_SIZE), -0.88, dtype=np.float32)
            elif ci == 1:
                vec = rng.normal(0.0, 1.0, size=(VEC_DIM,)).astype(np.float32)
                hf = rng.uniform(-1.0, 1.0, size=(HF_SIZE, HF_SIZE)).astype(np.float32)
            else:
                vec = rng.normal(0.0, 3.0, size=(VEC_DIM,)).astype(np.float32)
                hf = np.linspace(-1.5, 1.5, HF_SIZE * HF_SIZE, dtype=np.float32).reshape(HF_SIZE, HF_SIZE)

            # PyTorch reference
            with torch.no_grad():
                tv = torch.from_numpy(vec).unsqueeze(0)
                thf = torch.from_numpy(hf).reshape(1, 1, HF_SIZE, HF_SIZE)
                vn = torch.clamp((tv - sd["vec_norm.mean"]) / torch.sqrt(sd["vec_norm.var"].clamp(min=0.01) + 1e-5), -5.0, 5.0)
                c0 = torch.nn.functional.elu(torch.nn.functional.conv2d(thf, sd["hf_cnn.conv.0.weight"], sd["hf_cnn.conv.0.bias"], stride=2, padding=1))
                c2 = torch.nn.functional.elu(torch.nn.functional.conv2d(c0, sd["hf_cnn.conv.2.weight"], sd["hf_cnn.conv.2.bias"], stride=2, padding=1))
                c4 = torch.nn.functional.elu(torch.nn.functional.conv2d(c2, sd["hf_cnn.conv.4.weight"], sd["hf_cnn.conv.4.bias"], stride=2, padding=1))
                he = torch.nn.functional.linear(c4.flatten(1), sd["hf_cnn.fc.weight"], sd["hf_cnn.fc.bias"])
                h = torch.cat([vn, he], dim=-1)
                h = torch.nn.functional.elu(torch.nn.functional.linear(h, sd["trunk.0.weight"], sd["trunk.0.bias"]))
                h = torch.nn.functional.elu(torch.nn.functional.linear(h, sd["trunk.2.weight"], sd["trunk.2.bias"]))
                h = torch.nn.functional.elu(torch.nn.functional.linear(h, sd["trunk.4.weight"], sd["trunk.4.bias"]))
                pt_act = torch.tanh(torch.nn.functional.linear(h, sd["mu.weight"], sd["mu.bias"]))[0].numpy()

            np_act = eval_parkour_actor_np(tensors, vec, hf)
            max_pt_err = max(max_pt_err, float(np.max(np.abs(pt_act - np_act))))
            cases.append({
                "vec_obs": vec.tolist(),
                "hf": hf.reshape(-1).tolist(),
                "expected_action": pt_act.tolist(),
            })

        assert max_pt_err < 1e-5, f"{domain}: PyTorch vs NumPy mismatch {max_pt_err}"
        print(f"Exported {net_path.name}: {net_path.stat().st_size / 1e6:.2f} MB | pt_vs_np_err={max_pt_err:.2e} | sha={ckpt_sha[:12]}")
        golden_packs[domain] = {
            "path": str(net_path),
            "skill_bit": skill_bit,
            "action_scale": action_scale,
            "payload_sha256": payload_sha,
            "cases": cases,
        }

    loco_stats = build_loco_clip_bank(
        Path(args.loco_npz),
        Path(args.loco_npz).with_suffix(".json"),
        out_dir / "loco.parkourclips",
    )
    pk_stats = build_parkour_clip_bank(
        Path(args.parkour_npz),
        Path(args.parkour_npz).with_suffix(".json"),
        out_dir / "parkour.parkourclips",
    )
    print(f"Exported loco.parkourclips: {loco_stats} ({(out_dir / 'loco.parkourclips').stat().st_size / 1e6:.2f} MB)")
    print(f"Exported parkour.parkourclips: {pk_stats} ({(out_dir / 'parkour.parkourclips').stat().st_size / 1e6:.2f} MB)")

    (out_dir / "golden.json").write_text(json.dumps({"format": FORMAT_NET, "packs": golden_packs}, separators=(",", ":")))
    print(f"Wrote golden parity vectors to {out_dir / 'golden.json'}")


def main(argv: Optional[Sequence[str]] = None) -> int:
    p = argparse.ArgumentParser(description="Export OpenGothic Parkour Skill Packs")
    sub = p.add_subparsers(dest="cmd", required=True)

    pf = sub.add_parser("fixture", help="Generate deterministic NumPy-only test fixture")
    pf.add_argument("out_dir", type=Path)

    pe = sub.add_parser("export", help="Export real PyTorch checkpoints and clip banks")
    pe.add_argument("--loco", required=True)
    pe.add_argument("--acrobatics", required=True)
    pe.add_argument("--climb", required=True)
    pe.add_argument("--loco-npz", required=True)
    pe.add_argument("--parkour-npz", required=True)
    pe.add_argument("--out", default=str(Path.home() / ".local/share/gothic-ai/parkour"))

    args = p.parse_args(argv)
    if args.cmd == "fixture":
        generate_fixture(args.out_dir)
        return 0
    if args.cmd == "export":
        export_real(args)
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
