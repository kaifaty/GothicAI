"""Build, validate, and install the 3D Aquatic & Lakeside Flora content pack.

Generates:
  - High-resolution botanical PBR DDS maps (albedo, DXT5nm normal, ORM) in `<out>/materials/`
  - Sculpted 3D Blender GLB meshes for all 8 legacy aquatic/lakeside vobs in `<out>/meshes/aquatic/`
  - Clean merged `<out>/meshes/meshes.json` and `<out>/materials/materials.json`

Usage:
    uv run --with numpy --with scipy python3 scripts/content/aquatic/aquatic_flora_content.py \
        --out-dir /path/to/content \
        --preview-dir /path/to/previews
"""
from __future__ import annotations

import argparse
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

SCRIPT_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPT_DIR))
from aquatic_pbr import generate_all_pbr  # noqa: E402

AQUATIC_MESH_KEYS: Tuple[str, ...] = (
    "OWN_AQ_LILYPAD_A",
    "OWN_AQ_LILYPAD_B",
    "OWN_AQ_LILYPAD_C",
    "OWN_AQ_LOTUS_WHITE",
    "OWN_AQ_LOTUS_RED",
    "OWN_AQ_LOTUS_BUD_WHITE",
    "OWN_AQ_LOTUS_BUD_RED",
    "OWN_AQ_SEDGE_TUSSOCK",
    "OWN_AQ_CATTAIL_CLUMP",
    "OWN_AQ_WATER_BUSH",
    "NW_NATURE_PLANT_02",
    "NW_NATURE_DUCKWEED_72P",
    "NW_NATURE_DUCKWEED_144P",
)

# Max horizontal reach (meters) enforced against AquaticField::speciesReachCm()!
SINGLE_SPECIES_MAX_REACH_M: Dict[str, float] = {
    "OWN_AQ_LILYPAD_A": 1.00,
    "OWN_AQ_LILYPAD_B": 1.00,
    "OWN_AQ_LILYPAD_C": 1.00,
    "OWN_AQ_LOTUS_WHITE": 0.32,
    "OWN_AQ_LOTUS_RED": 0.32,
    "OWN_AQ_LOTUS_BUD_WHITE": 0.14,
    "OWN_AQ_LOTUS_BUD_RED": 0.14,
    "OWN_AQ_SEDGE_TUSSOCK": 0.65,
    "OWN_AQ_CATTAIL_CLUMP": 0.68,
    "OWN_AQ_WATER_BUSH": 0.78,
    "NW_NATURE_PLANT_02": 1.15,
}

# Legacy compound keys removed from meshes.json when installing the single-species AquaticField pack.
LEGACY_COMPOUND_KEYS: Tuple[str, ...] = (
    "NW_NATURE_WATERLILI_WHITE_32P",
    "NW_NATURE_WATERLILI_WHITE_64P",
    "NW_NATURE_WATERLILI_RED_32P",
    "NW_NATURE_WATERGRASS_02_100P",
    "NW_NATURE_WATERGRASS_56P",
    "OW_LOB_BUSH_REED_V1",
    "OW_LOB_BUSH_WATER_V1",
)

# Vanilla base-archive textures kept intentionally without PBR override so shader-level
# AquaticFlora procedural micro-fronds render them natively.
VANILLA_SHADER_MATERIALS: set[str] = {"NW_MISC_DUCKWEED_01.TGA"}

MAX_VERTS_PER_PRIMITIVE = 65535


def parse_glb_json(glb_path: Path) -> dict:
    """Read the JSON chunk of a GLB file without external dependencies."""
    data = glb_path.read_bytes()
    if len(data) < 20 or data[:4] != b"glTF":
        raise ValueError(f"{glb_path}: not a valid GLB file")
    _version, _length = struct.unpack_from("<II", data, 4)
    chunk_len, chunk_type = struct.unpack_from("<II", data, 12)
    if chunk_type != 0x4E4F534A:  # "JSON"
        raise ValueError(f"{glb_path}: first chunk is not JSON")
    return json.loads(data[20 : 20 + chunk_len].decode("utf-8"))


