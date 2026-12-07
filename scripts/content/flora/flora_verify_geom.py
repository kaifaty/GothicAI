"""Layer 1 local CPU 3D-geometry, LOD-retention, UV-bake, and PBR-palette critic for flora assets.

Mirrors `character_tool/head/ict/ict_verify_geom.py`: runs in ~1-2 seconds on CPU with zero GPU usage
and catches structural and material defects before wasting a game bench run:
  - floating disconnected shards in mid-air (e.g. single-view TRELLIS.2 oat panicle collapse)
  - flat billboard / banana-leaf collapse (low 3D PCA thickness or planar normals)
  - floor contact-shadow slabs or floating ungrounded roots
  - LOD1 thin-stem / silhouette collapse (single-step GPU QEM regression)
  - Cycles ray-miss black specks or unstripped studio grey backdrop bleed
  - crushed dark forest-shade albedo, cartoon neon-green saturation, flat procedural textures, or flower harmony leak
"""
from __future__ import annotations

import struct
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

GFLM_MAGIC = b"GFLM"
SPECIES_NAMES = (
    "daisy",
    "buttercup",
    "clover",
    "cornflower",
    "poppy",
    "plantain",
    "yarrow",
    "panicle",
    "fern",
    "cattail",
)

# Default calibrated thresholds: metric -> (warn, fail, higher_is_worse)
# Calibrated against historical GothicAI flora iterations v1..v5 (see reports/content/2026-12-07-flora-pipeline/README.md)
DEFAULT_GEOM_THRESHOLDS: dict[str, tuple[float, float, bool]] = {
    "floating_air_island_frac": (0.08, 0.16, True),
    "thickness_3d_ratio": (0.14, 0.07, False),
    "normal_3d_spread": (0.06, 0.025, False),
    "root_gap_frac": (0.04, 0.09, True),
    "floor_slab_frac": (0.06, 0.14, True),
    "zero_area_tri_frac": (0.005, 0.02, True),
    "lod1_height_retention": (0.86, 0.72, False),
    "lod1_width_retention": (0.82, 0.65, False),
}

DEFAULT_PBR_THRESHOLDS: dict[str, tuple[float, float, bool]] = {
    "bake_black_miss_frac": (0.012, 0.04, True),
    "neutral_grey_bg_frac": (0.05, 0.14, True),
    "albedo_srgb_mean_low": (0.28, 0.21, False),
    "albedo_srgb_mean_high": (0.76, 0.86, True),
    "neon_green_frac": (0.18, 0.36, True),
    "albedo_micro_contrast": (0.030, 0.016, False),
    "normal_relief_rms": (0.075, 0.035, False),
    "orm_ao_mean_low": (0.48, 0.34, False),
    "orm_rough_std": (0.002, 0.0005, False),
    "flower_harmony_leak": (0.25, 0.45, True),
}


def status_of(val: float, warn: float, fail: float, *, higher_is_worse: bool = True) -> str:
    if higher_is_worse:
        if val >= fail:
            return "FAIL"
        if val >= warn:
            return "WARN"
        return "PASS"
    if val <= fail:
        return "FAIL"
    if val <= warn:
        return "WARN"
    return "PASS"


def _make_check(
    name: str,
    val: float,
    thresholds: dict[str, tuple[float, float, bool]],
    detail: str = "",
    *,
    threshold_key: str | None = None,
) -> dict[str, Any]:
    key = threshold_key or name
    warn, fail, hi_bad = thresholds[key]
    op = "<=" if hi_bad else ">="
    return {
        "name": name,
        "value": round(float(val), 4),
        "threshold": f"{op} {warn} (FAIL {'>' if hi_bad else '<'} {fail})",
        "status": status_of(float(val), warn=warn, fail=fail, higher_is_worse=hi_bad),
        "detail": detail,
    }


