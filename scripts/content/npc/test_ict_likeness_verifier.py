"""Unit tests for ICT-FaceKit likeness verifier (3D/texture/groom sanitizers & CLI report)."""
from __future__ import annotations

import base64
import io
import json
import sys
from pathlib import Path

import numpy as np
import pytest
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
ICT_DIR = ROOT / "character-tool" / "src" / "character_tool" / "head" / "ict"
if str(ICT_DIR) not in sys.path:
    sys.path.insert(0, str(ICT_DIR))

import ict_verify_geom as geom  # noqa: E402
import verify_likeness  # noqa: E402


def _b64_jpeg(arr: np.ndarray) -> str:
    buf = io.BytesIO()
    Image.fromarray(arr.astype(np.uint8)).save(buf, format="JPEG", quality=90)
    return base64.b64encode(buf.getvalue()).decode("ascii")


def _make_fake_textures(build_dir: Path, *, exploded_lips: bool = False, bad_orm_y: bool = False) -> None:
    bake = build_dir / "bake"
    bake.mkdir(parents=True, exist_ok=True)
    # 512x256 scaled proxy (same 2:1 M_Face|M_BackHead aspect)
    h, w = 512, 1024
    nrm = np.full((h, w, 3), [128, 128, 255], dtype=np.uint8)
    # Add clean nasolabial relief on left half
    rng = np.random.default_rng(42)
    nrm[215:280, 170:215, 0] = np.clip(128 + rng.normal(0, 22, size=(65, 45)), 0, 255).astype(np.uint8)
    nrm[215:280, 297:342, 0] = np.clip(128 + rng.normal(0, 22, size=(65, 45)), 0, 255).astype(np.uint8)
    if exploded_lips:
        # Simulate Diego v7 Cycles missed-ray explosion inside inner lip core
        nrm[276:303, 209:303, 0] = 248
        nrm[276:303, 209:303, 1] = 244
    Image.fromarray(nrm).save(bake / "skin_normal.png")

    orm = np.full((512, 1024, 3), [255, 165, 0], dtype=np.uint8)
    lip_y = 251 if bad_orm_y else 289
    orm[lip_y - 6:lip_y + 6, 210:302, 1] = 115
    Image.fromarray(orm).save(bake / "skin_orm.png")

    eye = np.full((128, 128, 3), 210, dtype=np.uint8)
    eye[52:76, 52:76] = 12
    Image.fromarray(eye).save(bake / "eye.png")


def _make_fake_groom(build_dir: Path, *, tie_z_rel_cm: float = -0.3, stray_cheek: bool = False) -> None:
    gdir = build_dir / "groom"
    gdir.mkdir(parents=True, exist_ok=True)
    ear_bot_z = -0.02
    p_head = np.array([[0.0, 0.0, 0.0], [0.08, 0.0, 0.0]], dtype=np.float32)
    n_head = np.array([[0.0, -1.0, 0.0], [1.0, 0.0, 0.0]], dtype=np.float32)
    is_ear = np.array([False, True], dtype=bool)
    np.savez(gdir / "master_guides.npz", ear_bot_z=np.array(ear_bot_z, dtype=np.float32),
             P_head=p_head, N_head=n_head, is_ear=is_ear)

    pts = np.zeros((20, 4, 3), dtype=np.float32)
    pts[:, :, 1] = -0.05
    np.savez(
        gdir / "hair_groom.npz",
        pts=pts,
        has_ponytail=np.array(True),
        tie_center=np.array([0.0, 0.09, ear_bot_z + tie_z_rel_cm / 100.0], dtype=np.float32),
    )

    bpts = np.zeros((600, 8, 3), dtype=np.float32)
    bpts[:, :, 0] = np.linspace(-0.015, 0.015, 600)[:, None]  # contiguous central mustache (0.05 mm spacing)
    bpts[:, :, 1] = -0.08
    bpts[:, :, 2] = ear_bot_z
    if stray_cheek:
        bpts[:30, :, 0] = 0.042  # 5% stray mustache roots in bare nasolabial cheek zone (also detached island)
    np.savez(gdir / "beard_groom.npz", pts=bpts)


