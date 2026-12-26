"""Unit tests for the offline ST-FLIP waterfall extractor and DDS packer."""
from __future__ import annotations

import json
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

SCRIPT = Path(__file__).resolve().with_name("stflip_bake.py")


def _make_synthetic_site(site_dir: Path) -> None:
    site_dir.mkdir(parents=True, exist_ok=True)
    # Stepped cliff-ledge rock wall intersecting the synthetic falling stream so OWN_WFALL_LEDGE_SPLASH
    # collision detection (|d_stream - d_rock| < 0.35 m) is exercised by unit tests.
    rock_lines = []
    for z_val, y_val in ((0.0, 0.8), (3.5, -1.35), (6.5, -1.10), (9.5, -0.75), (12.0, 0.4)):
        for x_val in (-3.0, -1.5, 0.0, 1.5, 3.0):
            rock_lines.append(f"v {x_val:.2f} {y_val:.2f} {z_val:.2f}")
    (site_dir / "collider_rock.obj").write_text("\n".join(rock_lines) + "\n")
    (site_dir / "orig_pool.obj").write_text(
        "v -20 -20 0\nv 20 -20 0\nv 20 20 0\nv -20 20 0\nf 1 2 3\nf 1 3 4\n")
    (site_dir / "orig_waterfall.obj").write_text(
        "v -3.0 0.0 0.0\nv 3.0 0.0 0.0\nv -3.0 0.0 12.0\nv 3.0 0.0 12.0\n"
    )
    site_meta = {
        "world": "NEWWORLD",
        "chunks": ["4_-4", "5_-4"],
        "origin_blender_m": [-300.0, 240.0, 40.0],
        "pool_z_gothic_m": 40.0,
        "waterfall_material": "OWODWFALL_WATERFALL_01",
        "pool_material": "NW_MISC_SWAMPWATER_SEA_01",
        "waterfall_local_bbox": {"min": [-3.0, -1.0, 0.0], "max": [3.0, 1.0, 12.0]},
        "crest_local_bbox": {"min": [-2.5, -0.5, 11.5], "max": [2.5, 0.5, 12.0]},
        "flow_dir_blender_xy": [0.0, -1.0],
        "drop_height_m": 12.0,
        "legacy_decals": [{"key": "NEWWORLD.ZEN/base_gothic/87", "name": "OWODWFALL_STONE_A0.TGA"}],
    }
    (site_dir / "site.json").write_text(json.dumps(site_meta, indent=2))


def _make_synthetic_cache(cache_dir: Path) -> None:
    cache_dir.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(7)
    for frame in range(10, 14):
        # Parabolic falling sheet: x in [-2.5..2.5], z in [-0.2..12.0], y = -0.15 * (12 - z)**0.5
        n_wf = 4000
        u = rng.uniform(-2.4, 2.4, n_wf).astype(np.float32)
        z = rng.uniform(-0.2, 12.0, n_wf).astype(np.float32)
        fall = np.maximum(12.0 - z, 0.0)
        y = (-0.5 * np.sqrt(fall) + rng.normal(0.0, 0.15, n_wf)).astype(np.float32)
        wf_pos = np.stack((u, y, z), axis=1)
        wf_vel = np.stack((
            rng.normal(0.0, 0.3, n_wf),
            np.full(n_wf, -1.5),
            -np.sqrt(2.0 * 9.81 * fall + 1.0),
        ), axis=1).astype(np.float32)

        # Plunge pool surface radial outflow around (0, -1.8)
        n_pool = 3000
        ang = rng.uniform(0.0, 2.0 * np.pi, n_pool)
        rad = rng.uniform(0.4, 7.0, n_pool)
        px = (rad * np.cos(ang)).astype(np.float32)
        py = (-1.8 + rad * np.sin(ang)).astype(np.float32)
        pz = rng.uniform(-0.3, 0.2, n_pool).astype(np.float32)
        pool_pos = np.stack((px, py, pz), axis=1)
        pool_vel = np.stack((2.5 * np.cos(ang), 2.5 * np.sin(ang), np.zeros(n_pool)), axis=1).astype(np.float32)

        pos = np.concatenate([wf_pos, pool_pos], axis=0)
        vel = np.concatenate([wf_vel, pool_vel], axis=0)
        # Include two distinct inflow sources (src == 1 and src == 2) as in twin-stream waterfalls
        src_wf = np.where(u < 0.0, 1, 2).astype(np.int32)
        src = np.concatenate([src_wf, np.zeros(n_pool, dtype=np.int32)])
        np.savez(cache_dir / f"stflip_{frame:06d}.npz", positions=pos, velocities=vel, attr_source=src)

        # Whitewater concentrated at plunge impact & crest
        n_ww = 1500
        ww_pos = np.stack((
            rng.normal(0.0, 1.5, n_ww),
            rng.normal(-1.8, 0.9, n_ww),
            rng.uniform(-0.3, 1.0, n_ww),
        ), axis=1).astype(np.float32)
        ww_kind = rng.integers(0, 3, size=n_ww, dtype=np.uint8)
        np.savez(cache_dir / f"stflip_ww_{frame:06d}.npz", pos=ww_pos, vel=np.zeros_like(ww_pos),
                 kind=ww_kind, life=np.ones(n_ww))


