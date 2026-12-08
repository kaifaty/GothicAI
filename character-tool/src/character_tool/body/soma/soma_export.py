"""Export SOMA-X Hero body + V9 outfit into OpenGothic MDM, 110-joint MDH, render-rigs.json, and 4K DDS PBR.

Usage:
    uv run --with numpy --with pillow --with scipy python3 -m character_tool.body.soma.soma_export \
        --run ~/.local/share/gothic-ai/soma-x/hero-run-1 \
        --mdh <HUMANS.MDH.json> \
        --orig-mdm <HUM_BODY_NAKED0.MDM.json> \
        --head-skin <content/materials/head/skin.dds> \
        --out <staging_content_dir>
"""
from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter

from .. import dds, fit
from .soma_archetype import (
    apply_archetype_sculpt,
    build_arm_anchors,
    fit_garment_shoulder_drape,
    fit_garment_torso_depth,
    get_archetype,
    normalize_arm_points,
    reparent_neck2_twist,
)
from .soma_garment_fit import fit_garment_to_body
from .soma_head_stitch import stitch_head_and_soma_body
from .soma_pose_audit import audit_and_tuck_poses, write_pose_audit
from .soma_skin_textures import (
    build_realistic_body_skin,
    make_detail_normal_skin,
    rasterize_skin_zones,
)
from .soma_skin_transfer import fold_top4_weights, refine_garment_weights, smooth_neck_twist_weights
from .verify_garment import verify_garment, write_garment_verify

FLOOR = fit.FLOOR  # 99.95 cm
F_MIRROR = np.diag([-1.0, 1.0, 1.0])


def _to_lin(c: np.ndarray) -> np.ndarray:
    c = np.clip(np.asarray(c, dtype=np.float64), 0.0, 1.0)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def _to_srgb(c: np.ndarray) -> np.ndarray:
    c = np.clip(np.asarray(c, dtype=np.float64), 0.0, 1.0)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * (c ** (1.0 / 2.4)) - 0.055)


