"""Anatomically zoned 4K realistic body skin PBR texture synthesizer for NVIDIA SOMA-X bodies.

Transforms raw Tripo 3.5 / Cycles baked skin maps into AAA skin maps matching hero-head-v2 and
driving OpenGothic's multi-scatter dermal AO + per-pixel ORM.b skin biology shader:

1. **3D-to-UV anatomical zone map** derived directly from SOMA-X 110-joint skin weights & 3D coordinates
   (neck, nape, clavicles/chest, shoulders, forearms, elbows/knees, dorsal hands/knuckles, thin fingers).
   Works on any SOMA-X UV layout (clothed or naked) with UV-gutter dilation for clean mipmaps.
2. **Exact head-rim seam matching** sampling the actual `--soma-neck` rim UVs of `head.glb` on
   `head/skin.dds` and `head/skin_orm.dds` (falling back to the bare neck UV band `v=0.75..0.86`)
   so neck albedo and roughness match `hero-head-v2` without the legacy `v>0.86` yellow V8 bias.
3. **Baked-shadow de-lighting** of Tripo `skin_albedo.png` in linear RGB, lifting harsh painted
   crease shadows while preserving genuine muscle tone and warm/cool chromophores.
4. **4K biological albedo synthesis** (multi-scale melanin & hemoglobin mottling, warm flush on
   clavicles/knuckles/elbows, subtle cool venous undertone on forearms/hands, concave pore darkening,
   subtle weathered freckles and fine masculine forearm hair).
5. **4K anatomically zoned micro-relief normal (`body_normal.dds`) + Langer-line/pore tile
   (`skin_detail_normal.dds`)** via Reoriented Normal Mapping (RNM), bringing median `|xy|` from flat
   ~0.020 up to ~0.060–0.075 to match `head/skin_normal.dds`.
6. **4K zoned ORM (`body_orm.dds`)**:
   - `R`: softened baked AO × concave pore/crease cavity AO (feeds chromatic `skinMultiScatterAo`).
   - `G`: head-rim anchored roughness (`~0.667` neck, `~0.80` nape, `~0.59` clavicles/shoulders,
     `~0.71` forearms, `~0.76` hands/elbows) + pore specular breakup + Toksvig AA.
   - `B`: per-pixel skin biology/thickness (`0.50` standard thick body skin, `0.88–0.96` thin
     translucent fingers/webs, `0.28–0.36` dry calloused knuckles/elbows, `0.15` subtle arm hair).
"""
from __future__ import annotations

import json
import struct
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import distance_transform_edt, gaussian_filter


def _to_lin(c: np.ndarray) -> np.ndarray:
    c = np.clip(np.asarray(c, dtype=np.float32), 0.0, 1.0)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4).astype(np.float32)


def _to_srgb(c: np.ndarray) -> np.ndarray:
    c = np.clip(np.asarray(c, dtype=np.float32), 0.0, 1.0)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * np.power(np.maximum(c, 1e-8), 1.0 / 2.4) - 0.055).astype(np.float32)


def _rnm_blend(base_n: np.ndarray, detail_n: np.ndarray, strength: float = 1.0) -> np.ndarray:
    """Reoriented Normal Mapping (Barré-Brisebois & Hill 2012) in Vulkan tangent space (-Y)."""
    t = base_n.astype(np.float32).copy()
    u = detail_n.astype(np.float32).copy()
    if strength != 1.0:
        u[..., :2] *= strength
        u[..., 2] = np.sqrt(np.maximum(0.04, 1.0 - np.sum(u[..., :2] ** 2, axis=-1)))
    t[..., 2] += 1.0
    u[..., 0] = -u[..., 0]
    u[..., 1] = -u[..., 1]
    dot = np.sum(t * u, axis=-1, keepdims=True)
    r = t * (dot / np.maximum(t[..., 2:3], 1e-4)) - u
    r /= np.maximum(np.linalg.norm(r, axis=-1, keepdims=True), 1e-6)
    return r.astype(np.float32)


def _toksvig_roughness(normal_xyz: np.ndarray, base_rough: np.ndarray, sigma: float = 1.1) -> np.ndarray:
    """Fold sub-texel normal variance into perceptual roughness (Toksvig 2005)."""
    nx = gaussian_filter(normal_xyz[..., 0].astype(np.float32), sigma=sigma, mode="nearest")
    ny = gaussian_filter(normal_xyz[..., 1].astype(np.float32), sigma=sigma, mode="nearest")
    nz = gaussian_filter(normal_xyz[..., 2].astype(np.float32), sigma=sigma, mode="nearest")
    r_len = np.clip(np.sqrt(nx * nx + ny * ny + nz * nz), 1e-3, 1.0)
    var = np.maximum(0.0, (1.0 - r_len) / r_len)
    alpha2 = np.square(np.square(np.clip(base_rough, 0.08, 0.98)))
    alpha2_aa = np.clip(alpha2 + 0.5 * var, 0.0004, 0.96)
    return np.clip(np.power(alpha2_aa, 0.25), 0.12, 0.97).astype(np.float32)


def _upsample_field(grid: np.ndarray, target_hw: tuple[int, int]) -> np.ndarray:
    """Fast bilinear upsample via PIL (avoids slow scipy spline on 4096x4096 float32 arrays)."""
    th, tw = target_hw
    if grid.shape == (th, tw):
        return grid.astype(np.float32, copy=False)
    im = Image.fromarray(grid.astype(np.float32), mode="F").resize((tw, th), Image.Resampling.BILINEAR)
    return np.asarray(im, dtype=np.float32)


