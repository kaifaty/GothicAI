#!/usr/bin/env python3
"""Export a standalone botanical plant/herb/bush as an OpenGothic vob asset (GLB + DDS + meshes.json + materials.json).

Writes directly to a staged OPENGOTHIC_CONTENT root matching `pack_prop.py` conventions:
  - meshes/<slug>/model.glb          (binary glTF 2.0, Y-up Gothic cm/m scale, normals, tangents, UV0, mat=<MAT_KEY>.TGA)
  - meshes/meshes.json               ({"<VISUAL>": {"glb": "<slug>/model.glb"}})
  - materials/<slug>/albedo.dds      (DXT1 sRGB)
  - materials/<slug>/normal.dds      (DXT5nm tangent-space with OpenGothic green-channel flip)
  - materials/<slug>/orm.dds         (DXT1 linear AO / Roughness / Metallic)
  - materials/materials.json         ({"<MAT_KEY>.TGA": {..., "two_sided": true}})

Pure NumPy/Pillow GLB writer — zero Blender startup overhead and deterministic in CI tests.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image


def _load_dds_writer():
    repo_root = Path(__file__).resolve().parents[3]
    ct_src = repo_root / "character-tool" / "src"
    if str(ct_src) not in sys.path:
        sys.path.insert(0, str(ct_src))
    from character_tool.body.dds import write_dds  # type: ignore
    return write_dds


def _pad4(blob: bytes, pad_byte: bytes = b"\x00") -> bytes:
    rem = len(blob) % 4
    return blob if rem == 0 else blob + pad_byte * (4 - rem)


def write_glb_mesh(
    out_path: Path,
    positions: np.ndarray,
    faces: np.ndarray,
    normals: np.ndarray,
    uvs: np.ndarray,
    *,
    tangents: np.ndarray | None = None,
    material_name: str = "OWN_FLORA.TGA",
    mesh_name: str = "FloraVob",
    double_sided: bool = True,
) -> dict[str, Any]:
    """Write a clean, valid binary glTF 2.0 (.glb) with POSITION, NORMAL, TEXCOORD_0, optional TANGENT."""
    pos = np.ascontiguousarray(positions, dtype=np.float32)
    nrm = np.ascontiguousarray(normals, dtype=np.float32)
    uv = np.ascontiguousarray(uvs, dtype=np.float32)
    idx = np.ascontiguousarray(faces.reshape(-1), dtype=np.uint32)
    # glTF UV origin is top-left (V=0 at top); flip if OpenGL V=0 bottom convention was passed
    uv_gltf = np.ascontiguousarray(np.stack([uv[:, 0], 1.0 - uv[:, 1]], axis=-1), dtype=np.float32)

    chunks: list[bytes] = []
    buffer_views: list[dict[str, Any]] = []
    accessors: list[dict[str, Any]] = []

    def _add_buf(arr: np.ndarray, target: int, comp_type: int, acc_type: str, include_minmax: bool = False) -> int:
        raw = arr.tobytes()
        offset = sum(len(c) for c in chunks)
        chunks.append(_pad4(raw))
        bv_idx = len(buffer_views)
        buffer_views.append({
            "buffer": 0,
            "byteOffset": offset,
            "byteLength": len(raw),
            "target": target,
        })
        acc: dict[str, Any] = {
            "bufferView": bv_idx,
            "componentType": comp_type,
            "count": int(len(arr)),
            "type": acc_type,
        }
        if include_minmax and len(arr) > 0:
            acc["min"] = [float(x) for x in arr.min(axis=0)]
            acc["max"] = [float(x) for x in arr.max(axis=0)]
        acc_idx = len(accessors)
        accessors.append(acc)
        return acc_idx

    idx_acc = _add_buf(idx, 34963, 5125, "SCALAR")
    pos_acc = _add_buf(pos, 34962, 5126, "VEC3", include_minmax=True)
    nrm_acc = _add_buf(nrm, 34962, 5126, "VEC3")
    uv_acc = _add_buf(uv_gltf, 34962, 5126, "VEC2")
    attrs: dict[str, int] = {"POSITION": pos_acc, "NORMAL": nrm_acc, "TEXCOORD_0": uv_acc}
    if tangents is not None and len(tangents) == len(pos):
        tan = np.ascontiguousarray(tangents, dtype=np.float32)
        if tan.shape[1] == 3:
            tan = np.hstack([tan, np.ones((len(tan), 1), dtype=np.float32)])
        attrs["TANGENT"] = _add_buf(tan, 34962, 5126, "VEC4")

    bin_blob = b"".join(chunks)
    gltf = {
        "asset": {"version": "2.0", "generator": "GothicAI flora-pipeline"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": mesh_name, "mesh": 0}],
        "materials": [{
            "name": material_name,
            "doubleSided": bool(double_sided),
            "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 0.65},
        }],
        "meshes": [{
            "name": mesh_name,
            "primitives": [{"attributes": attrs, "indices": idx_acc, "material": 0, "mode": 4}],
        }],
        "buffers": [{"byteLength": len(bin_blob)}],
        "bufferViews": buffer_views,
        "accessors": accessors,
    }
    json_blob = _pad4(json.dumps(gltf, separators=(",", ":")).encode("utf-8"), pad_byte=b" ")
    total_len = 12 + 8 + len(json_blob) + 8 + len(bin_blob)
    header = struct.pack("<4sII", b"glTF", 2, total_len)
    j_hdr = struct.pack("<II", len(json_blob), 0x4E4F534A)
    b_hdr = struct.pack("<II", len(bin_blob), 0x004E4942)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(header + j_hdr + json_blob + b_hdr + bin_blob)
    return {"glb": str(out_path), "verts": int(len(pos)), "tris": int(len(faces)), "bytes": total_len}


def export_vob_bundle(
    npz_path: Path,
    staged_root: Path,
    *,
    visual: str,
    slug: str,
    height_m: float = 0.65,
    bury_frac: float = 0.04,
    two_sided: bool = True,
    albedo_path: Path | None = None,
    normal_path: Path | None = None,
    orm_path: Path | None = None,
    write_dds_maps: bool = True,
) -> dict[str, Any]:
    """Export one plant NPZ + PBR maps into a staged OpenGothic content root (`meshes/` + `materials/`)."""
    d = np.load(npz_path)
    v = d["v"].astype(np.float32).copy()
    f = d["f"].astype(np.uint32)
    n = d["n"].astype(np.float32)
    uv = d["uv"].astype(np.float32)
    t_vec = d["t"].astype(np.float32) if "t" in d else None
    t_sgn = d["tsign"].astype(np.float32) if "tsign" in d else None
    tan4 = np.hstack([t_vec, t_sgn[:, None]]) if (t_vec is not None and t_sgn is not None) else None

    # Normalize plant height & root burial into Gothic world units (meters -> OpenGothic glTF meters, ground at y=0)
    y_min, y_max = float(v[:, 1].min()), float(v[:, 1].max())
    cur_h = max(y_max - y_min, 1e-4)
    scale = height_m / cur_h
    v[:, 0] -= 0.5 * (float(v[:, 0].min()) + float(v[:, 0].max()))
    v[:, 2] -= 0.5 * (float(v[:, 2].min()) + float(v[:, 2].max()))
    v[:, 1] = (v[:, 1] - y_min) * scale - height_m * bury_frac
    v[:, 0] *= scale
    v[:, 2] *= scale

    mat_key = f"OWN_{slug.upper().replace('-', '_')}.TGA"
    glb_path = staged_root / "meshes" / slug / "model.glb"
    glb_info = write_glb_mesh(
        glb_path, v, f, n, uv, tangents=tan4, material_name=mat_key, mesh_name=visual, double_sided=two_sided
    )

    # Load PBR maps from explicit paths or NPZ fields
    def _get_map(path: Path | None, key: str, mode: str) -> np.ndarray:
        if path is not None and path.is_file():
            with Image.open(path) as im:
                return np.asarray(im.convert(mode), dtype=np.float32) / 255.0
        if key in d:
            return d[key].astype(np.float32)
        raise FileNotFoundError(f"Missing {key} map (neither --{key} nor '{key}' in {npz_path})")

    alb = _get_map(albedo_path, "alb", "RGB")[..., :3]
    nrm_01 = _get_map(normal_path, "nrm", "RGB")[..., :3]
    orm_raw = _get_map(orm_path, "orm", "RGBA")
    # Engine vob ORM is 3-channel (R=AO, G=Roughness, B=Metallic=0.0 for organic flora)
    orm_vob = np.stack([orm_raw[..., 0], orm_raw[..., 1], np.zeros_like(orm_raw[..., 0])], axis=-1)

    mat_dir = staged_root / "materials" / slug
    mat_dir.mkdir(parents=True, exist_ok=True)
    # Also save PNG previews for audit sheet / verifier
    Image.fromarray((np.clip(alb, 0, 1) * 255).astype(np.uint8)).save(mat_dir / "albedo.png")
    Image.fromarray((np.clip(nrm_01, 0, 1) * 255).astype(np.uint8)).save(mat_dir / "normal.png")
    Image.fromarray((np.clip(orm_raw, 0, 1) * 255).astype(np.uint8)).save(mat_dir / "orm.png")

    if write_dds_maps:
        write_dds = _load_dds_writer()
        nrm_vec = nrm_01 * 2.0 - 1.0
        nrm_vec[..., 1] *= -1.0  # OpenGL +Y up -> OpenGothic engine bitangent V-down convention (pack_prop.py)
        nrm_vec[..., 2] = np.maximum(nrm_vec[..., 2], 1e-3)
        nrm_vec /= np.maximum(np.linalg.norm(nrm_vec, axis=-1, keepdims=True), 1e-6)
        write_dds(mat_dir / "albedo.dds", alb, normal=False, linear_alpha=False)
        write_dds(mat_dir / "normal.dds", nrm_vec, normal=True, linear_alpha=False)
        write_dds(mat_dir / "orm.dds", orm_vob, normal=False, linear_alpha=False)

    mat_entry = {
        "albedo": f"{slug}/albedo.dds",
        "normal": f"{slug}/normal.dds",
        "orm": f"{slug}/orm.dds",
        "scale": 1.0,
        "antitile": "off",
        "antitile_cell": 1,
        "two_sided": bool(two_sided),
    }
    mat_table_p = staged_root / "materials" / "materials.json"
    mat_table = json.loads(mat_table_p.read_text()) if mat_table_p.is_file() else {}
    mat_table[mat_key] = mat_entry
    mat_table_p.write_text(json.dumps(mat_table, indent=2) + "\n")

    mesh_table_p = staged_root / "meshes" / "meshes.json"
    mesh_table = json.loads(mesh_table_p.read_text()) if mesh_table_p.is_file() else {}
    mesh_table[visual] = {"glb": f"{slug}/model.glb"}
    mesh_table_p.write_text(json.dumps(mesh_table, indent=2) + "\n")

    return {
        "visual": visual,
        "slug": slug,
        "material_key": mat_key,
        "glb": glb_info,
        "staged_root": str(staged_root),
    }


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="Export standalone flora vob (GLB + DDS + JSON indexes)")
    p.add_argument("--npz", type=Path, required=True)
    p.add_argument("--staged", type=Path, required=True)
    p.add_argument("--visual", required=True)
    p.add_argument("--slug", required=True)
    p.add_argument("--height-m", type=float, default=0.65)
    p.add_argument("--bury-frac", type=float, default=0.04)
    p.add_argument("--albedo", type=Path, default=None)
    p.add_argument("--normal", type=Path, default=None)
    p.add_argument("--orm", type=Path, default=None)
    p.add_argument("--no-dds", action="store_true")
    args = p.parse_args(argv)
    info = export_vob_bundle(
        args.npz,
        args.staged,
        visual=args.visual,
        slug=args.slug,
        height_m=args.height_m,
        bury_frac=args.bury_frac,
        albedo_path=args.albedo,
        normal_path=args.normal,
        orm_path=args.orm,
        write_dds_maps=not args.no_dds,
    )
    print(f"[export_vob] {info['visual']} -> {info['glb']['glb']} ({info['glb']['tris']} tris)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