def load_gflm_species(bin_path: Path, species_idx: int) -> dict[str, Any]:
    """Read LOD0 and LOD1 geometry for one species (0..9) from a GFLM v1 meshes.bin pack."""
    data = bin_path.read_bytes()
    if len(data) < 32 or data[:4] != GFLM_MAGIC:
        raise ValueError(f"Not a GFLM v1 file: {bin_path}")
    version, n_species, n_lods, lod0_stride, lod1_stride, n_verts, n_idx = struct.unpack_from("<7I", data, 4)
    if version != 1:
        raise ValueError(f"Unsupported GFLM version {version}")
    if not (0 <= species_idx < n_species):
        raise ValueError(f"species_idx {species_idx} out of range 0..{n_species - 1}")

    v_off = 32
    v_bytes = n_verts * 64
    i_off = v_off + v_bytes
    verts = np.frombuffer(data, dtype=np.float32, count=n_verts * 16, offset=v_off).reshape(n_verts, 16)
    indices = np.frombuffer(data, dtype=np.uint32, count=n_idx, offset=i_off)

    def _slice_lod(base: int, stride: int) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
        raw_i = indices[base : base + stride].reshape(-1, 3)
        # Unused trailing slots in meshes.bin are padded with 0xFFFFFFFF (or identical degenerate vertices)
        valid = (raw_i[:, 0] < n_verts) & (raw_i[:, 1] < n_verts) & (raw_i[:, 2] < n_verts) & ~(
            (raw_i[:, 0] == raw_i[:, 1]) & (raw_i[:, 1] == raw_i[:, 2])
        )
        tri_i = raw_i[valid]
        if len(tri_i) == 0:
            return np.zeros((0, 3), np.float32), np.zeros((0, 3), np.uint32), np.zeros((0, 3), np.float32), np.zeros((0, 2), np.float32)
        uniq, inv = np.unique(tri_i.ravel(), return_inverse=True)
        local_f = inv.reshape(-1, 3).astype(np.uint32)
        sub = verts[uniq]
        pos = sub[:, 0:3].copy()
        nrm = sub[:, 4:7].copy()
        uv = sub[:, 12:14].copy()
        return pos, local_f, nrm, uv

    lod0_base = species_idx * lod0_stride
    lod1_base = n_species * lod0_stride + species_idx * lod1_stride
    v0, f0, n0, uv0 = _slice_lod(lod0_base, lod0_stride)
    v1, f1, n1, uv1 = _slice_lod(lod1_base, lod1_stride) if n_lods >= 2 else (
        np.zeros((0, 3), np.float32), np.zeros((0, 3), np.uint32), np.zeros((0, 3), np.float32), np.zeros((0, 2), np.float32)
    )
    return {
        "lod0": {"v": v0, "f": f0, "n": n0, "uv": uv0},
        "lod1": {"v": v1, "f": f1, "n": n1, "uv": uv1},
        "header": {"n_species": n_species, "n_lods": n_lods, "lod0_stride": lod0_stride, "lod1_stride": lod1_stride},
    }


