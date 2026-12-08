"""Unit tests for the SOMA-X body/outfit pipeline (no external binary assets required)."""
from __future__ import annotations

import numpy as np

from character_tool.body.soma.soma_export import (
    _make_detail_normal_cloth,
    _make_detail_normal_skin,
    _mat_to_quat_wxyz,
    _toksvig_roughness,
)
from character_tool.body.soma.soma_fit import _detect_rotation_to_soma, _rot_between


def test_rot_between_and_quat_roundtrip() -> None:
    a = np.array([1.0, 0.0, 0.0])
    b = np.array([0.0, 1.0, 0.0])
    R = _rot_between(a, b)
    assert np.allclose(R @ a, b, atol=1e-6)
    assert np.isclose(np.linalg.det(R), 1.0, atol=1e-6)
    q = _mat_to_quat_wxyz(R)
    assert len(q) == 4
    assert np.isclose(np.linalg.norm(q), 1.0, atol=1e-6)
    assert np.isclose(q[0], np.cos(np.pi / 4.0), atol=1e-5)


def test_detect_rotation_to_soma_handles_x_forward_scan() -> None:
    rng = np.random.default_rng(7)
    # Synthetic standing humanoid facing +X (depth along X, arm span along Z, height along Y)
    torso = rng.uniform([-0.09, 0.20, -0.35], [0.09, 0.98, 0.35], size=(5000, 3))
    ankle = rng.uniform([-0.04, 0.09, -0.10], [0.04, 0.13, 0.10], size=(400, 3))
    feet = rng.uniform([-0.02, 0.00, -0.10], [0.14, 0.05, 0.10], size=(400, 3))  # toes protrude toward +X
    pts = np.vstack([torso, ankle, feet])
    R = _detect_rotation_to_soma(pts)
    rot = pts @ R.T
    # After rotation, toes must protrude toward +Z and height stays along Y
    feet_rot = rot[len(torso) + len(ankle):]
    ankle_rot = rot[len(torso):len(torso) + len(ankle)]
    assert float(feet_rot[:, 2].mean() - ankle_rot[:, 2].mean()) > 0.04
    assert np.isclose(np.linalg.det(R), 1.0, atol=1e-6)


def test_toksvig_and_detail_normals_valid() -> None:
    cloth_n = _make_detail_normal_cloth(64)
    skin_n = _make_detail_normal_skin(64)
    for n in (cloth_n, skin_n):
        assert n.shape == (64, 64, 3)
        norms = np.linalg.norm(n, axis=-1)
        assert np.allclose(norms, 1.0, atol=1e-4)
        assert float(n[..., 2].min()) > 0.4

    flat_n = np.zeros((32, 32, 3), dtype=np.float32)
    flat_n[..., 2] = 1.0
    rough = np.full((32, 32), 0.45, dtype=np.float32)
    r_flat = _toksvig_roughness(flat_n, rough)
    assert np.allclose(r_flat, 0.45, atol=1e-3)

    # High-frequency alternating normals must increase effective roughness
    checker = flat_n.copy()
    checker[::2, ::2, 0] = 0.6
    checker[::2, ::2, 2] = 0.8
    checker[1::2, 1::2, 0] = -0.6
    checker[1::2, 1::2, 2] = 0.8
    r_noisy = _toksvig_roughness(checker, rough)
    assert float(r_noisy.mean()) > 0.50


def test_fold_top4_weights_preserves_hierarchy() -> None:
    from character_tool.body.soma.soma_skin_transfer import fold_top4_weights

    # Chain: 0 (Hips) -> 1 (Spine) -> 2 (Arm) -> 3 (ForeArm) -> 4 (Hand) -> 5 (Thumb1) -> 6 (Thumb2)
    parents = [-1, 0, 1, 2, 3, 4, 5]
    # Vertex has 6 influences: top-4 are (0, 2, 3, 4); dropped are 5 (0.04, parent=4) and 6 (0.02, ancestor=4)
    ji = np.array([[0, 2, 3, 4, 5, 6]], dtype=np.int32)
    jw = np.array([[0.35, 0.25, 0.20, 0.14, 0.04, 0.02]], dtype=np.float32)
    j4, w4 = fold_top4_weights(ji, jw, parents)
    weights_by_joint = {int(j): float(w) for j, w in zip(j4[0], w4[0]) if w > 0}
    assert np.isclose(sum(weights_by_joint.values()), 1.0, atol=1e-6)
    # Both Thumb1 (0.04) and Thumb2 (0.02) MUST fold into Hand (4): 0.14 + 0.04 + 0.02 = 0.20 (NOT uniformly scaled!)
    assert np.isclose(weights_by_joint[4], 0.20, atol=1e-5)
    assert np.isclose(weights_by_joint[0], 0.35, atol=1e-5)
    assert np.isclose(weights_by_joint[2], 0.25, atol=1e-5)


def test_refine_garment_weights_masks_and_auto_rigid_lock() -> None:
    from character_tool.body.soma.soma_skin_transfer import refine_garment_weights

    joint_names = ["Hips", "Spine1", "Chest", "Neck1", "Head", "LeftLeg", "RightLeg"]
    parents = [-1, 0, 1, 2, 3, 0, 0]

    # Build a small 2-part synthetic mesh:
    # - Part A (verts 0..5): metallic buckle cluster at x=0, y=104, z=10 (6 verts, 4 tris)
    # - Part B (verts 6..8): left leg fabric at x=+8, y=70, z=0 with bogus RightLeg bleed & Neck1 bleed!
    co = np.array([
        [-1.0, 103.0, 10.0], [1.0, 103.0, 10.0], [1.0, 105.0, 10.0],
        [-1.0, 105.0, 10.0], [0.0, 104.0, 10.5], [0.0, 103.5, 10.5],
        [7.0, 70.0, 0.0], [9.0, 70.0, 0.0], [8.0, 72.0, 0.0],
    ], dtype=np.float64)
    tri_v = np.array([
        [0, 1, 4], [1, 2, 4], [2, 3, 4], [3, 0, 5], [0, 1, 5],
        [6, 7, 8],
    ], dtype=np.int32)
    tri_l = np.arange(tri_v.size, dtype=np.int32).reshape(-1, 3)
    # Put buckle UVs in left half (u=0.25 -> metallic=1.0), leg cloth in right half (u=0.75 -> metallic=0.0)
    uv = np.zeros((tri_v.size, 2), dtype=np.float32)
    uv[:15, 0] = 0.25
    uv[:15, 1] = 0.5
    uv[15:, 0] = 0.75
    uv[15:, 1] = 0.5
    met_img = np.zeros((16, 16), dtype=np.float32)
    met_img[:, :8] = 1.0

    ji = np.zeros((len(co), 4), dtype=np.int32)
    jw = np.zeros((len(co), 4), dtype=np.float32)
    # Buckle verts have mixed Spine1 (0.65) + Hips (0.35)
    for i in range(6):
        ji[i, :2] = [1, 0]
        jw[i, :2] = [0.65, 0.35]
    # Left leg cloth verts have LeftLeg (0.5) + bogus RightLeg (0.3) + bogus Neck1 (0.2)
    for i in range(6, 9):
        ji[i, :3] = [5, 6, 3]
        jw[i, :3] = [0.5, 0.3, 0.2]

    j4, w4, stats = refine_garment_weights(
        co, tri_v, ji, jw, joint_names, parents,
        tri_l=tri_l, uv=uv, metallic_img=met_img, smooth_iters=1,
    )
    # 1. Buckle cluster (6 verts) must be 100% rigidly locked to Spine1 (joint 1)!
    assert stats["rigid_verts_total"] == 6
    assert stats["rigid_clusters"][0]["bone"] == "Spine1"
    for i in range(6):
        assert int(j4[i, 0]) == 1 and np.isclose(w4[i, 0], 1.0, atol=1e-5)
    # 2. Left leg cloth must have ZERO Neck1/Head (3,4) and ZERO RightLeg (6)!
    for i in range(6, 9):
        active = {int(j) for j, w in zip(j4[i], w4[i]) if w > 1e-4}
        assert 3 not in active and 4 not in active and 6 not in active
        assert 5 in active and 2 in active  # LeftLeg + Chest (from stripped Neck1)