def _smoothstep(x: np.ndarray, a: float, b: float) -> np.ndarray:
    denom = b - a
    if abs(denom) < 1e-6:
        return np.zeros_like(x, dtype=np.float32)
    u = np.clip((x - a) / denom, 0.0, 1.0)
    return (u * u * (3.0 - 2.0 * u)).astype(np.float32)


def _tileable_fbm(shape: tuple[int, int], octaves: tuple[tuple[int, float], ...], seed: int) -> np.ndarray:
    """Fast deterministic multi-scale value noise upsampled to `shape`, zero-mean unit-std."""
    rng = np.random.default_rng(seed)
    h, w = shape
    acc = np.zeros((h, w), dtype=np.float32)
    wsum = 0.0
    for grid_n, amp in octaves:
        coarse = rng.standard_normal((grid_n, grid_n)).astype(np.float32)
        coarse = gaussian_filter(coarse, sigma=0.75, mode="wrap")
        up = _upsample_field(coarse, (h, w))
        acc += up * amp
        wsum += amp
    acc /= max(wsum, 1e-6)
    acc -= float(acc.mean())
    acc /= max(float(acc.std()), 1e-5)
    return acc


def _concave_pore_tile(size: int = 512, seed: int = 4201) -> tuple[np.ndarray, np.ndarray]:
    """Generate seamless concave cellular pores + directional diamond Langer lines (`height`, `cavity_ao`).

    Returns:
        height: float32 `(size, size)` in roughly `[-1.0, +0.4]` (negative inside pore pits & creases).
        cavity: float32 `(size, size)` in `[0.0, 1.0]` (`1.0` inside pores/creases, `0.0` on ridges).
    """
    rng = np.random.default_rng(seed)

    # 1. Concave pore pits via periodic Voronoi-like cellular distance (jittered grid of pore nuclei)
    def cellular_pits(cells: int, pit_radius: float, seed_off: int) -> np.ndarray:
        r = np.random.default_rng(seed + seed_off)
        jx = r.uniform(0.18, 0.82, (cells, cells)).astype(np.float32)
        jy = r.uniform(0.18, 0.82, (cells, cells)).astype(np.float32)
        yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) * (cells / size)
        ix = np.floor(xx).astype(np.int32)
        iy = np.floor(yy).astype(np.int32)
        fx = xx - ix
        fy = yy - iy
        min_d2 = np.full((size, size), 10.0, dtype=np.float32)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                nx = (ix + dx) % cells
                ny = (iy + dy) % cells
                ddx = (dx + jx[ny, nx]) - fx
                ddy = (dy + jy[ny, nx]) - fy
                d2 = ddx * ddx + ddy * ddy
                min_d2 = np.minimum(min_d2, d2)
        d = np.sqrt(min_d2)
        # Concave Gaussian dimple at each pore center (negative height!)
        pit = np.exp(-np.square(d / pit_radius))
        return pit.astype(np.float32)

    pores_fine = cellular_pits(56, 0.24, 1)
    pores_med = cellular_pits(28, 0.22, 2)

    # 2. Directional diamond Langer skin lines (criss-crossing micro-creases at ~±32 deg)
    y, x = np.mgrid[0:size, 0:size].astype(np.float32) / size
    tau = 2.0 * np.pi
    warp_x = gaussian_filter(rng.standard_normal((size, size)).astype(np.float32), sigma=12.0, mode="wrap")
    warp_y = gaussian_filter(rng.standard_normal((size, size)).astype(np.float32), sigma=12.0, mode="wrap")
    warp_x /= max(float(warp_x.std()), 1e-5)
    warp_y /= max(float(warp_y.std()), 1e-5)
    wx = x + 0.012 * warp_x
    wy = y + 0.012 * warp_y

    # Two intersecting diagonal skin-tension crease sets (sharpened valleys via |sin|^0.55)
    u1 = 22.0 * wx + 13.0 * wy
    u2 = 22.0 * wx - 13.0 * wy
    langer1 = 1.0 - np.power(np.abs(np.sin(tau * u1)), 0.55)
    langer2 = 1.0 - np.power(np.abs(np.sin(tau * u2)), 0.55)
    # Secondary broader tension lines (more horizontal along neck/arms)
    u3 = 11.0 * wy + 3.0 * wx + 0.18 * warp_x
    langer3 = 1.0 - np.power(np.abs(np.sin(tau * u3)), 0.65)
    creases = np.clip(0.45 * langer1 + 0.40 * langer2 + 0.35 * langer3, 0.0, 1.0)

    # 3. Subtle fine epidermal bumpiness between pores
    micro = gaussian_filter(rng.standard_normal((size, size)).astype(np.float32), sigma=1.4, mode="wrap")
    micro /= max(float(micro.std()), 1e-5)

    # Combined concave heightfield: flat/gently convex skin plateau with sharp concave pores & micro-creases
    height = -0.58 * pores_fine - 0.32 * pores_med - 0.36 * creases + 0.10 * micro
    cavity = np.clip(0.55 * pores_fine + 0.30 * pores_med + 0.42 * creases, 0.0, 1.0)
    return height.astype(np.float32), cavity.astype(np.float32)


