"""Unit tests for the 3D forest undergrowth & bushes PBR generator and pack builder."""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT / "scripts" / "content" / "forest"))

import forest_flora_content as content  # noqa: E402
import forest_pbr as pbr  # noqa: E402


def _make_minimal_glb(material_names: list[str], vert_count: int = 4) -> bytes:
    """Construct a minimal valid multi-material GLB binary with POSITION, NORMAL, TEXCOORD_0."""
    primitives = [
        {
            "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
            "indices": 3,
            "material": idx,
        }
        for idx in range(len(material_names))
    ]
    doc = {
        "asset": {"version": "2.0"},
        "materials": [{"name": m, "extras": {"group": "UNDEF"}} for m in material_names],
        "accessors": [
            {"componentType": 5126, "count": vert_count, "type": "VEC3", "min": [-0.5, -0.2, -0.5], "max": [0.5, 1.0, 0.5]},
            {"componentType": 5126, "count": vert_count, "type": "VEC3"},
            {"componentType": 5126, "count": vert_count, "type": "VEC2"},
            {"componentType": 5123, "count": 6, "type": "SCALAR"},
        ],
        "meshes": [{"name": "TestMesh", "primitives": primitives}],
    }
    json_bytes = json.dumps(doc).encode("utf-8")
    pad = (-len(json_bytes)) % 4
    json_bytes += b" " * pad
    total_len = 12 + 8 + len(json_bytes)
    header = b"glTF" + struct.pack("<III", 2, total_len, len(json_bytes)) + struct.pack("<I", 0x4E4F534A)
    return header + json_bytes


def test_generate_all_pbr_writes_valid_opaque_dds_sets(tmp_path: Path) -> None:
    recs = pbr.generate_all_pbr(tmp_path)
    expected_keys = {
        "OWN_FOREST_BARK.TGA",
        "OWN_FOREST_LEAF_HAZEL.TGA",
        "OWN_FOREST_LEAF_DARK.TGA",
        "OWN_FOREST_FERN.TGA",
        "OWN_FOREST_CONIFER.TGA",
        "OWN_FOREST_GRASS.TGA",
        "OWN_FOREST_BLOSSOM.TGA",
        "OWN_FOREST_BERRY.TGA",
    }
    assert set(recs.keys()) == expected_keys

    for key, entry in recs.items():
        for ch in ("albedo", "normal", "orm"):
            dds_path = tmp_path / str(entry[ch])
            assert dds_path.exists(), f"{key} missing {ch} at {dds_path}"
            magic = dds_path.read_bytes()[:4]
            assert magic == b"DDS ", f"{dds_path} invalid DDS magic"
        # All 3D forest materials are opaque geometry (DXT1 albedo, zero alpha-test overdraw)
        fourcc = (tmp_path / str(entry["albedo"])).read_bytes()[84:88]
        assert fourcc == b"DXT1", f"{key} opaque albedo must be DXT1, got {fourcc!r}"
        # Every material uses AnchorAuto foliage wind; two_sided (when present) must be a valid string mode
        assert entry["foliage"]["anchor"] == "auto"
        if "two_sided" in entry:
            assert entry["two_sided"] in ("same", "flip", "off")


def test_validate_glb_checks_attributes_materials_and_limits(tmp_path: Path) -> None:
    valid_mats = {"OWN_FOREST_BARK.TGA", "OWN_FOREST_LEAF_HAZEL.TGA"}
    ok_glb = tmp_path / "ok.glb"
    ok_glb.write_bytes(_make_minimal_glb(["OWN_FOREST_BARK", "OWN_FOREST_LEAF_HAZEL"], vert_count=128))
    stats = content.validate_glb(ok_glb, valid_mats)
    assert stats["verts"] == 256
    assert stats["tris"] == 4
    assert stats["materials"] == ["OWN_FOREST_BARK.TGA", "OWN_FOREST_LEAF_HAZEL.TGA"]
    assert stats["max_horiz_extent"] == 0.5

    too_big = tmp_path / "too_big.glb"
    too_big.write_bytes(_make_minimal_glb(["OWN_FOREST_BARK"], vert_count=70000))
    with pytest.raises(ValueError, match="limit"):
        content.validate_glb(too_big, valid_mats)

    bad_mat = tmp_path / "bad_mat.glb"
    bad_mat.write_bytes(_make_minimal_glb(["UNKNOWN_FOREST_MAT"], vert_count=16))
    with pytest.raises(ValueError, match="missing from materials.json"):
        content.validate_glb(bad_mat, valid_mats)


def test_merge_json_dict_preserves_existing_keys(tmp_path: Path) -> None:
    target = tmp_path / "meshes.json"
    target.write_text(json.dumps({"OWN_AQ_LILYPAD_A": {"glb": "aquatic/OWN_AQ_LILYPAD_A.glb"}}) + "\n", encoding="utf-8")
    content.merge_json_dict(target, {"OWN_FF_FERN_WOODLAND": {"glb": "forest/OWN_FF_FERN_WOODLAND.glb"}})
    merged = json.loads(target.read_text(encoding="utf-8"))
    assert merged == {
        "OWN_AQ_LILYPAD_A": {"glb": "aquatic/OWN_AQ_LILYPAD_A.glb"},
        "OWN_FF_FERN_WOODLAND": {"glb": "forest/OWN_FF_FERN_WOODLAND.glb"},
    }


def test_forest_species_keys_and_reach_contract() -> None:
    assert len(content.FOREST_MESH_KEYS) == 12
    for key in content.FOREST_MESH_KEYS:
        assert key.startswith("OWN_FF_")
        assert key in content.SINGLE_SPECIES_MAX_REACH_M
        assert 0.4 <= content.SINGLE_SPECIES_MAX_REACH_M[key] <= 1.5
        assert key in content.EXPECTED_MIN_MATERIALS
        assert content.EXPECTED_MIN_MATERIALS[key] >= 1