def test_texture_sanitizer_catches_v7_regressions(tmp_path: Path) -> None:
    pytest.importorskip("scipy")
    clean_dir = tmp_path / "clean"
    _make_fake_textures(clean_dir, exploded_lips=False, bad_orm_y=False)
    res_ok = {c["name"]: c for c in geom.check_textures(clean_dir)}
    assert res_ok["lip_normal_exploded_pct"]["status"] == "PASS"
    assert res_ok["nasolabial_normal_rms"]["status"] == "PASS"
    assert res_ok["skin_orm_lip_y_err_px"]["status"] == "PASS"
    assert res_ok["eye_pupil_center_lum"]["status"] == "PASS"

    bad_dir = tmp_path / "v7_bad"
    _make_fake_textures(bad_dir, exploded_lips=True, bad_orm_y=True)
    res_bad = {c["name"]: c for c in geom.check_textures(bad_dir)}
    assert res_bad["lip_normal_exploded_pct"]["status"] == "FAIL"
    assert res_bad["skin_orm_lip_y_err_px"]["status"] == "FAIL"


def test_texture_sanitizer_handles_rgba_dxt5_and_pale_eyes(tmp_path: Path) -> None:
    pytest.importorskip("scipy")
    bake = tmp_path / "bake"
    bake.mkdir(parents=True, exist_ok=True)
    h, w = 512, 1024
    # OpenGothic DXT5 normal layout: R=G=B=ny, A=nx
    nrm = np.full((h, w, 4), [128, 128, 128, 128], dtype=np.uint8)
    rng = np.random.default_rng(7)
    nrm[215:280, 170:215, 3] = np.clip(128 + rng.normal(0, 20, size=(65, 45)), 0, 255).astype(np.uint8)
    nrm[215:280, 297:342, 3] = np.clip(128 + rng.normal(0, 20, size=(65, 45)), 0, 255).astype(np.uint8)
    # Exploded nx encoded in alpha channel (must be detected even when G=128)
    nrm[276:303, 209:303, 3] = 250
    Image.fromarray(nrm, mode="RGBA").save(bake / "skin_normal.png")

    # Pale necromancer iris (like Xardas)
    eye = np.full((128, 128, 3), 210, dtype=np.uint8)
    eye[52:76, 52:76] = 105
    Image.fromarray(eye).save(bake / "eye.png")

    res_auto = {c["name"]: c for c in geom.check_textures(tmp_path, eye_style="auto")}
    assert res_auto["lip_normal_exploded_pct"]["status"] == "FAIL"
    assert res_auto["nasolabial_normal_rms"]["status"] == "PASS"
    assert res_auto["eye_pupil_center_lum"]["status"] == "FAIL"

    res_pale = {c["name"]: c for c in geom.check_textures(tmp_path, eye_style="pale")}
    assert "eye_pupil_center_lum" not in res_pale


def test_groom_sanitizer_catches_high_tie_and_stray_mustache(tmp_path: Path) -> None:
    pytest.importorskip("scipy")
    ok_dir = tmp_path / "ok"
    _make_fake_groom(ok_dir, tie_z_rel_cm=-0.37, stray_cheek=False)
    res_ok = {c["name"]: c for c in geom.check_groom(ok_dir, beard_style="mustache")}
    assert res_ok["ponytail_tie_rel_earlobe_cm"]["status"] == "PASS"
    assert res_ok["mustache_stray_cheek_pct"]["status"] == "PASS"
    assert res_ok["mustache_stray_island_pct"]["status"] == "PASS"

    bad_dir = tmp_path / "bad"
    _make_fake_groom(bad_dir, tie_z_rel_cm=3.5, stray_cheek=True)
    res_bad = {c["name"]: c for c in geom.check_groom(bad_dir, beard_style="mustache")}
    assert res_bad["ponytail_tie_rel_earlobe_cm"]["status"] == "FAIL"
    assert res_bad["mustache_stray_cheek_pct"]["status"] == "FAIL"
    assert res_bad["mustache_stray_island_pct"]["status"] == "FAIL"