def test_archetype_and_pose_audit_dqs_and_auto_tuck() -> None:
    from character_tool.body.soma.soma_archetype import (
        get_archetype,
        reparent_neck2_twist,
    )
    from character_tool.body.soma.soma_pose_audit import audit_and_tuck_poses, eval_dqs_mesh

    spec = get_archetype("gothic_male_hero")
    assert spec.arm_len_scale == 0.91
    jn = ["Root", "Neck1", "Neck2", "Head"]
    assert reparent_neck2_twist(jn, [-1, 0, 1, 2]) == [-1, 0, 1, 1]

    # Exact DQS cylinder twist test: 150-deg twist at 50/50 weights must preserve radius == 10.0 cm!
    bt = np.tile(np.eye(4, dtype=np.float64), (2, 1, 1))
    bt[1, 1, 3] = 30.0
    pt = bt.copy()
    th = np.deg2rad(150.0)
    pt[1, :3, :3] = np.array([
        [np.cos(th), 0.0, np.sin(th)],
        [0.0, 1.0, 0.0],
        [-np.sin(th), 0.0, np.cos(th)],
    ])
    v_rest = np.array([[10.0, 15.0, 0.0]], dtype=np.float64)
    j4 = np.array([[0, 1, 0, 0]], dtype=np.int32)
    w4 = np.array([[0.5, 0.5, 0.0, 0.0]], dtype=np.float32)
    v_out = eval_dqs_mesh(v_rest, j4, w4, bt, pt)
    radius = float(np.hypot(v_out[0, 0], v_out[0, 2]))
    assert np.isclose(radius, 10.0, atol=1e-4)

    # Auto-tuck test: skin patch poking +0.4 cm outside flat garment patch gets tucked cleanly inside (0.0 mm!)
    gx, gy = np.meshgrid(np.linspace(-10.0, 10.0, 9), np.linspace(110.0, 130.0, 9))
    g_co = np.column_stack([gx.ravel(), gy.ravel(), np.full(gx.size, 10.0)])
    g_tris = []
    for r in range(8):
        for c in range(8):
            i0 = r * 9 + c
            g_tris.append([i0, i0 + 1, i0 + 10])
            g_tris.append([i0, i0 + 10, i0 + 9])
    g_tri = np.array(g_tris, dtype=np.int32)
    # Skin patch sitting at z=10.4 (poking +4 mm through garment at z=10.0 in the center!)
    s_co = g_co.copy()
    s_co[:, 2] = 9.7
    center_mask = (np.abs(s_co[:, 0]) <= 3.0) & (np.abs(s_co[:, 1] - 120.0) <= 3.0)
    s_co[center_mask, 2] = 10.4
    j_id = np.zeros((len(g_co), 4), dtype=np.int32)
    w_id = np.zeros((len(g_co), 4), dtype=np.float32)
    w_id[:, 0] = 1.0
    bt1 = np.eye(4, dtype=np.float64)[None, :, :]
    tucked, rep = audit_and_tuck_poses(
        s_co, g_tri, j_id, w_id, g_co, g_tri, j_id, w_id,
        bt1, ["Hips"], [-1], poses={"Rest": {}},
    )
    assert rep["before"]["Rest"]["max_penetration_mm"] >= 3.5
    assert rep["after"]["Rest"]["max_penetration_mm"] == 0.0
    assert rep["tucked_verts"] >= int(center_mask.sum())
    assert float(tucked[center_mask, 2].max()) < 9.9


def test_apply_archetype_refreshes_backup_on_new_fit(tmp_path) -> None:
    from character_tool.body.soma.soma_archetype import apply_archetype_to_run

    jnames = [
        "Root", "Hips", "Chest", "Neck1", "Neck2", "Head",
        "LeftArm", "LeftForeArm", "LeftHand",
        "RightArm", "RightForeArm", "RightHand",
        "LeftLeg", "LeftShin", "LeftFoot",
        "RightLeg", "RightShin", "RightFoot",
    ]
    parents = [-1, 0, 1, 2, 3, 4, 2, 6, 7, 2, 9, 10, 1, 12, 13, 1, 15, 16]
    pos = {
        "Root": [0, 0, 0], "Hips": [0, 95, 0], "Chest": [0, 135, 0],
        "Neck1": [0, 150, 0], "Neck2": [0, 156, 0], "Head": [0, 162, 0],
        "LeftArm": [17, 145, 0], "LeftForeArm": [35, 125, 0], "LeftHand": [50, 105, 0],
        "RightArm": [-17, 145, 0], "RightForeArm": [-35, 125, 0], "RightHand": [-50, 105, 0],
        "LeftLeg": [10, 92, 0], "LeftShin": [10, 50, 0], "LeftFoot": [10, 8, 0],
        "RightLeg": [-10, 92, 0], "RightShin": [-10, 50, 0], "RightFoot": [-10, 8, 0],
    }
    bt = np.tile(np.eye(4, dtype=np.float64), (len(jnames), 1, 1))
    for i, n in enumerate(jnames):
        bt[i, :3, 3] = pos[n]

    def write_fit(z_shift: float) -> None:
        verts = np.array([[0.0, 130.0, 10.0 + z_shift], [5.0, 152.0, 0.0]], dtype=np.float32)
        np.savez_compressed(
            tmp_path / "fitted_soma.npz",
            verts_outfit=verts,
            joint_names=np.array(jnames),
            parent_indices=np.array(parents, dtype=np.int32),
            bind_transforms=bt,
        )

    # First fit + repeated archetype application must be idempotent
    write_fit(0.0)
    apply_archetype_to_run(tmp_path, "gothic_male_hero")
    v_once = np.load(tmp_path / "fitted_soma.npz")["verts_outfit"].copy()
    apply_archetype_to_run(tmp_path, "gothic_male_hero")
    v_twice = np.load(tmp_path / "fitted_soma.npz")["verts_outfit"].copy()
    assert np.allclose(v_once, v_twice, atol=1e-5)

    # Re-running fit (new unsculpted fitted_soma.npz without 'archetype') MUST refresh backup
    write_fit(5.0)
    apply_archetype_to_run(tmp_path, "gothic_male_hero")
    v_refit = np.load(tmp_path / "fitted_soma.npz")["verts_outfit"]
    assert float(v_refit[0, 2] - v_once[0, 2]) > 4.5


def test_none_archetype_and_out_of_range_pose_audit() -> None:
    from character_tool.body.soma.soma_archetype import get_archetype
    from character_tool.body.soma.soma_pose_audit import audit_and_tuck_poses

    none_spec = get_archetype("none")
    assert none_spec.build_scale == (1.0, 1.0, 1.0)
    assert none_spec.arm_len_scale == 1.0
    assert none_spec.trapezius_lift_cm == 0.0

    # Covered skin vertex that escapes >3 cm outside garment in a pose MUST be reported (not masked as -99)
    gx, gy = np.meshgrid(np.linspace(-6.0, 6.0, 5), np.linspace(114.0, 126.0, 5))
    g_co = np.column_stack([gx.ravel(), gy.ravel(), np.full(gx.size, 10.0)])
    g_tris = []
    for r in range(4):
        for c in range(4):
            i0 = r * 5 + c
            g_tris.append([i0, i0 + 1, i0 + 6])
            g_tris.append([i0, i0 + 6, i0 + 5])
    g_tri = np.array(g_tris, dtype=np.int32)
    s_co = g_co.copy()
    s_co[:, 2] = 9.7  # cleanly covered in rest pose
    # Put skin on bone 1 (rotates 45 deg around X -> moves > 5 cm away from stationary bone 0 garment!)
    bt2 = np.tile(np.eye(4, dtype=np.float64), (2, 1, 1))
    bt2[1, 1, 3] = 100.0
    j_gar = np.zeros((len(g_co), 4), dtype=np.int32)
    j_skn = np.zeros((len(s_co), 4), dtype=np.int32)
    j_skn[:, 0] = 1
    w_one = np.zeros((len(g_co), 4), dtype=np.float32)
    w_one[:, 0] = 1.0
    _, rep = audit_and_tuck_poses(
        s_co, g_tri, j_skn, w_one, g_co, g_tri, j_gar, w_one,
        bt2, ["Hips", "Spine1"], [-1, 0],
        auto_tuck=False,
        poses={"Escape": {"Spine1": (35.0, 0.0, 0.0)}},
    )
    assert rep["before"]["Escape"]["out_of_range_verts"] > 0
    assert rep["before"]["Escape"]["penetrating_verts"] > 0
    assert rep["before"]["Escape"]["max_penetration_mm"] > 30.0


