#!/usr/bin/env python3
"""Export a standalone botanical plant/herb/bush as an OpenGothic vob asset (GLB + DDS + meshes.json + materials.json).

Writes directly to a staged OPENGOTHIC_CONTENT root matching `pack_prop.py` conventions:
  - meshes/<slug>/model.glb          (binary glTF 2.0, Y-up Gothic cm/m scale, normals, tangents, UV0, mat=<MAT_KEY>.TGA)
  - meshes/meshes.json               ({"<VISUAL>": {"glb": "<slug>/model.glb"}})
  - materials/<slug>/albedo.dds      (DXT1 sRGB)
  - materials/<slug>/normal.dds      (DXT5nm tangent-space with OpenGothic green-channel flip)
  - materials/<slug>/orm.dds         (DXT1 linear AO / Roughness / Metallic)
  - materials/materials.json         ({"<MAT_KEY>.TGA": {..., "two_sided": "flip"}})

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


def clean_floating_shards(
    v: np.ndarray,
    f: np.ndarray,
    n: np.ndarray,
    uv: np.ndarray,
    tan4: np.ndarray | None,
    alb: np.ndarray | None = None,
    *,
    white_luma: float = 0.72,
    white_chroma: float = 0.06,
    min_comp_ratio: float = 0.12,
    weld_grid: float = 200.0,
) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray | None, dict[str, int]]:
    """Strip detached floating backdrop shards and bright neutral-white studio flaps before GLB export."""
    from scipy.sparse import csr_matrix
    from scipy.sparse.csgraph import connected_components

    f_orig = len(f)
    keep_f = np.ones(f_orig, dtype=bool)
    removed_white = 0
    if alb is not None and f_orig > 0:
        h, w = alb.shape[:2]
        f_uv = uv[f].mean(axis=1)
        px = np.clip((f_uv[:, 0] * w).astype(np.int32), 0, w - 1)
        py = np.clip(((1.0 - f_uv[:, 1]) * h).astype(np.int32), 0, h - 1)
        fc = alb[py, px, :3]
        f_luma = fc.mean(axis=-1)
        f_chroma = fc.max(axis=-1) - fc.min(axis=-1)
        bad_white = (f_luma > white_luma) & (f_chroma < white_chroma)
        if int((~bad_white).sum()) >= max(8, int(f_orig * 0.25)):
            keep_f &= ~bad_white
            removed_white = int(bad_white.sum())

    f_filt = f[keep_f]
    if len(f_filt) == 0:
        return v, f, n, uv, tan4, {"removed_white": 0, "removed_detached": 0, "components": 1}

    # Spatial weld vertices so UV seams never split true connected plant components
    pos_q = np.round(v * weld_grid).astype(np.int64)
    _, inv = np.unique(pos_q, axis=0, return_inverse=True)
    f_w = inv[f_filt]
    n_w = int(inv.max()) + 1
    rows = np.concatenate([f_w[:, 0], f_w[:, 1], f_w[:, 2], f_w[:, 1], f_w[:, 2], f_w[:, 0]])
    cols = np.concatenate([f_w[:, 1], f_w[:, 2], f_w[:, 0], f_w[:, 0], f_w[:, 1], f_w[:, 2]])
    adj = csr_matrix((np.ones(len(rows), dtype=np.int8), (rows, cols)), shape=(n_w, n_w))
    n_comp, labels = connected_components(adj, directed=False)
    comp_ids = labels[f_w[:, 0]]
    counts = np.bincount(comp_ids)
    main_comp = int(np.argmax(counts))
    valid_comps = counts >= max(8, int(counts[main_comp] * min_comp_ratio))
    keep_c = valid_comps[comp_ids]
    f_clean = f_filt[keep_c]
    removed_detached = int((~keep_c).sum())

    used_v, new_idx = np.unique(f_clean.reshape(-1), return_inverse=True)
    v_c = v[used_v]
    n_c = n[used_v]
    uv_c = uv[used_v]
    tan_c = tan4[used_v] if tan4 is not None else None
    f_c = new_idx.reshape(-1, 3).astype(np.uint32)
    return v_c, f_c, n_c, uv_c, tan_c, {
        "removed_white": removed_white,
        "removed_detached": removed_detached,
        "components": int(n_comp),
    }


def export_vob_bundle(
    npz_path: Path,
    staged_root: Path,
    *,
    visual: str,
    slug: str,
    height_m: float = 0.65,
    bury_frac: float = 0.04,
    min_y_m: float | None = None,
    two_sided: bool = True,
    clean_shards: bool = False,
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

    # Load PBR maps from explicit paths or NPZ fields (before optional shard cleanup so albedo is available)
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

    clean_info: dict[str, int] | None = None
    if clean_shards:
        v, f, n, uv, tan4, clean_info = clean_floating_shards(v, f, n, uv, tan4, alb=alb)

    # Normalize plant height & root/pivot placement into Gothic world units (meters -> OpenGothic glTF meters).
    # Center XZ around basal mass (bottom 35% of height) so upright stems anchor at (0, 0).
    y_min, y_max = float(v[:, 1].min()), float(v[:, 1].max())
    cur_h = max(y_max - y_min, 1e-4)
    scale = height_m / cur_h
    base_mask = v[:, 1] <= (y_min + 0.35 * cur_h)
    if int(base_mask.sum()) >= 16:
        cx = float(np.median(v[base_mask, 0]))
        cz = float(np.median(v[base_mask, 2]))
    else:
        cx = 0.5 * (float(v[:, 0].min()) + float(v[:, 0].max()))
        cz = 0.5 * (float(v[:, 2].min()) + float(v[:, 2].max()))
    target_min_y = float(min_y_m) if min_y_m is not None else (-height_m * bury_frac)
    v[:, 0] = (v[:, 0] - cx) * scale
    v[:, 2] = (v[:, 2] - cz) * scale
    v[:, 1] = (v[:, 1] - y_min) * scale + target_min_y

    mat_key = f"OWN_{slug.upper().replace('-', '_')}.TGA"
    glb_path = staged_root / "meshes" / slug / "model.glb"
    glb_info = write_glb_mesh(
        glb_path, v, f, n, uv, tangents=tan4, material_name=mat_key, mesh_name=visual, double_sided=two_sided
    )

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

    # OpenGothic resources_textures.cpp requires two_sided as a string ("flip" | "same" | "off"), never a boolean.
    mat_entry = {
        "albedo": f"{slug}/albedo.dds",
        "normal": f"{slug}/normal.dds",
        "orm": f"{slug}/orm.dds",
        "scale": 1.0,
        "antitile": "off",
        "antitile_cell": 1,
        "two_sided": "flip" if two_sided else "off",
    }
    mat_table_p = staged_root / "materials" / "materials.json"
    mat_table = json.loads(mat_table_p.read_text()) if mat_table_p.is_file() else {}
    mat_table[mat_key] = mat_entry
    mat_table_p.write_text(json.dumps(mat_table, indent=2) + "\n")

    mesh_table_p = staged_root / "meshes" / "meshes.json"
    mesh_table = json.loads(mesh_table_p.read_text()) if mesh_table_p.is_file() else {}
    mesh_table[visual] = {"glb": f"{slug}/model.glb"}
    mesh_table_p.write_text(json.dumps(mesh_table, indent=2) + "\n")

    res: dict[str, Any] = {
        "visual": visual,
        "slug": slug,
        "material_key": mat_key,
        "glb": glb_info,
        "staged_root": str(staged_root),
    }
    if clean_info is not None:
        res["clean_shards"] = clean_info
    return res


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="Export standalone flora vob (GLB + DDS + JSON indexes)")
    p.add_argument("--npz", type=Path, required=True)
    p.add_argument("--staged", type=Path, required=True)
    p.add_argument("--visual", required=True)
    p.add_argument("--slug", required=True)
    p.add_argument("--height-m", type=float, default=0.65)
    p.add_argument("--bury-frac", type=float, default=0.04)
    p.add_argument("--min-y-m", type=float, default=None, help="Explicit bottom Y pivot in meters (overrides --bury-frac)")
    p.add_argument("--clean-shards", action="store_true", help="Strip detached floating/white backdrop shards")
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
        min_y_m=args.min_y_m,
        clean_shards=args.clean_shards,
        albedo_path=args.albedo,
        normal_path=args.normal,
        orm_path=args.orm,
        write_dds_maps=not args.no_dds,
    )
    print(f"[export_vob] {info['visual']} -> {info['glb']['glb']} ({info['glb']['tris']} tris)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
