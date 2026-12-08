"""Unit tests for the 3D aquatic & lakeside flora PBR generator and pack builder."""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT / "scripts" / "content" / "aquatic"))

import aquatic_flora_content as content  # noqa: E402
import aquatic_pbr as pbr  # noqa: E402


def _make_minimal_glb(material_name: str, vert_count: int = 4) -> bytes:
    """Construct a minimal valid GLB binary with POSITION, NORMAL, TEXCOORD_0."""
    doc = {
        "asset": {"version": "2.0"},
        "materials": [{"name": material_name, "extras": {"group": "UNDEF"}}],
        "accessors": [
            {"componentType": 5126, "count": vert_count, "type": "VEC3", "min": [-1, -1, -1], "max": [1, 1, 1]},
            {"componentType": 5126, "count": vert_count, "type": "VEC3"},
            {"componentType": 5126, "count": vert_count, "type": "VEC2"},
            {"componentType": 5123, "count": 6, "type": "SCALAR"},
        ],
        "meshes": [
            {
                "name": "TestMesh",
                "primitives": [
                    {
                        "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                        "indices": 3,
                        "material": 0,
                    }
                ],
            }
        ],
    }
    json_bytes = json.dumps(doc).encode("utf-8")
    pad = (-len(json_bytes)) % 4
    json_bytes += b" " * pad
    total_len = 12 + 8 + len(json_bytes)
    header = b"glTF" + struct.pack("<III", 2, total_len, len(json_bytes)) + struct.pack("<I", 0x4E4F534A)
    return header + json_bytes


def test_generate_all_pbr_writes_valid_dds_sets(tmp_path: Path) -> None:
    # Use small sizes via direct helper calls + verify full schema keys from generate_all_pbr
    recs = pbr.generate_all_pbr(tmp_path)
    expected_keys = {
        "OWN_AQUATIC_LILYPAD.TGA",
        "OWN_AQUATIC_LOTUS_WHITE.TGA",
        "OWN_AQUATIC_LOTUS_RED.TGA",
        "OWN_AQUATIC_LOTUS_STAMEN.TGA",
        "OWN_AQUATIC_LILYPAD_STEM.TGA",
        "OWN_AQUATIC_WATERGRASS.TGA",
        "OWN_AQUATIC_CATTAIL_REED.TGA",
        "NW_MISC_SEEROSE_01.TGA",
        "NW_MISC_SEEROSE_BLUETE_WEISS_01.TGA",
        "NW_MISC_SEEROSE_BLUETE_ROT_01.TGA",
    }
    assert set(recs.keys()) == expected_keys

    for key, entry in recs.items():
        for ch in ("albedo", "normal", "orm"):
            dds_path = tmp_path / str(entry[ch])
            assert dds_path.exists(), f"{key} missing {ch} at {dds_path}"
            magic = dds_path.read_bytes()[:4]
            assert magic == b"DDS ", f"{dds_path} invalid DDS magic"
        if key.startswith("NW_MISC_"):
            # Chunk-baked cutouts must encode DXT5 (BC3) alpha channel
            fourcc = (tmp_path / str(entry["albedo"])).read_bytes()[84:88]
            assert fourcc == b"DXT5", f"{key} cutout albedo must be DXT5, got {fourcc!r}"
        else:
            # 3D mesh opaque materials use DXT1 (BC1) for fast opaque shading
            fourcc = (tmp_path / str(entry["albedo"])).read_bytes()[84:88]
            assert fourcc == b"DXT1", f"{key} opaque albedo must be DXT1, got {fourcc!r}"


def test_validate_glb_checks_attributes_and_material_limits(tmp_path: Path) -> None:
    valid_mats = {"OWN_AQUATIC_LILYPAD.TGA"}
    ok_glb = tmp_path / "ok.glb"
    ok_glb.write_bytes(_make_minimal_glb("OWN_AQUATIC_LILYPAD", vert_count=128))
    stats = content.validate_glb(ok_glb, valid_mats)
    assert stats["verts"] == 128
    assert stats["tris"] == 2
    assert stats["materials"] == ["OWN_AQUATIC_LILYPAD.TGA"]

    # Exceeding OpenGothic's uint16 vertex cap must raise
    too_big = tmp_path / "too_big.glb"
    too_big.write_bytes(_make_minimal_glb("OWN_AQUATIC_LILYPAD", vert_count=70000))
    with pytest.raises(ValueError, match="limit"):
        content.validate_glb(too_big, valid_mats)

    # Unknown material must raise
    bad_mat = tmp_path / "bad_mat.glb"
    bad_mat.write_bytes(_make_minimal_glb("UNKNOWN_MAT", vert_count=16))
    with pytest.raises(ValueError, match="missing from materials.json"):
        content.validate_glb(bad_mat, valid_mats)


def test_merge_json_dict_preserves_existing_keys_and_removes_legacy(tmp_path: Path) -> None:
    target = tmp_path / "meshes.json"
    target.write_text(
        json.dumps(
            {
                "EXISTING_VOB": {"glb": "other/vob.glb"},
                "NW_NATURE_WATERLILI_WHITE_32P": {"glb": "aquatic/NW_NATURE_WATERLILI_WHITE_32P.glb"},
            }
        )
        + "\n",
        encoding="utf-8",
    )
    content.merge_json_dict(
        target,
        {"OWN_AQ_LILYPAD_A": {"glb": "aquatic/OWN_AQ_LILYPAD_A.glb"}},
        remove_keys=content.LEGACY_COMPOUND_KEYS,
    )
    merged = json.loads(target.read_text(encoding="utf-8"))
    assert merged == {
        "EXISTING_VOB": {"glb": "other/vob.glb"},
        "OWN_AQ_LILYPAD_A": {"glb": "aquatic/OWN_AQ_LILYPAD_A.glb"},
    }


def test_single_species_keys_and_reach_contract() -> None:
    own_keys = [k for k in content.AQUATIC_MESH_KEYS if k.startswith("OWN_AQ_")]
    assert len(own_keys) == 10
    for k in own_keys:
        assert k in content.SINGLE_SPECIES_MAX_REACH_M
        assert content.SINGLE_SPECIES_MAX_REACH_M[k] > 0.0
    for legacy in content.LEGACY_COMPOUND_KEYS:
        assert legacy not in content.AQUATIC_MESH_KEYS


def test_patch_glb_alpha_mask_sets_mask_mode(tmp_path: Path) -> None:
    glb = tmp_path / "duckweed.glb"
    glb.write_bytes(_make_minimal_glb("NW_MISC_DUCKWEED_01", vert_count=16))
    assert content.patch_glb_alpha_mask(glb, content.VANILLA_SHADER_MATERIALS) is True
    doc = content.parse_glb_json(glb)
    assert doc["materials"][0]["alphaMode"] == "MASK"
    assert doc["materials"][0]["alphaCutoff"] == 0.5
    # Second call is a no-op
    assert content.patch_glb_alpha_mask(glb, content.VANILLA_SHADER_MATERIALS) is False