def make_detail_normal_skin(size: int = 512) -> np.ndarray:
    """Seamless tileable concave-pore + diamond Langer-line detail normal map (Vulkan -Y)."""
    h, _ = _concave_pore_tile(size=size, seed=4201)
    gx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.85
    gy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.85
    n = np.stack([-gx, gy, np.ones_like(h)], axis=-1)
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
    return n.astype(np.float32)


def _read_glb_skin_rim_uvs(head_glb_path: Path) -> np.ndarray | None:
    """Extract TEXCOORD_0 of the open lower neck rim vertices from an exported ICT `head.glb`."""
    try:
        raw = head_glb_path.read_bytes()
        if len(raw) < 28 or raw[:4] != b"glTF":
            return None
        json_len = struct.unpack_from("<I", raw, 12)[0]
        gltf = json.loads(raw[20 : 20 + json_len].decode("utf-8"))
        bin_chunk = raw[20 + json_len + 8 :]

        def read_acc(acc_idx: int) -> np.ndarray:
            a = gltf["accessors"][acc_idx]
            bv = gltf["bufferViews"][a["bufferView"]]
            off = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
            dt = {5126: np.float32, 5123: np.uint16, 5125: np.uint32}[a["componentType"]]
            nc = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
            arr = np.frombuffer(bin_chunk, dtype=dt, count=a["count"] * nc, offset=off)
            return arr.reshape(a["count"], nc) if nc > 1 else arr

        skin_prim = None
        for mesh in gltf.get("meshes", []):
            for prim in mesh.get("primitives", []):
                mat_i = prim.get("material")
                mat_name = gltf["materials"][mat_i].get("name", "") if mat_i is not None else ""
                if "skin" in mat_name.lower():
                    skin_prim = prim
                    break
            if skin_prim is not None:
                break
        if skin_prim is None or "TEXCOORD_0" not in skin_prim["attributes"]:
            return None

        pos = read_acc(skin_prim["attributes"]["POSITION"])
        uv = read_acc(skin_prim["attributes"]["TEXCOORD_0"])
        idx = read_acc(skin_prim["indices"]).reshape(-1, 3)

        # Open boundary edges after deduplicating split UV vertices
        key = np.round(pos, 5)
        _, inv = np.unique(key, axis=0, return_inverse=True)
        e0 = np.sort(np.stack([inv[idx[:, 0]], inv[idx[:, 1]]], axis=1), axis=1)
        e1 = np.sort(np.stack([inv[idx[:, 1]], inv[idx[:, 2]]], axis=1), axis=1)
        e2 = np.sort(np.stack([inv[idx[:, 2]], inv[idx[:, 0]]], axis=1), axis=1)
        edges = np.vstack([e0, e1, e2])
        edges = edges[edges[:, 0] != edges[:, 1]]
        ue, cnt = np.unique(edges, axis=0, return_counts=True)
        b_ids = set(ue[cnt == 1].ravel().tolist())
        bverts = np.array([i for i in range(len(pos)) if int(inv[i]) in b_ids], dtype=np.int32)
        if len(bverts) < 12:
            return None
        # In ICT head glTF bone frame, +X points downward toward neck base
        rim = bverts[pos[bverts, 0] > float(pos[:, 0].max()) - 0.06]
        if len(rim) < 12:
            return None
        return uv[rim].astype(np.float32)
    except Exception:
        return None


def sample_head_seam_reference(
    head_skin_path: Path,
    head_glb_path: Path | None = None,
) -> tuple[np.ndarray, float]:
    """Sample exact linear RGB albedo & roughness at the hero-head-v2 neck seam.

    Uses the actual bottom neck-rim UV ring from `head_glb_path` when available, avoiding the
    legacy yellow `HUM_BODY_NAKED_V8` blend band at `v > 0.87`. Falls back to `v=0.75..0.86`.
    """
    alb_img = np.asarray(Image.open(head_skin_path).convert("RGB"), dtype=np.float32) / 255.0
    h, w, _ = alb_img.shape
    orm_path = head_skin_path.with_name("skin_orm.dds")
    orm_img = (
        np.asarray(Image.open(orm_path).convert("RGB"), dtype=np.float32) / 255.0
        if orm_path.is_file()
        else None
    )

    rim_uv = _read_glb_skin_rim_uvs(head_glb_path) if head_glb_path is not None and head_glb_path.is_file() else None
    target_rough = 0.667
    if rim_uv is not None and len(rim_uv) >= 12:
        px = np.clip((rim_uv[:, 0] * (w - 1)).astype(np.int32), 0, w - 1)
        py = np.clip((rim_uv[:, 1] * (h - 1)).astype(np.int32), 0, h - 1)
        samples = alb_img[py, px]
        luma = 0.2126 * samples[:, 0] + 0.7152 * samples[:, 1] + 0.0722 * samples[:, 2]
        skin_m = (luma > 0.22) & (samples[:, 0] > samples[:, 1]) & (samples[:, 1] > samples[:, 2])
        if skin_m.sum() >= 10:
            samples = samples[skin_m]
        med_lin = np.median(_to_lin(samples), axis=0)
        if orm_img is not None:
            oh, ow, _ = orm_img.shape
            opx = np.clip((rim_uv[:, 0] * (ow - 1)).astype(np.int32), 0, ow - 1)
            opy = np.clip((rim_uv[:, 1] * (oh - 1)).astype(np.int32), 0, oh - 1)
            # Front/side neck roughness (exclude hair-adjacent nape spikes > 0.82)
            r_vals = orm_img[opy, opx, 1]
            r_clean = r_vals[r_vals < 0.82]
            if len(r_clean) >= 8:
                target_rough = float(np.median(r_clean))
        return med_lin.astype(np.float32), float(np.clip(target_rough, 0.56, 0.74))

    # Fallback: bare neck UV band (v = 0.75..0.86 avoids both beard above and V8 yellow blend below)
    patch = alb_img[int(h * 0.75) : int(h * 0.86), int(w * 0.25) : int(w * 0.75)]
    luma = 0.2126 * patch[..., 0] + 0.7152 * patch[..., 1] + 0.0722 * patch[..., 2]
    skin_m = (luma > 0.22) & (patch[..., 0] > patch[..., 1]) & (patch[..., 1] > patch[..., 2])
    if skin_m.sum() < 200:
        skin_m = luma > 0.15
    med_lin = np.median(_to_lin(patch[skin_m]), axis=0)
    if orm_img is not None:
        oh, ow, _ = orm_img.shape
        opatch = orm_img[int(oh * 0.75) : int(oh * 0.86), int(ow * 0.25) : int(ow * 0.75), 1]
        r_clean = opatch[opatch < 0.82]
        if len(r_clean) >= 100:
            target_rough = float(np.median(r_clean))
    return med_lin.astype(np.float32), float(np.clip(target_rough, 0.56, 0.74))


