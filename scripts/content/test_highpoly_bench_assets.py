"""Black-box acceptance and unit tests for scripts/content/highpoly_bench_assets.py
and scripts/bench/highpoly-nanite.bench (Phase 0, step 0.2).
"""
from __future__ import annotations

import json
import math
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT_PATH = REPO_ROOT / "scripts" / "content" / "highpoly_bench_assets.py"
BENCH_PATH = REPO_ROOT / "scripts" / "bench" / "highpoly-nanite.bench"

sys.path.insert(0, str(SCRIPT_PATH.parent))
import highpoly_bench_assets as hba


def _parse_glb(path: Path) -> tuple[dict, bytes]:
    raw = path.read_bytes()
    assert len(raw) >= 28, f"{path}: truncated GLB"
    magic, version, total_len = struct.unpack_from("<4sII", raw, 0)
    assert magic == b"glTF", f"{path}: bad magic {magic!r}"
    assert version == 2, f"{path}: expected glTF version 2, got {version}"
    assert total_len == len(raw), f"{path}: header length {total_len} != file size {len(raw)}"

    json_len, json_type = struct.unpack_from("<II", raw, 12)
    assert json_type.to_bytes(4, "little") == b"JSON"
    assert json_len % 4 == 0, f"{path}: JSON chunk not 4-byte aligned"
    json_end = 20 + json_len
    doc = json.loads(raw[20:json_end].decode("utf-8"))

    bin_len, bin_type = struct.unpack_from("<II", raw, json_end)
    assert bin_type.to_bytes(4, "little") == b"BIN\x00"
    assert bin_len % 4 == 0, f"{path}: BIN chunk not 4-byte aligned"
    bin_start = json_end + 8
    bin_end = bin_start + bin_len
    assert bin_end == len(raw), f"{path}: trailing bytes after BIN chunk"
    return doc, raw[bin_start:bin_end]


def _read_accessor(doc: dict, bin_bytes: bytes, acc_idx: int) -> np.ndarray:
    acc = doc["accessors"][acc_idx]
    bv = doc["bufferViews"][acc["bufferView"]]
    offset = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    assert bv.get("byteOffset", 0) % 4 == 0
    comp_type = acc["componentType"]
    acc_type = acc["type"]
    count = acc["count"]
    dtype = {5126: "<f4", 5123: "<u2", 5125: "<u4"}[comp_type]
    cols = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[acc_type]
    byte_len = count * cols * np.dtype(dtype).itemsize
    assert offset + byte_len <= bv.get("byteOffset", 0) + bv["byteLength"]
    assert offset + byte_len <= len(bin_bytes)
    arr = np.frombuffer(bin_bytes, dtype=dtype, count=count * cols, offset=offset)
    return arr.reshape(count) if cols == 1 else arr.reshape(count, cols)