def _rot_between(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    a = a / max(np.linalg.norm(a), 1e-12)
    b = b / max(np.linalg.norm(b), 1e-12)
    v = np.cross(a, b)
    c = float(np.clip(a @ b, -1.0, 1.0))
    nv = float(np.linalg.norm(v))
    if nv < 1e-9:
        return np.eye(3, dtype=np.float64)
    axis = v / nv
    ang = float(np.arctan2(nv, c))
    x, y, z = axis
    K = np.array([[0.0, -z, y], [z, 0.0, -x], [-y, x, 0.0]], dtype=np.float64)
    return np.eye(3) + np.sin(ang) * K + (1.0 - np.cos(ang)) * (K @ K)


def _mat_to_quat_wxyz(R: np.ndarray) -> list[float]:
    tr = R[0, 0] + R[1, 1] + R[2, 2]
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
    q = np.array([w, x, y, z], dtype=np.float64)
    q /= max(np.linalg.norm(q), 1e-12)
    return q.tolist()


def _toksvig_roughness(normal_xyz: np.ndarray, base_rough: np.ndarray, sigma: float = 1.2) -> np.ndarray:
    """Fold sub-texel normal variance into perceptual roughness (Toksvig 2005)."""
    nx = gaussian_filter(normal_xyz[..., 0].astype(np.float32), sigma=sigma, mode="nearest")
    ny = gaussian_filter(normal_xyz[..., 1].astype(np.float32), sigma=sigma, mode="nearest")
    nz = gaussian_filter(normal_xyz[..., 2].astype(np.float32), sigma=sigma, mode="nearest")
    r_len = np.clip(np.sqrt(nx * nx + ny * ny + nz * nz), 1e-3, 1.0)
    var = np.maximum(0.0, (1.0 - r_len) / r_len)
    alpha2 = np.square(np.square(np.clip(base_rough, 0.08, 0.98)))
    alpha2_aa = np.clip(alpha2 + 0.5 * var, 0.0004, 0.96)
    return np.clip(np.power(alpha2_aa, 0.25), 0.12, 0.97).astype(np.float32)


def _process_normal_png(path: Path, flip_y: bool = True, strength: float = 1.0) -> np.ndarray:
    """Load Blender Cycles tangent-space normal PNG -> [-1..1] float32 with OpenGL->Vulkan -Y flip & soft tanh."""
    img = np.asarray(Image.open(path).convert("RGB"), dtype=np.float32) / 255.0
    n = img * 2.0 - 1.0
    if flip_y:
        n[..., 1] *= -1.0
    if strength != 1.0:
        n[..., :2] *= strength
    # Soft tanh compression prevents extreme 90-deg grazing normal artifacts while keeping fine relief crisp
    xy_len = np.linalg.norm(n[..., :2], axis=-1, keepdims=True)
    xy_clamped = np.tanh(xy_len / 0.88) * 0.88
    n[..., :2] = np.where(xy_len > 1e-6, n[..., :2] * (xy_clamped / np.maximum(xy_len, 1e-6)), 0.0)
    n[..., 2] = np.sqrt(np.maximum(0.04, 1.0 - np.sum(n[..., :2] ** 2, axis=-1)))
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
    return n


def _make_detail_normal_cloth(size: int = 512) -> np.ndarray:
    """Generate seamless tileable coarse medieval woven wool/linen + micro-fiber normal map (Vulkan -Y)."""
    y, x = np.mgrid[0:size, 0:size].astype(np.float32) / size
    tau = 2.0 * np.pi
    # Basket/plain weave warp & weft threads (48 threads per tile) + organic yarn twist variation
    freq = 48.0
    warp = np.sin(tau * freq * x) * (0.6 + 0.4 * np.cos(tau * freq * y))
    weft = np.sin(tau * freq * y) * (0.6 - 0.4 * np.cos(tau * freq * x))
    # Subtle multi-frequency hand-loomed slub irregularity
    slub = 0.25 * np.sin(tau * 12.0 * x + 0.7 * np.sin(tau * 6.0 * y)) + \
           0.20 * np.sin(tau * 16.0 * y + 0.5 * np.cos(tau * 8.0 * x))
    h = 0.55 * (warp + weft) + slub
    gx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.42
    gy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.42
    n = np.stack([-gx, gy, np.ones_like(h)], axis=-1)
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
    return n.astype(np.float32)


def _make_detail_normal_skin(size: int = 512) -> np.ndarray:
    """Backward-compatible wrapper returning concave-pore + Langer-line detail normal map (Vulkan -Y)."""
    return make_detail_normal_skin(size=size)


def _sample_head_neck_linear(head_skin_path: Path) -> np.ndarray:
    """Sample median linear RGB of the lower neck region of hero-head-v2 skin map."""
    img = np.asarray(Image.open(head_skin_path).convert("RGB"), dtype=np.float64) / 255.0
    h, w, _ = img.shape
    # ICT-FaceKit head UV places neck/jaw skin in the lower-central band; filter strictly to skin-colored texels
    patch = img[int(h * 0.72):int(h * 0.94), int(w * 0.25):int(w * 0.75)]
    luma = 0.2126 * patch[..., 0] + 0.7152 * patch[..., 1] + 0.0722 * patch[..., 2]
    skin_m = (luma > 0.20) & (patch[..., 0] > patch[..., 1]) & (patch[..., 1] > patch[..., 2])
    if skin_m.sum() < 200:
        skin_m = luma > 0.15
    lin = _to_lin(patch[skin_m])
    med = np.median(lin, axis=0)
    print(f"[skin-match] Head neck linear median RGB = {med.round(4)} (sRGB={_to_srgb(med).round(3)})")
    return med


def _resample_weights_from_body(
    garment_co: np.ndarray,
    body_co: np.ndarray,
    body_ji: np.ndarray,
    body_jw: np.ndarray,
    k: int = 4,
) -> tuple[np.ndarray, np.ndarray]:
    """Transfer raw skinning weights from canonical body_co onto aligned garment_co with L/R side separation."""
    from scipy.spatial import cKDTree

    g = np.asarray(garment_co, dtype=np.float64)
    b = np.asarray(body_co, dtype=np.float64)
    # 4th coordinate separates left (+X) vs right (-X) below torso crotch/arms so inner thighs never cross-bleed
    g_tag = np.where(np.abs(g[:, 0]) > 1.5, np.sign(g[:, 0]) * 12.0, 0.0)
    b_tag = np.where(np.abs(b[:, 0]) > 1.5, np.sign(b[:, 0]) * 12.0, 0.0)
    tree = cKDTree(np.column_stack([b, b_tag]))
    dists, idxs = tree.query(np.column_stack([g, g_tag]), k=k)
    inv_d = 1.0 / np.maximum(dists, 0.25)
    inv_d /= inv_d.sum(axis=1, keepdims=True)
    m = body_ji.shape[1]
    out_ji = body_ji[idxs].reshape(len(g), k * m).astype(np.int32)
    out_jw = (body_jw[idxs].astype(np.float64) * inv_d[:, :, None]).reshape(len(g), k * m).astype(np.float32)
    return out_ji, out_jw


def _validate_canonical_mdh(nodes: list[dict], canonical_mdh_path: Path, atol: float = 1e-3) -> None:
    """Verify exported skeleton nodes match an already-installed canonical MDH bind pose."""
    canon = json.loads(Path(canonical_mdh_path).read_text(encoding="utf-8"))
    c_nodes = canon.get("data", {}).get("nodes", [])
    if len(c_nodes) != len(nodes):
        raise ValueError(
            f"Canonical rig {canonical_mdh_path} has {len(c_nodes)} bones, "
            f"but current export has {len(nodes)}; pass a distinct --rig-name instead."
        )
    max_diff = 0.0
    worst_bone = ""
    for n_cur, n_can in zip(nodes, c_nodes):
        if n_cur["name"] != n_can["name"] or int(n_cur["parent_index"]) != int(n_can["parent_index"]):
            raise ValueError(
                f"Canonical rig hierarchy mismatch at {n_cur['name']!r} vs {n_can['name']!r}; "
                f"pass a distinct --rig-name instead."
            )
        diff = float(np.max(np.abs(np.asarray(n_cur["transform"], dtype=np.float64) - np.asarray(n_can["transform"], dtype=np.float64))))
        if diff > max_diff:
            max_diff = diff
            worst_bone = n_cur["name"]
    if max_diff > atol:
        raise ValueError(
            f"Bind pose mismatch against canonical rig {canonical_mdh_path} "
            f"(bone={worst_bone!r}, max_diff={max_diff:.4f} > {atol}); "
            f"reuse the canonical fitted_soma.npz or omit --shared-rig-mdh to isolate this armor's rig."
        )


def _resolve_rig_name(
    mesh_name: str,
    *,
    is_armor: bool,
    rig_name: str | None = None,
    shared_rig_mdh: Path | None = None,
) -> str:
    """Resolve output rig name, isolating independent armor exports from HUM_RIG_SOMA."""
    if rig_name:
        return rig_name
    if shared_rig_mdh is not None:
        name = Path(shared_rig_mdh).name
        for suffix in (".MDH.json", ".mdh.json", ".MDH", ".mdh", ".json"):
            if name.endswith(suffix):
                name = name[:-len(suffix)]
                break
        return name or "HUM_RIG_SOMA"
    if is_armor:
        return f"HUM_RIG_SOMA_{Path(mesh_name).stem.upper()}"
    return "HUM_RIG_SOMA"


def export_hero(
    run_dir: Path,
    mdh_path: Path,
    orig_mdm_path: Path,
    head_skin_path: Path | None,
    out_root: Path,
    body_variant: str = "9",
    build_scale: tuple[float, float, float] | None = None,
    archetype_name: str = "gothic_male_hero",
    skip_dds: bool = False,
    auto_tuck: bool = True,
    head_glb_path: Path | None = None,
    head_glb_out: Path | None = None,
    garment_fit: str = "auto",
    garment_layer: str = "leather",
    mesh_name: str = "HUM_BODY_HERO.MDM",
    outfit_mat: str = "OWN_HERO_OUTFIT_V9",
    mat_folder: str = "own-hero-soma",
    shared_skin: bool = False,
    is_armor: bool = False,
    sheen: float = 0.42,
    detail_strength: float = 0.30,
    rig_name: str | None = None,
    shared_rig_mdh: Path | None = None,
) -> None:
    arch = get_archetype(archetype_name)
    if build_scale is None:
        build_scale = arch.build_scale

    meta = json.loads((run_dir / "alignment.json").read_text(encoding="utf-8"))
    fitted = dict(np.load(run_dir / "fitted_soma.npz", allow_pickle=True))
    joint_names = [str(x) for x in fitted["joint_names"]]
    parent_indices = reparent_neck2_twist(joint_names, fitted["parent_indices"].astype(int).tolist())
    bt_soma_raw = fitted["bind_transforms"].astype(np.float64).copy()  # unscaled SOMA cm (for pose audit!)
    bt_soma = bt_soma_raw.copy()
    sidx = {n: i for i, n in enumerate(joint_names)}

    # Apply heroic Gothic 2 athletic build proportions (sx, sy, sz) uniformly to BOTH mesh vertices and
    # all 110 joint bind positions (keeping bone rotations strictly orthonormal so zero shear enters skinning!).
    sc = np.array(build_scale, dtype=np.float64)
    bt_soma[:, :3, 3] *= sc[None, :]

    # Normalize SOMA-X arm length (~61.3 cm -> ~55.8 cm matching Gothic 2's 55.7 cm!) along the
    # shoulder->elbow->wrist chain while keeping hands/fingers 100% unscaled and keeping sleeves/bracers locked!
    arm_anchors = build_arm_anchors(bt_soma, joint_names)
    bt_soma[:, :3, 3] = normalize_arm_points(bt_soma[:, :3, 3], arm_anchors, arch.arm_len_scale)

    # Load Gothic HUMANS.MDH
    g_names, _g_parent, _g_local, g_glob = fit.load_skeleton(mdh_path)
    gi = {n: i for i, n in enumerate(g_names)}
    G = lambda n: g_glob[gi[n]]
    hum = json.loads(mdh_path.read_text(encoding="utf-8"))["data"]

    # Align SOMA Hips Z onto Gothic BIP01 PELVIS Z
    hips_soma = bt_soma[sidx["Hips"], :3, 3]
    tz = float(G("BIP01 PELVIS")[2, 3] - hips_soma[2])

    def s2g_pos(p: np.ndarray, apply_scale: bool = False) -> np.ndarray:
        p = np.asarray(p, dtype=np.float64)
        if apply_scale:
            p = normalize_arm_points(p * sc, arm_anchors, arch.arm_len_scale)
        return np.stack([-p[..., 0], p[..., 1] - FLOOR, p[..., 2] + tz], axis=-1)

    # Convert all 110 SOMA-X bind transforms into Gothic HUMANS.MDH model space (det = +1)
    rig_bind: list[np.ndarray] = []
    for j in range(len(joint_names)):
        M = np.eye(4, dtype=np.float64)
        M[:3, :3] = F_MIRROR @ bt_soma[j, :3, :3] @ F_MIRROR
        if j == 0:  # Root at Gothic floor origin
            M[:3, 3] = np.array([0.0, -FLOOR, tz], dtype=np.float64)
        else:
            M[:3, 3] = s2g_pos(bt_soma[j, :3, 3])
        rig_bind.append(M)

    # --- Write HUM_BODY_HERO.MDM (2 draw calls: skin + outfit_v9!) ---
    src_mdm = json.loads(orig_mdm_path.read_text(encoding="utf-8"))
    mat_template = dict(src_mdm["data"]["meshes"][0]["mesh"]["materials"][0])
    bin_ = bytearray()

    def block(arr: bytes, count: int) -> dict:
        off = len(bin_)
        bin_.extend(arr)
        return {"offset": off, "count": count}

    def obb(points: np.ndarray) -> dict:
        lo, hi = points.min(0), points.max(0)
        return {
            "center": ((lo + hi) / 2).tolist(),
            "axes": [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]],
            "half_width": ((hi - lo) / 2 + 1e-4).tolist(),
            "children": [],
        }

    # --- Load parts, apply Smart Garment Weight Transfer + Hierarchical Top-4 + 6-Pose Extreme Audit & Auto-Tuck ---
    skin_d = dict(np.load(run_dir / "body_skin.npz", allow_pickle=True))
    outfit_d = dict(np.load(run_dir / "outfit_v9.npz", allow_pickle=True))

    hips_id = sidx.get("Hips", 0)
    skin_ji_src = skin_d.get("joint_indices_raw", skin_d["joint_indices"])
    skin_jw_src = skin_d.get("joint_weights_raw", skin_d["joint_weights"])
    skin_ji_src, skin_jw_src = smooth_neck_twist_weights(
        skin_d["co"], skin_ji_src, skin_jw_src, joint_names, bt_soma_raw
    )
    skin_j4, skin_w4 = fold_top4_weights(skin_ji_src, skin_jw_src, parent_indices, fallback_joint=hips_id)

    # Keep body skin and garment strictly aligned on the same archetype sculpt:
    # - Normal flow (soma_fit -> soma_blender_bake -> soma_export): fitted_soma.npz already carries
    #   'archetype' == archetype_name, so body_skin.npz is sculpted and outfit_v9.npz receives the
    #   matching smooth displacement field here (or no sculpt when archetype == 'none').
    # - Unsculpted run (soma_fit --archetype none): apply the selected archetype sculpt to BOTH body
    #   skin and garment consistently (no-op when archetype == 'none').
    # - Mismatched archetype: fail fast instead of exporting a body/garment mismatch.
    stored_arch = str(fitted["archetype"]) if "archetype" in fitted else None
    if stored_arch is not None and stored_arch != arch.name:
        raise ValueError(
            f"fitted_soma.npz was sculpted with archetype {stored_arch!r}, but --archetype {arch.name!r} "
            f"was requested. Re-run apply_archetype_to_run(run_dir, {arch.name!r}) and soma_blender_bake.py "
            f"--skip-skin-bake --reuse-outfit first."
        )
    skin_co_in = skin_d["co"]
    if stored_arch is None and arch.name != "none":
        skin_co_in, _ = apply_archetype_sculpt(skin_co_in, bt_soma_raw, joint_names, arch)

    outfit_ji_src = outfit_d.get("joint_indices_raw", outfit_d["joint_indices"])
    outfit_jw_src = outfit_d.get("joint_weights_raw", outfit_d["joint_weights"])
    full_body_co = fitted["verts_outfit"]
    body_tris = fitted["triangles"] if "triangles" in fitted else None
    met_path = run_dir / "bake" / "outfit_metallic.png"
    is_canonical_run = bool(meta.get("canonical_run"))
    if arch.name != "none" or (garment_fit == "auto" and is_canonical_run):
        if garment_fit == "auto":
            pre_path = run_dir / "fitted_soma_pre_sculpt.npz"
            pre_body = np.load(pre_path, allow_pickle=True)["verts_outfit"] if pre_path.is_file() else None
            co_in = (
                outfit_d["co"]
                if (pre_body is not None or arch.name == "none")
                else apply_archetype_sculpt(outfit_d["co"], bt_soma_raw, joint_names, arch)[0]
            )
            outfit_co_sculpted, fit_stats = fit_garment_to_body(
                co_in,
                outfit_d["tri_v"],
                full_body_co,
                body_tris=body_tris,
                body_src_co=pre_body,
                layer=garment_layer,
                tri_l=outfit_d["tri_l"],
                uv=outfit_d["uv"],
                metallic_path=met_path if met_path.is_file() else None,
            )
            print(f"[garment-fit] {json.dumps(fit_stats)}")
            if pre_body is not None and fit_stats.get("max_disp_cm", 0.0) > 2.0:
                outfit_ji_src, outfit_jw_src = _resample_weights_from_body(
                    outfit_co_sculpted, full_body_co, fitted["joint_indices"], fitted["joint_weights"],
                )
        else:
            outfit_co_sculpted, _ = apply_archetype_sculpt(outfit_d["co"], bt_soma_raw, joint_names, arch)
            outfit_co_sculpted, tailor_stats = fit_garment_torso_depth(outfit_co_sculpted, full_body_co)
            outfit_co_sculpted, drape_stats = fit_garment_shoulder_drape(outfit_co_sculpted, full_body_co)
            print(f"[garment-tailor] {json.dumps({**tailor_stats, **drape_stats})}")
    else:
        outfit_co_sculpted = outfit_d["co"].copy()
    outfit_j4, outfit_w4, garment_stats = refine_garment_weights(
        outfit_co_sculpted,
        outfit_d["tri_v"],
        outfit_ji_src,
        outfit_jw_src,
        joint_names,
        parent_indices,
        tri_l=outfit_d["tri_l"],
        uv=outfit_d["uv"],
        metallic_path=run_dir / "bake" / "outfit_metallic.png",
    )
    print(f"[garment-weights] {json.dumps(garment_stats)}")

    # 33 procedural twist specs (32 SOMA limb twists + Neck2 50% twist) for 6-pose DQS validation
    audit_twists = [
        (tj, of_j, ag_j, ax_j, float(sh))
        for tj, of_j, ag_j, ax_j, sh in meta.get("twist_specs", [])
        if tj in sidx and of_j in sidx and ag_j in sidx and ax_j in sidx
    ]
    if "Neck2" in sidx and "Head" in sidx and "Neck1" in sidx:
        audit_twists.append(("Neck2", "Head", "Neck1", "Head", 0.5))

    skin_co_audited, pose_audit = audit_and_tuck_poses(
        skin_co_in,
        skin_d["tri_v"],
        skin_j4,
        skin_w4,
        outfit_co_sculpted,
        outfit_d["tri_v"],
        outfit_j4,
        outfit_w4,
        bt_soma_raw,
        joint_names,
        parent_indices,
        audit_twists,
        auto_tuck=auto_tuck,
    )
    write_pose_audit(pose_audit, run_dir / "pose_audit.json")
    np.savez_compressed(
        run_dir / "outfit_fitted.npz",
        co=outfit_co_sculpted.astype(np.float32),
        garment_fit=np.array(garment_fit),
        garment_layer=np.array(garment_layer),
        archetype=np.array(arch.name),
    )
    garment_verdict = verify_garment(
        outfit_d["co"],
        outfit_co_sculpted,
        outfit_d["tri_v"],
        full_body_co,
        body_tris=body_tris,
        pose_audit=pose_audit,
        tri_l=outfit_d["tri_l"],
        uv=outfit_d["uv"],
        metallic_path=met_path if met_path.is_file() else None,
    )
    write_garment_verify(garment_verdict, run_dir / "garment_verify.json")
    print(f"[garment-verify] passed={garment_verdict['passed']} {json.dumps(garment_verdict['metrics'])}")
    print(
        f"[pose-audit] tucked={pose_audit['tucked_verts']} verts (max {pose_audit['max_tuck_mm']} mm) | "
        + ", ".join(
            f"{k}: {pose_audit['before'][k]['max_penetration_mm']}->{pose_audit['after'][k]['max_penetration_mm']}mm"
            for k in pose_audit["after"]
        )
    )

    # Compute head socket frame early so AAA head-to-body neck stitching shares the exact same bind matrix
    soma_head_pos = rig_bind[sidx["Head"]][:3, 3]
    gothic_head_pos = G("BIP01 HEAD")[:3, 3]
    # Seat hero-head-v2 at natural MPFB height (~185.7 cm total, chin ~158.4 cm) centered over SOMA-X neck
    head_dy = float(159.6 * sc[1] - 161.2 - 3.4)
    head_shift = np.array([0.0, head_dy, float(soma_head_pos[2] - gothic_head_pos[2] - 1.0)], dtype=np.float64)
    m_head_sock_g = G("BIP01 HEAD").copy()
    m_head_sock_g[:3, 3] += head_shift

    skin_zone_mesh = (skin_d["co"], skin_d["tri_v"], skin_d["tri_l"], skin_d["uv"], skin_j4, skin_w4)
    skin_pre_gothic = False
    skin_locked_normals: dict[int, np.ndarray] | None = None
    skin_co_for_write = skin_co_audited
    if head_glb_path is not None:
        out_glb = head_glb_out if head_glb_out is not None else (out_root / "characters" / "hero" / "head.glb")
        skin_p_g = s2g_pos(skin_co_audited, apply_scale=True)
        ln0 = skin_d["loop_normal"].astype(np.float64)
        skin_ln_g = np.c_[-ln0[:, 0] / sc[0], ln0[:, 1] / sc[1], ln0[:, 2] / sc[2]]
        skin_ln_g /= np.maximum(np.linalg.norm(skin_ln_g, axis=1, keepdims=True), 1e-9)
        (
            skin_co_for_write,
            st_tri_v,
            st_tri_l,
            st_uv,
            st_ln_g,
            skin_j4,
            skin_w4,
            stitch_rep,
        ) = stitch_head_and_soma_body(
            head_glb_path,
            out_glb,
            m_head_sock_g,
            skin_p_g,
            skin_d["tri_v"],
            skin_d["tri_l"],
            skin_d["uv"],
            skin_ln_g,
            skin_j4,
            skin_w4,
            joint_names,
            y_n1_g=float(rig_bind[sidx["Neck1"]][1, 3]),
            floor_y=-FLOOR,
        )
        skin_locked_normals = stitch_rep.pop("_locked_normals", None)
        skin_d = {
            **skin_d,
            "tri_v": st_tri_v,
            "tri_l": st_tri_l,
            "uv": st_uv,
            "loop_normal": st_ln_g,
        }
        skin_pre_gothic = True
        print(f"[head-stitch] {json.dumps(stitch_rep)} -> {out_glb}")

    def write_part(
        d: dict,
        co_s: np.ndarray,
        j4: np.ndarray,
        w4: np.ndarray,
        matname: str,
        texname: str,
        tex_size: int,
        pre_gothic: bool = False,
        locked_normals: dict[int, np.ndarray] | None = None,
    ) -> tuple[dict, dict]:
        co_s = np.asarray(co_s, dtype=np.float64)
        tri_l = d["tri_l"].astype(np.int64)
        tri_v = d["tri_v"].astype(np.int64)
        uv = d["uv"].astype(np.float64)
        ln_s = d["loop_normal"].astype(np.float64)
        j4 = np.asarray(j4, dtype=np.int64)
        w4 = np.asarray(w4, dtype=np.float64)

        nv = len(co_s)
        assert nv <= 65535, f"{matname}: vertex count {nv} exceeds 16-bit MDM limit"

        P = co_s if pre_gothic else s2g_pos(co_s, apply_scale=True)
        inv_bind = {n: np.linalg.inv(rig_bind[n]) for n in np.unique(j4[w4 > 0]).tolist()}
        Ph = np.c_[P, np.ones(nv)]
        weights = []
        for v in range(nv):
            ws = []
            for k in range(4):
                wk = float(w4[v, k])
                if wk <= 0.0:
                    continue
                n = int(j4[v, k])
                loc = (inv_bind[n] @ Ph[v])[:3]
                ws.append((wk, loc, n))
            weights.append(ws)

        # Recompute smooth area-weighted shading normals from the final deformed Gothic geometry P
        # (reflecting archetype sculpt, multi-pose auto-tuck, build scale, and nonlinear arm-length normalization!),
        # oriented to agree with the mirrored pre-deform loop normals.
        if pre_gothic:
            nr_ref = ln_s / np.maximum(np.linalg.norm(ln_s, axis=1, keepdims=True), 1e-9)
        else:
            nr_ref = np.c_[-ln_s[:, 0] / sc[0], ln_s[:, 1] / sc[1], ln_s[:, 2] / sc[2]]
            nr_ref /= np.maximum(np.linalg.norm(nr_ref, axis=1, keepdims=True), 1e-9)

        loop_vertex = np.zeros(len(uv), dtype=np.int64)
        loop_vertex[tri_l.ravel()] = tri_v.ravel()
        fn_g = np.cross(P[tri_v[:, 1]] - P[tri_v[:, 0]], P[tri_v[:, 2]] - P[tri_v[:, 0]])
        if float(np.sum(fn_g * nr_ref[tri_l].mean(axis=1))) < 0.0:
            fn_g = -fn_g
        vn_g = np.zeros((nv, 3), dtype=np.float64)
        for corner in range(3):
            np.add.at(vn_g, tri_v[:, corner], fn_g)
        vn_len = np.linalg.norm(vn_g, axis=1, keepdims=True)
        nr_geom = np.where(vn_len[loop_vertex] > 1e-9, vn_g[loop_vertex] / np.maximum(vn_len[loop_vertex], 1e-9), nr_ref)
        if locked_normals:
            for vi_lock, n_lock in locked_normals.items():
                nr_geom[loop_vertex == vi_lock] = n_lock
        nr = nr_geom / np.maximum(np.linalg.norm(nr_geom, axis=1, keepdims=True), 1e-9)
        uv_g = np.c_[uv[:, 0], 1.0 - uv[:, 1]]
        key = np.c_[loop_vertex, np.round(uv_g * 1e5), np.round(nr * 1e4)]
        _, first, inverse = np.unique(key, axis=0, return_index=True, return_inverse=True)
        inverse = inverse.ravel()
        assert len(first) <= 65535, f"{matname}: wedge count {len(first)} exceeds 16-bit MDM limit"
        wedge_n, wedge_uv, wedge_i = nr[first], uv_g[first], loop_vertex[first]
        tris = inverse[tri_l]
        # Gothic front faces are clockwise (cross(b-a, c-a) . n < 0)
        a, b, c = (P[wedge_i[tris[:, i]]] for i in range(3))
        pos_frac = float(((np.cross(b - a, c - a) * wedge_n[tris].mean(1)).sum(1) > 0).mean())
        if pos_frac > 0.5:
            tris = tris[:, [0, 2, 1]]

        vnorm = np.zeros((nv, 3), dtype=np.float64)
        np.add.at(vnorm, wedge_i, wedge_n)
        vnorm /= np.maximum(np.linalg.norm(vnorm, axis=1, keepdims=True), 1e-9)
        model_pos = P + np.array([0.0, FLOOR, 0.0])

        positions = block(model_pos.astype("<f4").tobytes(), nv)
        normals = block(vnorm.astype("<f4").tobytes(), nv)
        triangles = block(tris.astype("<u2").tobytes(), len(tris))
        wdt = np.dtype([("n", "<f4", 3), ("uv", "<f4", 2), ("i", "<u2")])
        wa = np.zeros(len(first), wdt)
        wa["n"] = wedge_n
        wa["uv"] = wedge_uv
        wa["i"] = wedge_i
        wedges = block(wa.tobytes(), len(first))

        woff = len(bin_)
        for ws in weights:
            bin_.extend(struct.pack("<I", len(ws)))
            for wt, p_loc, n in ws:
                bin_.extend(struct.pack("<4f", wt, *p_loc) + bytes([n]))
        wref = {"offset": woff, "count": nv, "byte_length": len(bin_) - woff}
        used = sorted({n for ws in weights for _, _, n in ws})
        bboxes = [obb(np.array([p_loc for ws in weights for _, p_loc, n in ws if n == u])) for u in used]

        mat = dict(mat_template)
        mat.update(name=matname, texture=texname, color=[128, 128, 128, 255], texture_scale=[float(tex_size)] * 2)
        mesh_rec = {
            "positions": positions,
            "normals": normals,
            "sub_meshes": [{"mat": mat, "triangles": triangles, "wedges": wedges}],
            "materials": [mat],
            "alpha_test": 0,
            "bbox": [model_pos.min(0).tolist(), model_pos.max(0).tolist()],
            "obbox": obb(model_pos),
        }
        rep = {
            "name": matname,
            "verts": nv,
            "wedges": len(first),
            "tris": len(tris),
            "winding_flip": pos_frac > 0.5,
            "used_bones": len(used),
            "bbox": [model_pos.min(0).round(1).tolist(), model_pos.max(0).round(1).tolist()],
        }
        return {"mesh": mesh_rec, "bboxes": bboxes, "weights": wref}, rep

    MESH = mesh_name
    RIGNAME = _resolve_rig_name(mesh_name, is_armor=is_armor, rig_name=rig_name, shared_rig_mdh=shared_rig_mdh)
    outfit_tex = outfit_mat if outfit_mat.upper().endswith(".TGA") else (outfit_mat + ".TGA")
    parts, reports = [], []
    for d, co_arr, j_arr, w_arr, mat_name, tex_name, is_pg, lock_n in (
        (skin_d, skin_co_for_write, skin_j4, skin_w4, "OWN_HERO_BODY_SOMA", "OWN_HERO_BODY_SOMA.TGA", skin_pre_gothic, skin_locked_normals),
        (outfit_d, outfit_co_sculpted, outfit_j4, outfit_w4, outfit_mat, outfit_tex, False, None),
    ):
        p, r = write_part(d, co_arr, j_arr, w_arr, mat_name, tex_name, 4096, pre_gothic=is_pg, locked_normals=lock_n)
        parts.append(p)
        reports.append(r)

    models_dir = out_root / "models"
    models_dir.mkdir(parents=True, exist_ok=True)
    mdm_rec = {
        "format": "gothic-model",
        "version": 1,
        "kind": "mesh",
        "buffer": MESH + ".bin",
        "byte_length": len(bin_),
        "attachment_order": [],
        "data": {"meshes": parts, "attachments": []},
    }
    (models_dir / (MESH + ".bin")).write_bytes(bytes(bin_))
    (models_dir / (MESH + ".json")).write_text(json.dumps(mdm_rec), encoding="utf-8")

    # --- Write HUM_RIG_SOMA.MDH (110 joints) ---
    T0 = np.eye(4, dtype=np.float64)
    T0[:3, 3] = G("BIP01")[:3, :3] @ np.array(hum["root_translation"], dtype=np.float64)
    nodes = []
    for j, (jname, par, M) in enumerate(zip(joint_names, parent_indices, rig_bind)):
        local = (T0 @ M) if par < 0 else (np.linalg.inv(rig_bind[par]) @ M)
        nodes.append({"parent_index": par, "name": jname, "transform": local.T.reshape(-1).tolist()})

    mdh_rec = {
        "format": "gothic-model",
        "version": 1,
        "kind": "hierarchy",
        "buffer": RIGNAME + ".MDH.bin",
        "byte_length": 0,
        "data": {
            "nodes": nodes,
            "bbox": hum["bbox"],
            "collision_bbox": hum["collision_bbox"],
            "root_translation": [0.0, 0.0, 0.0],
            "checksum": 0,
            "source_date": hum["source_date"],
            "source_path": "character-tool/body/soma (NVIDIA SOMA-X 110-joint rig)",
        },
    }
    if shared_rig_mdh is not None:
        _validate_canonical_mdh(nodes, shared_rig_mdh)
        print(f"[rig] Validated canonical bind pose against {shared_rig_mdh} -> reusing rig {RIGNAME}")
    else:
        (models_dir / (RIGNAME + ".MDH.bin")).write_bytes(b"")
        (models_dir / (RIGNAME + ".MDH.json")).write_text(json.dumps(mdh_rec), encoding="utf-8")

    # --- Write render-rigs.json (SOMA-X 110-joint + 32 twists + shoulders + legs/arms IK + sockets) ---
    ANKLE = np.array([0.0, -5.0, 9.0], dtype=np.float64)
    ankle_world = lambda S: G(f"BIP01 {S} FOOT")[:3, 3] + ANKLE

    MAP = {
        "Hips": "PELVIS",
        "Spine1": "SPINE",
        "Spine2": "SPINE1",
        "Chest": "SPINE2",
        "Neck1": "NECK",
        "Head": "HEAD",
    }
    # Keep Spine1/Spine2/Chest at natural SOMA-X upright posture (align = identity) instead of forcing
    # Gothic HUMANS.MDH's -10.4 deg backward thoracic tilt + +8.4 deg lumbar hyperlordosis onto SOMA-X's
    # already straight anatomical spine (which puffed the chest out like a barrel in idle!).
    CHAIN = {
        "Neck1": "Head",
    }
    DIRS = {
        "Neck1":  G("BIP01 HEAD")[:3, 3]   - G("BIP01 NECK")[:3, 3],
    }
    for Side, S in (("Left", "L"), ("Right", "R")):
        MAP.update({
            f"{Side}Shoulder": f"{S} CLAVICLE",
            f"{Side}Arm":      f"{S} UPPERARM",
            f"{Side}ForeArm":  f"{S} FOREARM",
            f"{Side}Hand":     f"{S} HAND",
            f"{Side}Leg":      f"{S} THIGH",
            f"{Side}Shin":     f"{S} CALF",
            f"{Side}Foot":     f"{S} FOOT",
            f"{Side}ToeBase":  f"{S} TOE0",
        })
        CHAIN.update({
            f"{Side}Arm":     f"{Side}ForeArm",
            f"{Side}ForeArm": f"{Side}Hand",
            f"{Side}Hand":    f"{Side}HandMiddle2",
            f"{Side}Leg":     f"{Side}Shin",
            f"{Side}Shin":    f"{Side}Foot",
            f"{Side}Foot":    f"{Side}ToeBase",
        })
        # Clavicles stay at-ease (align=identity) just like mpfb_write.py CLAVICLES=at-ease!
        DIRS.update({
            f"{Side}Arm":     G(f"BIP01 {S} FOREARM")[:3, 3] - G(f"BIP01 {S} UPPERARM")[:3, 3],
            f"{Side}ForeArm": G(f"BIP01 {S} HAND")[:3, 3]    - G(f"BIP01 {S} FOREARM")[:3, 3],
            f"{Side}Hand":    G(f"BIP01 {S} FINGER0")[:3, 3] - G(f"BIP01 {S} HAND")[:3, 3],
            f"{Side}Leg":     G(f"BIP01 {S} CALF")[:3, 3]    - G(f"BIP01 {S} THIGH")[:3, 3],
            f"{Side}Shin":    ankle_world(S)                 - G(f"BIP01 {S} CALF")[:3, 3],
            f"{Side}Foot":    G(f"BIP01 {S} TOE0")[:3, 3]    - ankle_world(S),
        })

    def _rot_axis(axis: list[float], deg: float) -> np.ndarray:
        a = np.asarray(axis, dtype=np.float64)
        a /= max(float(np.linalg.norm(a)), 1e-12)
        th = np.deg2rad(deg)
        c, s = float(np.cos(th)), float(np.sin(th))
        x, y, z = a
        K = np.array([[0.0, -z, y], [z, 0.0, -x], [-y, x, 0.0]], dtype=np.float64)
        return np.eye(3) + s * K + (1.0 - c) * (K @ K)

    align: dict[str, np.ndarray] = {}
    bones_out = []
    for jname in joint_names:
        e: dict = {"name": jname}
        if jname in MAP:
            e["source"] = "BIP01 " + MAP[jname]
            if jname in DIRS and jname in CHAIN:
                ours = rig_bind[sidx[CHAIN[jname]]][:3, 3] - rig_bind[sidx[jname]][:3, 3]
                A = _rot_between(ours, DIRS[jname])
            elif jname == "LeftShoulder":
                # SOMA-X clavicles sit 8 deg higher than Gothic's bind (-9 deg vs -17 deg); without a -8 deg
                # downward offset, Gothic's S_RUN +12 deg clavicle lift shrugs SOMA's shoulders above horizontal!
                # Left arm is at -X in Gothic model space: +Z rotation drops -X downward (-Y)!
                A = _rot_axis([0.0, 0.0, 1.0], 8.0)
            elif jname == "RightShoulder":
                # Right arm is at +X in Gothic model space: -Z rotation drops +X downward (-Y)!
                A = _rot_axis([0.0, 0.0, 1.0], -8.0)
            else:
                A = np.eye(3, dtype=np.float64)
            align[jname] = A
            e["align"] = _mat_to_quat_wxyz(A)
        bones_out.append(e)

    # Sockets: place hero-head-v2 cleanly onto SOMA-X Head joint!
    def make_socket(src: str, bone: str, shift: np.ndarray | None = None) -> dict:
        Mg = G(src).copy()
        if shift is not None:
            Mg[:3, 3] += shift
        Mb = rig_bind[sidx[bone]].copy()
        A = align.get(bone, np.eye(3, dtype=np.float64))
        Mb[:3, :3] = A @ Mb[:3, :3]
        if bone in ("LeftHand", "RightHand"):
            Mb[:3, 3] = G("BIP01 " + MAP[bone])[:3, 3]
        off = np.linalg.inv(Mb) @ Mg
        return {"bone": bone, "offset": off.T.reshape(-1).tolist()}

    print(f"[rig] Build scale={sc.tolist()}, Head socket shift (dy, dz) cm = ({head_shift[1]:.2f}, {head_shift[2]:.2f})")

    # 32 NVIDIA SOMA-X procedural limb twist bones + Neck2 50% twist bone (prevents LBS neck collapse on 60° head turns!)
    twists = [
        {"bone": tj, "of": of_j, "against": ag_j, "axis": ax_j, "share": float(sh)}
        for tj, of_j, ag_j, ax_j, sh in meta.get("twist_specs", [])
        if tj in sidx and of_j in sidx and ag_j in sidx and ax_j in sidx
    ]
    if "Neck2" in sidx and "Head" in sidx and "Neck1" in sidx:
        twists.append({"bone": "Neck2", "of": "Head", "against": "Neck1", "axis": "Head", "share": 0.5})
    shoulders = [
        {"clavicle": f"{Side}Shoulder", "arm": f"{Side}Arm", "elbow": f"{Side}ForeArm", "chest": "Chest",
         "share": 0.33, "from": 45.0, "max": 30.0}
        for Side in ("Left", "Right")
    ]
    legs = [
        {
            "thigh": f"{Side}Leg", "calf": f"{Side}Shin", "foot": f"{Side}Foot", "ball": f"{Side}ToeBase",
            "source_foot": f"BIP01 {S} FOOT", "source_knee": f"BIP01 {S} CALF",
            "ankle": (np.linalg.inv(G(f"BIP01 {S} FOOT")) @ np.r_[ankle_world(S), 1.0])[:3].tolist(),
            "soft": 0.5,
        }
        for Side, S in (("Left", "L"), ("Right", "R"))
    ]
    arms = [
        {"upper": "RightArm", "lower": "RightForeArm", "hand": "RightHand", "source_hand": "BIP01 R HAND", "soft": 1.0},
        {"upper": "LeftArm", "lower": "LeftForeArm", "hand": "LeftHand", "source_hand": "BIP01 L HAND", "holds": "RightHand", "soft": 1.0},
    ]
    # Gothic's hand is a fist in its bind pose (BIP01 L/R FINGER0 bends the finger block), whereas SOMA-X's bind pose
    # has open fingers. Compute SOMA-X's anatomical power-grip fist pose (matching mpfb_export.py / mpfb_write.py) so
    # holding swords/torches/fists (Hands::open=0) grips tightly around ZS_RIGHTHAND/ZS_LEFTHAND while open-palm
    # gestures (Hands::open=1) slerp smoothly back to SOMA-X's open bind pose via RenderRig::solve!

    # SOMA-X local +Y curls all 4 fingers cleanly into the palm on BOTH Left & Right hands;
    # Thumb1 (+Y flex, -Z palmward adduction) + Thumb2/3 (+Y flex) opposes tightly across the curled fingers.
    FINGER_FIST = {
        "Index":  (65.0, 85.0, 50.0),
        "Middle": (72.0, 90.0, 55.0),
        "Ring":   (76.0, 92.0, 55.0),
        "Pinky":  (80.0, 92.0, 55.0),
    }
    THUMB_FIST = (
        ("1", (38.0, -25.0)),  # (+Y flex, -Z palmward opposition)
        ("2", (35.0, 0.0)),
        ("3", (40.0, 0.0)),
    )
    local_bind = [
        rig_bind[j].copy() if parent_indices[j] < 0 else (np.linalg.inv(rig_bind[parent_indices[j]]) @ rig_bind[j])
        for j in range(len(joint_names))
    ]
    local_fist = [m.copy() for m in local_bind]
    fist_source: dict[str, str] = {}
    for Side, S in (("Left", "L"), ("Right", "R")):
        for fname, angs in FINGER_FIST.items():
            for j_num, deg in zip((2, 3, 4), angs):
                jn = f"{Side}Hand{fname}{j_num}"
                if jn in sidx:
                    local_fist[sidx[jn]][:3, :3] = local_fist[sidx[jn]][:3, :3] @ _rot_axis([0, 1, 0], deg)
                    fist_source[jn] = f"BIP01 {S} FINGER0"
        for t_num, (deg_y, deg_z) in THUMB_FIST:
            jn = f"{Side}HandThumb{t_num}"
            if jn in sidx:
                R_t = _rot_axis([0, 1, 0], deg_y)
                if deg_z != 0.0:
                    R_t = R_t @ _rot_axis([0, 0, 1], deg_z)
                local_fist[sidx[jn]][:3, :3] = local_fist[sidx[jn]][:3, :3] @ R_t
                fist_source[jn] = f"BIP01 {S} HAND"

    # Forward kinematics of fist pose in Gothic model space
    world_fist: list[np.ndarray] = []
    for j, par in enumerate(parent_indices):
        world_fist.append(local_fist[j].copy() if par < 0 else (world_fist[par] @ local_fist[j]))

    by_name = {e["name"]: e for e in bones_out}
    for jn, src_bone in fist_source.items():
        Side = "Left" if jn.startswith("Left") else "Right"
        j = sidx[jn]
        A = align[f"{Side}Hand"] @ world_fist[j][:3, :3] @ rig_bind[j][:3, :3].T
        by_name[jn]["source"] = src_bone
        by_name[jn]["align"] = _mat_to_quat_wxyz(A)

    # Place weapon sockets using Gothic's exact bind orientation & knuckle-relative grip position!
    # In Gothic 2 weapon meshes, (0,0,0) sits near the blade/crossguard while the leather grip runs along -X_sock;
    # anchoring ZS_RIGHTHAND to SOMA-X's aligned Middle2 knuckle using Gothic/MPFB's exact knuckle-to-socket vector
    # [-12.45, +3.05, +4.31] cm seats the leather hilt dead-center inside the closed right fist right below the guard!
    def make_hand_socket(src: str, Side: str) -> dict:
        bone = f"{Side}Hand"
        sock = make_socket(src, bone)
        if src == "ZS_RIGHTHAND":
            off = np.array(sock["offset"], dtype=np.float64).reshape(4, 4).T
            A_hand = align[bone]
            R_ha = A_hand @ rig_bind[sidx[bone]][:3, :3]
            R_sock = R_ha @ off[:3, :3]
            p_mid_aligned = A_hand @ (rig_bind[sidx[f"{Side}HandMiddle2"]][:3, 3] - rig_bind[sidx[bone]][:3, 3])
            p_sock_aligned = p_mid_aligned + R_sock @ np.array([-12.45, 3.05, 4.31], dtype=np.float64)
            off[:3, 3] = R_ha.T @ p_sock_aligned
            return {"bone": bone, "offset": off.T.reshape(-1).tolist()}
        return sock

    if shared_rig_mdh is not None:
        rr_table: dict = {
            "format": "gothic-render-rigs",
            "version": 1,
            "meshes": {MESH: RIGNAME},
        }
        models_files = {MESH: MESH + ".json"}
    else:
        rr_table = {
            "format": "gothic-render-rigs",
            "version": 1,
            "rigs": {
                RIGNAME: {
                    "skeleton": RIGNAME + ".MDH",
                    "source": "HUMANS.MDH",
                    "bones": bones_out,
                    "root": {"bone": "Hips", "source": "BIP01 PELVIS", "knees": True},
                    "legs": legs,
                    "twists": twists,
                    "shoulders": shoulders,
                    "arms": arms,
                    "sockets": {
                        "BIP01 HEAD": make_socket("BIP01 HEAD", "Head", head_shift),
                        "ZS_RIGHTHAND": make_hand_socket("ZS_RIGHTHAND", "Right"),
                        "ZS_LEFTHAND": make_hand_socket("ZS_LEFTHAND", "Left"),
                    },
                }
            },
            "meshes": {MESH: RIGNAME},
        }
        models_files = {MESH: MESH + ".json", RIGNAME + ".MDH": RIGNAME + ".MDH.json"}
    if not is_armor:
        rr_table["bodies"] = {"HUM_BODY_NAKED0": {body_variant: MESH}}
    (models_dir / "render-rigs.json").write_text(json.dumps(rr_table, indent=1) + "\n", encoding="utf-8")
    (models_dir / "models.json").write_text(
        json.dumps({"format": "gothic-models", "version": 1, "files": models_files}, indent=1) + "\n",
        encoding="utf-8",
    )

    # --- Pack 4K PBR DDS Maps + Detail Normals ---
    bake_dir = run_dir / "bake"
    mat_dir = out_root / "materials" / mat_folder
    mat_dir.mkdir(parents=True, exist_ok=True)

    req_dds = ["outfit_albedo.dds", "outfit_normal.dds", "outfit_orm.dds", "cloth_detail_normal.dds"]
    if not shared_skin:
        req_dds += ["body_albedo.dds", "body_normal.dds", "body_orm.dds", "skin_detail_normal.dds"]
    dds_files = [mat_dir / n for n in req_dds]
    if skip_dds and all(p.is_file() for p in dds_files):
        print("[dds] Reusing existing 4K DDS maps (--skip-dds)")
    else:
        if not shared_skin:
            # 1. Skin maps: anatomically zoned 4K realistic skin (de-lit Tripo + exact head-rim color/roughness
            #    match + concave pores/Langer normal + zoned ORM.b skin biology for OpenGothic skin_brdf.glsl)
            skin_alb_raw = np.asarray(Image.open(bake_dir / "skin_albedo.png").convert("RGB"), dtype=np.float32) / 255.0
            skin_nrm_raw = _process_normal_png(bake_dir / "skin_normal.png", flip_y=True, strength=1.0)
            skin_rgh_raw = np.asarray(Image.open(bake_dir / "skin_roughness.png").convert("L"), dtype=np.float32) / 255.0
            skin_ao_raw = np.asarray(Image.open(bake_dir / "skin_ao.png").convert("L"), dtype=np.float32) / 255.0
            zones_512 = rasterize_skin_zones(
                *skin_zone_mesh,
                joint_names,
                bt_soma_raw,
                grid_size=512,
            )
            skin_alb, skin_nrm, skin_orm, skin_stats = build_realistic_body_skin(
                skin_alb_raw,
                skin_nrm_raw,
                skin_rgh_raw,
                skin_ao_raw,
                zones_512=zones_512,
                head_skin_path=head_skin_path,
                head_glb_path=head_glb_path,
            )
            print(f"[skin-pbr] {json.dumps(skin_stats)}")

            print("[dds] Writing 4K skin DDS maps...")
            dds.write_dds(mat_dir / "body_albedo.dds", np.clip(skin_alb, 0.0, 1.0))
            dds.write_dds(mat_dir / "body_normal.dds", skin_nrm, normal=True)
            dds.write_dds(mat_dir / "body_orm.dds", np.clip(skin_orm, 0.0, 1.0))
            dds.write_dds(mat_dir / "skin_detail_normal.dds", _make_detail_normal_skin(512), normal=True)

        # 2. Outfit/Armor maps (4K albedo + normal + ORM with Toksvig Specular AA & metallic mask for buckles/rivets!)
        out_alb = np.asarray(Image.open(bake_dir / "outfit_albedo.png").convert("RGB"), dtype=np.float64) / 255.0
        out_nrm = _process_normal_png(bake_dir / "outfit_normal.png", flip_y=True, strength=1.0)
        out_rgh = np.asarray(Image.open(bake_dir / "outfit_roughness.png").convert("L"), dtype=np.float32) / 255.0
        out_met = np.asarray(Image.open(bake_dir / "outfit_metallic.png").convert("L"), dtype=np.float32) / 255.0
        out_ao = np.asarray(Image.open(bake_dir / "outfit_ao.png").convert("L"), dtype=np.float32) / 255.0
        out_ao = np.clip(1.0 - 0.60 * (1.0 - out_ao), 0.30, 1.0)
        out_rgh = np.where(out_met > 0.4, np.clip(out_rgh, 0.25, 0.65), np.clip(out_rgh * 0.70 + 0.28, 0.52, 0.96))
        out_rgh = _toksvig_roughness(out_nrm, out_rgh, sigma=1.1)
        out_orm = np.stack([out_ao, out_rgh, np.clip(out_met, 0.0, 1.0)], axis=-1)

        print(f"[dds] Writing 4K {outfit_mat} DDS maps...")
        dds.write_dds(mat_dir / "outfit_albedo.dds", np.clip(out_alb, 0.0, 1.0))
        dds.write_dds(mat_dir / "outfit_normal.dds", out_nrm, normal=True)
        dds.write_dds(mat_dir / "outfit_orm.dds", np.clip(out_orm, 0.0, 1.0))
        dds.write_dds(mat_dir / "cloth_detail_normal.dds", _make_detail_normal_cloth(512), normal=True)

    # 4. materials.json (enabling BK_SSS + BK2_SHEEN + BK2_DETAIL_NORMAL + two_sided!)
    materials_json: dict = {}
    if not shared_skin:
        materials_json["OWN_HERO_BODY_SOMA.TGA"] = {
            "albedo": f"{mat_folder}/body_albedo.dds",
            "normal": f"{mat_folder}/body_normal.dds",
            "orm": f"{mat_folder}/body_orm.dds",
            "scale": 1.0,
            "antitile": "off",
            "antitile_cell": 1.0,
            "skin": True,
            "detail_normal": {
                "texture": f"{mat_folder}/skin_detail_normal.dds",
                "scale": 16.0,
                "strength": 0.24,
            },
        }
    materials_json[outfit_tex] = {
        "albedo": f"{mat_folder}/outfit_albedo.dds",
        "normal": f"{mat_folder}/outfit_normal.dds",
        "orm": f"{mat_folder}/outfit_orm.dds",
        "scale": 1.0,
        "antitile": "off",
        "antitile_cell": 1.0,
        "sheen": float(sheen),
        "two_sided": "flip",
        "detail_normal": {
            "texture": f"{mat_folder}/cloth_detail_normal.dds",
            "scale": 18.0,
            "strength": float(detail_strength),
        },
    }
    (out_root / "materials" / "materials.json").write_text(json.dumps(materials_json, indent=2) + "\n", encoding="utf-8")
    summary = {"mesh": MESH, "rig": RIGNAME, "joints": len(joint_names), "twists": len(twists), "parts": reports}
    print(json.dumps(summary, indent=2))