def rasterize_skin_zones(
    co: np.ndarray,
    tri_v: np.ndarray,
    tri_l: np.ndarray,
    uv: np.ndarray,
    joint_indices: np.ndarray,
    joint_weights: np.ndarray,
    joint_names: list[str],
    bt_soma_raw: np.ndarray,
    grid_size: int = 512,
) -> dict[str, np.ndarray]:
    """Rasterize 3D SOMA-X anatomical skin zones into UV space with seamless gutter dilation.

    Returns a dict of `float32 (grid_size, grid_size)` masks in `[0, 1]`:
    `neck`, `nape`, `clavicle`, `forearm`, `hand`, `fingers_thin`, `elbow_knee`, `sun_exposed`.
    """
    n_verts = len(co)
    jidx = {name: i for i, name in enumerate(joint_names)}

    def joint_weight_sum(pred) -> np.ndarray:
        ids = [i for i, n in enumerate(joint_names) if pred(n)]
        if not ids:
            return np.zeros(n_verts, dtype=np.float32)
        mask = np.isin(joint_indices, ids)
        return np.clip(np.where(mask, joint_weights, 0.0).sum(axis=1), 0.0, 1.0).astype(np.float32)

    w_neck_j = joint_weight_sum(lambda n: n in ("Neck1", "Neck2", "Head"))
    w_chest_j = joint_weight_sum(lambda n: n in ("Chest", "LeftShoulder", "RightShoulder", "Spine2"))
    w_forearm_j = joint_weight_sum(lambda n: "ForeArm" in n)
    w_hand_j = joint_weight_sum(lambda n: "Hand" in n and not any(c.isdigit() for c in n))
    w_finger_j = joint_weight_sum(lambda n: "Hand" in n and any(c.isdigit() for c in n))
    w_finger_tip_j = joint_weight_sum(lambda n: "Hand" in n and (n.endswith("2") or n.endswith("3") or n.endswith("4")))

    # Geometric anatomical refinements in unscaled SOMA cm (Y=up, +Z=forward, X=left/right)
    y = co[:, 1].astype(np.float32)
    z = co[:, 2].astype(np.float32)
    abs_x = np.abs(co[:, 0]).astype(np.float32)

    y_neck = float(bt_soma_raw[jidx["Neck1"], 1, 3]) if "Neck1" in jidx else 152.0
    z_neck = float(bt_soma_raw[jidx["Neck1"], 2, 3]) if "Neck1" in jidx else 0.0
    y_chest = float(bt_soma_raw[jidx["Chest"], 1, 3]) if "Chest" in jidx else 135.0

    # Neck & nape
    neck = np.clip(w_neck_j * 1.15 + _smoothstep(y, y_neck - 4.0, y_neck + 2.5) * _smoothstep(abs_x, 12.0, 7.0), 0.0, 1.0)
    nape = neck * _smoothstep(z, z_neck + 0.5, z_neck - 4.0)

    # Clavicle / upper chest (slightly oilier & warmer than arms/hands)
    clavicle = np.clip(
        w_chest_j * _smoothstep(y, y_chest - 2.0, y_chest + 12.0) * _smoothstep(z, -1.0, 6.0) * (1.0 - 0.7 * neck),
        0.0,
        1.0,
    )

    # Forearms, hands, and thin fingers
    forearm = np.clip(w_forearm_j, 0.0, 1.0)
    hand = np.clip(w_hand_j + 0.55 * w_finger_j, 0.0, 1.0)
    fingers_thin = np.clip(w_finger_tip_j * 1.15 + 0.35 * (w_finger_j - w_finger_tip_j), 0.0, 1.0)

    # Elbows & knees (distance to ForeArm / Shin joints -> dry calloused joints)
    elbow_knee = np.zeros(n_verts, dtype=np.float32)
    for jn, rad in (("LeftForeArm", 6.5), ("RightForeArm", 6.5), ("LeftShin", 8.0), ("RightShin", 8.0)):
        if jn in jidx:
            jp = bt_soma_raw[jidx[jn], :3, 3].astype(np.float32)
            dist = np.linalg.norm(co.astype(np.float32) - jp[None, :], axis=1)
            elbow_knee = np.maximum(elbow_knee, _smoothstep(dist, rad, rad * 0.25))

    # Sun-exposed outdoor areas (neck/collar, upper shoulders, forearms, dorsal hands)
    sun_exposed = np.clip(0.85 * forearm + 0.90 * hand + 0.65 * neck + 0.45 * clavicle, 0.0, 1.0)

    zone_names = ("neck", "nape", "clavicle", "forearm", "hand", "fingers_thin", "elbow_knee", "sun_exposed")
    v_attrs = np.stack([neck, nape, clavicle, forearm, hand, fingers_thin, elbow_knee, sun_exposed], axis=-1)
    n_ch = len(zone_names)

    # Rasterize triangles in UV space (Blender UV v=0 bottom -> row = (1-v)*(G-1))
    G = int(grid_size)
    uv_px = np.empty_like(uv, dtype=np.float32)
    uv_px[:, 0] = np.clip(uv[:, 0], 0.0, 1.0) * (G - 1)
    uv_px[:, 1] = (1.0 - np.clip(uv[:, 1], 0.0, 1.0)) * (G - 1)

    t_uv = uv_px[tri_l]  # (T, 3, 2)
    t_attr = v_attrs[tri_v]  # (T, 3, C)

    buf = np.zeros((G, G, n_ch), dtype=np.float32)
    cov = np.zeros((G, G), dtype=np.bool_)

    # Vectorized per-triangle bounding-box barycentric rasterization (16k tris -> ~0.25 s)
    # Use small-bbox batching by sampling triangle vertices + centroid + barycentric interior
    u0, v0 = t_uv[:, 0, 0], t_uv[:, 0, 1]
    u1, v1 = t_uv[:, 1, 0], t_uv[:, 1, 1]
    u2, v2 = t_uv[:, 2, 0], t_uv[:, 2, 1]
    xmin = np.clip(np.floor(np.minimum(np.minimum(u0, u1), u2)).astype(np.int32), 0, G - 1)
    xmax = np.clip(np.ceil(np.maximum(np.maximum(u0, u1), u2)).astype(np.int32), 0, G - 1)
    ymin = np.clip(np.floor(np.minimum(np.minimum(v0, v1), v2)).astype(np.int32), 0, G - 1)
    ymax = np.clip(np.ceil(np.maximum(np.maximum(v0, v1), v2)).astype(np.int32), 0, G - 1)
    denom = (v1 - v2) * (u0 - u2) + (u2 - u1) * (v0 - v2)

    for ti in range(len(tri_v)):
        d = float(denom[ti])
        if abs(d) < 1e-6:
            continue
        x0_i, x1_i = int(xmin[ti]), int(xmax[ti])
        y0_i, y1_i = int(ymin[ti]), int(ymax[ti])
        if x1_i - x0_i > int(G * 0.85) or y1_i - y0_i > int(G * 0.85):
            continue  # Skip wrap-around degenerate UV seam triangles
        xs = np.arange(x0_i, x1_i + 1, dtype=np.float32)[None, :]
        ys = np.arange(y0_i, y1_i + 1, dtype=np.float32)[:, None]
        inv_d = 1.0 / d
        w0 = ((v1[ti] - v2[ti]) * (xs - u2[ti]) + (u2[ti] - u1[ti]) * (ys - v2[ti])) * inv_d
        w1 = ((v2[ti] - v0[ti]) * (xs - u2[ti]) + (u0[ti] - u2[ti]) * (ys - v2[ti])) * inv_d
        w2 = 1.0 - w0 - w1
        inside = (w0 >= -0.02) & (w1 >= -0.02) & (w2 >= -0.02)
        if not np.any(inside):
            continue
        yy_i, xx_i = np.nonzero(inside)
        val = (
            w0[inside, None] * t_attr[ti, 0][None, :]
            + w1[inside, None] * t_attr[ti, 1][None, :]
            + w2[inside, None] * t_attr[ti, 2][None, :]
        )
        buf[y0_i + yy_i, x0_i + xx_i] = val
        cov[y0_i + yy_i, x0_i + xx_i] = True

    # Nearest-neighbor Voronoi gutter dilation so UV island boundaries & mipmaps never bleed zeros
    if np.any(cov) and not np.all(cov):
        _, nearest_idx = distance_transform_edt(~cov, return_indices=True)
        buf = buf[nearest_idx[0], nearest_idx[1]]

    # Smooth gently to remove low-res triangle faceting across zone boundaries
    out: dict[str, np.ndarray] = {}
    for ci, name in enumerate(zone_names):
        out[name] = np.clip(gaussian_filter(buf[..., ci], sigma=3.0, mode="nearest"), 0.0, 1.0).astype(np.float32)
    return out