def test_smooth_neck_twist_weights_linear_twist_and_strips_jaw() -> None:
    from character_tool.body.soma.soma_skin_transfer import smooth_neck_twist_weights

    jnames = ["Chest", "Neck1", "Neck2", "Head", "Jaw"]
    bt = np.tile(np.eye(4, dtype=np.float64), (5, 1, 1))
    bt[1, 1, 3] = 152.0  # Neck1
    bt[2, 1, 3] = 158.0  # Neck2
    bt[3, 1, 3] = 165.0  # Head
    # 3 verts along neck: bottom (150.5), mid (157.25), top (164.5), originally polluted with Jaw!
    co = np.array([[0.0, 150.5, 0.0], [0.0, 157.25, 0.0], [0.0, 164.5, 0.0]], dtype=np.float64)
    ji = np.array([[1, 0, 0, 0], [1, 4, 0, 0], [4, 3, 0, 0]], dtype=np.int32)
    jw = np.array([[1.0, 0.0, 0.0, 0.0], [0.5, 0.5, 0.0, 0.0], [0.8, 0.2, 0.0, 0.0]], dtype=np.float32)

    oj, ow = smooth_neck_twist_weights(co, ji, jw, jnames, bt)
    for vi in range(3):
        wm = {jnames[int(j)]: float(w) for j, w in zip(oj[vi], ow[vi]) if w > 1e-4}
        assert "Jaw" not in wm
        assert np.isclose(sum(wm.values()), 1.0, atol=1e-5)
    # Mid-neck vertex (t ~ 0.5) must give Neck2 peak weight ~0.50!
    mid_wm = {jnames[int(j)]: float(w) for j, w in zip(oj[1], ow[1]) if w > 1e-4}
    assert mid_wm.get("Neck2", 0.0) > 0.45
    # Top-neck vertex (t = 1.0) must hand off 100% to Head
    top_wm = {jnames[int(j)]: float(w) for j, w in zip(oj[2], ow[2]) if w > 1e-4}
    assert np.isclose(top_wm.get("Head", 0.0), 1.0, atol=1e-5)


def test_fit_garment_torso_depth_compresses_bloated_chest_and_keeps_clearance() -> None:
    from character_tool.body.soma.soma_archetype import fit_garment_torso_depth

    # Synthetic body cylinder: depth 24 cm (Z in [-12, +12]) across Y=85..156
    ang = np.linspace(0, 2 * np.pi, 32, endpoint=False)
    ys = np.linspace(86.0, 156.0, 20)
    b_pts, g_pts = [], []
    for y in ys:
        for a in ang:
            b_pts.append([14.0 * np.cos(a), y, 12.0 * np.sin(a)])
            # Bloated Tripo garment: depth 34 cm (+5 cm front & back air!)
            g_pts.append([15.5 * np.cos(a), y, 17.0 * np.sin(a)])
    body_co = np.array(b_pts, dtype=np.float32)
    gar_co = np.array(g_pts, dtype=np.float32)

    out, st = fit_garment_torso_depth(gar_co, body_co, front_clearance_cm=1.6, back_clearance_cm=1.3)
    assert st["chest_depth_before_cm"] > 33.0
    assert 26.5 <= st["chest_depth_after_cm"] <= 28.0
    # Guarantee minimum clearance: front chest garment stays strictly in front of body skin
    mc = (out[:, 1] >= 126.0) & (out[:, 1] <= 144.0) & (np.abs(out[:, 0]) <= 10.0)
    assert float(out[mc, 2].max()) >= float(body_co[mc, 2].max()) + 1.0


def test_soma_head_stitch_zero_seam_gap_and_glb_skin(tmp_path) -> None:
    from character_tool.body.soma.soma_head_stitch import (
        JOINT_NAMES_HEAD,
        _read_accessor,
        read_glb,
        stitch_head_and_soma_body,
        write_glb,
    )

    # Build a synthetic head dome GLB (open bottom rim at y_g=162 cm, radius 5 cm, + 1 morph target!)
    n_seg = 16
    rings = [
        (0.0, 5.0),    # bottom rim (glTF x=0.0 -> Gothic up=0 -> y_g=162)
        (-0.04, 6.5),  # mid jaw (up=4 -> y_g=166)
        (-0.12, 7.0),  # brow (up=12 -> y_g=174)
        (-0.20, 0.01), # crown cap (up=20 -> y_g=182)
    ]
    ang = np.linspace(0, 2 * np.pi, n_seg, endpoint=False)
    h_pos, h_nrm, h_uv = [], [], []
    for xg, r in rings:
        for a in ang:
            y = r * 0.01 * np.sin(a)
            z = r * 0.01 * np.cos(a)
            h_pos.append([xg, y, z])
            h_nrm.append([0.0, np.sin(a), np.cos(a)])
            h_uv.append([a / (2 * np.pi), (-xg) / 0.20])
    h_pos = np.array(h_pos, dtype=np.float32)
    h_nrm = np.array(h_nrm, dtype=np.float32)
    h_uv = np.array(h_uv, dtype=np.float32)
    h_tris = []
    for ri in range(len(rings) - 1):
        for si in range(n_seg):
            s1 = (si + 1) % n_seg
            a0 = ri * n_seg + si
            a1 = ri * n_seg + s1
            b0 = (ri + 1) * n_seg + si
            b1 = (ri + 1) * n_seg + s1
            h_tris.append([a0, a1, b1])
            h_tris.append([a0, b1, b0])
    h_idx = np.array(h_tris, dtype=np.uint16).ravel()
    # Morph target that moves ALL verts by +1 cm -> seam rim must be clamped to 0.0 while brow keeps 100%!
    morph_dp = np.tile(np.array([0.01, 0.0, 0.0], dtype=np.float32), (len(h_pos), 1))
    morph_dn = np.zeros_like(morph_dp)

    bin_buf = bytearray()
    bvs, accs = [], []

    def add_arr(arr: np.ndarray, ctype: int, atype: str) -> int:
        while len(bin_buf) % 4 != 0:
            bin_buf.append(0)
        off = len(bin_buf)
        raw = np.ascontiguousarray(arr).tobytes()
        bin_buf.extend(raw)
        bv = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(raw)})
        acc = len(accs)
        accs.append({"bufferView": bv, "componentType": ctype, "count": int(arr.shape[0]), "type": atype})
        return acc

    a_pos = add_arr(h_pos, 5126, "VEC3")
    a_nrm = add_arr(h_nrm, 5126, "VEC3")
    a_uv = add_arr(h_uv, 5126, "VEC2")
    a_idx = add_arr(h_idx, 5123, "SCALAR")
    a_mdp = add_arr(morph_dp, 5126, "VEC3")
    a_mdn = add_arr(morph_dn, 5126, "VEC3")

    gltf = {
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "face", "mesh": 0}],
        "materials": [{"name": "OWN_TEST_HEAD"}],
        "meshes": [{
            "name": "face",
            "extras": {"targetNames": ["jawOpen"]},
            "primitives": [{
                "attributes": {"POSITION": a_pos, "NORMAL": a_nrm, "TEXCOORD_0": a_uv},
                "indices": a_idx,
                "material": 0,
                "targets": [{"POSITION": a_mdp, "NORMAL": a_mdn}],
            }],
        }],
        "buffers": [{"byteLength": len(bin_buf)}],
        "bufferViews": bvs,
        "accessors": accs,
    }
    in_glb = tmp_path / "head_in.glb"
    out_glb = tmp_path / "head_out.glb"
    write_glb(in_glb, gltf, bin_buf)

    # Head socket matrix: Gothic BIP01 HEAD convention (local +X = up +Y, local +Y = -X, local +Z = +Z) at y_g=62.0 (floor=-100 -> y_floor=162)
    m_sock = np.array([
        [0.0, -1.0, 0.0, 0.0],
        [1.0,  0.0, 0.0, 62.0],
        [0.0,  0.0, 1.0, 0.0],
        [0.0,  0.0, 0.0, 1.0],
    ], dtype=np.float64)

    # Synthetic SOMA-X neck cylinder in Gothic rig_bind space (y_g = 52..65 cm -> floor=152..165 cm, radius 5.5 cm)
    ys_neck = np.linspace(52.0, 65.0, 8)
    s_pos, s_nrm = [], []
    for y in ys_neck:
        for a in ang:
            s_pos.append([5.5 * np.sin(a), y, 5.5 * np.cos(a)])
            s_nrm.append([np.sin(a), 0.0, np.cos(a)])
    s_pos = np.array(s_pos, dtype=np.float64)
    s_nrm = np.array(s_nrm, dtype=np.float64)
    s_tris = []
    for ri in range(len(ys_neck) - 1):
        for si in range(n_seg):
            s1 = (si + 1) % n_seg
            a0 = ri * n_seg + si
            a1 = ri * n_seg + s1
            b0 = (ri + 1) * n_seg + si
            b1 = (ri + 1) * n_seg + s1
            s_tris.append([a0, b1, a1])
            s_tris.append([a0, b0, b1])
    s_tri_v = np.array(s_tris, dtype=np.int32)
    s_tri_l = np.arange(len(s_tri_v) * 3, dtype=np.int32).reshape(-1, 3)
    s_uv = np.zeros((len(s_tri_v) * 3, 2), dtype=np.float32) + 0.5
    s_ln = s_nrm[s_tri_v.ravel()]
    jnames = ["Hips", "Chest", "Neck1", "Neck2", "Head"]
    s_j4 = np.zeros((len(s_pos), 4), dtype=np.int32)
    s_j4[:, 0] = 2
    s_w4 = np.zeros((len(s_pos), 4), dtype=np.float32)
    s_w4[:, 0] = 1.0

    co_out, tv_out, tl_out, uv_out, ln_out, j4_out, w4_out, rep = stitch_head_and_soma_body(
        in_glb, out_glb, m_sock, s_pos, s_tri_v, s_tri_l, s_uv, s_ln, s_j4, s_w4,
        jnames, y_n1_g=54.0, floor_y=-100.0,
    )
    assert rep["head_rim_verts"] == n_seg
    assert rep["max_seam_gap_mm"] == 0.0
    assert rep["bridge_tris"] == 2 * n_seg
    assert rep["head_skinned_verts"] >= n_seg

    # Inspect output GLB: valid skin + JOINTS_0 + WEIGHTS_0 + clamped rim morph!
    og, ob = read_glb(out_glb)
    assert len(og["skins"]) == 1
    assert [og["nodes"][j]["name"] for j in og["skins"][0]["joints"]] == list(JOINT_NAMES_HEAD)
    assert og["nodes"][0]["skin"] == 0
    fp = og["meshes"][0]["primitives"][0]
    assert "JOINTS_0" in fp["attributes"] and "WEIGHTS_0" in fp["attributes"]
    jw_out = _read_accessor(og, ob, fp["attributes"]["WEIGHTS_0"])
    assert np.allclose(jw_out.sum(axis=1), 1.0, atol=1e-5)
    # Morph delta at rim (first n_seg verts) must be 0.0, while brow ring (2*n_seg..3*n_seg) stays intact!
    mdp_out = _read_accessor(og, ob, fp["targets"][0]["POSITION"])
    assert np.max(np.abs(mdp_out[:n_seg])) < 1e-6
    assert np.min(np.abs(mdp_out[2 * n_seg : 3 * n_seg, 0])) > 0.009