def patch_glb_alpha_mask(glb_path: Path, mask_material_keys: set[str]) -> bool:
    """Ensure alpha-tested vanilla materials (e.g. NW_MISC_DUCKWEED_01) carry glTF alphaMode=MASK."""
    data = glb_path.read_bytes()
    if len(data) < 20 or data[:4] != b"glTF":
        raise ValueError(f"{glb_path}: not a valid GLB file")
    version, _length = struct.unpack_from("<II", data, 4)
    chunk_len, chunk_type = struct.unpack_from("<II", data, 12)
    if chunk_type != 0x4E4F534A:
        raise ValueError(f"{glb_path}: first chunk is not JSON")
    doc = json.loads(data[20 : 20 + chunk_len].decode("utf-8"))
    rest = data[20 + chunk_len :]

    changed = False
    for mat in doc.get("materials", []):
        mname = str(mat.get("name", "")).upper()
        key = mname if mname.endswith(".TGA") else f"{mname}.TGA"
        if key in mask_material_keys and mat.get("alphaMode") != "MASK":
            mat["alphaMode"] = "MASK"
            mat["alphaCutoff"] = 0.5
            changed = True
    if not changed:
        return False

    json_bytes = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    json_bytes += b" " * ((-len(json_bytes)) % 4)
    total_len = 12 + 8 + len(json_bytes) + len(rest)
    out = b"glTF" + struct.pack("<IIII", version, total_len, len(json_bytes), 0x4E4F534A) + json_bytes + rest
    glb_path.write_bytes(out)
    return True


def validate_glb(glb_path: Path, valid_materials: set[str]) -> Dict[str, object]:
    """Validate OpenGothic GLB contract (attributes, uint16 vertex limit, material keys)."""
    doc = parse_glb_json(glb_path)
    meshes = doc.get("meshes", [])
    if not meshes:
        raise ValueError(f"{glb_path}: no meshes found")
    accessors = doc.get("accessors", [])
    materials = doc.get("materials", [])

    total_verts = 0
    total_tris = 0
    used_mats: List[str] = []
    bmin = [float("inf")] * 3
    bmax = [float("-inf")] * 3

    for mesh in meshes:
        for pi, prim in enumerate(mesh.get("primitives", [])):
            attrs = prim.get("attributes", {})
            for req in ("POSITION", "NORMAL", "TEXCOORD_0"):
                if req not in attrs:
                    raise ValueError(f"{glb_path}: primitive {pi} missing {req}")
            pos_acc = accessors[attrs["POSITION"]]
            vcount = int(pos_acc["count"])
            if vcount == 0 or vcount > MAX_VERTS_PER_PRIMITIVE:
                raise ValueError(
                    f"{glb_path}: primitive {pi} has {vcount} vertices (limit 1..{MAX_VERTS_PER_PRIMITIVE})"
                )
            total_verts += vcount
            if "min" in pos_acc and "max" in pos_acc:
                for k in range(3):
                    bmin[k] = min(bmin[k], float(pos_acc["min"][k]))
                    bmax[k] = max(bmax[k], float(pos_acc["max"][k]))
            if "indices" in prim:
                total_tris += int(accessors[prim["indices"]]["count"]) // 3
            mat_idx = prim.get("material")
            if mat_idx is None or mat_idx >= len(materials):
                raise ValueError(f"{glb_path}: primitive {pi} has no material")
            mname = str(materials[mat_idx].get("name", ""))
            key = mname.upper()
            if not key.endswith(".TGA"):
                key += ".TGA"
            if key not in valid_materials:
                raise ValueError(f"{glb_path}: material {mname!r} ({key}) missing from materials.json")
            if key not in used_mats:
                used_mats.append(key)

    return {
        "verts": total_verts,
        "tris": total_tris,
        "materials": used_mats,
        "gltf_min": [round(x, 3) for x in bmin],
        "gltf_max": [round(x, 3) for x in bmax],
        "max_horiz_extent": round(max(abs(bmin[0]), abs(bmax[0]), abs(bmin[2]), abs(bmax[2])), 3),
    }