def load_glb_mesh(glb_path: Path) -> tuple[np.ndarray, np.ndarray, np.ndarray | None]:
    """Read merged triangle mesh (positions Y-up, faces, optional UV0) from a binary glTF (.glb) without Blender."""
    import json

    raw = glb_path.read_bytes()
    if len(raw) < 20 or raw[:4] != b"glTF":
        raise ValueError(f"Not a valid GLB file: {glb_path}")
    j_len, j_type = struct.unpack_from("<II", raw, 12)
    if j_type != 0x4E4F534A:
        raise ValueError(f"Missing JSON chunk in {glb_path}")
    gltf = json.loads(raw[20 : 20 + j_len].decode("utf-8"))
    b_off = 20 + j_len
    bin_blob = b""
    if b_off + 8 <= len(raw):
        b_len, b_type = struct.unpack_from("<II", raw, b_off)
        if b_type == 0x004E4942:
            bin_blob = raw[b_off + 8 : b_off + 8 + b_len]

    comp_dtypes = {
        5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32,
    }
    type_counts = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}

    def _read_accessor(acc_idx: int) -> np.ndarray:
        acc = gltf["accessors"][acc_idx]
        bv = gltf["bufferViews"][acc["bufferView"]]
        dtype = comp_dtypes[acc["componentType"]]
        nc = type_counts[acc["type"]]
        stride = bv.get("byteStride") or (np.dtype(dtype).itemsize * nc)
        start = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
        count = acc["count"]
        if stride == np.dtype(dtype).itemsize * nc:
            arr = np.frombuffer(bin_blob, dtype=dtype, count=count * nc, offset=start)
            return arr.reshape(count, nc) if nc > 1 else arr.copy()
        out = np.empty((count, nc), dtype=dtype)
        es = np.dtype(dtype).itemsize * nc
        for i in range(count):
            o = start + i * stride
            out[i] = np.frombuffer(bin_blob, dtype=dtype, count=nc, offset=o)
        return out if nc > 1 else out[:, 0]

    all_v, all_f, all_uv = [], [], []
    v_base = 0
    for mesh in gltf.get("meshes", []):
        for prim in mesh.get("primitives", []):
            attrs = prim.get("attributes", {})
            if "POSITION" not in attrs:
                continue
            pos = _read_accessor(attrs["POSITION"]).astype(np.float32)
            if "indices" in prim:
                idx = _read_accessor(prim["indices"]).astype(np.uint32).reshape(-1, 3)
            else:
                idx = np.arange(len(pos), dtype=np.uint32).reshape(-1, 3)
            all_v.append(pos)
            all_f.append(idx + v_base)
            if "TEXCOORD_0" in attrs:
                all_uv.append(_read_accessor(attrs["TEXCOORD_0"]).astype(np.float32))
            else:
                all_uv.append(np.zeros((len(pos), 2), dtype=np.float32))
            v_base += len(pos)
    if not all_v:
        return np.zeros((0, 3), np.float32), np.zeros((0, 3), np.uint32), None
    return np.vstack(all_v), np.vstack(all_f), np.vstack(all_uv)


def _connected_component_ids(v: np.ndarray, f: np.ndarray, weld_radius: float) -> np.ndarray:
    """Group mesh vertices into spatially connected components (triangle edges + proximity weld)."""
    n = len(v)
    parent = np.arange(n, dtype=np.int32)

    def find(x: int) -> int:
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    def union(a: int, b: int) -> None:
        ra, rb = find(a), find(b)
        if ra != rb:
            if ra < rb:
                parent[rb] = ra
            else:
                parent[ra] = rb

    for a, b, c in f:
        ai, bi, ci = int(a), int(b), int(c)
        union(ai, bi)
        union(bi, ci)

    if weld_radius > 0.0 and n > 1:
        # Spatial welding merges physically touching sub-parts (e.g. fern pinna seated on rachis)
        # while keeping truly air-gapped floating shards isolated.
        tree = cKDTree(v)
        pairs = tree.query_pairs(r=weld_radius, output_type="ndarray")
        for a, b in pairs:
            union(int(a), int(b))

    roots = np.array([find(i) for i in range(n)], dtype=np.int32)
    _, comp_ids = np.unique(roots, return_inverse=True)
    return comp_ids