def test_fit_garment_shoulder_drape_covers_trapezius_without_moving_vneck() -> None:
    from character_tool.body.soma.soma_archetype import fit_garment_shoulder_drape

    # Synthetic diagonal trapezius body: Y_top slopes from 156 cm at |X|=9 down to 151 cm at |X|=19
    xs = np.linspace(-20.0, 20.0, 41)
    zs = np.linspace(-6.0, 6.0, 9)
    b_pts, g_pts = [], []
    for x in xs:
        for z in zs:
            y_body = 156.0 - 0.5 * max(abs(x) - 9.0, 0.0)
            b_pts.append([x, y_body, z])
            b_pts.append([x, 140.0, z])
            # Flat-clipped garment top at Y = 151.0 everywhere (exposes trapezius at |X|=9..17!)
            y_gar = 148.0 if abs(x) < 8.0 and z > 2.0 else 151.0
            g_pts.append([x, y_gar, z])
            g_pts.append([x, 140.0, z])
    body_co = np.array(b_pts, dtype=np.float32)
    gar_co = np.array(g_pts, dtype=np.float32)

    out, st = fit_garment_shoulder_drape(gar_co, body_co, clearance_cm=0.55)
    assert st["max_lift_cm"] > 2.5
    # At |X|=12, top of garment must now sit above the trapezius (154.5 cm)!
    m_mid = (np.abs(np.abs(out[:, 0]) - 12.0) < 0.6) & (gar_co[:, 1] > 150.0) & (out[:, 2] < 2.0)
    assert float(out[m_mid, 1].max()) >= 154.8
    # Front V-neck center (|X| < 7, Z > 2) must remain completely untouched!
    m_vneck = (np.abs(out[:, 0]) < 7.0) & (out[:, 2] > 2.0)
    assert np.allclose(out[m_vneck], gar_co[m_vneck], atol=1e-5)


def test_archetype_spine_nape_no_midneck_lump() -> None:
    from character_tool.body.soma.soma_archetype import apply_archetype_sculpt, get_archetype

    pos = {
        "Root": [0.0, 0.0, 0.0],
        "Hips": [0.0, 95.0, 0.0],
        "Chest": [0.0, 138.0, 0.0],
        "Neck1": [0.0, 152.0, 0.0],
        "Neck2": [0.0, 158.0, 0.0],
        "Head": [0.0, 165.0, 0.0],
        "LeftArm": [17.0, 145.0, 0.0],
        "LeftForeArm": [35.0, 125.0, 0.0],
        "LeftHand": [50.0, 105.0, 0.0],
        "RightArm": [-17.0, 145.0, 0.0],
        "RightForeArm": [-35.0, 125.0, 0.0],
        "RightHand": [-50.0, 105.0, 0.0],
        "LeftLeg": [10.0, 92.0, 0.0],
        "LeftShin": [10.0, 50.0, 0.0],
        "LeftFoot": [10.0, 8.0, 0.0],
        "RightLeg": [-10.0, 92.0, 0.0],
        "RightShin": [-10.0, 50.0, 0.0],
        "RightFoot": [-10.0, 8.0, 0.0],
    }
    jnames = list(pos.keys())
    bt = np.tile(np.eye(4, dtype=np.float64), (len(jnames), 1, 1))
    for i, n in enumerate(jnames):
        bt[i, :3, 3] = pos[n]

    # Sample rear midline (x=0, z=-6.5) from upper thoracic (Y=136) to occiput (Y=164)
    ys = np.array([136.0, 144.0, 150.0, 154.0, 157.0, 158.5, 162.5], dtype=np.float64)
    co = np.column_stack([np.zeros_like(ys), ys, np.full_like(ys, -6.5)])
    spec = get_archetype("gothic_male_hero")
    co_out, _ = apply_archetype_sculpt(co, bt, jnames, spec)
    dz = co_out[:, 2] - co[:, 2]

    # Upper thoracic (Y=136..144) flattens forward (+Z)
    assert dz[0] > 2.0 and dz[1] > 2.0
    # Mid-neck rear (Y=150..158.5) must NEVER push backward (-Z) into a lump!
    assert float(dz[2:6].min()) >= -1e-6
    # Occiput transition (Y=162.5) receives gentle rear nape fill (-Z)
    assert dz[6] < -0.2