def test_run_verification_writes_json_md_and_sheet(tmp_path: Path) -> None:
    pytest.importorskip("scipy")
    # Synthetic aligned portrait with dark irises on bright sclera for eye_lines.fit_iris
    face = np.full((512, 512, 3), [185, 140, 115], dtype=np.uint8)
    for cx in (194, 318):
        face[210:238, cx - 22:cx + 22] = [235, 232, 228]  # sclera
        yy, xx = np.mgrid[:512, :512]
        iris = np.hypot(xx - cx, yy - 224) <= 9.0
        face[iris] = [45, 28, 18]

    concept_p = tmp_path / "concept.jpg"
    render_p = tmp_path / "render.jpg"
    Image.fromarray(face).save(concept_p)
    Image.fromarray(face).save(render_p)

    lm106 = np.full((106, 2), [256.0, 260.0], dtype=np.float64)
    lm106[33:43] = [[172 + i * (44.0 / 9.0), 224 + (-10 if i < 5 else 10)] for i in range(10)]
    lm106[35] = [172.0, 224.0]
    lm106[39] = [216.0, 224.0]
    lm106[87:97] = [[296 + i * (44.0 / 9.0), 224 + (-10 if i < 5 else 10)] for i in range(10)]
    lm106[89] = [296.0, 224.0]
    lm106[93] = [340.0, 224.0]

    def _fake_remote(_url, _c, _r, *, return_overlays=True):
        return {
            "identity_cosine": 0.74,
            "elapsed_ms": 180.0,
            "landmarks_geom": {
                "nme_all_ipd": 0.04,
                "group_nme_ipd": {"jaw": 0.03},
                "proportions": {
                    "lower_jaw_width_ratio": 0.99,
                    "eye_to_chin_ratio": 1.00,
                    "eye_lr_height_asym_ipd": 0.005,
                },
            },
            "parsing": {
                "part_iou": {"hair": 0.78, "eyes": 0.74, "lips": 0.72},
                "forehead_skin_leak": 0.03,
                "cheek_hair_leak": 0.0,
                "head_area_ratio": 1.00,
                "head_width_ratio": 0.99,
                "color_lab": {
                    "skin": {"delta_e": 5.2, "chroma_de": 0.54, "delta_l": 1.0, "delta_a": 0.5, "delta_b": 0.2},
                    "lips": {"delta_e": 6.1, "chroma_de": 0.0, "delta_l": -1.0, "delta_a": 0.0, "delta_b": 0.0},
                    "hair": {"delta_e": 4.0, "chroma_de": 0.0, "delta_l": 0.5, "delta_a": 0.0, "delta_b": 0.0},
                },
            },
            "dinov2": {
                "global_cls_cosine": 0.82,
                "zone_cosines": {
                    "eyes": 0.91, "nasolabial": 0.89, "lips_mustache": 0.90, "forehead_hairline": 0.78,
                },
            },
            "aligned_lm106": {"concept": lm106.tolist(), "render": lm106.tolist()},
            "overlays": {
                "aligned_concept_b64": _b64_jpeg(face),
                "aligned_render_b64": _b64_jpeg(face),
                "parsing_overlay_b64": _b64_jpeg(face),
            },
        }

    out_dir = tmp_path / "out"
    report = verify_likeness.run_verification(
        stage="in-game",
        concept_path=concept_p,
        render_path=render_p,
        out_dir=out_dir,
        url="http://fake.local:47836",
        remote_fn=_fake_remote,
    )
    assert report["verdict"] == "PASS"
    assert (out_dir / "likeness_report.json").is_file()
    assert (out_dir / "likeness_report.md").is_file()
    assert (out_dir / "likeness_audit_sheet.jpg").is_file()
    assert json.loads((out_dir / "likeness_report.json").read_text())["verdict"] == "PASS"

    # Regression check: -10% chin squash and narrowed head silhouette must FAIL proportion gates
    def _squashed_remote(_url, _c, _r, *, return_overlays=True):
        d = _fake_remote(_url, _c, _r, return_overlays=return_overlays)
        d["landmarks_geom"]["proportions"]["eye_to_chin_ratio"] = 0.90
        d["parsing"]["head_width_ratio"] = 0.86
        return d

    rep_bad = verify_likeness.run_verification(
        stage="in-game",
        concept_path=concept_p,
        render_path=render_p,
        out_dir=tmp_path / "out_squashed",
        url="http://fake.local:47836",
        remote_fn=_squashed_remote,
    )
    by_name = {c["name"]: c for c in rep_bad["checks"]}
    assert rep_bad["verdict"] == "FAIL"
    assert by_name["lm_chin_height_ratio_dev"]["status"] == "FAIL"
    assert by_name["parsing_head_width_ratio_dev"]["status"] == "FAIL"