def merge_json_dict(path: Path, updates: Dict[str, object], remove_keys: Tuple[str, ...] = ()) -> None:
    """Merge updates into a JSON object file while preserving unrelated keys."""
    path.parent.mkdir(parents=True, exist_ok=True)
    existing: Dict[str, object] = {}
    if path.exists():
        loaded = json.loads(path.read_text(encoding="utf-8"))
        if isinstance(loaded, dict):
            existing = loaded
    for key in remove_keys:
        existing.pop(key, None)
    existing.update(updates)
    path.write_text(json.dumps(existing, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def find_blender(explicit: Optional[str] = None) -> str:
    if explicit:
        return explicit
    for cand in (
        shutil.which("blender"),
        "/opt/homebrew/bin/blender",
        "/Applications/Blender.app/Contents/MacOS/Blender",
        "/usr/bin/blender",
    ):
        if cand and Path(cand).exists():
            return cand
    raise RuntimeError("Blender binary not found. Pass --blender /path/to/blender.")


def build_aquatic_pack(
    out_dir: Path,
    preview_dir: Optional[Path] = None,
    blender_bin: Optional[str] = None,
    skip_blender: bool = False,
) -> Dict[str, object]:
    out_dir = out_dir.resolve()
    materials_dir = out_dir / "materials"
    meshes_dir = out_dir / "meshes"
    aquatic_meshes_dir = meshes_dir / "aquatic"

    mat_records = generate_all_pbr(materials_dir)
    merge_json_dict(materials_dir / "materials.json", mat_records)

    if not skip_blender:
        blender = find_blender(blender_bin)
        cmd = [
            blender,
            "-b",
            "--factory-startup",
            "--python",
            str(SCRIPT_DIR / "aquatic_flora_gen.py"),
            "--",
            "--out-dir",
            str(aquatic_meshes_dir),
        ]
        if preview_dir is not None:
            cmd.extend(["--preview-dir", str(preview_dir.resolve())])
        subprocess.run(cmd, check=True)

    valid_mats = set(mat_records.keys()) | VANILLA_SHADER_MATERIALS
    mesh_map: Dict[str, Dict[str, str]] = {}
    report: Dict[str, object] = {"materials": len(mat_records), "meshes": {}}

    for key in AQUATIC_MESH_KEYS:
        glb = aquatic_meshes_dir / f"{key}.glb"
        if not glb.exists():
            raise FileNotFoundError(f"Expected generated mesh missing: {glb}")
        patch_glb_alpha_mask(glb, VANILLA_SHADER_MATERIALS)
        stats = validate_glb(glb, valid_mats)
        reach_limit = SINGLE_SPECIES_MAX_REACH_M.get(key)
        if reach_limit is not None and float(stats["max_horiz_extent"]) > reach_limit + 1e-3:
            raise ValueError(
                f"{glb}: horizontal extent {stats['max_horiz_extent']} m exceeds AquaticField limit {reach_limit} m"
            )
        mesh_map[key] = {"glb": f"aquatic/{key}.glb"}
        report["meshes"][key] = stats

    for stale_key in LEGACY_COMPOUND_KEYS:
        stale_glb = aquatic_meshes_dir / f"{stale_key}.glb"
        if stale_glb.exists():
            stale_glb.unlink()

    merge_json_dict(meshes_dir / "meshes.json", mesh_map, remove_keys=LEGACY_COMPOUND_KEYS)
    return report


def main() -> None:
    parser = argparse.ArgumentParser(description="Build & validate 3D aquatic flora content pack.")
    parser.add_argument("--out-dir", type=Path, required=True, help="Target OPENGOTHIC_CONTENT directory.")
    parser.add_argument("--preview-dir", type=Path, default=None, help="Optional dir for Blender Workbench previews.")
    parser.add_argument("--blender", type=str, default=None, help="Path to Blender executable.")
    parser.add_argument("--skip-blender", action="store_true", help="Only regenerate PBR DDS + validate existing GLBs.")
    args = parser.parse_args()

    rep = build_aquatic_pack(
        out_dir=args.out_dir,
        preview_dir=args.preview_dir,
        blender_bin=args.blender,
        skip_blender=args.skip_blender,
    )
    print(json.dumps(rep, indent=2))


if __name__ == "__main__":
    main()