def delight_skin_albedo(skin_alb_srgb: np.ndarray, skin_ao: np.ndarray, strength: float = 0.55) -> np.ndarray:
    """Lift harsh Tripo-baked lighting shadows in linear RGB while preserving skin hue & muscle tone."""
    lin = _to_lin(skin_alb_srgb)
    luma = 0.2126 * lin[..., 0] + 0.7152 * lin[..., 1] + 0.0722 * lin[..., 2]

    # Identify valid skin texels (avoid pulling dark UV background gutters into the median)
    srgb = np.clip(skin_alb_srgb, 0.0, 1.0)
    sluma = 0.2126 * srgb[..., 0] + 0.7152 * srgb[..., 1] + 0.0722 * srgb[..., 2]
    skin_m = (sluma > 0.16) & (srgb[..., 0] > srgb[..., 1] + 0.02) & (srgb[..., 1] > srgb[..., 2] + 0.01)
    med_luma = float(np.median(luma[skin_m])) if skin_m.sum() > 500 else max(float(np.median(luma)), 0.05)

    # Two-band illumination field at 512px:
    #   1) broad (sigma=9) lifts large directional shadows (under arms, clavicles)
    #   2) mid-frequency (sigma=2.5, ~20px at 4K) softens harsh Tripo-baked highlight/shadow blotches on hands & tendons
    h, w = luma.shape
    luma_512 = np.asarray(Image.fromarray(luma, mode="F").resize((512, 512), Image.Resampling.BILINEAR), dtype=np.float32)
    luma_broad = _upsample_field(gaussian_filter(luma_512, sigma=9.0, mode="nearest"), (h, w))
    luma_mid = _upsample_field(gaussian_filter(luma_512, sigma=2.5, mode="nearest"), (h, w))

    # AO-informed broad shadow lift + gentle mid-band blotch compression (pulls both harsh cracks & white Tripo paint)
    ao_lift = 1.0 / np.clip(np.power(np.clip(skin_ao, 0.35, 1.0), 0.45), 0.65, 1.0)
    broad_gain = np.clip((med_luma / np.maximum(luma_broad, 0.030)) * np.clip(ao_lift, 1.0, 1.35), 0.84, 2.45)
    mid_ratio = luma_broad / np.maximum(luma_mid, 0.025)
    mid_gain = np.clip(mid_ratio, 0.74, 1.55)
    # Blend broad de-light + 42% mid-band compression so real anatomy reads cleanly without painted comic blotches
    eff_gain = (1.0 + float(strength) * (broad_gain - 1.0)) * (1.0 + 0.42 * (mid_gain - 1.0))
    # Gate smoothly off non-skin dark gutters
    skin_soft = _smoothstep(sluma.astype(np.float32), 0.10, 0.22)
    eff_gain = 1.0 + (eff_gain - 1.0) * skin_soft

    delit_lin = np.clip(lin * eff_gain[..., None], 0.0, 1.0)
    return delit_lin.astype(np.float32)