def test_stage_input_validation_and_no_fit_verify_fallback(tmp_path: Path) -> None:
    pytest.importorskip("scipy")
    concept_p = tmp_path / "concept.jpg"
    render_p = tmp_path / "render.jpg"
    Image.fromarray(np.full((64, 64, 3), 140, dtype=np.uint8)).save(concept_p)
    Image.fromarray(np.full((64, 64, 3), 140, dtype=np.uint8)).save(render_p)

    # Empty check list must never silently PASS
    assert verify_likeness.overall_verdict([]) == "FAIL"

    # Missing required inputs per stage raise ValueError
    with pytest.raises(ValueError, match="--build-dir"):
        verify_likeness.run_verification(stage="pre-game", concept_path=concept_p, out_dir=tmp_path / "o1")
    with pytest.raises(ValueError, match="--render"):
        verify_likeness.run_verification(stage="in-game", concept_path=concept_p, out_dir=tmp_path / "o2")
    with pytest.raises(ValueError, match="--render"):
        bdir = tmp_path / "b_missing_render"
        bdir.mkdir()
        verify_likeness.run_verification(
            stage="both", concept_path=concept_p, build_dir=bdir, out_dir=tmp_path / "o3",
        )
    with pytest.raises(ValueError, match="--build-dir"):
        verify_likeness.run_verification(
            stage="both", concept_path=concept_p, render_path=render_p, out_dir=tmp_path / "o4",
        )

    # Pre-game must NOT auto-send diagnostic fit_verify.jpg collage to GPU service
    bdir = tmp_path / "b_with_fit_verify"
    _make_fake_textures(bdir)
    Image.fromarray(np.full((64, 64, 3), 100, dtype=np.uint8)).save(bdir / "fit_verify.jpg")
    called = False

    def _boom_remote(*_a, **_kw):
        nonlocal called
        called = True
        raise AssertionError("remote_fn must not be called on fit_verify.jpg")

    rep = verify_likeness.run_verification(
        stage="pre-game",
        concept_path=concept_p,
        build_dir=bdir,
        out_dir=tmp_path / "o5",
        url="http://fake.local:47836",
        remote_fn=_boom_remote,
    )
    assert not called
    assert rep["inputs"]["render"] is None
    assert rep["verdict"] in ("PASS", "WARN")


def test_3d_geometry_uses_exported_head_rest_skin_for_eyelids(tmp_path: Path, monkeypatch) -> None:
    pytest.importorskip("scipy")
    import ict_io

    # Provide a minimal local ICT_FACEKIT_DIR so landmark-dependent eyelid checks run in CI without game assets
    ict_dir = tmp_path / "ict"
    ict_dir.mkdir()
    lm_idx = list(range(68))
    (ict_dir / "vertex_indices.json").write_text(json.dumps({"idx_to_landmark_verts": lm_idx}))
    monkeypatch.setenv("ICT_FACEKIT_DIR", str(ict_dir))

    n_total = ict_io.PARTS["lashes_r"][1]
    skin_end = ict_io.PARTS["backhead"][1]
    v_cm = np.zeros((n_total, 3), dtype=np.float32)
    # Place eyeballs at (+/-3.1, 3.6, 8.0) cm with radius ~1.3 cm
    eye_l_a, eye_l_b = ict_io.PARTS["eye_l"]
    eye_r_a, eye_r_b = ict_io.PARTS["eye_r"]
    v_cm[eye_l_a:eye_l_b] = [3.1, 3.6, 8.0]
    v_cm[eye_l_a, 0] += 1.3
    v_cm[eye_r_a:eye_r_b] = [-3.1, 3.6, 8.0]
    v_cm[eye_r_a, 0] -= 1.3
    # Parietal vault width 15.4 cm above eyes and balanced vertical proportion
    v_cm[70] = [-7.7, 7.0, 0.0]
    v_cm[71] = [7.7, 7.0, 0.0]
    v_cm[72] = [0.0, 14.5, 0.0]
    v_cm[8] = [0.0, -7.8, 7.0]  # chin landmark
    # Symmetric eyelid openings in intermediate ict_fitted.npz (both 8.0 mm tall)
    for base, sx in ((36, -3.1), (42, 3.1)):
        v_cm[base + 0] = [sx - 1.0, 3.6, 8.8]
        v_cm[base + 1] = [sx - 0.3, 4.0, 8.9]
        v_cm[base + 2] = [sx + 0.3, 4.0, 8.9]
        v_cm[base + 3] = [sx + 1.0, 3.6, 8.8]
        v_cm[base + 4] = [sx + 0.3, 3.2, 8.9]
        v_cm[base + 5] = [sx - 0.3, 3.2, 8.9]

    bdir = tmp_path / "build"
    bdir.mkdir()
    np.savez(bdir / "ict_fitted.npz", verts_cm=v_cm, verts_pca_cm=v_cm.copy())

    # Without head_rest_skin.npz, eyelids are symmetric -> PASS
    c_fit = {c["name"]: c for c in geom.check_3d_geometry(bdir)}
    assert c_fit["eyelid_opening_lr_asym_mm"]["status"] == "PASS"

    # Introduce an export-time 2.5 mm right upper-lid droop ONLY in head_rest_skin.npz -> must FAIL!
    v_rest_cm = v_cm[:skin_end].copy()
    v_rest_cm[37, 1] -= 0.25
    v_rest_cm[38, 1] -= 0.25
    np.savez(bdir / "head_rest_skin.npz", V_skin_rest=ict_io.ict_cm_to_canon_m(v_rest_cm).astype(np.float32))
    c_rest = {c["name"]: c for c in geom.check_3d_geometry(bdir)}
    assert c_rest["eyelid_opening_lr_asym_mm"]["status"] == "FAIL"
    assert c_rest["eyelid_opening_lr_asym_mm"]["value"] == pytest.approx(2.5, abs=0.05)

    # Without vertex_indices.json, skull ratio must be skipped rather than using M_Face neck minimum
    monkeypatch.setattr(geom, "_load_ict_landmark_indices", lambda: None)
    c_no_lm = {c["name"]: c for c in geom.check_3d_geometry(bdir)}
    assert "skull_above_over_face_below" not in c_no_lm


