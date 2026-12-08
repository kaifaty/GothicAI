"""Offline unit tests for the unified flora pipeline, 3-layer critic, GLB vob exporter, and safe installer."""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image
import pytest

_FLORA_DIR = Path(__file__).resolve().parent
if str(_FLORA_DIR) not in sys.path:
    sys.path.insert(0, str(_FLORA_DIR))

import bake_vob_pbr  # noqa: E402
import cutout_ref  # noqa: E402
import export_vob  # noqa: E402
import flora_install  # noqa: E402
import flora_recipe  # noqa: E402
import flora_verify_geom as geom  # noqa: E402
import refine_direct3d_v3  # noqa: E402
import verify_flora  # noqa: E402


def _make_3d_bush_mesh(height: float = 0.8, radius: float = 0.35, y_offset: float = -0.02):
    """Build a healthy grounded 3D volumetric bush (6 angled 3D tetra-fronds meeting at stem base)."""
    verts = [[0.0, y_offset, 0.0], [0.0, y_offset + 0.12 * height, 0.0]]
    faces = []
    for k in range(6):
        ang = k * (2.0 * np.pi / 6.0)
        ca, sa = np.cos(ang), np.sin(ang)
        tx, tz = -sa, ca
        base = len(verts)
        verts.append([ca * 0.04, y_offset + 0.02, sa * 0.04])
        verts.append([ca * radius + tx * 0.12, y_offset + 0.55 * height, sa * radius + tz * 0.12])
        verts.append([ca * radius - tx * 0.12, y_offset + 0.62 * height, sa * radius - tz * 0.12])
        verts.append([ca * radius * 0.65, y_offset + height, sa * radius * 0.65])
        # Horizontal spreading blossom/leaf cap so normals cover both vertical and horizontal hemispheres
        verts.append([ca * (radius + 0.14), y_offset + 0.50 * height, sa * (radius + 0.14)])
        # Grounded stem bridge + 3D leaf volume + horizontal cap
        faces.append([0, base, base + 1])
        faces.append([0, base + 2, base])
        faces.append([base, base + 1, base + 3])
        faces.append([base, base + 3, base + 2])
        faces.append([base + 1, base + 2, base + 3])
        faces.append([base + 1, base + 4, base + 2])
    v = np.array(verts, dtype=np.float32)
    f = np.array(faces, dtype=np.uint32)
    # Vertex normals & UVs
    n = np.zeros_like(v)
    v0, v1, v2 = v[f[:, 0]], v[f[:, 1]], v[f[:, 2]]
    fn = np.cross(v1 - v0, v2 - v0)
    for j in range(3):
        np.add.at(n, f[:, j], fn)
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
    uv = np.stack([
        np.clip(0.5 + v[:, 0] / max(2 * radius, 1e-4), 0.05, 0.95),
        np.clip((v[:, 1] - y_offset) / max(height, 1e-4), 0.05, 0.95),
    ], axis=-1).astype(np.float32)
    return v, f, n, uv