@pytest.mark.parametrize("timed", [False, True])
def test_extract_and_pack_roundtrip(tmp_path: Path, timed: bool) -> None:
    site_dir = tmp_path / "site"
    cache_dir = tmp_path / "cache"
    baked_dir = tmp_path / "baked"
    staging_dir = tmp_path / "staging"
    preview_path = tmp_path / "preview.png"

    _make_synthetic_site(site_dir)
    _make_synthetic_cache(cache_dir)
    if timed:
        (tmp_path / "run_meta.json").write_text(json.dumps({"fps": 5}))

    subprocess.run(
        [sys.executable, str(SCRIPT), "extract",
         "--site", str(site_dir), "--cache", str(cache_dir),
         "--start-frame", "10", "--end-frame", "13",
         "--grid-size", "32", "--mesh-u", "12", "--mesh-v", "16",
         "--out", str(baked_dir)],
        check=True,
    )
    assert (baked_dir / "baked_fields.npz").is_file()
    assert (baked_dir / "vat_frames.npz").is_file()
    assert (baked_dir / "water_velocity_field.npz").is_file()
    assert (baked_dir / "envelope_sheet_world.obj").is_file()
    assert (baked_dir / "envelope_veil_world.obj").is_file()
    assert (baked_dir / "envelope_crown_world.obj").is_file()
    assert (baked_dir / "envelope_crown_rock_world.obj").is_file()
    assert (baked_dir / "envelope_trickles_world.obj").is_file()
    assert (baked_dir / "envelope_collar_world.obj").is_file()
    hotspots = json.loads((baked_dir / "hotspots.json").read_text())
    assert hotspots["envelope_mesh"]["tris"] > 40
    assert hotspots["veil_mesh"]["tris"] > 40
    assert hotspots["crown_mesh"]["tris"] > 10
    assert hotspots["collar_mesh"]["tris"] > 40
    assert hotspots["trickle_mesh"]["tris"] > 20
    assert 4 <= len(hotspots["strands"]) <= 7
    pfx_names = {e["pfx"] for e in hotspots["emitters"]}
    assert "OWN_WFALL_CASCADE" not in pfx_names
    assert pfx_names == {
        "OWN_WFALL_CREST", "OWN_WFALL_LEDGE_SPLASH", "OWN_WFALL_SPLASH", "OWN_WFALL_SPRAY", "OWN_WFALL_MIST", "OWN_WFALL_EDGE_WISP",
    }
    mist_emitters = [e for e in hotspots["emitters"] if e["pfx"] == "OWN_WFALL_MIST"]
    assert 4 <= len(mist_emitters) <= 5
    assert len({e["yaw_deg"] for e in mist_emitters}) >= 4
    assert all(0.30 <= e["local_blender_m"][2] <= 0.65 for e in mist_emitters)
    assert 8 <= len(hotspots["wet_zones"]) <= 12
    assert hotspots["sheet_bounds"]["max_speed_m_s"] > 8.0
    assert hotspots["vat"]["frames"] == 64
    assert hotspots["vat"]["scale_cm"] >= 60.0
    assert hotspots["vat"]["fps"] > 0.0
    assert hotspots["velocity_field"]["dims"] == [32, 32, 32]
    assert hotspots["velocity_field"]["max_speed_m_s"] > 5.0

    # Pre-seed mock Cycles OptiX .dds files to prove pack preserves them byte-for-byte
    mat_dir = staging_dir / "materials" / "xardas-waterfall"
    mat_dir.mkdir(parents=True, exist_ok=True)
    sentinel_files = {}
    for fname in ("wfall_albedo.dds", "wfall_normal.dds",
                  "wfall_mist_fb.dds", "wfall_mist_6way_pos.dds", "wfall_mist_6way_neg.dds",
                  "wfall_splash_fb.dds", "wfall_splash_6way_pos.dds", "wfall_splash_6way_neg.dds",
                  "wfall_wisp_fb.dds", "wfall_wisp_6way_pos.dds", "wfall_wisp_6way_neg.dds"):
        payload = f"DDS-CYCLES-SENTINEL-{fname}".encode()
        (mat_dir / fname).write_bytes(payload)
        sentinel_files[fname] = payload
    # Seed a stale cascade flipbook to verify pack cleans it up
    (mat_dir / "wfall_cascade_fb.dds").write_bytes(b"STALE-CASCADE")

    subprocess.run(
        [sys.executable, str(SCRIPT), "pack",
         "--site", str(site_dir), "--baked", str(baked_dir),
         "--out", str(staging_dir), "--tex-size", "64",
         "--preview", str(preview_path)],
        check=True,
    )
    assert preview_path.is_file()
    assert not (mat_dir / "wfall_cascade_fb.dds").exists()

    # Verify lossless 512x512 16-bit RGBA PNG VAT header (IHDR: W=512, H=512, bit_depth=16, color_type=6)
    vat_png = (mat_dir / "wfall_vat.png").read_bytes()
    assert vat_png[:8] == b"\x89PNG\r\n\x1a\n"
    assert vat_png[12:16] == b"IHDR"
    vw, vh, vdepth, vctype = struct.unpack_from(">IIBB", vat_png, 16)
    assert (vw, vh, vdepth, vctype) == (512, 512, 16, 6)

    # Cycles OptiX DDS textures must remain completely untouched
    for fname, payload in sentinel_files.items():
        assert (mat_dir / fname).read_bytes() == payload, f"{fname} was overwritten!"

    # Check DDS headers for pack-generated flowmaps/bowl maps
    for name, expected_fourcc in (
        ("wfall_flow.dds", b"DXT5"),
        ("bowl_flow.dds", b"DXT5"),
        ("crown_flow.dds", b"DXT5"),
        ("collar_flow.dds", b"DXT5"),
        ("bowl_normal.dds", b"DXT5"),
        ("bowl_albedo.dds", b"DXT1"),
    ):
        raw = (mat_dir / name).read_bytes()
        assert raw[:4] == b"DDS "
        w, h = struct.unpack_from("<II", raw, 12)
        fourcc = raw[84:88]
        assert (w, h) == (64, 64)
        assert fourcc == expected_fourcc, f"{name}: expected {expected_fourcc!r}, got {fourcc!r}"

    # Verify smooth alpha in DXT5 flowmap (not binary 0/255 cutout hardened!)
    flow_raw = (mat_dir / "wfall_flow.dds").read_bytes()[128:]
    block_a0 = [flow_raw[i] for i in range(0, (64 // 4) ** 2 * 16, 16)]
    block_a1 = [flow_raw[i + 1] for i in range(0, (64 // 4) ** 2 * 16, 16)]
    mid_alphas = [a for a in block_a0 + block_a1 if 10 < a < 245]
    assert len(mid_alphas) > 5, "DXT5 flowmap alpha appears hard-quantized instead of smooth"

    # Verify materials.json, particles.d, vobs.d contracts
    mats = json.loads((staging_dir / "materials" / "materials.json").read_text())
    assert mats["OWN_WFALL_XARDAS_01.TGA"]["water"]["kind"] == "waterfall"
    assert mats["OWN_WFALL_XARDAS_01.TGA"]["water"]["flow"] == "xardas-waterfall/wfall_flow.dds"
    assert mats["OWN_WFALL_XARDAS_01.TGA"]["water"]["vat"] == "xardas-waterfall/wfall_vat.png"
    assert mats["OWN_WFALL_XARDAS_01.TGA"]["water"]["vat_scale_cm"] >= 60.0
    assert mats["OWN_WFALL_XARDAS_01.TGA"]["water"]["vat_fps"] == (round(64 * 5 / 3, 1) if timed else 24.0)
    assert mats["OWN_WFALL_XARDAS_01.TGA"]["water"]["curl_warp"] > 0.15
    assert mats["OWN_WFALL_XARDAS_VEIL.TGA"]["water"]["kind"] == "waterfall"
    assert mats["OWN_WFALL_XARDAS_VEIL.TGA"]["water"]["vat"] == "xardas-waterfall/wfall_vat.png"
    assert mats["OWN_WFALL_XARDAS_VEIL.TGA"]["water"]["opacity"] <= 0.25
    assert mats["OWN_WFALL_XARDAS_CROWN.TGA"]["water"]["flow"] == "xardas-waterfall/crown_flow.dds"
    assert mats["OWN_WFALL_XARDAS_TRICKLE.TGA"]["water"]["kind"] == "waterfall"
    assert mats["OWN_WFALL_XARDAS_COLLAR.TGA"]["water"]["flow"] == "xardas-waterfall/collar_flow.dds"
    assert mats["OWN_WFALL_XARDAS_BOWL.TGA"]["water"]["kind"] == "lake"
    assert mats["OWN_WFALL_XARDAS_BOWL.TGA"]["water"]["wave_scale"] <= 0.6
    assert 0.80 <= mats["OWN_WFALL_XARDAS_BOWL.TGA"]["water"]["foam_strength"] <= 1.35
    assert mats["OWN_WFALL_XARDAS_BOWL.TGA"]["water"]["boil_height_cm"] == (0.0 if timed else 68.0)
    assert mats["OWN_WFALL_XARDAS_BOWL.TGA"]["water"]["foam_scatter"] >= 0.50
    assert "OWN_WFALL_CASCADE_FB.TGA" not in mats
    assert mats["OWN_WFALL_SPLASH_FB.TGA"]["albedo"] == "xardas-waterfall/wfall_splash_fb.dds"
    assert mats["OWN_WFALL_SPLASH_FB.TGA"]["normal"] == "xardas-waterfall/wfall_splash_6way_pos.dds"
    assert mats["OWN_WFALL_SPLASH_FB.TGA"]["orm"] == "xardas-waterfall/wfall_splash_6way_neg.dds"
    assert mats["OWN_WFALL_MIST_FB.TGA"]["albedo"] == "xardas-waterfall/wfall_mist_fb.dds"
    assert mats["OWN_WFALL_MIST_FB.TGA"]["normal"] == "xardas-waterfall/wfall_mist_6way_pos.dds"
    assert mats["OWN_WFALL_WISP_FB.TGA"]["albedo"] == "xardas-waterfall/wfall_wisp_fb.dds"
    assert mats["OWN_WFALL_WISP_FB.TGA"]["normal"] == "xardas-waterfall/wfall_wisp_6way_pos.dds"
    wz = json.loads((staging_dir / "worlds" / "NEWWORLD" / "wet-zones.d" / "xardas_waterfall.json").read_text())
    assert wz["format"] == 1 and 8 <= len(wz["zones"]) <= 12

    # Verify Block B 3D water velocity field (water-fields.d/*.json + binary .wvf)
    wf_dir = staging_dir / "worlds" / "NEWWORLD" / "water-fields.d"
    wf_doc = json.loads((wf_dir / "xardas_waterfall.json").read_text())
    assert wf_doc["format"] == 1 and len(wf_doc["volumes"]) == 1
    vol = wf_doc["volumes"][0]
    assert vol["dims"] == [32, 32, 32]
    assert vol["max_speed_m_s"] > 5.0
    wvf_bytes = (wf_dir / vol["data"]).read_bytes()
    assert len(wvf_bytes) == 32 * 32 * 32 * 3 * 2
    q_arr = np.frombuffer(wvf_bytes, dtype="<i2").reshape(32, 32, 32, 3)
    v_arr = q_arr.astype(np.float32) / 32767.0 * vol["max_speed_m_s"]
    # Falling stream must have strong negative Y velocity in Gothic axes
    assert float(v_arr[:, :, :, 1].min()) < -4.0
    # Outer boundary cells must taper cleanly to 0
    assert float(np.max(np.abs(v_arr[0]))) < 1e-4 and float(np.max(np.abs(v_arr[-1]))) < 1e-4

    pfx = json.loads((staging_dir / "particles.d" / "waterfalls.json").read_text())
    assert pfx["format"] == 1
    by_name = {e["name"]: e for e in pfx["effects"]}
    assert set(by_name) == {"OWN_WFALL_CREST", "OWN_WFALL_LEDGE_SPLASH", "OWN_WFALL_SPLASH", "OWN_WFALL_SPRAY", "OWN_WFALL_MIST", "OWN_WFALL_EDGE_WISP"}
    assert by_name["OWN_WFALL_EDGE_WISP"]["softDepth"] == 65.0
    assert by_name["OWN_WFALL_EDGE_WISP"]["set"]["visOrientation_S"] == "VELO"
    assert by_name["OWN_WFALL_MIST"]["softDepth"] == 30.0
    assert by_name["OWN_WFALL_MIST"]["set"]["dirFOR_S"] == "OBJECT"
    assert by_name["OWN_WFALL_CREST"]["softDepth"] == 90.0
    assert by_name["OWN_WFALL_SPLASH"]["softDepth"] == 30.0
    assert by_name["OWN_WFALL_LEDGE_SPLASH"]["softDepth"] == 30.0
    assert "stretch" not in by_name["OWN_WFALL_LEDGE_SPLASH"] and "minPixels" not in by_name["OWN_WFALL_LEDGE_SPLASH"]
    assert "softDepth" not in by_name["OWN_WFALL_SPRAY"]
    assert by_name["OWN_WFALL_SPRAY"]["set"]["visOrientation_S"] == "VELO"

    vobs = json.loads((staging_dir / "worlds" / "NEWWORLD" / "vobs.d" / "xardas_waterfall.json").read_text())
    assert vobs["format"] == 1
    assert vobs["remove"] == sorted(f"NEWWORLD.ZEN/base_gothic/{n}" for n in (87, 249, 255, 258))
    for keep_lily in (250, 252, 263):
        assert f"NEWWORLD.ZEN/base_gothic/{keep_lily}" not in vobs["remove"]
    stream_file = staging_dir / "worlds/NEWWORLD/waterfall-streams.json"
    if timed:
        assert all(e["pfx"] != "OWN_WFALL_SPLASH" for e in vobs["add"])
        streams = json.loads(stream_file.read_text())
        assert (streams["site_order"], streams["seed_base"]) == ("0", 0)
        assert [s["source"] for s in streams["streams"]] == [1, 2]
        assert len(streams["mask"]) == 65*65
        rows = sum(len(lane) for s in streams["streams"] for lane in s["lanes"])
        assert stream_file.with_suffix(".flow").stat().st_size == 40 * rows * streams["frames"]
        for source in streams["streams"]:
            assert len(source["hits"]) == 4
            for lane in source["lanes"]:
                assert lane[-1][2] == 4000
                assert all(a[0] < b[0] and a[2] > b[2] for a, b in zip(lane, lane[1:]))
    else:
        assert not stream_file.exists()
        assert len(vobs["add"]) == len(hotspots["emitters"])
    vob_mist = [e for e in vobs["add"] if e["pfx"] == "OWN_WFALL_MIST"]
    assert len({e["yaw_deg"] for e in vob_mist}) >= 4

    if timed:
        # Refresh the measured profile with a seam overlap. Pack a second
        # site, then repack the original without overwriting the other one.
        # Source IDs persist in the recirculating lake. Even a large group
        # of returning particles must not tow a falling channel across it.
        sample = cache_dir / "stflip_000011.npz"
        with np.load(sample) as frame:
            values = dict(frame)
        values["positions"] = np.vstack([values["positions"], np.tile([-9, -9, .4], (500, 1))])
        values["velocities"] = np.vstack([values["velocities"], np.tile([0, 0, -2], (500, 1))])
        values["attr_source"] = np.append(values["attr_source"], np.ones(500, dtype=np.int32))
        np.savez(sample, **values)
        # Native and compact recordings both carry this metadata file.
        (cache_dir / "stflip_meta.json").write_text(json.dumps({"frame_end_baked": 13}))
        subprocess.run([sys.executable, str(SCRIPT.with_name("stflip_streams.py")),
                        "--cache", str(cache_dir), "--baked", str(baked_dir),
                        "--first", "10", "--last", "13", "--overlap", "1"], check=True)
        # Topology can change. A quad must keep its common diagonal and
        # the loop must read the tail before the non-overlapping frames.
        from stflip_streams import write_surface
        mesh = tmp_path / "mesh"
        mesh.mkdir()
        # A second patch has the same source ID but hangs in midair.
        patch = np.array([[0,-1.5,3],[1,-1.5,3],[1,-1.5,4],[0,-1.5,4]])
        points = np.vstack((patch, patch+[0,1,0]))
        for i in (13, 11, 12):
            np.savez(mesh / f"{i:06}.npz", v=points, tri=np.empty((0,3), dtype=int),
                     quad=np.arange(8).reshape(2,4))
            np.savez(mesh / f"stflip_{i:06}.npz", positions_mm=points*1000,
                     source=np.ones(8, dtype=np.uint8),
                     velocities=np.array([[0,0,-13]]*4 + [[0,0,0]]*4))
            # One corner contains foam, another has spray and expired bubbles.
            np.savez(mesh / f"stflip_ww_{i:06}.npz", pos=points[[0,1,1]],
                     life=np.array([1.,1.,0.]), kind=np.array([0,2,1]))
        from stflip_streams import refresh_profiles
        (cache_dir / "stflip_meta.json").write_text(json.dumps({
            "dx": .225, "cache_owner_id": "native", "frame_end_baked": 13}))
        source = {"cache": "different", "dx": .225, "hybrid": False}
        (mesh / "source.json").write_text(json.dumps(source))
        with pytest.raises(ValueError, match="recording do not match"):
            refresh_profiles(cache_dir, baked_dir, 10, 13, 1, mesh)
        source["cache"] = "native"
        (mesh / "source.json").write_text(json.dumps(source))
        refresh_profiles(cache_dir, baked_dir, 10, 13, 1, mesh)
        assert len(json.loads((baked_dir / "streams.json").read_text())["surface"]) == 3
        write_surface(mesh, baked_dir, 10, 1, mesh, np.array([0,2]), .15)
        world = stream_file.parent
        original = {f: f.read_bytes() for f in (stream_file, stream_file.with_suffix(".flow"),
                                                 wf_dir / "xardas_waterfall.wvf")}
        metadata = [site_dir / "site.json", baked_dir / "hotspots.json"]
        saved = [p.read_text() for p in metadata]
        extra_site, extra_data = map(json.loads, saved)
        extra_site.update(site_id="greg", chunks=["7_-3"], legacy_decals=[])
        extra_data["site"]["site_id"] = "greg"
        command = [sys.executable, str(SCRIPT), "pack", "--site", str(site_dir),
                   "--baked", str(baked_dir), "--out", str(staging_dir), "--tex-size", "64"]
        for p, data in zip(metadata, (extra_site, extra_data)):
            p.write_text(json.dumps(data))
        subprocess.run(command, check=True)
        assert all(f.read_bytes() == value for f, value in original.items())
        other = world / "waterfall-streams.d/greg.json"
        info = json.loads(other.read_text())
        assert (info["site_order"], info["seed_base"]) == ("1", 41)
        assert info["frames"] == 3
        assert info["surface"] == [[4, 2]]*3
        surface = other.with_suffix(".surface").read_bytes()
        assert len(surface) == 3*(4*12+6*2)
        for offset in range(0,len(surface),4*12+6*2):
            assert sorted(surface[offset+11+j*12] & 31 for j in range(4)) == [0,0,0,2]
            z = struct.unpack_from("<h", surface, offset+4)[0]
            assert z == round(-100*(extra_site["origin_blender_m"][1]-1.5)-info["pool"][2])
        assert set(struct.unpack_from("<6H", surface, 4*12)) == {0, 1, 2, 3}
        assert info["format"] == 2 and info["spray"] == 1536
        flow = np.fromfile(other.with_suffix(".flow"), "<f4").reshape(-1, 10)
        assert np.max(abs(flow[:, :2])) < 300
        assert np.all(flow[:, 4] <= flow[:, 2])
        offset = 0
        for source in info["streams"]:
            lanes = source["lanes"]
            assert 0 < len(lanes) <= 24
            length = len(lanes)*len(lanes[0])*info["frames"]
            profiles = flow[offset:offset+length].reshape(len(lanes),len(lanes[0]),info["frames"],10)
            offset += length
            budget = profiles[:,:,:,9].sum(axis=0)
            np.testing.assert_allclose(budget, np.broadcast_to(budget[0],budget.shape), rtol=1e-5)
            assert np.isclose(budget.mean(), 12)
        assert offset == len(flow)
        assert other.with_suffix(".spray").stat().st_size == info["spray"] * 3 * 32
        assert (wf_dir / "greg_waterfall.wvf").exists()
        for p, raw in zip(metadata, saved):
            p.write_text(raw)
        subprocess.run(command, check=True)
        layer = json.loads((world / "vobs.d" / "xardas_waterfall.json").read_text())
        assert all(e["pfx"] != "OWN_WFALL_MIST" for e in layer["add"])
        assert json.loads(other.read_text()) == info
        mats = json.loads((staging_dir / "materials/materials.json").read_text())
        assert mats["OWN_WFALL_GREG_BOWL.TGA"]["water"]["foam_strength"] == 0.24
        assert mats["OWN_WFALL_XARDAS_BOWL.TGA"]["water"]["foam_strength"] == 0.24

def test_delayed_branch_and_dry_gap():
    from stflip_streams import plunge_surface, sections, split_quads, transport

    guide = [[0,0,100,0,200,180],[.25,0,50,0,200,180],[.5,0,0,0,200,180]]
    track = {"source": 1, "lanes": [guide]*12}
    # Two distinct clusters overlap in the frontal projection.
    p = np.array([[0.,z,y] for y in (1.,.5) for z in (-1.,1.) for _ in range(20)])
    velocity = np.tile([0.,0.,-2.],(len(p),1))
    def measure(previous):
        return sections(track,p,np.ones(len(p)),velocity,np.empty((0,3)),np.zeros(3),20.,previous)
    first, active = measure(None)
    second, _ = measure(active)
    assert len(first[0][0]) == 1 and len(second[0][0]) == 2
    data = transport(track,[second,second,second],4,0)
    assert np.all(abs(data[:,:,:,1]) >= 96)
    assert np.any(data[:,0,0,1]>0) and np.any(data[:,0,0,1]<0)
    dry = transport(track,[second,[second[0],None],second],4,0)
    assert np.all(dry[:,:,0,9] == 0) and np.all(dry[:,:,1,9] > 0)

    # A missing patch of markers must not punch through either curtain.
    # Keep the much wider dry gap between them, including at the waterline.
    sheet = np.mgrid[-200:201:7,0:581:7,-17:18:7].reshape(3,-1).T
    sheet = sheet[(abs(sheet[:,0])>13) | (abs(sheet[:,1]-280)>13)]
    markers = np.vstack((sheet - [290,0,0], sheet + [290,0,0]))
    pos, quads = plunge_surface(markers[:0], markers, np.zeros(3))
    tri = split_quads(quads)
    assert pos[:,1].min() < 0 and pos[:,1].max() > 550
    # The marker-only region widens at impact. Keep at least a metre
    # of clearance there and 1.5 m above the transition.
    assert np.all(abs(pos[:,0]) > 50)
    assert np.all(abs(pos[pos[:,1]>120,0]) > 75)
    assert np.all(np.ptp(pos[tri,0],axis=1) < 50)
    sides = tri[:,[[0,1],[1,2],[2,0]]].reshape(-1,2)
    edges, count = np.unique(np.sort(sides,axis=1),axis=0,return_counts=True)
    assert np.all(count == 2)
    assert len(pos)-len(edges)+len(tri) == 4  # Two closed shells without tunnels.

    # Greg has a sparser recording and submerged markers. The paired feeds
    # must stay connected down to the pool without following its bottom.
    sparse = markers[::5]
    submerged = sparse[sparse[:,1]<200] - [0,200,0]
    pos, quads = plunge_surface(sparse[:0], np.vstack((sparse, submerged)),
                                np.zeros(3), site="greg")
    assert -40 < pos[:,1].min() < 0 and pos[:,1].max() > 550
    assert np.all(abs(pos[:,0]) > 50)
    assert len(pos)-len(quads) == 4