def test_3d_geometry_jaw_width_matches_exported_lm_sel(tmp_path: Path, monkeypatch) -> None:
    pytest.importorskip("scipy")
    import ict_io

    ict_dir = tmp_path / "ict"
    ict_dir.mkdir()
    lm_idx = list(range(68))
    (ict_dir / "vertex_indices.json").write_text(json.dumps({"idx_to_landmark_verts": lm_idx}))
    monkeypatch.setenv("ICT_FACEKIT_DIR", str(ict_dir))

    n_total = ict_io.PARTS["lashes_r"][1]
    v_cm = np.zeros((n_total, 3), dtype=np.float32)
    eye_l_a, eye_l_b = ict_io.PARTS["eye_l"]
    eye_r_a, eye_r_b = ict_io.PARTS["eye_r"]
    v_cm[eye_l_a:eye_l_b] = [3.1, 3.6, 8.0]
    v_cm[eye_l_a, 0] += 1.3
    v_cm[eye_r_a:eye_r_b] = [-3.1, 3.6, 8.0]
    v_cm[eye_r_a, 0] -= 1.3
    v_cm[70], v_cm[71], v_cm[72] = [-7.5, 7.0, 0.0], [7.5, 7.0, 0.0], [0.0, 14.5, 0.0]
    v_cm[8] = [0.0, -7.8, 7.0]

    # Exported lm_sel matching updated ict_fit.py ([8] + 17..67 + [3, 5, 7, 9, 11, 13])
    jaw_sel = [3, 5, 7, 9, 11, 13]
    lm_sel = np.array([8] + list(range(17, 68)) + jaw_sel, dtype=np.int32)
    jaw_xs = {3: -6.2, 5: -5.4, 7: -3.0, 9: 3.0, 11: 5.4, 13: 6.2}
    for k, x in jaw_xs.items():
        v_cm[k] = [x, -5.0, 4.0]
    lm_tgt = v_cm[lm_sel].copy()

    bdir_ok = tmp_path / "jaw_ok"
    bdir_ok.mkdir()
    np.savez(bdir_ok / "ict_fitted.npz", verts_cm=v_cm, verts_pca_cm=v_cm.copy(), lm_target_cm=lm_tgt, lm_sel=lm_sel)
    c_ok = {c["name"]: c for c in geom.check_3d_geometry(bdir_ok)}
    assert "jaw_angle_width_err_mm" in c_ok
    assert c_ok["jaw_angle_width_err_mm"]["status"] == "PASS"

    # Narrow fitted jaw by 12 mm total (6 mm per side) against target -> must FAIL!
    v_narrow = v_cm.copy()
    for k in jaw_sel:
        v_narrow[k, 0] *= 11.2 / 12.4
    bdir_bad = tmp_path / "jaw_bad"
    bdir_bad.mkdir()
    np.savez(bdir_bad / "ict_fitted.npz", verts_cm=v_narrow, verts_pca_cm=v_narrow.copy(), lm_target_cm=lm_tgt, lm_sel=lm_sel)
    c_bad = {c["name"]: c for c in geom.check_3d_geometry(bdir_bad)}
    assert c_bad["jaw_angle_width_err_mm"]["status"] == "FAIL"
    assert c_bad["jaw_angle_width_err_mm"]["value"] == pytest.approx(12.0, abs=0.2)