def check_mesh_geometry(
    v: np.ndarray,
    f: np.ndarray,
    *,
    v_lod1: np.ndarray | None = None,
    f_lod1: np.ndarray | None = None,
    thresholds: dict[str, tuple[float, float, bool]] = DEFAULT_GEOM_THRESHOLDS,
    weld_frac: float = 0.020,
) -> tuple[list[dict[str, Any]], dict[str, Any]]:
    """Run Layer-1 CPU 3D geometry, topology, grounding, and LOD1 retention checks."""
    checks: list[dict[str, Any]] = []
    if len(v) == 0 or len(f) == 0:
        return [
            {"name": "mesh_non_empty", "value": 0, "threshold": "> 0 tris", "status": "FAIL", "detail": "empty mesh"}
        ], {"tri_count": 0, "vert_count": 0}

    v = np.asarray(v, dtype=np.float64)
    f = np.asarray(f, dtype=np.int64)
    v0, v1, v2 = v[f[:, 0]], v[f[:, 1]], v[f[:, 2]]
    cross = np.cross(v1 - v0, v2 - v0)
    dbl_area = np.linalg.norm(cross, axis=-1)
    areas = 0.5 * dbl_area
    total_area = float(areas.sum())
    zero_area_frac = float((areas < 1e-10).mean())

    bmin = v.min(axis=0)
    bmax = v.max(axis=0)
    ext = np.maximum(bmax - bmin, 1e-6)
    height = float(ext[1])
    width_xz = float(max(ext[0], ext[2]))
    diag = float(np.linalg.norm(ext))

    # 1. Floating mid-air islands (catches TRELLIS.2 broken oat/panicle floating shards)
    comp_v = _connected_component_ids(v, f, weld_radius=diag * weld_frac)
    comp_f = comp_v[f[:, 0]]
    n_comp = int(comp_v.max()) + 1
    floating_area = 0.0
    n_floating_comp = 0
    ground_cut = float(bmin[1]) + 0.14 * height
    for cid in range(n_comp):
        vm = comp_v == cid
        if not vm.any():
            continue
        c_min_y = float(v[vm, 1].min())
        if c_min_y > ground_cut:
            fm = comp_f == cid
            floating_area += float(areas[fm].sum())
            n_floating_comp += 1
    floating_frac = floating_area / max(total_area, 1e-9)
    checks.append(_make_check(
        "floating_air_island_frac",
        floating_frac,
        thresholds,
        detail=f"{n_floating_comp}/{n_comp} components above y>{ground_cut:.3f}m",
    ))

    # 2. 3D thickness ratio via PCA eigenvalues (catches flat 2D billboard cards & squashed leaves)
    vc = v - v.mean(axis=0, keepdims=True)
    eigvals = np.sort(np.linalg.eigvalsh((vc.T @ vc) / max(len(v), 1)))
    eigvals = np.maximum(eigvals, 0.0)
    thickness_3d = float(np.sqrt(eigvals[0] / max(eigvals[1], 1e-10)))
    checks.append(_make_check(
        "thickness_3d_ratio",
        thickness_3d,
        thresholds,
        detail=f"PCA std ratio sqrt(l0/l1); bbox={ext[0]:.2f}x{ext[1]:.2f}x{ext[2]:.2f}m",
    ))

    # 3. 3D face normal spread (area-weighted covariance min eigenvalue; catches planar sheets)
    valid_n = dbl_area > 1e-10
    if valid_n.any():
        fn = cross[valid_n] / dbl_area[valid_n, None]
        w_n = areas[valid_n] / max(float(areas[valid_n].sum()), 1e-9)
        ncov = (fn * w_n[:, None]).T @ fn
        n_eigs = np.sort(np.maximum(np.linalg.eigvalsh(ncov), 0.0))
        normal_spread = float(n_eigs[0])
    else:
        normal_spread = 0.0
    checks.append(_make_check(
        "normal_3d_spread",
        normal_spread,
        thresholds,
        detail="area-weighted min eigenvalue of face-normal scatter (0=planar, 0.33=isotropic)",
    ))

    # 4. Root grounding gap (catches floating plants not seated at y <= 0)
    root_gap_frac = max(0.0, float(bmin[1])) / max(height, 1e-4)
    checks.append(_make_check(
        "root_gap_frac",
        root_gap_frac,
        thresholds,
        detail=f"min_y={bmin[1]:.4f}m (height={height:.3f}m)",
    ))

    # 5. Contact-shadow floor slab at bottom (catches plantain beige contact-shadow disc)
    if valid_n.any():
        tri_min_y = np.minimum(np.minimum(v0[:, 1], v1[:, 1]), v2[:, 1])
        tri_max_y = np.maximum(np.maximum(v0[:, 1], v1[:, 1]), v2[:, 1])
        fn_all = np.zeros_like(cross)
        fn_all[valid_n] = cross[valid_n] / dbl_area[valid_n, None]
        is_slab = (tri_max_y < bmin[1] + 0.045 * height) & (np.abs(fn_all[:, 1]) > 0.88) & (tri_min_y <= bmin[1] + 0.02 * height)
        floor_slab_frac = float(areas[is_slab].sum()) / max(total_area, 1e-9)
    else:
        floor_slab_frac = 0.0
    checks.append(_make_check(
        "floor_slab_frac",
        floor_slab_frac,
        thresholds,
        detail="horizontal flat geometry fraction within bottom 4.5% of height",
    ))

    # 6. Degenerate zero-area triangles
    checks.append(_make_check(
        "zero_area_tri_frac",
        zero_area_frac,
        thresholds,
        detail=f"{int((areas < 1e-10).sum())}/{len(f)} degenerate tris",
    ))

    summary: dict[str, Any] = {
        "vert_count": int(len(v)),
        "tri_count": int(len(f)),
        "bbox_m": [round(float(x), 4) for x in ext],
        "min_y_m": round(float(bmin[1]), 4),
        "components_total": n_comp,
        "components_floating": n_floating_comp,
    }

    # 7. LOD1 silhouette retention (catches GPU QEM stem/cattail collapse)
    if v_lod1 is not None and f_lod1 is not None and len(v_lod1) > 0 and len(f_lod1) > 0:
        vl1 = np.asarray(v_lod1, dtype=np.float64)
        ext1 = np.maximum(vl1.max(axis=0) - vl1.min(axis=0), 1e-6)
        h_ret = float(ext1[1]) / max(height, 1e-4)
        w_ret = float(max(ext1[0], ext1[2])) / max(width_xz, 1e-4)
        checks.append(_make_check(
            "lod1_height_retention",
            min(h_ret, 1.0 / max(h_ret, 1e-4)),
            thresholds,
            detail=f"LOD1 height {ext1[1]:.3f}m vs LOD0 {height:.3f}m ({len(f_lod1)} tris)",
        ))
        checks.append(_make_check(
            "lod1_width_retention",
            min(w_ret, 1.0 / max(w_ret, 1e-4)),
            thresholds,
            detail=f"LOD1 width {max(ext1[0], ext1[2]):.3f}m vs LOD0 {width_xz:.3f}m",
        ))
        summary["lod1_tri_count"] = int(len(f_lod1))
        summary["lod1_vert_count"] = int(len(vl1))

    return checks, summary