def test_head_stitch_preserves_sub_3mm_rim_vertices_zero_slits(tmp_path) -> None:
    from character_tool.body.soma.soma_head_stitch import stitch_head_and_soma_body, write_glb

    # Non-uniform azimuths with a tight 0.18 cm (< 0.28 cm coarse weld!) vertex pair on the rim
    ang = np.sort(np.concatenate([np.linspace(0.0, 2.0 * np.pi, 16, endpoint=False), [0.036]]))
    n_seg = len(ang)
    rings = [(0.0, 5.0), (-0.04, 6.2), (-0.12, 6.8), (-0.20, 0.01)]
    h_pos, h_nrm, h_uv = [], [], []
    for xg, r in rings:
        for a in ang:
            h_pos.append([xg, r * 0.01 * np.sin(a), r * 0.01 * np.cos(a)])
            h_nrm.append([0.0, np.sin(a), np.cos(a)])
            h_uv.append([a / (2.0 * np.pi), (-xg) / 0.20])
    h_pos = np.array(h_pos, dtype=np.float32)
    h_nrm = np.array(h_nrm, dtype=np.float32)
    h_uv = np.array(h_uv, dtype=np.float32)
    h_tris = []
    for ri in range(len(rings) - 1):
        for si in range(n_seg):
            s1 = (si + 1) % n_seg
            a0, a1 = ri * n_seg + si, ri * n_seg + s1
            b0, b1 = (ri + 1) * n_seg + si, (ri + 1) * n_seg + s1
            h_tris.append([a0, a1, b1])
            h_tris.append([a0, b1, b0])
    h_idx = np.array(h_tris, dtype=np.uint16).ravel()

    bin_buf = bytearray()
    bvs, accs = [], []

    def add_arr(arr: np.ndarray, ctype: int, atype: str) -> int:
        while len(bin_buf) % 4 != 0:
            bin_buf.append(0)
        off = len(bin_buf)
        raw = np.ascontiguousarray(arr).tobytes()
        bin_buf.extend(raw)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(raw)})
        accs.append({"bufferView": len(bvs) - 1, "componentType": ctype, "count": int(arr.shape[0]), "type": atype})
        return len(accs) - 1

    gltf = {
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "face", "mesh": 0}],
        "materials": [{"name": "OWN_TEST_HEAD"}],
        "meshes": [{
            "name": "face",
            "primitives": [{
                "attributes": {
                    "POSITION": add_arr(h_pos, 5126, "VEC3"),
                    "NORMAL": add_arr(h_nrm, 5126, "VEC3"),
                    "TEXCOORD_0": add_arr(h_uv, 5126, "VEC2"),
                },
                "indices": add_arr(h_idx, 5123, "SCALAR"),
                "material": 0,
            }],
        }],
        "buffers": [{"byteLength": len(bin_buf)}],
        "bufferViews": bvs,
        "accessors": accs,
    }
    in_glb = tmp_path / "tight_head.glb"
    out_glb = tmp_path / "tight_head_out.glb"
    write_glb(in_glb, gltf, bin_buf)

    m_sock = np.array([
        [0.0, -1.0, 0.0, 0.0],
        [1.0, 0.0, 0.0, 62.0],
        [0.0, 0.0, 1.0, 0.0],
        [0.0, 0.0, 0.0, 1.0],
    ], dtype=np.float64)
    ys_neck = np.linspace(52.0, 65.0, 8)
    s_ang = np.linspace(0.0, 2.0 * np.pi, 16, endpoint=False)
    s_pos, s_nrm = [], []
    for y in ys_neck:
        for a in s_ang:
            s_pos.append([5.5 * np.sin(a), y, 5.5 * np.cos(a)])
            s_nrm.append([np.sin(a), 0.0, np.cos(a)])
    s_pos = np.array(s_pos, dtype=np.float64)
    s_nrm = np.array(s_nrm, dtype=np.float64)
    s_tris = []
    for ri in range(len(ys_neck) - 1):
        for si in range(16):
            s1 = (si + 1) % 16
            a0, a1 = ri * 16 + si, ri * 16 + s1
            b0, b1 = (ri + 1) * 16 + si, (ri + 1) * 16 + s1
            s_tris.append([a0, b1, a1])
            s_tris.append([a0, b0, b1])
    s_tri_v = np.array(s_tris, dtype=np.int32)
    s_tri_l = np.arange(len(s_tri_v) * 3, dtype=np.int32).reshape(-1, 3)
    s_uv = np.full((len(s_tri_v) * 3, 2), 0.5, dtype=np.float32)
    s_ln = s_nrm[s_tri_v.ravel()]
    jnames = ["Hips", "Chest", "Neck1", "Neck2", "Head"]
    s_j4 = np.zeros((len(s_pos), 4), dtype=np.int32)
    s_j4[:, 0] = 2
    s_w4 = np.zeros((len(s_pos), 4), dtype=np.float32)
    s_w4[:, 0] = 1.0

    _, _, _, _, _, _, _, rep = stitch_head_and_soma_body(
        in_glb, out_glb, m_sock, s_pos, s_tri_v, s_tri_l, s_uv, s_ln, s_j4, s_w4,
        jnames, y_n1_g=54.0, floor_y=-100.0,
    )
    # Exact 0.05 mm rim loop must retain ALL 17 vertices (not collapse the 1.8 mm pair to 16!)
    assert rep["head_rim_verts"] == n_seg
    assert rep["max_seam_gap_mm"] == 0.0


def test_head_stitch_preserves_full_soma_neck_rim_without_dropping_tris(tmp_path) -> None:
    from character_tool.body.soma.soma_head_stitch import stitch_head_and_soma_body, write_glb

    # Synthetic --soma-neck head: open smooth bare-neck rim at radius 7.0 cm (W=14.0, D=14.0 >= 12x11 cm)
    n_seg = 24
    ang = np.linspace(0.0, 2.0 * np.pi, n_seg, endpoint=False)
    rings = [
        (0.03, 7.0),   # bottom bare-neck cut rim (up=-3 cm -> y_g=59 -> H=159 cm)
        (-0.02, 7.8),  # jaw/beard zone (must NOT be dropped!)
        (-0.12, 8.2),  # brow
        (-0.22, 0.01), # crown
    ]
    h_pos, h_nrm, h_uv = [], [], []
    for xg, r in rings:
        for a in ang:
            h_pos.append([xg, r * 0.01 * np.sin(a), r * 0.01 * np.cos(a)])
            h_nrm.append([0.0, np.sin(a), np.cos(a)])
            h_uv.append([a / (2.0 * np.pi), (0.03 - xg) / 0.25])
    h_pos = np.array(h_pos, dtype=np.float32)
    h_nrm = np.array(h_nrm, dtype=np.float32)
    h_uv = np.array(h_uv, dtype=np.float32)
    h_tris = []
    for ri in range(len(rings) - 1):
        for si in range(n_seg):
            s1 = (si + 1) % n_seg
            a0, a1 = ri * n_seg + si, ri * n_seg + s1
            b0, b1 = (ri + 1) * n_seg + si, (ri + 1) * n_seg + s1
            h_tris.append([a0, a1, b1])
            h_tris.append([a0, b1, b0])
    h_idx = np.array(h_tris, dtype=np.uint16).ravel()

    bin_buf = bytearray()
    bvs, accs = [], []

    def add_arr(arr: np.ndarray, ctype: int, atype: str) -> int:
        while len(bin_buf) % 4 != 0:
            bin_buf.append(0)
        off = len(bin_buf)
        raw = np.ascontiguousarray(arr).tobytes()
        bin_buf.extend(raw)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(raw)})
        accs.append({"bufferView": len(bvs) - 1, "componentType": ctype, "count": int(arr.shape[0]), "type": atype})
        return len(accs) - 1

    gltf = {
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "face", "mesh": 0}],
        "materials": [{"name": "OWN_TEST_HEAD"}],
        "meshes": [{
            "name": "face",
            "primitives": [{
                "attributes": {
                    "POSITION": add_arr(h_pos, 5126, "VEC3"),
                    "NORMAL": add_arr(h_nrm, 5126, "VEC3"),
                    "TEXCOORD_0": add_arr(h_uv, 5126, "VEC2"),
                },
                "indices": add_arr(h_idx, 5123, "SCALAR"),
                "material": 0,
            }],
        }],
        "buffers": [{"byteLength": len(bin_buf)}],
        "bufferViews": bvs,
        "accessors": accs,
    }
    in_glb = tmp_path / "soma_neck_head.glb"
    out_glb = tmp_path / "soma_neck_head_out.glb"
    write_glb(in_glb, gltf, bin_buf)

    m_sock = np.array([
        [0.0, -1.0, 0.0, 0.0],
        [1.0, 0.0, 0.0, 62.0],
        [0.0, 0.0, 1.0, 0.0],
        [0.0, 0.0, 0.0, 1.0],
    ], dtype=np.float64)
    ys_neck = np.linspace(52.0, 65.0, 10)
    s_pos, s_nrm = [], []
    for y in ys_neck:
        for a in ang:
            s_pos.append([7.2 * np.sin(a), y, 7.2 * np.cos(a)])
            s_nrm.append([np.sin(a), 0.0, np.cos(a)])
    s_pos = np.array(s_pos, dtype=np.float64)
    s_nrm = np.array(s_nrm, dtype=np.float64)
    s_tris = []
    for ri in range(len(ys_neck) - 1):
        for si in range(n_seg):
            s1 = (si + 1) % n_seg
            a0, a1 = ri * n_seg + si, ri * n_seg + s1
            b0, b1 = (ri + 1) * n_seg + si, (ri + 1) * n_seg + s1
            s_tris.append([a0, b1, a1])
            s_tris.append([a0, b0, b1])
    s_tri_v = np.array(s_tris, dtype=np.int32)
    s_tri_l = np.arange(len(s_tri_v) * 3, dtype=np.int32).reshape(-1, 3)
    s_uv = np.full((len(s_tri_v) * 3, 2), 0.5, dtype=np.float32)
    s_ln = s_nrm[s_tri_v.ravel()]
    jnames = ["Hips", "Chest", "Neck1", "Neck2", "Head"]
    s_j4 = np.zeros((len(s_pos), 4), dtype=np.int32)
    s_j4[:, 0] = 2
    s_w4 = np.zeros((len(s_pos), 4), dtype=np.float32)
    s_w4[:, 0] = 1.0

    _, _, _, _, _, _, _, rep = stitch_head_and_soma_body(
        in_glb, out_glb, m_sock, s_pos, s_tri_v, s_tri_l, s_uv, s_ln, s_j4, s_w4,
        jnames, y_n1_g=56.0, floor_y=-100.0,
    )
    # Full --soma-neck head MUST preserve 100% of head triangles (0 dropped!) with 0.0 mm seam gap
    assert rep["head_tris_dropped"] == 0
    assert rep["head_rim_verts"] == n_seg
    assert rep["max_seam_gap_mm"] == 0.0
    # Verify flared head.glb POSITION stays upright (brow/crown x_gltf < 0, NOT inverted!)
    from character_tool.body.soma.soma_head_stitch import _read_accessor, read_glb
    og, ob = read_glb(out_glb)
    pos_out = _read_accessor(og, ob, og["meshes"][0]["primitives"][0]["attributes"]["POSITION"])
    assert np.allclose(pos_out[2 * n_seg :], h_pos[2 * n_seg :], atol=1e-5)