def _make_organic_pbr_tiles(size: int = 128) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Build realistic textured olive-moss PBR tiles with micro-veins and non-flat normals."""
    rng = np.random.default_rng(42)
    yy, xx = np.mgrid[:size, :size].astype(np.float32) / float(size)
    vein = 0.5 + 0.5 * np.sin((xx * 28.0 + np.sin(yy * 14.0) * 0.6) * np.pi)
    noise = rng.normal(0.0, 0.07, size=(size, size)).astype(np.float32)
    base_g = np.clip(0.46 + 0.10 * (vein - 0.5) + noise, 0.18, 0.72)
    alb = np.stack([base_g * 0.74, base_g, base_g * 0.44], axis=-1).astype(np.float32)
    nx = np.clip(0.5 + 0.25 * np.cos(xx * 28.0 * np.pi), 0.0, 1.0)
    ny = np.clip(0.5 + 0.18 * np.sin(yy * 22.0 * np.pi), 0.0, 1.0)
    nrm = np.stack([nx, ny, np.full_like(nx, 0.92)], axis=-1).astype(np.float32)
    ao = np.clip(0.62 + 0.30 * vein, 0.5, 1.0)
    rough = np.clip(0.48 + 0.16 * (1.0 - vein), 0.3, 0.85)
    sss = np.full_like(ao, 0.72)
    harm = np.full_like(ao, 0.35)
    orm = np.stack([ao, rough, sss, harm], axis=-1).astype(np.float32)
    return alb, nrm, orm


def test_geom_critic_passes_healthy_3d_bush() -> None:
    v, f, _, _ = _make_3d_bush_mesh()
    checks, summary = geom.check_mesh_geometry(v, f, v_lod1=v * 0.98, f_lod1=f)
    assert summary["tri_count"] == len(f)
    assert geom.overall_verdict(checks) == "PASS", [c for c in checks if c["status"] != "PASS"]


def test_geom_critic_catches_flat_billboard_floating_shards_slab_and_lod_collapse() -> None:
    # 1. Flat 2D billboard card -> FLAT_GEOMETRY_COLLAPSE
    v_flat = np.array([[0, 0, 0], [0.5, 0, 0], [0.5, 1.0, 0], [0, 1.0, 0]], dtype=np.float32)
    f_flat = np.array([[0, 1, 2], [0, 2, 3]], dtype=np.uint32)
    c_flat, _ = geom.check_mesh_geometry(v_flat, f_flat)
    assert geom.overall_verdict(c_flat) == "FAIL"
    assert any(d["code"] == "FLAT_GEOMETRY_COLLAPSE" for d in geom.diagnose_defects(c_flat))

    # 2. Floating mid-air shards (TRELLIS.2 broken oat panicle) -> SWITCH_TO_LACY_ROUTE
    v_ok, f_ok, _, _ = _make_3d_bush_mesh()
    shard_v = np.array([
        [0.55, 0.70, 0.55], [1.05, 0.70, 0.55], [0.80, 1.15, 0.55],
        [0.55, 0.72, 0.95], [1.05, 0.72, 0.95], [0.80, 1.18, 0.95],
        [-0.55, 0.70, -0.55], [-1.05, 0.70, -0.55], [-0.80, 1.15, -0.55],
    ], dtype=np.float32)
    base = len(v_ok)
    shard_f = np.array([
        [base, base + 1, base + 2],
        [base + 3, base + 4, base + 5],
        [base + 6, base + 7, base + 8],
    ], dtype=np.uint32)
    c_sh, _ = geom.check_mesh_geometry(np.vstack([v_ok, shard_v]), np.vstack([f_ok, shard_f]))
    assert any(c["name"] == "floating_air_island_frac" and c["status"] == "FAIL" for c in c_sh)
    assert any(d["code"] == "SWITCH_TO_LACY_ROUTE" for d in geom.diagnose_defects(c_sh))

    # 3. Contact-shadow floor slab -> RECUTOUT_REF_SHADOW
    slab_v = np.array([[-1.2, -0.02, -1.2], [1.2, -0.02, -1.2], [1.2, -0.02, 1.2], [-1.2, -0.02, 1.2]], dtype=np.float32)
    slab_f = np.array([[base, base + 1, base + 2], [base, base + 2, base + 3]], dtype=np.uint32)
    c_sl, _ = geom.check_mesh_geometry(np.vstack([v_ok, slab_v]), np.vstack([f_ok, slab_f]))
    assert any(c["name"] == "floor_slab_frac" and c["status"] == "FAIL" for c in c_sl)
    assert any(d["code"] == "RECUTOUT_REF_SHADOW" for d in geom.diagnose_defects(c_sl))

    # 4. LOD1 height collapse (GPU QEM cattail regression) -> USE_TWO_STAGE_QEM
    v_collapsed = v_ok.copy()
    v_collapsed[:, 1] *= 0.45
    c_lod, _ = geom.check_mesh_geometry(v_ok, f_ok, v_lod1=v_collapsed, f_lod1=f_ok)
    assert any(c["name"] == "lod1_height_retention" and c["status"] == "FAIL" for c in c_lod)
    assert any(d["code"] == "USE_TWO_STAGE_QEM" for d in geom.diagnose_defects(c_lod))


def test_pbr_critic_catches_dark_neon_smooth_black_miss_and_flower_leak() -> None:
    alb, nrm, orm = _make_organic_pbr_tiles()
    c_ok, _ = geom.check_pbr_textures(alb, nrm, orm)
    assert geom.overall_verdict(c_ok) == "PASS", [c for c in c_ok if c["status"] != "PASS"]

    # Dark shade crush (v4 fern)
    c_dark, _ = geom.check_pbr_textures(alb * 0.35, nrm, orm)
    assert any(d["code"] == "CALIBRATE_UNLIT_ALBEDO" for d in geom.diagnose_defects(c_dark))

    # Cartoon neon green (v3 fern)
    neon = np.full((64, 64, 3), [0.12, 0.85, 0.10], dtype=np.float32)
    c_neon, _ = geom.check_pbr_textures(neon, nrm[:64, :64], orm[:64, :64])
    codes = {d["code"] for d in geom.diagnose_defects(c_neon)}
    assert "DESATURATE_GOTHIC_PALETTE" in codes
    assert "UPGRADE_TO_PHOTO_SCANS" in codes

    # Cycles black ray-miss specks
    alb_miss = alb.copy()
    alb_miss[:24, :24] = 0.0
    c_miss, _ = geom.check_pbr_textures(alb_miss, nrm, orm)
    assert any(d["code"] == "REBAKE_ZERO_MISS_BVH" for d in geom.diagnose_defects(c_miss))

    # Vivid red flower with green harmony leak
    red_flower = np.full((64, 64, 3), [0.85, 0.14, 0.12], dtype=np.float32)
    orm_leak = orm[:64, :64].copy()
    orm_leak[..., 3] = 0.90
    c_fl, _ = geom.check_pbr_textures(red_flower, nrm[:64, :64], orm_leak, is_flower=True)
    assert any(d["code"] == "MASK_PETAL_HARMONY" for d in geom.diagnose_defects(c_fl))


def test_cutout_ref_strips_backdrop_and_contact_shadow(tmp_path: Path) -> None:
    img = np.full((128, 128, 3), 245, dtype=np.uint8)
    img[20:96, 42:86] = [58, 118, 44]  # green plant
    img[96:116, 36:92] = [190, 202, 188]  # bright contact shadow at base
    src = tmp_path / "ref.png"
    dst = tmp_path / "cut.png"
    Image.fromarray(img).save(src)
    info = cutout_ref.cutout_reference(src, dst, strip_shadow=True, out_size=128)
    assert dst.is_file()
    assert info["shadow_pixels_stripped"] > 400
    out_arr = np.asarray(Image.open(dst))
    assert out_arr.shape == (128, 128, 4)
    assert out_arr[2, 2, 3] == 0  # transparent corners


def test_vob_export_glb_roundtrip_critic_and_safe_install(tmp_path: Path) -> None:
    v, f, n, uv = _make_3d_bush_mesh()
    alb, nrm, orm = _make_organic_pbr_tiles()
    npz_p = tmp_path / "fern.npz"
    np.savez(npz_p, v=v, f=f, n=n, uv=uv, alb=alb, nrm=nrm, orm=orm)

    staged = tmp_path / "staged"
    info = export_vob.export_vob_bundle(
        npz_p, staged, visual="NW_NATURE_FERN_01", slug="flora-test-fern", write_dds_maps=False
    )
    glb_p = Path(info["glb"]["glb"])
    assert glb_p.is_file()
    v_read, f_read, uv_read = geom.load_glb_mesh(glb_p)
    assert len(v_read) == len(v)
    assert len(f_read) == len(f)
    assert uv_read is not None and len(uv_read) == len(v)

    # Critic run on exported GLB + PNG maps
    audit_dir = tmp_path / "audit"
    rep = verify_flora.run_verify(verify_flora.parse_args([
        "--glb", str(glb_p),
        "--albedo", str(staged / "materials/flora-test-fern/albedo.png"),
        "--normal", str(staged / "materials/flora-test-fern/normal.png"),
        "--orm", str(staged / "materials/flora-test-fern/orm.png"),
        "--out", str(audit_dir),
        "--no-neural",
    ]))
    assert rep["verdict"] == "PASS", rep["checks"]
    assert (audit_dir / "flora_report.json").is_file()
    assert (audit_dir / "flora_report.md").is_file()

    # Safe installer merges without clobbering unrelated content entries
    content_root = tmp_path / "content"
    (content_root / "meshes").mkdir(parents=True)
    (content_root / "materials").mkdir(parents=True)
    (content_root / "meshes/meshes.json").write_text(json.dumps({"EXISTING_BARREL": {"glb": "barrel/model.glb"}}))
    (content_root / "materials/materials.json").write_text(json.dumps({"EXISTING.TGA": {"albedo": "x/a.dds"}}))

    dry_res = flora_install.install_flora(staged, content_root, dry=True)
    assert len(dry_res["actions"]) >= 2
    assert not (content_root / "meshes/flora-test-fern/model.glb").exists()

    flora_install.install_flora(staged, content_root, dry=False)
    assert (content_root / "meshes/flora-test-fern/model.glb").is_file()
    merged_m = json.loads((content_root / "meshes/meshes.json").read_text())
    assert "EXISTING_BARREL" in merged_m and "NW_NATURE_FERN_01" in merged_m
    merged_mat = json.loads((content_root / "materials/materials.json").read_text())
    assert "EXISTING.TGA" in merged_mat and "OWN_FLORA_TEST_FERN.TGA" in merged_mat
    # OpenGothic resources_textures.cpp requires two_sided as a string ("flip" | "same" | "off"), never a bool
    assert merged_mat["OWN_FLORA_TEST_FERN.TGA"]["two_sided"] == "flip"


def test_cutout_gradient_backdrop_preserves_bright_bulb(tmp_path: Path) -> None:
    # Smooth 2D studio gradient backdrop (#A0A0A0 top-left -> #EAEAEA bottom-right) with a green plant + bright white turnip bulb inside
    h, w = 128, 128
    yy, xx = np.mgrid[:h, :w].astype(np.float32)
    bg = np.clip(165.0 + 55.0 * (yy / h) + 25.0 * (xx / w), 0, 255)
    img = np.stack([bg, bg, bg], axis=-1).astype(np.uint8)
    img[22:72, 40:88] = [54, 128, 42]      # leafy turnip top
    img[72:102, 48:80] = [238, 224, 206]   # bright pale turnip bulb enclosed by dark-brown collar/outline
    img[72:102, 48:51] = [132, 92, 62]
    img[72:102, 77:80] = [132, 92, 62]
    img[99:102, 48:80] = [132, 92, 62]
    src = tmp_path / "beet_grad.png"
    dst = tmp_path / "beet_cut.png"
    Image.fromarray(img).save(src)
    info = cutout_ref.cutout_reference(src, dst, strip_shadow=False, out_size=128)
    assert info["fg_coverage"] > 0.15
    out = np.asarray(Image.open(dst))
    # All four corners of the gradient backdrop must be transparent
    assert out[2, 2, 3] == 0 and out[2, -3, 3] == 0 and out[-3, 2, 3] == 0 and out[-3, -3, 3] == 0
    # Lower center (bright pale bulb) must stay opaque!
    assert out[96, 64, 3] > 200


def test_export_vob_min_y_pivot_clean_shards_and_roughness_helper(tmp_path: Path) -> None:
    v, f, n, uv = _make_3d_bush_mesh()
    alb, nrm, orm = _make_organic_pbr_tiles()
    # Add a detached pure-white floating backdrop flap + a tiny detached green speck
    flap_v = np.array([[0.8, 0.0, 0.8], [1.1, 0.0, 0.8], [0.95, 0.02, 1.1]], dtype=np.float32)
    flap_n = np.array([[0.0, 1.0, 0.0]] * 3, dtype=np.float32)
    flap_uv = np.array([[0.02, 0.98], [0.04, 0.98], [0.03, 0.96]], dtype=np.float32)
    alb_w = alb.copy()
    alb_w[:10, :10] = 0.95  # pure neutral white corner sampled by the flap
    base = len(v)
    v2 = np.vstack([v, flap_v])
    f2 = np.vstack([f, np.array([[base, base + 1, base + 2]], dtype=np.uint32)])
    n2 = np.vstack([n, flap_n])
    uv2 = np.vstack([uv, flap_uv])

    npz_p = tmp_path / "mushroom.npz"
    np.savez(npz_p, v=v2, f=f2, n=n2, uv=uv2, alb=alb_w, nrm=nrm, orm=orm)
    staged = tmp_path / "staged"
    info = export_vob.export_vob_bundle(
        npz_p,
        staged,
        visual="ITPL_MUSHROOM_01",
        slug="flora-itpl-mushroom-01",
        height_m=0.32,
        min_y_m=-0.16,
        two_sided=False,
        clean_shards=True,
        write_dds_maps=False,
    )
    assert info["clean_shards"]["removed_white"] >= 1
    assert info["glb"]["tris"] == len(f)
    v_glb, _, _ = geom.load_glb_mesh(Path(info["glb"]["glb"]))
    assert abs(float(v_glb[:, 1].min()) - (-0.16)) < 1e-4
    assert abs(float(v_glb[:, 1].max()) - 0.16) < 1e-4
    mats = json.loads((staged / "materials/materials.json").read_text())
    assert mats["OWN_FLORA_ITPL_MUSHROOM_01.TGA"]["two_sided"] == "off"

    # bake_vob_pbr roughness key extraction (`roughness` > `rough` > default) + Z-up -> Y-up
    r_pref = bake_vob_pbr.extract_roughness({"roughness": np.array([0.4, 0.7]), "rough": np.array([0.1, 0.1])}, 2)
    assert np.allclose(r_pref, [0.4, 0.7])
    r_leg = bake_vob_pbr.extract_roughness({"rough": np.array([0.5, 0.8])}, 2)
    assert np.allclose(r_leg, [0.5, 0.8])
    r_def = bake_vob_pbr.extract_roughness({}, 3, default=0.62)
    assert np.allclose(r_def, [0.62, 0.62, 0.62])
    yup = bake_vob_pbr.trellis_zup_to_yup(np.array([[1.0, 2.0, 3.0]], dtype=np.float32))
    assert np.allclose(yup, [[1.0, 3.0, -2.0]])


def test_recipe_loader_and_neural_evaluator(tmp_path: Path) -> None:
    rec_p = tmp_path / "flora.json"
    rec_p.write_text(json.dumps({
        "target": "vob",
        "name": "health_herb",
        "visual": "ITPL_HEALTH_HERB_01",
        "route": "trellis2",
        "refiner": "direct3d_v3",
        "refiner_resolution": 1024,
        "strip_shadow": True,
        "min_y_m": -0.16,
        "clean_shards": True,
        "vob_tex_size": 1024,
    }))
    rec = flora_recipe.load_recipe(rec_p)
    assert rec.target == "vob" and len(rec.species) == 1
    assert rec.species[0].visual == "ITPL_HEALTH_HERB_01" and rec.species[0].strip_shadow
    assert rec.species[0].refiner == "direct3d_v3" and rec.species[0].refiner_resolution == 1024
    assert rec.species[0].min_y_m == -0.16 and rec.species[0].clean_shards is True and rec.species[0].vob_tex_size == 1024

    # Axis round-trip for Direct3D-V3 refiner (TRELLIS.2 Z-up <-> Direct3D-V3 Y-up)
    pts = np.array([[0.2, -0.3, 0.8], [-0.4, 0.5, 0.1]], dtype=np.float32)
    rt = refine_direct3d_v3.d3d_yup_to_trellis_zup(refine_direct3d_v3.trellis_zup_to_d3d_yup(pts))
    assert np.allclose(rt, pts, atol=1e-6)
    aligned = refine_direct3d_v3.align_refined_to_coarse(pts * 2.5 + 1.0, pts)
    assert np.allclose(aligned, pts, atol=1e-5)

    neural_checks = verify_flora.evaluate_neural_checks({
        "dinov2": {"global_cls_cosine": 0.81, "patch_fg_cosine": 0.72, "band_cosines": {"top_canopy": 0.75}},
        "silhouette": {"iou": 0.65, "aspect_ratio_dev": 0.08, "fill_ratio_diff": 0.05},
        "color_lab": {"delta_e": 11.2, "chroma_de": 7.4},
    })
    assert all(c["status"] == "PASS" for c in neural_checks)