def _box_blur_2d(img: np.ndarray, radius: int = 4) -> np.ndarray:
    out = img.astype(np.float32, copy=True)
    k = 2 * radius + 1
    acc = np.zeros_like(out)
    for d in range(-radius, radius + 1):
        acc += np.roll(out, d, axis=1)
    out = acc / k
    acc = np.zeros_like(out)
    for d in range(-radius, radius + 1):
        acc += np.roll(out, d, axis=0)
    return acc / k


def _rasterize_uv_mask(uv: np.ndarray, f: np.ndarray, h: int, w: int) -> np.ndarray:
    """Fast approximate UV coverage mask from triangle vertices and centroids (zero external rasterizer)."""
    mask = np.zeros((h, w), dtype=bool)
    if len(uv) == 0 or len(f) == 0:
        return mask
    u = np.clip(uv[:, 0], 0.0, 0.999999)
    v_coord = np.clip(1.0 - uv[:, 1], 0.0, 0.999999)
    tri_u = u[f]
    tri_v = v_coord[f]
    # Sample vertices + edge midpoints + centroid (7 samples per triangle)
    weights = (
        (1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0),
        (0.5, 0.5, 0.0), (0.0, 0.5, 0.5), (0.5, 0.0, 0.5),
        (1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0),
    )
    for wa, wb, wc in weights:
        su = np.clip(((tri_u[:, 0] * wa + tri_u[:, 1] * wb + tri_u[:, 2] * wc) * w).astype(np.int32), 0, w - 1)
        sv = np.clip(((tri_v[:, 0] * wa + tri_v[:, 1] * wb + tri_v[:, 2] * wc) * h).astype(np.int32), 0, h - 1)
        mask[sv, su] = True
    return mask