def build_realistic_body_skin(
    skin_alb_srgb: np.ndarray,
    skin_nrm_base: np.ndarray,
    skin_rgh_base: np.ndarray,
    skin_ao_base: np.ndarray,
    *,
    zones_512: dict[str, np.ndarray] | None = None,
    head_skin_path: Path | None = None,
    head_glb_path: Path | None = None,
    seed: int = 202612,
) -> tuple[np.ndarray, np.ndarray, np.ndarray, dict[str, float]]:
    """Synthesize AAA 4K body skin albedo, normal, and ORM maps driving OpenGothic's skin shader.

    Returns:
        albedo_srgb: float32 `(H, W, 3)` in `[0, 1]`
        normal_xyz:  float32 `(H, W, 3)` unit normals in Vulkan tangent space (`-Y`)
        orm_rgb:     float32 `(H, W, 3)` (`R=AO`, `G=Roughness`, `B=SkinBiology/Thickness`)
        stats:       diagnostic metrics dict for logging & tests
    """
    h, w, _ = skin_alb_srgb.shape
    hw = (h, w)

    # Upsample anatomical zones (or use neutral defaults when mesh zones are omitted in unit tests)
    def get_zone(name: str, default: float = 0.0) -> np.ndarray:
        if zones_512 is None or name not in zones_512:
            return np.full(hw, default, dtype=np.float32)
        return _upsample_field(zones_512[name], hw)

    z_neck = get_zone("neck")
    z_nape = get_zone("nape")
    z_clav = get_zone("clavicle")
    z_forearm = get_zone("forearm")
    z_hand = get_zone("hand")
    z_fingers = get_zone("fingers_thin")
    z_elbow = get_zone("elbow_knee")
    z_sun = get_zone("sun_exposed", 0.35)

    # 1. De-light raw Tripo baked skin shadows in linear RGB
    lin = delight_skin_albedo(skin_alb_srgb, skin_ao_base, strength=0.58)

    # 2. Match exact hero-head-v2 neck seam albedo & roughness
    target_rough = 0.667
    gain_rgb = np.ones(3, dtype=np.float32)
    if head_skin_path is not None and head_skin_path.is_file():
        target_lin, target_rough = sample_head_seam_reference(head_skin_path, head_glb_path)
        srgb_cur = _to_srgb(lin)
        sluma = 0.2126 * srgb_cur[..., 0] + 0.7152 * srgb_cur[..., 1] + 0.0722 * srgb_cur[..., 2]
        smask = (sluma > 0.22) & (srgb_cur[..., 0] > srgb_cur[..., 1] + 0.025) & (srgb_cur[..., 1] > srgb_cur[..., 2] + 0.015)
        # Prefer neck zone texels when available so the head-neck junction matches 1:1
        neck_m = smask & (z_neck > 0.35)
        ref_m = neck_m if neck_m.sum() >= 500 else smask
        if ref_m.sum() >= 200:
            cur_lin = np.median(lin[ref_m], axis=0)
            raw_g = np.clip(target_lin / np.maximum(cur_lin, 1e-4), 0.55, 1.65)
            # 95% match on neck, 88% across rest of body so natural outdoor torso/arm tan stays alive
            g_body = 1.0 + 0.88 * (raw_g - 1.0)
            g_neck = 1.0 + 0.96 * (raw_g - 1.0)
            eff_g = g_body[None, None, :] * (1.0 - z_neck[..., None]) + g_neck[None, None, :] * z_neck[..., None]
            lin = np.clip(lin * eff_g, 0.0, 1.0)
            gain_rgb = g_neck.astype(np.float32)

    # 3. Synthesize 4K concave pore + directional Langer-line heightfield (tiled seamlessly with low-freq modulation)
    tile_h, tile_cav = _concave_pore_tile(size=512, seed=seed + 11)
    reps_y = max(1, (h + 511) // 512)
    reps_x = max(1, (w + 511) // 512)
    pore_h = np.tile(tile_h, (reps_y, reps_x))[:h, :w]
    pore_cav = np.tile(tile_cav, (reps_y, reps_x))[:h, :w]

    # Regional micro-relief modulation: finer on neck/chest, stronger on weathered forearms/hands/elbows
    macro_mod = _tileable_fbm(hw, ((24, 0.6), (64, 0.4)), seed=seed + 23)
    relief_scale = np.clip(
        0.72
        + 0.25 * z_forearm
        + 0.42 * z_hand
        + 0.50 * z_elbow
        - 0.12 * z_neck
        + 0.14 * macro_mod,
        0.45,
        1.55,
    )
    pore_h_mod = pore_h * relief_scale
    pore_cav_mod = np.clip(pore_cav * relief_scale, 0.0, 1.0)

    # 4. Biological dermal chromophore variation (melanin + hemoglobin + forearm veins + subtle hair)
    melanin = _tileable_fbm(hw, ((20, 0.55), (56, 0.30), (140, 0.15)), seed=seed + 31)
    hemo = _tileable_fbm(hw, ((32, 0.45), (96, 0.35), (220, 0.20)), seed=seed + 47)
    freckles_raw = _tileable_fbm(hw, ((180, 0.6), (360, 0.4)), seed=seed + 61)
    freckles = _smoothstep(freckles_raw, 1.65, 2.55) * z_sun * (1.0 - 0.65 * z_neck)

    # Subtle directional forearm/chest hair filaments (masked off neck, nape, palms/fingers)
    rng_hair = np.random.default_rng(seed + 79)
    hair_g = rng_hair.standard_normal((512, 512)).astype(np.float32)
    # Anisotropic blur stretches noise along hair-growth direction
    hair_s = gaussian_filter(hair_g, sigma=(2.2, 0.55), mode="wrap")
    hair_s = (hair_s - float(hair_s.mean())) / max(float(hair_s.std()), 1e-5)
    hair_tile = _smoothstep(hair_s, 1.45, 2.35)
    hair_mask = np.tile(hair_tile, (reps_y, reps_x))[:h, :w] * np.clip(
        0.85 * z_forearm + 0.30 * z_clav + 0.20 * z_hand * (1.0 - z_fingers), 0.0, 1.0
    ) * (1.0 - z_neck)

    # Subtle cool venous filaments along forearms & dorsal hands
    vein_f = _tileable_fbm(hw, ((40, 0.55), (100, 0.45)), seed=seed + 97)
    vein_line = np.exp(-np.square(vein_f / 0.16)) * np.clip(0.80 * z_forearm + 0.90 * z_hand * (1.0 - z_fingers), 0.0, 1.0)

    # Apply biological chromophore shifts in linear RGB (restrained so skin stays natural, never blotchy!)
    # Melanin: warm olive-tan shift (suppresses blue/green slightly more than red)
    mel_t = 0.042 * melanin * (1.0 - 0.45 * z_neck)
    lin[..., 0] *= 1.0 - 0.35 * mel_t
    lin[..., 1] *= 1.0 - 0.75 * mel_t
    lin[..., 2] *= 1.0 - 1.10 * mel_t

    # Hemoglobin: micro-capillary rosy warmth + subtle joint/clavicle/knuckle flush
    flush = np.clip(0.28 * z_clav + 0.35 * z_hand + 0.25 * z_elbow, 0.0, 0.55)
    hemo_t = (0.030 * hemo + 0.045 * flush) * (1.0 - 0.50 * z_neck)
    lin[..., 0] *= 1.0 + 0.55 * hemo_t
    lin[..., 1] *= 1.0 - 0.35 * hemo_t
    lin[..., 2] *= 1.0 - 0.50 * hemo_t

    # Cool venous undertone on forearms & hands
    lin[..., 0] *= 1.0 - 0.040 * vein_line
    lin[..., 1] *= 1.0 - 0.008 * vein_line
    lin[..., 2] *= 1.0 + 0.032 * vein_line

    # Outdoor sun-freckles, pore cavity darkening, and subtle masculine forearm/chest hair
    lin *= (1.0 - 0.14 * freckles)[..., None]
    lin *= (1.0 - 0.048 * pore_cav_mod)[..., None]
    lin *= (1.0 - 0.11 * hair_mask)[..., None]

    albedo_srgb = _to_srgb(np.clip(lin, 0.0, 1.0))

    # 5. Synthesize 4K micro-relief normal and RNM-blend onto Tripo macro normal
    # Calibrated so median |xy| lands around ~0.09–0.11 matching hero-head-v2 skin_normal.dds (0.092)
    gx = (np.roll(pore_h_mod, -1, axis=1) - np.roll(pore_h_mod, 1, axis=1)) * 0.28
    gy = (np.roll(pore_h_mod, -1, axis=0) - np.roll(pore_h_mod, 1, axis=0)) * 0.28
    # Subtle dorsal vein/tendon ridge normal on forearms & hands
    vgx = (np.roll(vein_line, -1, axis=1) - np.roll(vein_line, 1, axis=1)) * 0.14
    vgy = (np.roll(vein_line, -1, axis=0) - np.roll(vein_line, 1, axis=0)) * 0.14
    micro_n = np.stack([-(gx + vgx), (gy + vgy), np.ones_like(pore_h_mod)], axis=-1)
    micro_n /= np.maximum(np.linalg.norm(micro_n, axis=-1, keepdims=True), 1e-6)

    # Boost base Tripo macro normal gently (1.20x) before RNM-blending 4K pores & Langer lines
    base_boost = skin_nrm_base.astype(np.float32).copy()
    base_boost[..., :2] *= 1.20
    base_boost[..., 2] = np.sqrt(np.maximum(0.06, 1.0 - np.sum(base_boost[..., :2] ** 2, axis=-1)))
    base_boost /= np.maximum(np.linalg.norm(base_boost, axis=-1, keepdims=True), 1e-6)
    normal_xyz = _rnm_blend(base_boost, micro_n, strength=0.78)

    # 6. Build 4K zoned ORM (R=AO, G=Roughness, B=Skin Biology / Thickness for OpenGothic shader!)
    # R: softened baked AO * pore/crease cavity AO (drives chromatic skinMultiScatterAo!)
    ao_macro = np.clip(1.0 - 0.48 * (1.0 - skin_ao_base.astype(np.float32)), 0.42, 1.0)
    ao_final = np.clip(ao_macro * (1.0 - 0.16 * pore_cav_mod), 0.36, 1.0)

    # G: anatomically zoned roughness anchored to exact head-rim roughness on neck!
    # Keep baked roughness variation (centered around its median) while setting physically accurate zone baselines
    r_base = skin_rgh_base.astype(np.float32)
    r_dev = np.clip(r_base - float(np.median(r_base)), -0.14, 0.14)
    # Default body skin slightly drier than oilier clavicles, anchored to head rim (~0.667) on neck
    r_zone = np.full(hw, target_rough + 0.015, dtype=np.float32)
    r_zone += -0.055 * z_clav            # slightly oilier clavicles & upper chest (~0.62)
    r_zone += 0.035 * z_forearm          # weathered forearms (~0.71)
    r_zone += 0.070 * z_hand             # dry weathered hands/knuckles (~0.75)
    r_zone += 0.095 * z_elbow            # dry elbows/knees (~0.77)
    r_zone += 0.145 * z_nape             # matches hero-head-v2 drier nape (~0.82)
    # Anchor front/side neck right to head rim roughness
    neck_front = np.clip(z_neck * (1.0 - z_nape), 0.0, 1.0)
    r_zone = r_zone * (1.0 - neck_front) + target_rough * neck_front
    # High-frequency pore specular breakup (pore pits rougher, skin plateaus slightly satiny)
    r_final = r_zone + 0.35 * r_dev + 0.050 * pore_cav_mod + 0.025 * macro_mod + 0.06 * hair_mask
    r_final = np.clip(r_final, 0.50, 0.88)
    r_final = _toksvig_roughness(normal_xyz, r_final, sigma=1.0)

    # B: per-pixel skin biology/thickness for OpenGothic skin_brdf.glsl (>= 0.02 activates explicit mode):
    #   0.50 = normal thick body skin (full SSS wrap, restrained backscatter)
    #   0.88..0.96 = thin translucent fingers & webs (warm sunlit backlit glow)
    #   0.28..0.36 = dry calloused elbows & knuckles
    #   0.14 = fine forearm hair (suppresses glossy sebum/SSS on hair)
    bio = np.full(hw, 0.50, dtype=np.float32)
    bio = bio + 0.42 * z_fingers - 0.18 * z_elbow - 0.10 * z_hand * (1.0 - z_fingers)
    bio = np.where(hair_mask > 0.15, bio * (1.0 - 0.72 * hair_mask), bio)
    bio = np.clip(bio, 0.08, 0.96)

    orm_rgb = np.stack([ao_final, r_final, bio], axis=-1).astype(np.float32)

    nrm_xy_med = float(np.median(np.linalg.norm(normal_xyz[..., :2], axis=-1)))
    stats = {
        "neck_gain_r": round(float(gain_rgb[0]), 3),
        "neck_gain_g": round(float(gain_rgb[1]), 3),
        "neck_gain_b": round(float(gain_rgb[2]), 3),
        "target_neck_rough": round(float(target_rough), 3),
        "body_rough_med": round(float(np.median(r_final)), 3),
        "body_ao_med": round(float(np.median(ao_final)), 3),
        "body_bio_med": round(float(np.median(bio)), 3),
        "body_bio_p95": round(float(np.percentile(bio, 95)), 3),
        "normal_xy_med": round(nrm_xy_med, 4),
    }
    return albedo_srgb, normal_xyz, orm_rgb, stats