def test_barber_trim_mustache_clips_at_upper_lip_and_preserves_wings() -> None:
    pytest.importorskip("scipy")
    import facial_hair

    rng = np.random.default_rng(1)
    ux = np.array([-0.025, 0.0, 0.025], dtype=np.float64)
    uz = np.array([-0.030, -0.028, -0.030], dtype=np.float64)
    wing_floor_z = -0.045

    # 3 strands of 8 points each:
    #   [0] central 10 mm strand rooted at z=-0.022 growing down to -0.032 (crosses upper lip at -0.028) -> clipped, NOT dropped!
    #   [1] outer wing 12 mm strand at x=+0.030 growing from -0.030 to -0.042 (above wing floor) -> untouched!
    #   [2] root already on upper lip (z=-0.0282) -> shorter than min_len_m -> dropped!
    t = np.linspace(0.0, 1.0, 8)
    s0 = np.column_stack([np.zeros(8), np.full(8, -0.09), -0.022 - 0.010 * t])
    s1 = np.column_stack([np.full(8, 0.030), np.full(8, -0.08), -0.030 - 0.012 * t])
    s2 = np.column_stack([np.zeros(8), np.full(8, -0.09), -0.0282 - 0.005 * t])
    pts = np.stack([s0, s1, s2], axis=0)

    trimmed, keep = facial_hair._barber_trim_mustache_strands(
        pts, ux, uz, lip_xmin=-0.025, lip_xmax=0.025, wing_floor_z=wing_floor_z,
        rng=rng, overhang_m=0.0006, jitter_m=0.0, min_len_m=0.0014,
    )
    assert keep.tolist() == [True, True, False]
    assert trimmed.shape == (2, 8, 3)
    # Central strand clipped cleanly at z = -0.028 - 0.0006 = -0.0286
    assert trimmed[0, -1, 2] == pytest.approx(-0.0286, abs=1e-4)
    # Wing strand outside mouth X-span keeps its full 12 mm descending length
    assert trimmed[1, -1, 2] == pytest.approx(-0.042, abs=1e-4)


def test_2d_eye_lines_detects_large_iris_shift_with_fixed_lid_landmarks() -> None:
    pytest.importorskip("scipy")
    yy, xx = np.mgrid[:512, :512]

    def _make_eyes(shift_px: float) -> np.ndarray:
        img = np.full((512, 512, 3), [185, 140, 115], dtype=np.uint8)
        for cx in (194, 318):
            img[210:238, cx - 22:cx + 22] = [235, 232, 228]
            iris = np.hypot(xx - (cx + shift_px), yy - 224) <= 9.0
            img[iris] = [40, 24, 16]
        return img

    lm106 = np.full((106, 2), [256.0, 260.0], dtype=np.float64)
    lm106[33:43] = [[172 + i * (44.0 / 9.0), 224 + (-10 if i < 5 else 10)] for i in range(10)]
    lm106[35], lm106[39] = [172.0, 224.0], [216.0, 224.0]
    lm106[87:97] = [[296 + i * (44.0 / 9.0), 224 + (-10 if i < 5 else 10)] for i in range(10)]
    lm106[89], lm106[93] = [296.0, 224.0], [340.0, 224.0]

    # Shift render irises by +5.5 px (~0.125 eye width) while keeping eye contour landmarks fixed
    checks, _ = geom.check_2d_eye_lines(_make_eyes(0.0), _make_eyes(5.5), lm106, lm106)
    by_name = {c["name"]: c for c in checks}
    assert by_name["eye_iris_x_shift"]["status"] == "FAIL"
    assert by_name["eye_iris_x_shift"]["value"] >= 0.10