def main() -> None:
    ap = argparse.ArgumentParser(description="Export SOMA-X Hero body + V9 outfit for OpenGothic.")
    ap.add_argument("--run", type=Path, required=True)
    ap.add_argument("--mdh", type=Path, required=True)
    ap.add_argument("--orig-mdm", type=Path, required=True)
    ap.add_argument("--head-skin", type=Path, default=None)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--variant", default="9")
    ap.add_argument("--archetype", default="gothic_male_hero",
                    help="Gothic SOMA-X body archetype preset (default: gothic_male_hero)")
    ap.add_argument("--build-scale", type=float, nargs=3, default=None,
                    help="Override athletic body build scale (sx sy sz); defaults to archetype preset")
    ap.add_argument("--skip-dds", action="store_true", help="Reuse existing 4K DDS maps in --out")
    ap.add_argument("--no-auto-tuck", action="store_true", help="Disable automatic 6-pose skin tuck")
    ap.add_argument("--head-glb", type=Path, default=None,
                    help="Optional head.glb to stitch 1-to-1 onto SOMA-X neck with shared normals & DQS skinning")
    ap.add_argument("--head-glb-out", type=Path, default=None,
                    help="Destination path for the skinned/normal-matched head.glb (default: <out>/characters/hero/head.glb)")
    ap.add_argument("--garment-fit", choices=("auto", "legacy"), default="auto",
                    help="Garment fitting mode: auto (cage warp + SDF + rigid lock) or legacy heuristics")
    ap.add_argument("--garment-layer", choices=("cloth", "leather", "armor"), default="leather",
                    help="KCD2-style garment clearance profile for --garment-fit auto (default: leather)")
    ap.add_argument("--mesh-name", default="HUM_BODY_HERO.MDM",
                    help="Output MDM filename (e.g. ARMOR_LEATHER_L.MDM for ITAR_LEATHER_L)")
    ap.add_argument("--outfit-mat", default="OWN_HERO_OUTFIT_V9",
                    help="Outfit material name (e.g. OWN_ARMOR_LEATHER_L)")
    ap.add_argument("--mat-folder", default="own-hero-soma",
                    help="Material subfolder under <out>/materials/ (e.g. own-armor-leather-l)")
    ap.add_argument("--shared-skin", action="store_true",
                    help="Reuse already-installed OWN_HERO_BODY_SOMA.TGA skin DDS instead of duplicating 4K skin maps")
    ap.add_argument("--is-armor", action="store_true",
                    help="Export as an equipped ITAR_* armor MDM (omit HUM_BODY_NAKED0 bodies entry in render-rigs.json)")
    ap.add_argument("--sheen", type=float, default=0.42, help="Charlie fabric sheen strength (default 0.42; ~0.22 for leather)")
    ap.add_argument("--detail-strength", type=float, default=0.30, help="Tileable detail_normal strength (default 0.30)")
    ap.add_argument("--rig-name", default=None,
                    help="Explicit render rig name (default: HUM_RIG_SOMA for body, or isolated HUM_RIG_SOMA_<STEM> for --is-armor)")
    ap.add_argument("--shared-rig-mdh", type=Path, default=None,
                    help="Canonical installed <RIG>.MDH.json to validate against and reuse without overwriting in body_install")
    args = ap.parse_args()
    export_hero(
        args.run, args.mdh, args.orig_mdm, args.head_skin, args.out, args.variant,
        build_scale=tuple(args.build_scale) if args.build_scale is not None else None,
        archetype_name=args.archetype,
        skip_dds=args.skip_dds,
        auto_tuck=not args.no_auto_tuck,
        head_glb_path=args.head_glb,
        head_glb_out=args.head_glb_out,
        garment_fit=args.garment_fit,
        garment_layer=args.garment_layer,
        mesh_name=args.mesh_name,
        outfit_mat=args.outfit_mat,
        mat_folder=args.mat_folder,
        shared_skin=args.shared_skin,
        is_armor=args.is_armor,
        sheen=args.sheen,
        detail_strength=args.detail_strength,
        rig_name=args.rig_name,
        shared_rig_mdh=args.shared_rig_mdh,
    )


if __name__ == "__main__":
    main()