def test_detail_normal_skin_is_unit_and_nonflat() -> None:
    from character_tool.body.soma.soma_skin_textures import make_detail_normal_skin

    n = make_detail_normal_skin(128)
    assert n.shape == (128, 128, 3)
    norms = np.linalg.norm(n, axis=-1)
    assert np.allclose(norms, 1.0, atol=1e-4)
    assert float(n[..., 2].min()) > 0.2
    xy_med = float(np.median(np.linalg.norm(n[..., :2], axis=-1)))
    assert 0.03 < xy_med < 0.45


def test_rasterize_skin_zones_maps_joints_with_gutter_dilation() -> None:
    from character_tool.body.soma.soma_skin_textures import rasterize_skin_zones

    jnames = ["Hips", "Chest", "Neck1", "LeftForeArm", "LeftHand", "LeftHandIndex2"]
    bt = np.tile(np.eye(4, dtype=np.float64), (len(jnames), 1, 1))
    bt[1, :3, 3] = [0.0, 135.0, 2.0]
    bt[2, :3, 3] = [0.0, 152.0, 0.0]
    bt[3, :3, 3] = [30.0, 125.0, 0.0]
    bt[4, :3, 3] = [45.0, 105.0, 0.0]
    bt[5, :3, 3] = [52.0, 98.0, 0.0]

    # Two UV quads: left half = Neck1, right half = LeftHandIndex2 (thin finger!)
    co = np.array(
        [
            [0.0, 154.0, 2.0], [3.0, 154.0, 2.0], [3.0, 157.0, 2.0], [0.0, 157.0, 2.0],
            [52.0, 98.0, 0.0], [54.0, 98.0, 0.0], [54.0, 96.0, 0.0], [52.0, 96.0, 0.0],
        ],
        dtype=np.float32,
    )
    tri_v = np.array([[0, 1, 2], [0, 2, 3], [4, 5, 6], [4, 6, 7]], dtype=np.int32)
    tri_l = np.arange(12, dtype=np.int32).reshape(4, 3)
    uv_v = np.array(
        [
            [0.10, 0.20], [0.40, 0.20], [0.40, 0.80], [0.10, 0.80],
            [0.60, 0.20], [0.90, 0.20], [0.90, 0.80], [0.60, 0.80],
        ],
        dtype=np.float32,
    )
    uv = uv_v[tri_v.ravel()]
    j4 = np.zeros((8, 4), dtype=np.int32)
    w4 = np.zeros((8, 4), dtype=np.float32)
    j4[:4, 0] = 2  # Neck1
    j4[4:, 0] = 5  # LeftHandIndex2
    w4[:, 0] = 1.0

    zones = rasterize_skin_zones(co, tri_v, tri_l, uv, j4, w4, jnames, bt, grid_size=64)
    assert zones["neck"][32, 16] > 0.85
    assert zones["fingers_thin"][32, 48] > 0.85
    assert zones["neck"][32, 48] < 0.05
    # Gutter at u=0.02 should inherit nearby neck values via Voronoi dilation (not stay zero!)
    assert zones["neck"][32, 1] > 0.50