def _parse_dds_header(path: Path) -> dict:
    raw = path.read_bytes()
    assert raw[:4] == b"DDS ", f"{path}: invalid DDS magic"
    assert len(raw) >= 128
    fields = struct.unpack_from("<31I", raw, 4)
    dw_size, _flags, height, width, _pitch, _depth, mip_count = fields[:7]
    assert dw_size == 124
    pf_size, pf_flags, fourcc_int = fields[18:21]
    assert pf_size == 32
    assert pf_flags & 0x4  # DDPF_FOURCC
    fourcc = struct.pack("<I", fourcc_int)
    block_bytes = {b"DXT1": 8, b"DXT5": 16}[fourcc]
    expected_payload = 0
    w, h = width, height
    for _ in range(mip_count):
        bx = max(1, (w + 3) // 4)
        by = max(1, (h + 3) // 4)
        expected_payload += bx * by * block_bytes
        w = max(1, w // 2)
        h = max(1, h // 2)
    assert len(raw) == 128 + expected_payload, f"{path}: DDS size mismatch"
    return {
        "width": width,
        "height": height,
        "mip_count": mip_count,
        "fourcc": fourcc,
        "payload": raw[128:],
    }


def _decode_bc3_alpha_mip0(payload: bytes, width: int, height: int) -> np.ndarray:
    blocks_x = width // 4
    blocks_y = height // 4
    num_blocks = blocks_x * blocks_y
    raw = np.frombuffer(payload, dtype=np.uint8, count=num_blocks * 16).reshape(num_blocks, 16)
    a0 = raw[:, 0].astype(np.int32)
    a1 = raw[:, 1].astype(np.int32)
    packed = np.zeros(num_blocks, dtype=np.uint64)
    for b in range(6):
        packed |= raw[:, 2 + b].astype(np.uint64) << np.uint64(8 * b)
    selectors = ((packed[:, None] >> (3 * np.arange(16, dtype=np.uint64))) & np.uint64(7)).astype(np.int32)
    # DDS bc3() always writes 8-entry palette when a0 >= a1; handle general BC3 mode too.
    pal8 = np.stack([a0, a1] + [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)], axis=1)
    pal6 = np.stack(
        [a0, a1]
        + [((5 - i) * a0 + i * a1) // 5 for i in range(1, 5)]
        + [np.zeros_like(a0), np.full_like(a0, 255)],
        axis=1,
    )
    palette = np.where((a0 > a1)[:, None], pal8, pal6)
    alpha_blocks = np.take_along_axis(palette, selectors, axis=1).astype(np.uint8)
    return alpha_blocks.reshape(blocks_y, blocks_x, 4, 4).transpose(0, 2, 1, 3).reshape(height, width)


def test_full_scale_cli_generation_glb_dds_vobs_and_seams(tmp_path):
    out_dir = tmp_path / "highpoly-content"
    summary_path = tmp_path / "summary.json"
    proc = subprocess.run(
        [
            sys.executable,
            str(SCRIPT_PATH),
            "--out",
            str(out_dir),
            "--summary-json",
            str(summary_path),
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode == 0, f"stderr={proc.stderr}\nstdout={proc.stdout}"
    assert "56 GLB tiles" in proc.stdout
    assert "7,000,000 unique tris" in proc.stdout
    assert "84,000,000 instanced tris" in proc.stdout

    manifest = json.loads((out_dir / "manifest.json").read_text(encoding="utf-8"))
    assert json.loads(summary_path.read_text(encoding="utf-8")) == manifest
    assert manifest["total_tiles"] == 56
    assert manifest["vertices_per_tile"] == 63001
    assert manifest["triangles_per_tile"] == 125000
    assert manifest["unique_triangles"] == 7_000_000
    assert manifest["instances"] == 12
    assert manifest["instanced_triangles"] == 84_000_000
    assert 50_000_000 <= manifest["instanced_triangles"] <= 100_000_000

    assert manifest["assets"]["cliff"]["tiles"] == 16
    assert manifest["assets"]["cliff"]["unique_triangles"] == 2_000_000
    assert manifest["assets"]["wall"]["tiles"] == 8
    assert manifest["assets"]["wall"]["unique_triangles"] == 1_000_000
    assert manifest["assets"]["plaza"]["tiles"] == 32
    assert manifest["assets"]["plaza"]["unique_triangles"] == 4_000_000

    # meshes/meshes.json contract (voblayer.cpp)
    meshes_index = json.loads((out_dir / "meshes" / "meshes.json").read_text(encoding="utf-8"))
    assert len(meshes_index) == 56
    n = 250
    stride = n + 1
    tile_buffers: dict[str, tuple[np.ndarray, np.ndarray, np.ndarray]] = {}

    for key, entry in meshes_index.items():
        assert key == key.upper()
        assert "." not in key
        rel_glb = entry["glb"]
        assert not rel_glb.startswith("/") and ".." not in Path(rel_glb).parts
        glb_path = out_dir / "meshes" / rel_glb
        assert glb_path.is_file()

        doc, bin_bytes = _parse_glb(glb_path)
        assert doc["asset"]["version"] == "2.0"
        assert doc["scene"] == 0
        assert len(doc["buffers"]) == 1
        assert "uri" not in doc["buffers"][0]
        assert doc["buffers"][0]["byteLength"] == len(bin_bytes)
        assert len(doc["materials"]) == 1
        mat = doc["materials"][0]
        assert mat["name"] in {"OWN_HP_CLIFF", "OWN_HP_WALL", "OWN_HP_PLAZA"}
        assert mat["alphaMode"] == "OPAQUE"
        assert mat["extras"]["group"] == "STONE"

        prim = doc["meshes"][0]["primitives"][0]
        assert prim["mode"] == 4
        pos = _read_accessor(doc, bin_bytes, prim["attributes"]["POSITION"])
        nrm = _read_accessor(doc, bin_bytes, prim["attributes"]["NORMAL"])
        uv = _read_accessor(doc, bin_bytes, prim["attributes"]["TEXCOORD_0"])
        idx = _read_accessor(doc, bin_bytes, prim["indices"])

        assert doc["accessors"][prim["indices"]]["componentType"] == 5123  # UNSIGNED_SHORT
        assert pos.shape == (63001, 3)
        assert pos.shape[0] <= 65535
        assert nrm.shape == (63001, 3)
        assert uv.shape == (63001, 2)
        assert idx.shape == (125000 * 3,)
        assert np.all(np.isfinite(pos))
        assert np.all(np.isfinite(nrm))
        assert np.all(np.isfinite(uv))
        assert idx.min() == 0 and idx.max() == pos.shape[0] - 1
        lengths = np.linalg.norm(nrm, axis=1)
        np.testing.assert_allclose(lengths, 1.0, atol=1e-5)

        # Verify glTF CCW winding AND OpenGothic gltfmesh.cpp (-100*x, +100*y, +100*z) X-mirror convention
        tris = idx.reshape(-1, 3)
        p0, p1, p2 = pos[tris[:, 0]], pos[tris[:, 1]], pos[tris[:, 2]]
        face_cross = np.cross(p1 - p0, p2 - p0)
        tri_norm = nrm[tris[:, 0]] + nrm[tris[:, 1]] + nrm[tris[:, 2]]
        dots_gltf = np.sum(face_cross * tri_norm, axis=1)
        assert np.all(dots_gltf > 0.0), f"{key}: inverted glTF CCW winding"

        scale_m = np.array([-100.0, 100.0, 100.0], dtype=np.float32)
        flip_n = np.array([-1.0, 1.0, 1.0], dtype=np.float32)
        m0, m1, m2 = p0 * scale_m, p1 * scale_m, p2 * scale_m
        m_cross = np.cross(m1 - m0, m2 - m0)
        m_norm = tri_norm * flip_n
        dots_mrm = np.sum(m_cross * m_norm, axis=1)
        assert np.all(dots_mrm < 0.0), f"{key}: failed OpenGothic X-mirror MRM convention"

        tile_buffers[key] = (
            pos.reshape(stride, stride, 3),
            nrm.reshape(stride, stride, 3),
            uv.reshape(stride, stride, 2),
        )

    # Verify watertight shared seams (exact pos, normal, uv) across every adjacent tile edge
    for prefix, cols, rows in (("OWN_HP_CLIFF", 4, 4), ("OWN_HP_WALL", 4, 2), ("OWN_HP_PLAZA", 8, 4)):
        for ty in range(rows):
            for tx in range(cols):
                k = f"{prefix}_{ty * cols + tx:02d}"
                p_cur, n_cur, u_cur = tile_buffers[k]
                if tx + 1 < cols:
                    k_right = f"{prefix}_{ty * cols + (tx + 1):02d}"
                    p_r, n_r, u_r = tile_buffers[k_right]
                    np.testing.assert_array_equal(p_cur[:, -1, :], p_r[:, 0, :])
                    np.testing.assert_array_equal(n_cur[:, -1, :], n_r[:, 0, :])
                    np.testing.assert_array_equal(u_cur[:, -1, :], u_r[:, 0, :])
                if ty + 1 < rows:
                    k_up = f"{prefix}_{(ty + 1) * cols + tx:02d}"
                    p_u, n_u, u_u = tile_buffers[k_up]
                    np.testing.assert_array_equal(p_cur[-1, :, :], p_u[0, :, :])
                    np.testing.assert_array_equal(n_cur[-1, :, :], n_u[0, :, :])
                    np.testing.assert_array_equal(u_cur[-1, :, :], u_u[0, :, :])

    # Verify materials/materials.json + BC1 albedo, DXT5nm normal, BC3 orm.a DDS
    materials = json.loads((out_dir / "materials" / "materials.json").read_text(encoding="utf-8"))
    assert set(materials.keys()) == {"OWN_HP_CLIFF.TGA", "OWN_HP_WALL.TGA", "OWN_HP_PLAZA.TGA"}
    for mat_key, entry in materials.items():
        assert entry["scale"] == pytest.approx(1.0)
        assert entry["parallax"] == {"scale": 0.035, "source": "alpha"}
        alb_dds = _parse_dds_header(out_dir / "materials" / entry["albedo"])
        nrm_dds = _parse_dds_header(out_dir / "materials" / entry["normal"])
        orm_dds = _parse_dds_header(out_dir / "materials" / entry["orm"])

        assert alb_dds["fourcc"] == b"DXT1"
        assert nrm_dds["fourcc"] == b"DXT5"
        assert orm_dds["fourcc"] == b"DXT5"
        for dds in (alb_dds, nrm_dds, orm_dds):
            assert dds["width"] == 512 and dds["height"] == 512
            assert dds["mip_count"] == 10  # log2(512) + 1

        height_u8 = _decode_bc3_alpha_mip0(orm_dds["payload"], 512, 512)
        assert int(height_u8.max()) - int(height_u8.min()) > 100, f"{mat_key}: constant orm.a height"
        assert float(height_u8.std()) > 20.0

    # Verify worlds/NEWWORLD/vobs.d/highpoly-nanite.json schema (voblayer.cpp format: 1)
    vob_doc = json.loads((out_dir / "worlds" / "NEWWORLD" / "vobs.d" / "highpoly-nanite.json").read_text(encoding="utf-8"))
    assert vob_doc["format"] == 1
    additions = vob_doc["add"]
    assert len(additions) == 56 * 12
    seen_keys = set()
    seen_ids = set()
    inst0_positions = set()
    for item in additions:
        assert set(item.keys()) == {"key", "kind", "visual", "collision", "position", "yaw_deg"}
        assert item["kind"] == "mesh"
        assert item["collision"] == "none"
        assert item["visual"] in meshes_index
        assert isinstance(item["position"], list) and len(item["position"]) == 3
        assert all(isinstance(v, (int, float)) and math.isfinite(v) for v in item["position"])
        assert isinstance(item["yaw_deg"], (int, float)) and math.isfinite(item["yaw_deg"])
        assert item["key"] not in seen_keys
        seen_keys.add(item["key"])
        lid = hba.fnv1a_layer_id(item["key"])
        assert lid not in seen_ids
        seen_ids.add(lid)
        if item["key"].startswith("hp.00."):
            inst0_positions.add(tuple(item["position"]))
    assert tuple(hba.HERO_ANCHOR_CM) in inst0_positions
    assert sum(manifest["tiles"][i]["triangles"] for i in range(56)) * 12 == 84_000_000


def test_determinism_and_seed_variation(tmp_path):
    out_a = tmp_path / "run_a"
    out_b = tmp_path / "run_b"
    out_c = tmp_path / "run_c"

    hba.generate_assets(out_a, seed=73013, tile_grid=16, tex_size=64, instances=2)
    hba.generate_assets(out_b, seed=73013, tile_grid=16, tex_size=64, instances=2)
    hba.generate_assets(out_c, seed=99999, tile_grid=16, tex_size=64, instances=2)

    files_a = sorted(p.relative_to(out_a) for p in out_a.rglob("*") if p.is_file())
    files_b = sorted(p.relative_to(out_b) for p in out_b.rglob("*") if p.is_file())
    assert files_a == files_b
    for rel in files_a:
        assert (out_a / rel).read_bytes() == (out_b / rel).read_bytes(), f"mismatch on {rel}"

    assert (out_a / "meshes" / "highpoly" / "own_hp_cliff_00.glb").read_bytes() != (
        out_c / "meshes" / "highpoly" / "own_hp_cliff_00.glb"
    ).read_bytes()
    assert (out_a / "materials" / "highpoly" / "cliff_orm.dds").read_bytes() != (
        out_c / "materials" / "highpoly" / "cliff_orm.dds"
    ).read_bytes()


def test_safety_refusals(tmp_path):
    # 1. --tile-grid producing > 65535 vertices (255 -> 256^2 = 65536)
    proc = subprocess.run(
        [sys.executable, str(SCRIPT_PATH), "--out", str(tmp_path / "bad_grid"), "--tile-grid", "255"],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode != 0
    assert "65535" in proc.stderr

    # 2. Invalid --tex-size / --instances
    with pytest.raises(ValueError, match="power of two"):
        hba.generate_assets(tmp_path / "bad_tex", tile_grid=8, tex_size=100, instances=1)
    with pytest.raises(ValueError, match="--instances"):
        hba.generate_assets(tmp_path / "bad_inst", tile_grid=8, tex_size=64, instances=0)

    # 3. Symlinked --out path refused
    target_dir = tmp_path / "real_target"
    target_dir.mkdir()
    symlink_out = tmp_path / "symlink_out"
    symlink_out.symlink_to(target_dir)
    proc_sym = subprocess.run(
        [sys.executable, str(SCRIPT_PATH), "--out", str(symlink_out), "--tile-grid", "8", "--tex-size", "64"],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc_sym.returncode != 0
    assert "symlink" in proc_sym.stderr.lower()

    # 4. Tracked repo output directory outside .bench-out/ refused
    tracked_out = REPO_ROOT / "scripts" / "content" / "forbidden_generated_out"
    proc_repo = subprocess.run(
        [sys.executable, str(SCRIPT_PATH), "--out", str(tracked_out), "--tile-grid", "8", "--tex-size", "64"],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc_repo.returncode != 0
    assert "outside .bench-out" in proc_repo.stderr
    assert not tracked_out.exists()

    # 5. Working content directory ~/.local/share/gothic-ai/content refused
    working_content = Path.home() / ".local" / "share" / "gothic-ai" / "content"
    with pytest.raises(ValueError, match="working content directory"):
        hba.validate_output_path(working_content)
    with pytest.raises(ValueError, match="working content directory"):
        hba.validate_output_path(working_content / "sub")


def test_cook_lod_invokes_converter_with_base_env(tmp_path):
    out_dir = tmp_path / "cooked_out"
    base_dir = tmp_path / "base_x1"
    base_dir.mkdir()
    marker_file = tmp_path / "converter_call.json"

    stub_conv = tmp_path / "fake-content-convert"
    stub_conv.write_text(
        f"""#!/usr/bin/env python3
import json, os, sys
from pathlib import Path
out = Path(sys.argv[2])
Path({str(marker_file)!r}).write_text(json.dumps({{
    "argv": sys.argv[1:],
    "OPENGOTHIC_BASE": os.environ.get("OPENGOTHIC_BASE"),
}}))
for glb in sorted((out / "meshes" / "highpoly").glob("*.glb")):
    glb.with_suffix(".clod").write_bytes(b"CLOD")
""",
        encoding="utf-8",
    )
    stub_conv.chmod(0o755)

    manifest = hba.generate_assets(
        out_dir,
        tile_grid=8,
        tex_size=64,
        instances=1,
        cook_lod=True,
        converter=stub_conv,
        base_dir=base_dir,
    )
    call_info = json.loads(marker_file.read_text(encoding="utf-8"))
    assert call_info["argv"] == ["cook-mesh-lod", str(out_dir.resolve())]
    assert call_info["OPENGOTHIC_BASE"] == str(base_dir.resolve())
    assert manifest["cook_lod"]["enabled"] is True
    assert manifest["cook_lod"]["clod_count"] == 56
    assert manifest["cook_lod"]["clod_bytes"] == 56 * 4


def test_highpoly_nanite_bench_syntax_and_segments():
    assert BENCH_PATH.is_file()
    raw_lines = BENCH_PATH.read_text(encoding="utf-8").splitlines()
    commands = [line.strip() for line in raw_lines if line.strip() and not line.strip().startswith("#")]

    for required in (
        "seed 73013",
        "cheat god",
        "world-check NEWWORLD.ZEN",
        "set time 12 0",
        "cadence normal",
        "overlay off",
        "ui off",
        "view full",
        "cam lift off",
    ):
        assert required in commands, f"missing setup command: {required}"

    samples = []
    i = 0
    while i < len(commands):
        if commands[i].startswith("perf sample "):
            seg_name = commands[i].split(None, 2)[2]
            assert i >= 2
            assert commands[i - 2] == "streaming wait", f"{seg_name}: expected streaming wait before wait 10000"
            assert commands[i - 1] == "wait 10000", f"{seg_name}: expected wait 10000 before perf sample"
            assert i >= 3 and commands[i - 3].startswith("cam at "), f"{seg_name}: expected cam at before streaming wait"

            body = []
            j = i + 1
            while j < len(commands) and commands[j] != "perf stop":
                body.append(commands[j])
                j += 1
            assert j < len(commands) and commands[j] == "perf stop", f"{seg_name}: missing perf stop"
            samples.append((seg_name, commands[i - 3], body))
            i = j + 1
        else:
            i += 1

    assert [s[0] for s in samples] == [
        "perf-highpoly/view-1-closeup",
        "perf-highpoly/view-2-flythrough",
        "perf-highpoly/view-3-dense-city",
    ]

    # View 1: close-up near hero harbour anchor
    cam1 = [float(v) for v in samples[0][1].split()[2:]]
    assert len(cam1) == 6
    dist_cm = math.dist(cam1[:3], hba.HERO_ANCHOR_CM)
    assert dist_cm < 1500.0, f"closeup camera too far from hero anchor: {dist_cm:.1f} cm"
    assert any(cmd.startswith("wait ") for cmd in samples[0][2])

    # View 2: flythrough with cam fly ... <ms> paired with matching wait <ms>
    fly_cmds = [cmd for cmd in samples[1][2] if cmd.startswith("cam fly ")]
    assert len(fly_cmds) == 1
    fly_parts = fly_cmds[0].split()
    assert len(fly_parts) == 9  # cam fly x y z tx ty tz ms
    fly_ms = int(fly_parts[-1])
    assert fly_ms >= 8000
    assert f"wait {fly_ms}" in samples[1][2]

    # View 3: dense city overview
    assert any(cmd.startswith("wait ") for cmd in samples[2][2])
