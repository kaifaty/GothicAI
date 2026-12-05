"""Build, validate, and install the 3D Forest Undergrowth & Bushes content pack (`OWN_FF_*`).

Generates:
  - High-resolution botanical PBR DDS maps (albedo, DXT5nm normal, ORM) in `<out>/materials/`
  - Sculpted single-species 3D Blender GLB meshes for all 12 ForestField species in `<out>/meshes/forest/`
  - Clean merged `<out>/meshes/meshes.json` and `<out>/materials/materials.json`

Usage:
    uv run --with numpy python3 scripts/content/forest/forest_flora_content.py \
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
from forest_pbr import ALPHA_MASK_MATERIALS, generate_all_pbr  # noqa: E402

FOREST_MESH_KEYS: Tuple[str, ...] = (
    "OWN_FF_FERN_WOODLAND",
    "OWN_FF_FERN_SMALL",
    "OWN_FF_FERN_BRACKEN",
    "OWN_FF_FERN_CREEPING",
    "OWN_FF_BUSH_HAZEL",
    "OWN_FF_BUSH_LOW",
    "OWN_FF_BUSH_BRAMBLE",
    "OWN_FF_BUSH_SAPLING",
    "OWN_FF_BUSH_CONIFER",
    "OWN_FF_GRASS_TUFT_A",
    "OWN_FF_GRASS_TUFT_B",
    "OWN_FF_HERB_CLUMP",
)

# Max horizontal reach (meters) enforced against ForestField::speciesReachCm()!
SINGLE_SPECIES_MAX_REACH_M: Dict[str, float] = {
    "OWN_FF_FERN_WOODLAND": 1.35,
    "OWN_FF_FERN_SMALL": 1.05,
    "OWN_FF_FERN_BRACKEN": 1.55,
    "OWN_FF_FERN_CREEPING": 0.82,
    "OWN_FF_BUSH_HAZEL": 1.35,
    "OWN_FF_BUSH_LOW": 0.95,
    "OWN_FF_BUSH_BRAMBLE": 1.22,
    "OWN_FF_BUSH_SAPLING": 1.32,
    "OWN_FF_BUSH_CONIFER": 0.96,
    "OWN_FF_GRASS_TUFT_A": 0.78,
    "OWN_FF_GRASS_TUFT_B": 0.82,
    "OWN_FF_HERB_CLUMP": 0.62,
}

# Minimum distinct materials expected in each GLB so a broken material-slot remap cannot slip through.
EXPECTED_MIN_MATERIALS: Dict[str, int] = {
    "OWN_FF_FERN_WOODLAND": 1,
    "OWN_FF_FERN_SMALL": 1,
    "OWN_FF_FERN_BRACKEN": 2,
    "OWN_FF_FERN_CREEPING": 1,
    "OWN_FF_BUSH_HAZEL": 2,
    "OWN_FF_BUSH_LOW": 2,
    "OWN_FF_BUSH_BRAMBLE": 3,
    "OWN_FF_BUSH_SAPLING": 2,
    "OWN_FF_BUSH_CONIFER": 2,
    "OWN_FF_GRASS_TUFT_A": 1,
    "OWN_FF_GRASS_TUFT_B": 2,
    "OWN_FF_HERB_CLUMP": 3,
}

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
    """Ensure foliage-atlas materials carry glTF alphaMode=MASK and alphaCutoff=0.5."""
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
        if key in mask_material_keys and (mat.get("alphaMode") != "MASK" or mat.get("alphaCutoff") != 0.5):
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


def merge_json_dict(path: Path, updates: Dict[str, object]) -> None:
    """Merge updates into a JSON object file while preserving unrelated keys."""
    path.parent.mkdir(parents=True, exist_ok=True)
    existing: Dict[str, object] = {}
    if path.exists():
        loaded = json.loads(path.read_text(encoding="utf-8"))
        if isinstance(loaded, dict):
            existing = loaded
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


def build_forest_pack(
    out_dir: Path,
    preview_dir: Optional[Path] = None,
    blender_bin: Optional[str] = None,
    skip_blender: bool = False,
) -> Dict[str, object]:
    out_dir = out_dir.resolve()
    materials_dir = out_dir / "materials"
    meshes_dir = out_dir / "meshes"
    forest_meshes_dir = meshes_dir / "forest"

    mat_records = generate_all_pbr(materials_dir, preview_dir=preview_dir)
    merge_json_dict(materials_dir / "materials.json", mat_records)

    if not skip_blender:
        blender = find_blender(blender_bin)
        cmd = [
            blender,
            "-b",
            "--factory-startup",
            "--python",
            str(SCRIPT_DIR / "forest_flora_gen.py"),
            "--",
            "--out-dir",
            str(forest_meshes_dir),
        ]
        if preview_dir is not None:
            cmd.extend(["--preview-dir", str(preview_dir.resolve())])
        subprocess.run(cmd, check=True)

    valid_mats = set(mat_records.keys())
    mesh_map: Dict[str, Dict[str, str]] = {}
    report: Dict[str, object] = {"materials": len(mat_records), "meshes": {}}

    for key in FOREST_MESH_KEYS:
        glb = forest_meshes_dir / f"{key}.glb"
        if not glb.exists():
            raise FileNotFoundError(f"Expected generated mesh missing: {glb}")
        patch_glb_alpha_mask(glb, ALPHA_MASK_MATERIALS)
        stats = validate_glb(glb, valid_mats)
        min_mats = EXPECTED_MIN_MATERIALS[key]
        if len(stats["materials"]) < min_mats:
            raise ValueError(
                f"{glb}: exported {len(stats['materials'])} materials ({stats['materials']}), expected >= {min_mats}"
            )
        reach_limit = SINGLE_SPECIES_MAX_REACH_M[key]
        if float(stats["max_horiz_extent"]) > reach_limit + 1e-3:
            raise ValueError(
                f"{glb}: horizontal extent {stats['max_horiz_extent']} m exceeds ForestField limit {reach_limit} m"
            )
        mesh_map[key] = {"glb": f"forest/{key}.glb"}
        report["meshes"][key] = stats

    merge_json_dict(meshes_dir / "meshes.json", mesh_map)
    return report


def main() -> None:
    ap = argparse.ArgumentParser(description="Build 3D Forest Undergrowth & Bushes content pack")
    ap.add_argument("--out-dir", required=True, type=Path, help="Content root (receives materials/ and meshes/)")
    ap.add_argument("--preview-dir", type=Path, default=None, help="Optional Blender Workbench preview PNG directory")
    ap.add_argument("--blender", type=str, default=None, help="Path to blender executable")
    ap.add_argument("--skip-blender", action="store_true", help="Only regenerate PBR DDS and validate existing GLBs")
    args = ap.parse_args()

    report = build_forest_pack(
        out_dir=args.out_dir,
        preview_dir=args.preview_dir,
        blender_bin=args.blender,
        skip_blender=args.skip_blender,
    )
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