def test_realistic_skin_delight_normal_roughness_and_biology(tmp_path: Path) -> None:
    from PIL import Image

    from character_tool.body.soma.soma_skin_textures import build_realistic_body_skin

    h, w = 256, 256
    # Synthetic Tripo albedo with dark baked shadow stripe on left half
    alb = np.full((h, w, 3), [0.56, 0.42, 0.31], dtype=np.float32)
    alb[:, : w // 4] = [0.26, 0.19, 0.14]  # harsh baked Tripo shadow
    nrm = np.zeros((h, w, 3), dtype=np.float32)
    nrm[..., 2] = 1.0  # completely flat base normal (|xy|=0)
    rgh = np.full((h, w), 0.54, dtype=np.float32)
    ao = np.ones((h, w), dtype=np.float32)
    ao[:, : w // 4] = 0.50

    # Synthetic zones: top-left=neck, top-right=clavicle, bottom-left=fingers_thin, bottom-right=elbow_knee
    z_zeros = np.zeros((64, 64), dtype=np.float32)
    zones = {
        k: z_zeros.copy()
        for k in ("neck", "nape", "clavicle", "forearm", "hand", "fingers_thin", "elbow_knee", "sun_exposed")
    }
    zones["neck"][:32, :32] = 1.0
    zones["clavicle"][:32, 32:] = 1.0
    zones["fingers_thin"][32:, :32] = 1.0
    zones["elbow_knee"][32:, 32:] = 1.0

    # Synthetic head skin reference (sRGB=[0.51, 0.39, 0.31]) + ORM (roughness=0.67)
    head_alb_p = tmp_path / "skin.dds"
    head_orm_p = tmp_path / "skin_orm.dds"
    Image.fromarray(np.full((64, 64, 3), [130, 99, 79], dtype=np.uint8)).save(head_alb_p, format="PNG")
    Image.fromarray(np.full((64, 64, 3), [255, 171, 0], dtype=np.uint8)).save(head_orm_p, format="PNG")

    out_alb, out_nrm, out_orm, stats = build_realistic_body_skin(
        alb, nrm, rgh, ao, zones_512=zones, head_skin_path=head_alb_p, seed=7
    )
    assert out_alb.shape == (h, w, 3)
    assert out_nrm.shape == (h, w, 3)
    assert out_orm.shape == (h, w, 3)
    # 1. Baked shadow stripe lifted cleanly (delighted)
    assert float(out_alb[:, : w // 4, 0].mean()) > 0.30
    # 2. Flat normal gained realistic concave pore/Langer relief and stays unit length
    assert np.allclose(np.linalg.norm(out_nrm, axis=-1), 1.0, atol=1e-4)
    assert 0.025 < stats["normal_xy_med"] < 0.16
    # 3. Roughness is anchored to head rim on neck, oilier on clavicles, drier on elbows
    r_neck = float(np.median(out_orm[: h // 2, : w // 2, 1]))
    r_clav = float(np.median(out_orm[: h // 2, w // 2 :, 1]))
    r_elbow = float(np.median(out_orm[h // 2 :, w // 2 :, 1]))
    assert r_clav < r_neck < r_elbow
    # 4. ORM.b encodes skin biology (>= 0.08 everywhere; thin fingers > normal neck > dry elbows)
    b_neck = float(np.median(out_orm[: h // 2, : w // 2, 2]))
    b_fingers = float(np.median(out_orm[h // 2 :, : w // 2, 2]))
    b_elbow = float(np.median(out_orm[h // 2 :, w // 2 :, 2]))
    assert float(out_orm[..., 2].min()) >= 0.079
    assert b_fingers > 0.80 > b_neck > b_elbow


def test_garment_fit_cage_sdf_balloon_and_rigid_buckle() -> None:
    from character_tool.body.soma.soma_garment_fit import fit_garment_to_body
    from character_tool.body.soma.verify_garment import GarmentGateThresholds, verify_garment

    # Synthetic cylindrical torso body (Y = 0..170 cm, radius 14 cm) + sculpted target (+2 cm wider in X)
    n_y, n_a = 18, 24
    ys = np.linspace(0.0, 170.0, n_y)
    angs = np.linspace(0.0, 2.0 * np.pi, n_a, endpoint=False)
    b_src, b_dst = [], []
    for y in ys:
        for a in angs:
            b_src.append([14.0 * np.cos(a), y, 12.0 * np.sin(a)])
            b_dst.append([16.0 * np.cos(a), y, 12.0 * np.sin(a)])
    b_src = np.array(b_src, dtype=np.float32)
    b_dst = np.array(b_dst, dtype=np.float32)
    b_tris = []
    for iy in range(n_y - 1):
        for ia in range(n_a):
            ia1 = (ia + 1) % n_a
            p00, p01 = iy * n_a + ia, iy * n_a + ia1
            p10, p11 = (iy + 1) * n_a + ia, (iy + 1) * n_a + ia1
            b_tris.append([p00, p01, p11])
            b_tris.append([p00, p11, p10])
    b_tris = np.array(b_tris, dtype=np.int32)

    # Garment cylinder around torso (Y = 90..150 cm):
    # - left side dents INWARD (penetration!), front puffs OUTWARD (Tripo balloon!), bottom front has metallic buckle!
    gy_n, ga_n = 12, 24
    gys = np.linspace(90.0, 150.0, gy_n)
    g_co = []
    g_uv_v = []
    for iy, y in enumerate(gys):
        for ia, a in enumerate(angs):
            rx, rz = 15.0, 13.0
            if np.cos(a) > 0.7 and 110.0 <= y <= 135.0:
                rx = 12.0  # inward skin penetration
            if np.sin(a) > 0.7 and 115.0 <= y <= 140.0:
                rz = 18.5  # Tripo front chest balloon (+6.5 cm!)
            g_co.append([rx * np.cos(a), y, rz * np.sin(a)])
            # Put front lower buckle vertices into UV [0.8..1.0, 0.8..1.0]
            is_buckle = (iy in (1, 2, 3)) and (ia in (5, 6, 7))
            g_uv_v.append([0.9, 0.9] if is_buckle else [0.1, 0.1])
    g_co = np.array(g_co, dtype=np.float32)
    g_uv_v = np.array(g_uv_v, dtype=np.float32)
    g_tris = []
    for iy in range(gy_n - 1):
        for ia in range(ga_n):
            ia1 = (ia + 1) % ga_n
            p00, p01 = iy * ga_n + ia, iy * ga_n + ia1
            p10, p11 = (iy + 1) * ga_n + ia, (iy + 1) * ga_n + ia1
            g_tris.append([p00, p01, p11])
            g_tris.append([p00, p11, p10])
    g_tris = np.array(g_tris, dtype=np.int32)
    g_tri_l = np.arange(len(g_tris) * 3, dtype=np.int32).reshape(-1, 3)
    g_uv = g_uv_v[g_tris.ravel()]

    # Metallic mask: UV >= 0.75 is rigid metal buckle
    met_img = np.zeros((32, 32), dtype=np.float32)
    met_img[:8, 24:] = 1.0  # Blender v=0.9 -> row=(1-0.9)*31 ~ 3, col=0.9*31 ~ 28

    fitted_co, rep = fit_garment_to_body(
        g_co,
        g_tris,
        b_dst,
        body_tris=b_tris,
        body_src_co=b_src,
        layer="leather",
        tri_l=g_tri_l,
        uv=g_uv,
        metallic_img=met_img,
    )
    assert rep["penetrating_before"] > 0
    assert rep["penetrating_after"] == 0
    assert rep["chest_depth_after_cm"] < rep["chest_depth_before_cm"]
    assert rep["rigid_clusters"] == 1
    assert rep["rigid_max_strain_pct"] == 0.0

    verdict = verify_garment(
        g_co,
        fitted_co,
        g_tris,
        b_dst,
        body_tris=b_tris,
        tri_l=g_tri_l,
        uv=g_uv,
        metallic_img=met_img,
        thresholds=GarmentGateThresholds(max_torso_depth_cm=34.0),
    )
    assert verdict["passed"], f"Expected garment verification pass, got {verdict}"
    # Verify gate catches budget violation cleanly (tris and UV-split wedges!)
    strict_fail = verify_garment(
        g_co,
        fitted_co,
        g_tris,
        b_dst,
        body_tris=b_tris,
        thresholds=GarmentGateThresholds(max_tris=10),
    )
    assert not strict_fail["passed"]
    assert any("tris" in f for f in strict_fail["failures"])
    # Distinct UV per corner -> wedges > geometric verts; gate must reject when wedges exceed max_verts
    split_uv = np.stack([np.linspace(0.0, 1.0, len(g_tris) * 3), np.linspace(0.0, 1.0, len(g_tris) * 3)], axis=1)
    wedge_fail = verify_garment(
        g_co,
        fitted_co,
        g_tris,
        b_dst,
        body_tris=b_tris,
        tri_l=g_tri_l,
        uv=split_uv,
        thresholds=GarmentGateThresholds(max_verts=len(g_co) + 5),
    )
    assert not wedge_fail["passed"]
    assert wedge_fail["metrics"]["wedges"] > len(g_co) + 5
    assert any("wedges" in f for f in wedge_fail["failures"])


def test_soma_export_armor_flags_cli_and_render_rigs(tmp_path: Path) -> None:
    """Verify soma_export armor flags, isolated rig naming, and canonical bind-pose validation."""
    import inspect
    import json
    import pytest

    from character_tool.body.soma import soma_export

    sig = inspect.signature(soma_export.export_hero)
    for param in (
        "mesh_name", "outfit_mat", "mat_folder", "shared_skin",
        "is_armor", "sheen", "detail_strength", "rig_name", "shared_rig_mdh",
    ):
        assert param in sig.parameters, f"Missing armor export parameter {param!r}"
    assert sig.parameters["mesh_name"].default == "HUM_BODY_HERO.MDM"
    assert sig.parameters["is_armor"].default is False
    assert sig.parameters["shared_skin"].default is False

    # Independent armor export without --shared-rig-mdh must isolate its rig name (never overwrite HUM_RIG_SOMA)
    assert soma_export._resolve_rig_name("HUM_BODY_HERO.MDM", is_armor=False) == "HUM_RIG_SOMA"
    assert soma_export._resolve_rig_name("ARMOR_LEATHER_L.MDM", is_armor=True) == "HUM_RIG_SOMA_ARMOR_LEATHER_L"
    assert soma_export._resolve_rig_name(
        "ARMOR_LEATHER_L.MDM", is_armor=True, shared_rig_mdh=tmp_path / "HUM_RIG_SOMA.MDH.json",
    ) == "HUM_RIG_SOMA"

    # Canonical MDH validation passes on identical bind pose and fails loudly on drifted bone transform
    nodes = [
        {"name": "Root", "parent_index": -1, "transform": np.eye(4).reshape(-1).tolist()},
        {"name": "LeftArm", "parent_index": 0, "transform": np.eye(4).reshape(-1).tolist()},
    ]
    canon = tmp_path / "HUM_RIG_SOMA.MDH.json"
    canon.write_text(json.dumps({"data": {"nodes": nodes}}), encoding="utf-8")
    soma_export._validate_canonical_mdh(nodes, canon)

    drifted = [nodes[0], {"name": "LeftArm", "parent_index": 0, "transform": (np.eye(4) + 0.05).reshape(-1).tolist()}]
    with pytest.raises(ValueError, match="Bind pose mismatch"):
        soma_export._validate_canonical_mdh(drifted, canon)


def test_detect_rotation_to_soma_prefers_head_when_boots_disagree() -> None:
    """When turnaround side-view boots point backwards, head/nose protrusion must win."""
    from character_tool.body.soma.soma_fit import _detect_rotation_to_soma

    rng = np.random.default_rng(7)
    # Build synthetic Tripo-style figure: arms span Z ([-0.35, +0.35]), depth along X, height Y in [0, 1]
    torso = np.column_stack([
        rng.uniform(-0.08, 0.08, 400),
        rng.uniform(0.20, 0.85, 400),
        rng.uniform(-0.35, 0.35, 400),
    ])
    ankles = np.column_stack([
        rng.uniform(-0.02, 0.02, 80),
        rng.uniform(0.09, 0.13, 80),
        rng.uniform(-0.10, 0.10, 80),
    ])
    # Head centered near x=0 (up to crown y=1.0) with nose protruding towards +X at y=0.90..0.93
    head = np.column_stack([
        rng.uniform(-0.05, 0.05, 160),
        rng.uniform(0.87, 1.00, 160),
        rng.uniform(-0.06, 0.06, 160),
    ])
    nose = np.column_stack([
        rng.uniform(0.07, 0.09, 25),
        rng.uniform(0.90, 0.93, 25),
        rng.uniform(-0.015, 0.015, 25),
    ])
    # Case 1: Normal feet pointing +X
    feet_fwd = np.column_stack([
        rng.uniform(-0.02, 0.10, 80),
        rng.uniform(0.0, 0.05, 80),
        rng.uniform(-0.10, 0.10, 80),
    ])
    pts_ok = np.vstack([torso, ankles, head, nose, feet_fwd])
    R_ok = _detect_rotation_to_soma(pts_ok)
    assert np.allclose(R_ok @ np.array([1.0, 0.0, 0.0]), [0.0, 0.0, 1.0])

    # Case 2: Flipped boots pointing -X while head/nose still points +X -> must still map +X to +Z!
    feet_back = feet_fwd.copy()
    feet_back[:, 0] = -feet_back[:, 0]
    pts_bad = np.vstack([torso, ankles, head, nose, feet_back])
    R_bad = _detect_rotation_to_soma(pts_bad)
    assert np.allclose(R_bad @ np.array([1.0, 0.0, 0.0]), [0.0, 0.0, 1.0])


def test_pose_audit_protects_bare_neck_cylinder_and_covers_high_collar() -> None:
    """Auto-tuck must never crush exposed bare neck above collar rim (y>151.5, |x|<9.5),
    while still covering upper chest skin genuinely behind a high armor collar (signed_rest < -0.15)."""
    from character_tool.body.soma.soma_pose_audit import _identify_covered_skin_candidates

    # Vertical front-facing collar panel at z=5.0, x in [-8, +8], y in [145, 155]
    gx, gy = np.meshgrid(np.linspace(-8.0, 8.0, 5), np.linspace(145.0, 155.0, 5))
    g_co = np.column_stack([gx.ravel(), gy.ravel(), np.full(gx.size, 5.0)])
    g_tris = []
    for r in range(4):
        for c in range(4):
            i0 = r * 5 + c
            g_tris.append([i0, i0 + 1, i0 + 6])
            g_tris.append([i0, i0 + 6, i0 + 5])
    g_tri = np.array(g_tris, dtype=np.int32)

    # Skin mesh behind the collar at z=4.5, extending up into bare neck at y=153..156
    sx, sy = np.meshgrid(np.linspace(-6.0, 6.0, 5), np.linspace(146.0, 156.0, 6))
    s_co = np.column_stack([sx.ravel(), sy.ravel(), np.full(sx.size, 4.5)])
    s_tris = []
    for r in range(5):
        for c in range(4):
            i0 = r * 5 + c
            s_tris.append([i0, i0 + 1, i0 + 6])
            s_tris.append([i0, i0 + 6, i0 + 5])
    s_tri = np.array(s_tris, dtype=np.int32)

    covered, _ = _identify_covered_skin_candidates(s_co, s_tri, g_co, g_tri)
    # Bare neck cylinder (y > 151.5, |x| < 9.5) must NEVER be marked covered
    assert not np.any(covered[s_co[:, 1] > 151.5])
    # Chest skin strictly behind high collar lacing (y=146..148, |x|<=3, z=4.5 < 5.0) MUST be covered
    high_collar_chest = (s_co[:, 1] >= 145.5) & (s_co[:, 1] <= 148.5) & (np.abs(s_co[:, 0]) <= 3.5)
    assert np.all(covered[high_collar_chest])


def test_garment_fit_deflates_baggy_sleeves_and_waist() -> None:
    """Full-body zoned radial tailoring must slim baggy sleeves & waist while keeping min clearance."""
    from character_tool.body.soma.soma_garment_fit import fit_garment_to_body

    # Simple body cylinder (y in [0, 180]) + arm cylinder extending along +X (x in [20, 48], y=120)
    theta = np.linspace(0.0, 2.0 * np.pi, 16, endpoint=False)
    y_vals = np.linspace(0.0, 180.0, 19)
    b_verts, b_tris = [], []
    for y in y_vals:
        for th in theta:
            b_verts.append([14.0 * np.cos(th), y, 10.0 * np.sin(th)])
    n_ring = len(theta)
    for r in range(len(y_vals) - 1):
        for c in range(n_ring):
            cn = (c + 1) % n_ring
            i0 = r * n_ring + c
            i1 = r * n_ring + cn
            i2 = (r + 1) * n_ring + c
            i3 = (r + 1) * n_ring + cn
            b_tris.append([i0, i1, i3])
            b_tris.append([i0, i3, i2])
    body = np.array(b_verts, dtype=np.float64)
    b_tri = np.array(b_tris, dtype=np.int32)

    # Oversized baggy garment shell (+4.5 cm radial air gap around torso & waist)
    g_verts = []
    for y in y_vals:
        for th in theta:
            g_verts.append([18.5 * np.cos(th), y, 14.5 * np.sin(th)])
    g_co = np.array(g_verts, dtype=np.float64)
    fitted, _ = fit_garment_to_body(g_co, b_tri, body, body_tris=b_tri, layer="leather")

    # Waist band (y ~ 105..120 -> y_norm ~ 0.58..0.67) and legs (y ~ 30..70) must both deflate inward!
    m_waist = (g_co[:, 1] >= 105.0) & (g_co[:, 1] <= 120.0)
    r_before = np.hypot(g_co[m_waist, 0], g_co[m_waist, 2]).mean()
    r_after = np.hypot(fitted[m_waist, 0], fitted[m_waist, 2]).mean()
    assert r_after < r_before - 0.8, f"Expected baggy waist deflation, got {r_before:.2f} -> {r_after:.2f}"
    m_leg = (g_co[:, 1] >= 30.0) & (g_co[:, 1] <= 70.0)
    rl_before = np.hypot(g_co[m_leg, 0], g_co[m_leg, 2]).mean()
    rl_after = np.hypot(fitted[m_leg, 0], fitted[m_leg, 2]).mean()
    assert rl_after < rl_before - 0.8, f"Expected baggy leg deflation, got {rl_before:.2f} -> {rl_after:.2f}"


def test_lbs_pose_arms_with_include_legs_rotates_legs_to_scan_stance() -> None:
    """Verify lbs_pose_arms(..., include_legs=True) aligns LeftLeg/RightLeg toward shifted scan calves."""
    from character_tool.body.soma.soma_fit import lbs_pose_arms

    jnames = ["Hips", "LeftArm", "LeftHand", "RightArm", "RightHand", "LeftLeg", "LeftFoot", "RightLeg", "RightFoot"]
    parents = [-1, 0, 1, 0, 3, 0, 5, 0, 7]
    bt = np.tile(np.eye(4, dtype=np.float64), (len(jnames), 1, 1))
    pos = {
        "Hips": [0, 95, 0],
        "LeftArm": [18, 145, 0], "LeftHand": [48, 115, 0],
        "RightArm": [-18, 145, 0], "RightHand": [-48, 115, 0],
        "LeftLeg": [10, 90, 0], "LeftFoot": [10, 10, -8],
        "RightLeg": [-10, 90, 0], "RightFoot": [-10, 10, -8],
    }
    for i, n in enumerate(jnames):
        bt[i, :3, 3] = pos[n]

    verts = np.array([[10.0, 30.0, -6.0], [-10.0, 30.0, -6.0]], dtype=np.float32)
    ji = np.array([[5, 0, 0, 0], [7, 0, 0, 0]], dtype=np.int32)
    jw = np.array([[1.0, 0.0, 0.0, 0.0], [1.0, 0.0, 0.0, 0.0]], dtype=np.float32)

    rng = np.random.default_rng(11)
    # Scan calves shifted forward to z=+4 (vs bind z=-6)
    l_calf = np.column_stack([rng.uniform(8, 18, 80), rng.uniform(18, 40, 80), rng.uniform(2, 6, 80)])
    r_calf = np.column_stack([rng.uniform(-18, -8, 80), rng.uniform(18, 40, 80), rng.uniform(2, 6, 80)])
    scan_pts = np.vstack([l_calf, r_calf])

    v_no_legs, _ = lbs_pose_arms(verts, bt, jnames, parents, ji, jw, scan_pts, include_legs=False)
    v_with_legs, _ = lbs_pose_arms(verts, bt, jnames, parents, ji, jw, scan_pts, include_legs=True)
    assert np.allclose(v_no_legs, verts)
    assert float(v_with_legs[0, 2]) > float(verts[0, 2]) + 4.0
    assert float(v_with_legs[1, 2]) > float(verts[1, 2]) + 4.0