def check_pbr_textures(
    albedo_rgb: np.ndarray,
    normal_rgb: np.ndarray | None = None,
    orm_rgba: np.ndarray | None = None,
    *,
    uv: np.ndarray | None = None,
    faces: np.ndarray | None = None,
    is_flower: bool = False,
    thresholds: dict[str, tuple[float, float, bool]] = DEFAULT_PBR_THRESHOLDS,
) -> tuple[list[dict[str, Any]], dict[str, Any]]:
    """Run Layer-1 CPU PBR texture checks (black misses, studio grey bleed, shade crush, neon green, micro-contrast)."""
    alb = np.asarray(albedo_rgb, dtype=np.float32)
    if alb.max() > 1.5:
        alb = alb / 255.0
    alb = np.clip(alb[..., :3], 0.0, 1.0)
    h, w = alb.shape[:2]

    if uv is not None and faces is not None and len(uv) > 0 and len(faces) > 0:
        cov = _rasterize_uv_mask(uv, faces, h, w)
        if int(cov.sum()) < 64:
            cov = np.ones((h, w), dtype=bool)
    else:
        cov = np.ones((h, w), dtype=bool)

    pix = alb[cov]
    luma_map = 0.25 * alb[..., 0] + 0.60 * alb[..., 1] + 0.15 * alb[..., 2]
    luma_cov = luma_map[cov]
    max_c = pix.max(axis=-1)
    min_c = pix.min(axis=-1)
    sat = (max_c - min_c) / np.maximum(max_c, 1e-4)

    checks: list[dict[str, Any]] = []

    # 1. Black ray-miss specks (catches Cycles Selected-to-Active misses)
    black_miss = float((max_c < 0.015).mean())
    checks.append(_make_check(
        "bake_black_miss_frac",
        black_miss,
        thresholds,
        detail="fraction of UV-covered texels with max(RGB) < 0.015",
    ))

    # 2. Unstripped neutral studio grey backdrop (#555555..#666666)
    grad_x = np.abs(np.roll(luma_map, -1, axis=1) - luma_map)
    grad_y = np.abs(np.roll(luma_map, -1, axis=0) - luma_map)
    flat_grad = (grad_x + grad_y)[cov]
    is_grey_bg = (sat < 0.045) & (luma_cov > 0.25) & (luma_cov < 0.44) & (flat_grad < 0.018)
    grey_frac = float(is_grey_bg.mean())
    checks.append(_make_check(
        "neutral_grey_bg_frac",
        grey_frac,
        thresholds,
        detail="flat neutral grey backdrop pixels leaking onto UV surface",
    ))

    # 3. Unlit PBR albedo luminance calibration (catches dark forest-shade crush like v4 fern)
    mean_luma = float(luma_cov.mean())
    checks.append(_make_check(
        "albedo_srgb_mean_low",
        mean_luma,
        thresholds,
        detail=f"mean sRGB luma={mean_luma:.3f} (unlit PBR foliage target ~0.35-0.58)",
    ))
    checks.append(_make_check(
        "albedo_srgb_mean_high",
        mean_luma,
        thresholds,
        detail=f"mean sRGB luma={mean_luma:.3f}",
    ))

    # 4. Cartoon neon-green saturation (catches unnatural radioactive green, allows natural lush meadow leaves)
    is_neon = (pix[:, 1] > pix[:, 0] * 1.62) & (pix[:, 1] > 0.52) & (sat > 0.72)
    neon_frac = float(is_neon.mean())
    checks.append(_make_check(
        "neon_green_frac",
        neon_frac,
        thresholds,
        detail="over-saturated neon-green foliage pixels (G > 1.62*R, G > 0.52, sat > 0.72)",
    ))

    # 5. Micro-contrast (catches smooth plastic procedural sin() textures vs real veined photo scans!)
    blur = _box_blur_2d(luma_map, radius=4)
    hp = np.abs(luma_map - blur)[cov]
    micro_contrast = float(hp.mean() / max(mean_luma, 0.05))
    checks.append(_make_check(
        "albedo_micro_contrast",
        micro_contrast,
        thresholds,
        detail="normalized high-frequency vein/mottle contrast (low = plastic/smooth)",
    ))

    summary: dict[str, Any] = {
        "albedo_mean_srgb": [round(float(pix[:, i].mean()), 3) for i in range(3)],
        "albedo_luma_mean": round(mean_luma, 4),
        "micro_contrast": round(micro_contrast, 4),
        "uv_samples": int(cov.sum()),
    }

    # 6. Normal map relief RMS
    if normal_rgb is not None:
        nrm = np.asarray(normal_rgb, dtype=np.float32)
        if nrm.max() > 1.5:
            nrm = nrm / 255.0
        nxy = nrm[..., :2][cov] * 2.0 - 1.0
        n_rms = float(np.sqrt(np.mean(nxy[:, 0] ** 2 + nxy[:, 1] ** 2)))
        checks.append(_make_check(
            "normal_relief_rms",
            n_rms,
            thresholds,
            detail="tangent-space XY relief RMS (0 = flat dummy normal map)",
        ))
        summary["normal_relief_rms"] = round(n_rms, 4)

    # 7. ORM checks (AO crush, roughness variation, flower harmony leak)
    if orm_rgba is not None:
        orm = np.asarray(orm_rgba, dtype=np.float32)
        if orm.max() > 1.5:
            orm = orm / 255.0
        ao_cov = orm[..., 0][cov]
        rough_cov = orm[..., 1][cov]
        checks.append(_make_check(
            "orm_ao_mean_low",
            float(ao_cov.mean()),
            thresholds,
            detail=f"mean baked AO={ao_cov.mean():.3f}",
        ))
        checks.append(_make_check(
            "orm_rough_std",
            float(rough_cov.std()),
            thresholds,
            detail=f"roughness mean={rough_cov.mean():.3f}, std={rough_cov.std():.3f}",
        ))
        summary["orm_ao_mean"] = round(float(ao_cov.mean()), 4)
        summary["orm_rough_mean"] = round(float(rough_cov.mean()), 4)

        if is_flower and orm.shape[-1] >= 4:
            # Vivid non-green petals (white, red, blue, yellow blossoms) should not have high green harmony
            harm_cov = orm[..., 3][cov]
            is_blossom = ((pix[:, 0] > pix[:, 1] * 1.15) | (pix[:, 2] > pix[:, 1] * 1.12) | ((sat < 0.22) & (luma_cov > 0.65)))
            if int(is_blossom.sum()) >= 32:
                leak = float((harm_cov[is_blossom] > 0.45).mean())
                checks.append(_make_check(
                    "flower_harmony_leak",
                    leak,
                    thresholds,
                    detail="fraction of vivid flower petal texels leaking green ground harmony",
                ))

    return checks, summary


def diagnose_defects(checks: list[dict[str, Any]]) -> list[dict[str, str]]:
    """Map failing/warning critic metrics to concrete route & fix actions."""
    by_name = {c["name"]: c for c in checks}
    advice: list[dict[str, str]] = []

    def _bad(key: str) -> bool:
        return key in by_name and by_name[key]["status"] in ("WARN", "FAIL")

    if _bad("floating_air_island_frac"):
        advice.append({
            "code": "SWITCH_TO_LACY_ROUTE",
            "severity": by_name["floating_air_island_frac"]["status"],
            "action": "Floating mid-air shards detected (typical of single-view TRELLIS.2 on lacy spikelets/fronds). Switch species to route='lacy_photo' or clean reference silhouette.",
        })
    if _bad("thickness_3d_ratio") or _bad("normal_3d_spread"):
        advice.append({
            "code": "FLAT_GEOMETRY_COLLAPSE",
            "severity": "FAIL" if any(by_name.get(k, {}).get("status") == "FAIL" for k in ("thickness_3d_ratio", "normal_3d_spread")) else "WARN",
            "action": "Mesh is too flat/planar (billboard or merged banana-leaf sheet). Use a 3/4-view botanical reference or procedural 3D rosette/frond route.",
        })
    if _bad("floor_slab_frac"):
        advice.append({
            "code": "RECUTOUT_REF_SHADOW",
            "severity": by_name["floor_slab_frac"]["status"],
            "action": "Contact shadow at plant base turned into a solid 3D floor slab. Re-run cutout_ref.py with --strip-shadow before 3D generation.",
        })
    if _bad("root_gap_frac"):
        advice.append({
            "code": "FIX_ROOT_GROUNDING",
            "severity": by_name["root_gap_frac"]["status"],
            "action": "Plant base floats above y=0. Increase bury_frac in flora.json so roots seat cleanly into terrain.",
        })
    if _bad("lod1_height_retention") or _bad("lod1_width_retention"):
        advice.append({
            "code": "USE_TWO_STAGE_QEM",
            "severity": "FAIL",
            "action": "LOD1 lost silhouette height/width (parallel GPU QEM stem collapse). Run 2-stage simplification: CuMesh 40k -> Blender sequential QEM.",
        })
    if _bad("bake_black_miss_frac"):
        advice.append({
            "code": "REBAKE_ZERO_MISS_BVH",
            "severity": by_name["bake_black_miss_frac"]["status"],
            "action": "Black bake misses on thin petals/leaves. Use GPU cuBVH.unsigned_distance() baking instead of raycast Selected-to-Active.",
        })
    if _bad("neutral_grey_bg_frac"):
        advice.append({
            "code": "CLEAN_SCAN_MASK",
            "severity": by_name["neutral_grey_bg_frac"]["status"],
            "action": "Neutral studio grey backdrop leaked into UV texture. Tighten foreground mask dilation and largest-component extraction.",
        })
    if _bad("albedo_srgb_mean_low") or _bad("orm_ao_mean_low"):
        advice.append({
            "code": "CALIBRATE_UNLIT_ALBEDO",
            "severity": "FAIL" if by_name.get("albedo_srgb_mean_low", {}).get("status") == "FAIL" else "WARN",
            "action": "Unlit albedo/AO is too dark and will crush to black in forest shade. Lift mid-leaf albedo toward ~0.45 sRGB and raise ao_floor >= 0.55.",
        })
    if _bad("neon_green_frac"):
        advice.append({
            "code": "DESATURATE_GOTHIC_PALETTE",
            "severity": by_name["neon_green_frac"]["status"],
            "action": "Cartoon neon-green foliage detected. Shift toward weathered Khorinis olive-moss (G/R ~ 1.38, B/G ~ 0.44) and lower green harmony on shaded woodland species.",
        })
    if _bad("albedo_micro_contrast") or _bad("normal_relief_rms"):
        advice.append({
            "code": "UPGRADE_TO_PHOTO_SCANS",
            "severity": "WARN",
            "action": "Texture lacks organic micro-veins/weathering (reads plastic/procedural). Replace procedural fill with studio macro photo-scans + multi-scale Sobel normals.",
        })
    if _bad("flower_harmony_leak"):
        advice.append({
            "code": "MASK_PETAL_HARMONY",
            "severity": by_name["flower_harmony_leak"]["status"],
            "action": "Green ground-harmony mask leaks onto vivid flower petals. Keep orm.a <= 0.15 on non-green blossoms.",
        })
    return advice


def overall_verdict(checks: list[dict[str, Any]]) -> str:
    if any(c["status"] == "FAIL" for c in checks):
        return "FAIL"
    if any(c["status"] == "WARN" for c in checks):
        return "WARN"
    return "PASS"


def load_image_array(path: Path, mode: str = "RGB") -> np.ndarray:
    with Image.open(path) as im:
        return np.asarray(im.convert(mode), dtype=np.float32) / 255.0
