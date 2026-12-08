"""Procedural PBR texture generator (albedo, DXT5nm normal, ORM DDS) for 3D Aquatic Flora.

Generates clean, high-resolution, Gothic-palette botanical PBR maps with zero 2002 painted
muddy branches or low-res artifacts. Outputs engine-native DDS mip chains via character_tool's
BC1/BC3 encoder (`character-tool/src/character_tool/body/dds.py`).
"""
from __future__ import annotations

import math
import sys
from pathlib import Path
from typing import Dict

import numpy as np

REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT / "character-tool" / "src"))
from character_tool.body.dds import write_dds  # noqa: E402


def _smoothstep(edge0: float | np.ndarray, edge1: float | np.ndarray, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / np.maximum(edge1 - edge0, 1e-8), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _value_noise_2d(u: np.ndarray, v: np.ndarray, freq: int, seed: int) -> np.ndarray:
    """Periodic smooth 2D value noise on [0, 1)^2."""
    rng = np.random.default_rng(seed)
    grid = rng.random((freq, freq), dtype=np.float32)
    x = (u * freq) % freq
    y = (v * freq) % freq
    ix = np.floor(x).astype(np.int32)
    iy = np.floor(y).astype(np.int32)
    fx = x - ix
    fy = y - iy
    sx = fx * fx * (3.0 - 2.0 * fx)
    sy = fy * fy * (3.0 - 2.0 * fy)
    ix1 = (ix + 1) % freq
    iy1 = (iy + 1) % freq
    a = grid[iy, ix]
    b = grid[iy, ix1]
    c = grid[iy1, ix]
    d = grid[iy1, ix1]
    return (a * (1.0 - sx) + b * sx) * (1.0 - sy) + (c * (1.0 - sx) + d * sx) * sy


def _fbm(u: np.ndarray, v: np.ndarray, base_freq: int, octaves: int, seed: int) -> np.ndarray:
    acc = np.zeros_like(u, dtype=np.float32)
    amp = 0.5
    norm = 0.0
    for o in range(octaves):
        acc += amp * _value_noise_2d(u, v, base_freq * (1 << o), seed + o * 97)
        norm += amp
        amp *= 0.5
    return acc / max(norm, 1e-6)


def _height_to_normal(height: np.ndarray, strength: float) -> np.ndarray:
    """Convert periodic heightfield [0..1] to tangent-space normal (H, W, 3) in [-1..1]."""
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5 * strength
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5 * strength
    n = np.stack([-dx, -dy, np.ones_like(height)], axis=2).astype(np.float32)
    n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-8)
    return n


def _write_pbr_set(
    out_dir: Path,
    slug: str,
    albedo: np.ndarray,
    normal: np.ndarray,
    orm: np.ndarray,
) -> Dict[str, str]:
    sub = out_dir / slug
    sub.mkdir(parents=True, exist_ok=True)
    write_dds(sub / "albedo.dds", albedo.astype(np.float32))
    write_dds(sub / "normal.dds", normal.astype(np.float32), normal=True)
    write_dds(sub / "orm.dds", orm.astype(np.float32))
    return {
        "albedo": f"{slug}/albedo.dds",
        "normal": f"{slug}/normal.dds",
        "orm": f"{slug}/orm.dds",
    }


def make_lilypad_pbr(out_dir: Path, size: int = 512) -> Dict[str, str]:
    """Polar UV (u = angle 0..1 around pad, v = radius 0..1 from stem center to rim)."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u = xx  # angular coordinate [0..1]
    r = yy  # radial coordinate [0..1]: 0=center, 1=outer curled rim
    ang = u * 2.0 * math.pi

    n_macro = _fbm(u, r, 4, 4, 101)
    n_micro = _fbm(u, r, 16, 3, 203)

    # Dichotomous radial leaf venation: delicate fine botanical veins (not heavy spokes)
    warp = (n_macro - 0.5) * 0.34
    v1 = np.power(0.5 + 0.5 * np.cos(ang * 15.0 + warp * 5.5 + r * 0.7), 11.0)
    v2 = np.power(0.5 + 0.5 * np.cos(ang * 30.0 - warp * 7.5 - r * 2.5), 12.0) * _smoothstep(0.28, 0.72, r)
    v3 = np.power(0.5 + 0.5 * np.cos(ang * 60.0 + warp * 9.0), 12.0) * _smoothstep(0.58, 0.92, r)
    veins = np.clip(v1 * 0.78 + v2 * 0.50 + v3 * 0.28, 0.0, 1.0) * _smoothstep(0.05, 0.22, r) * (1.0 - 0.35 * _smoothstep(0.92, 1.0, r))

    # Glistening hydrophobic water droplets scattered on pad
    drop_noise = _value_noise_2d(u, r, 24, 307)
    beads = _smoothstep(0.84, 0.94, drop_noise) * _smoothstep(0.10, 0.25, r) * (1.0 - _smoothstep(0.88, 0.98, r))

    # Deep natural Central European Nymphaea lily pad palette in sRGB (rich moss-jade -> olive -> muted burgundy-bronze rim)
    center_col = np.array([0.09, 0.19, 0.055], dtype=np.float32)
    jade_deep = np.array([0.10, 0.23, 0.068], dtype=np.float32)
    jade_fresh = np.array([0.21, 0.36, 0.11], dtype=np.float32)
    bronze_rim = np.array([0.33, 0.19, 0.12], dtype=np.float32)
    vein_col = np.array([0.30, 0.44, 0.15], dtype=np.float32)

    mottle = _smoothstep(0.22, 0.80, n_macro * 0.78 + n_micro * 0.22)
    base = jade_deep * (1.0 - mottle[..., None]) + jade_fresh * mottle[..., None]
    # Center depression slight darkening
    c_mask = 1.0 - _smoothstep(0.0, 0.22, r)
    base = base * (1.0 - 0.48 * c_mask[..., None]) + center_col * (0.48 * c_mask[..., None])
    # Organic bronze-burgundy sun-tanned margin around outer edge
    rim_mask = _smoothstep(0.75, 0.98, r + (n_macro - 0.5) * 0.20)
    base = base * (1.0 - 0.42 * rim_mask[..., None]) + bronze_rim * (0.42 * rim_mask[..., None])
    # Subtle delicate raised radial veins
    albedo = base * (1.0 - 0.26 * veins[..., None]) + vein_col * (0.26 * veins[..., None])
    albedo = np.clip(albedo * (0.88 + 0.22 * n_micro[..., None]), 0.0, 1.0)

    # Height -> crisp normal map (fine botanical veins + subtle leaf dimple + upturned rim)
    height = 0.45 + 0.26 * veins + 0.08 * n_micro + 0.10 * beads + 0.12 * _smoothstep(0.84, 1.0, r)
    normal = _height_to_normal(height, strength=4.2)

    # ORM: waxy botanical cuticle (roughness 0.26..0.42)
    ao = np.clip(0.78 + 0.22 * _smoothstep(0.0, 0.28, r) - 0.12 * (1.0 - veins) * 0.3, 0.55, 1.0)
    rough = np.clip(0.39 - 0.09 * veins - 0.05 * mottle, 0.25, 0.43)
    rough = rough * (1.0 - 0.50 * beads) + 0.18 * (0.50 * beads)
    metal = np.zeros_like(ao)
    orm = np.stack([ao, rough, metal], axis=2)

    return _write_pbr_set(out_dir, "own-aquatic-lilypad", albedo, normal, orm)


def make_lotus_petal_pbr(out_dir: Path, variant: str, size: int = 512) -> Dict[str, str]:
    """Petal UV: u = across width [0..1], v = base (0) -> apex tip (1)."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u = xx
    v = yy

    n_soft = _fbm(u, v, 6, 3, 401 if variant == "white" else 501)
    # Fine silky longitudinal petal striation veins
    flute = 0.5 + 0.5 * np.sin((u - 0.5) * 44.0 + (n_soft - 0.5) * 2.2)
    keel = np.exp(-((u - 0.5) * 6.5) ** 2) * (1.0 - 0.4 * v)
    edge_soft = _smoothstep(0.0, 0.18, 0.5 - np.abs(u - 0.5))

    if variant == "white":
        # Creamy ivory-pearl Nymphaea alba petal (sRGB) with warm sunlit cream heart
        heart = np.array([0.94, 0.84, 0.46], dtype=np.float32)
        mid = np.array([0.91, 0.90, 0.87], dtype=np.float32)
        tip = np.array([0.96, 0.95, 0.94], dtype=np.float32)
        slug = "own-aquatic-lotus-white"
    else:
        # Gothic crimson-rose Nymphaea rubra petal (sRGB: rich velvety rose -> blush -> golden base)
        heart = np.array([0.92, 0.72, 0.32], dtype=np.float32)
        mid = np.array([0.78, 0.28, 0.38], dtype=np.float32)
        tip = np.array([0.91, 0.52, 0.60], dtype=np.float32)
        slug = "own-aquatic-lotus-red"

    t_base = _smoothstep(0.02, 0.28, v)
    t_tip = _smoothstep(0.42, 0.96, v)
    col = heart * (1.0 - t_base[..., None]) + mid * t_base[..., None]
    col = col * (1.0 - t_tip[..., None]) + tip * t_tip[..., None]
    # Subtle silky rib luminance modulation
    col = np.clip(col * (0.93 + 0.08 * flute[..., None] + 0.04 * (n_soft[..., None] - 0.5)), 0.0, 0.97)

    height = 0.50 + 0.22 * keel + 0.14 * flute * edge_soft + 0.06 * n_soft
    normal = _height_to_normal(height, strength=2.6)

    ao = np.clip(0.76 + 0.24 * _smoothstep(0.0, 0.35, v), 0.70, 1.0)
    rough = np.clip(0.36 - 0.08 * flute + 0.06 * (1.0 - v), 0.24, 0.44)
    orm = np.stack([ao, rough, np.zeros_like(ao)], axis=2)

    return _write_pbr_set(out_dir, slug, col, normal, orm)


def make_stamen_pbr(out_dir: Path, size: int = 256) -> Dict[str, str]:
    """Golden-saffron lotus stamens & warm amber receptacle."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    n = _fbm(xx, yy, 8, 3, 611)
    base = np.array([0.76, 0.44, 0.06], dtype=np.float32)
    tip = np.array([0.96, 0.78, 0.16], dtype=np.float32)
    t = _smoothstep(0.15, 0.85, yy)
    col = np.clip((base * (1.0 - t[..., None]) + tip * t[..., None]) * (0.90 + 0.18 * n[..., None]), 0.0, 0.98)
    normal = _height_to_normal(0.5 + 0.25 * n, strength=2.5)
    orm = np.stack([0.80 + 0.20 * t, np.full_like(yy, 0.54), np.zeros_like(yy)], axis=2)
    return _write_pbr_set(out_dir, "own-aquatic-stamen", col, normal, orm)


def make_stem_pbr(out_dir: Path, size: int = 256) -> Dict[str, str]:
    """Glossy dark olive-brown submerged aquatic stems & sepals."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    n = _fbm(xx, yy, 6, 3, 711)
    rib = 0.5 + 0.5 * np.sin(xx * 32.0)
    dark = np.array([0.18, 0.26, 0.11], dtype=np.float32)
    olive = np.array([0.28, 0.39, 0.16], dtype=np.float32)
    col = np.clip((dark * (1.0 - n[..., None]) + olive * n[..., None]) * (0.90 + 0.14 * rib[..., None]), 0.0, 1.0)
    normal = _height_to_normal(0.5 + 0.18 * rib + 0.12 * n, strength=2.5)
    orm = np.stack([np.full_like(yy, 0.85), np.full_like(yy, 0.28), np.zeros_like(yy)], axis=2)
    return _write_pbr_set(out_dir, "own-aquatic-stem", col, normal, orm)


def make_watergrass_pbr(out_dir: Path, size: int = 512) -> Dict[str, str]:
    """Parallel-veined 3D sword-iris, sedge & lakeside reed blades (u=across width, v=base..tip)."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u = xx
    v = yy

    n_macro = _fbm(u, v, 4, 3, 811)
    n_fine = _fbm(u, v, 20, 2, 823)
    # Crisp parallel fibrous leaf ribs + strong central midrib keel
    ribs = 0.5 + 0.5 * np.sin(u * 56.0 + (n_macro - 0.5) * 1.4)
    keel = np.exp(-((u - 0.5) * 9.0) ** 2)

    # Vertical natural botanical gradient (sRGB): dark wet waterline sheath -> deep emerald -> moss olive -> sunlit straw tip
    wet_base = np.array([0.11, 0.21, 0.07], dtype=np.float32)
    emerald = np.array([0.19, 0.35, 0.11], dtype=np.float32)
    olive_mid = np.array([0.32, 0.46, 0.16], dtype=np.float32)
    straw_tip = np.array([0.48, 0.45, 0.20], dtype=np.float32)

    t1 = _smoothstep(0.05, 0.38, v)
    t2 = _smoothstep(0.32, 0.78, v)
    t3 = _smoothstep(0.76, 0.99, v + (n_macro - 0.5) * 0.12)

    col = wet_base * (1.0 - t1[..., None]) + emerald * t1[..., None]
    col = col * (1.0 - t2[..., None]) + olive_mid * t2[..., None]
    col = col * (1.0 - t3[..., None]) + straw_tip * t3[..., None]
    # Brighter central keel + subtle rib variation
    col = np.clip(col * (0.88 + 0.14 * ribs[..., None] + 0.12 * keel[..., None] + 0.08 * (n_fine[..., None] - 0.5)), 0.0, 1.0)

    height = 0.40 + 0.35 * keel + 0.18 * ribs + 0.07 * n_fine
    normal = _height_to_normal(height, strength=3.4)

    ao = np.clip(0.68 + 0.32 * _smoothstep(0.0, 0.42, v), 0.62, 1.0)
    # Wet glossy sheath near water -> satin-matte fibrous upper blade
    rough = np.clip(0.24 + 0.28 * _smoothstep(0.08, 0.72, v) - 0.05 * keel, 0.20, 0.56)
    orm = np.stack([ao, rough, np.zeros_like(ao)], axis=2)

    return _write_pbr_set(out_dir, "own-aquatic-watergrass", col, normal, orm)


def make_cattail_pbr(out_dir: Path, size: int = 256) -> Dict[str, str]:
    """Velvety dark chocolate-umber Typha cattail spike."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    n1 = _fbm(xx, yy, 12, 3, 911)
    n2 = _fbm(xx, yy, 32, 2, 923)
    deep = np.array([0.28, 0.17, 0.10], dtype=np.float32)
    warm = np.array([0.44, 0.28, 0.16], dtype=np.float32)
    fuzz = np.clip(n1 * 0.55 + n2 * 0.45, 0.0, 1.0)
    col = np.clip(deep * (1.0 - fuzz[..., None]) + warm * fuzz[..., None], 0.0, 1.0)
    normal = _height_to_normal(0.5 + 0.35 * fuzz, strength=4.0)
    orm = np.stack([0.75 + 0.25 * fuzz, np.clip(0.76 + 0.14 * n2, 0.72, 0.92), np.zeros_like(yy)], axis=2)
    return _write_pbr_set(out_dir, "own-aquatic-cattail", col, normal, orm)


def make_chunk_seerose_cutout_pbr(out_dir: Path, size: int = 1024) -> Dict[str, str]:
    """Clean 1024x1024 cutout replacement for chunk-baked NW_MISC_SEEROSE_01.TGA (no muddy black stems!)."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    albedo = np.zeros((size, size, 4), dtype=np.float32)
    height = np.full((size, size), 0.30, dtype=np.float32)
    ao = np.ones((size, size), dtype=np.float32)
    rough = np.full((size, size), 0.28, dtype=np.float32)

    # Scatter 9 clean crisp botanical lily pads with V-notches, veins, and bronze rims (tiling cleanly)
    pads = [
        (0.22, 0.22, 0.165, 0.4, 0.0),
        (0.58, 0.18, 0.145, 2.1, 0.35),
        (0.84, 0.30, 0.130, 4.2, 0.65),
        (0.16, 0.62, 0.155, 5.1, 0.20),
        (0.46, 0.52, 0.185, 1.3, 0.10),
        (0.76, 0.62, 0.150, 3.5, 0.50),
        (0.28, 0.86, 0.125, 0.9, 0.75),
        (0.62, 0.84, 0.145, 4.9, 0.25),
        (0.88, 0.86, 0.110, 2.7, 0.45),
    ]
    n_macro = _fbm(xx, yy, 8, 4, 1201)
    n_micro = _fbm(xx, yy, 32, 3, 1217)

    # Pre-fill RGB with natural dark jade for mip bleed safety (zero dark muddy fringe!)
    albedo[:, :, :3] = np.array([0.22, 0.38, 0.14], dtype=np.float32)

    for cx, cy, rad, notch_ang, bronze_amt in pads:
        dx = ((xx - cx + 0.5) % 1.0) - 0.5
        dy = ((yy - cy + 0.5) % 1.0) - 0.5
        r = np.sqrt(dx * dx + dy * dy) / rad
        ang = np.arctan2(dy, dx)
        d_ang = np.abs(np.arctan2(np.sin(ang - notch_ang), np.cos(ang - notch_ang)))

        # Slight organic edge ripple + clean V-notch cleft
        r_edge = 1.0 + 0.045 * np.sin(ang * 5.0 + notch_ang) + 0.03 * (n_macro - 0.5)
        notch_cut = _smoothstep(0.16, 0.30, d_ang + 0.12 * (1.0 - np.clip(r, 0.0, 1.0)))
        inside = (1.0 - _smoothstep(r_edge - 0.04, r_edge + 0.015, r)) * notch_cut
        mask = inside > 0.05
        if not np.any(mask):
            continue

        v1 = np.power(0.5 + 0.5 * np.cos((ang - notch_ang) * 14.0 + r * 0.8), 6.0)
        v2 = np.power(0.5 + 0.5 * np.cos((ang - notch_ang) * 28.0 - r * 2.2), 8.0) * _smoothstep(0.3, 0.8, r)
        veins = np.clip(v1 * 0.8 + v2 * 0.5, 0.0, 1.0) * _smoothstep(0.05, 0.22, r)

        jade_a = np.array([0.22, 0.40, 0.14], dtype=np.float32)
        jade_b = np.array([0.38, 0.54, 0.20], dtype=np.float32)
        bronze = np.array([0.46, 0.32, 0.20], dtype=np.float32)
        vein_c = np.array([0.48, 0.62, 0.25], dtype=np.float32)

        t_m = _smoothstep(0.25, 0.78, n_macro)
        col = jade_a * (1.0 - t_m[..., None]) + jade_b * t_m[..., None]
        rim = _smoothstep(0.72, 0.98, r) * (0.25 + 0.45 * bronze_amt)
        col = col * (1.0 - rim[..., None]) + bronze * rim[..., None]
        col = col * (1.0 - 0.32 * veins[..., None]) + vein_c * (0.32 * veins[..., None])
        col = np.clip(col * (0.92 + 0.16 * n_micro[..., None]), 0.0, 1.0)

        w = inside[mask]
        albedo[mask, :3] = col[mask]
        albedo[mask, 3] = np.maximum(albedo[mask, 3], w)
        height[mask] = 0.55 + 0.28 * veins[mask] + 0.10 * _smoothstep(0.80, 1.0, r[mask])
        ao[mask] = np.clip(0.84 + 0.16 * _smoothstep(0.0, 0.28, r[mask]), 0.72, 1.0)
        rough[mask] = np.clip(0.28 - 0.07 * veins[mask], 0.18, 0.32)

    normal = _height_to_normal(height, strength=3.8)
    orm = np.stack([ao, rough, np.zeros_like(ao)], axis=2)
    return _write_pbr_set(out_dir, "own-chunk-seerose", albedo, normal, orm)


def make_chunk_blossom_cutout_pbr(out_dir: Path, variant: str, size: int = 512) -> Dict[str, str]:
    """Crisp 512x512 cutout replacement for chunk-baked NW_MISC_SEEROSE_BLUETE_{WEISS,ROT}_01.TGA."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u = (xx - 0.5) * 2.0  # [-1..1]
    v = 1.0 - yy          # 0 at bottom -> 1 at top (Gothic flower card orientation)

    albedo = np.zeros((size, size, 4), dtype=np.float32)
    height = np.full((size, size), 0.40, dtype=np.float32)
    ao = np.full((size, size), 0.90, dtype=np.float32)
    rough = np.full((size, size), 0.34, dtype=np.float32)

    if variant == "white":
        base_fill = np.array([0.90, 0.89, 0.85], dtype=np.float32)
        petal_hi = np.array([0.96, 0.95, 0.93], dtype=np.float32)
        petal_lo = np.array([0.82, 0.81, 0.76], dtype=np.float32)
        slug = "own-chunk-lotus-white"
    else:
        base_fill = np.array([0.78, 0.24, 0.34], dtype=np.float32)
        petal_hi = np.array([0.90, 0.38, 0.48], dtype=np.float32)
        petal_lo = np.array([0.62, 0.14, 0.22], dtype=np.float32)
        slug = "own-chunk-lotus-red"

    albedo[:, :, :3] = base_fill
    # Side-view multi-petal lotus cup silhouette (7 layered pointed petals + golden center crown)
    petals = [
        (-0.52, 0.16, 0.28, 0.52, -0.55, 0.88),
        (0.52, 0.16, 0.28, 0.52, 0.55, 0.88),
        (-0.30, 0.18, 0.24, 0.66, -0.32, 0.94),
        (0.30, 0.18, 0.24, 0.66, 0.32, 0.94),
        (-0.14, 0.20, 0.22, 0.74, -0.14, 0.98),
        (0.14, 0.20, 0.22, 0.74, 0.14, 0.98),
        (0.00, 0.22, 0.23, 0.78, 0.00, 1.00),
    ]
    for cx, cy, pw, ph, tilt, lit in petals:
        dx = u - cx
        dy = v - cy
        cs, sn = math.cos(tilt), math.sin(tilt)
        lx = (cs * dx - sn * dy) / pw
        ly = (sn * dx + cs * dy) / ph
        # Pointed lotus petal SDF: wide at ly=0.35, pointed tip at ly=1.0
        env = np.maximum(np.sin(np.clip(ly, 0.0, 1.0) * math.pi), 0.0) ** 0.75 * (1.0 - 0.22 * np.clip(ly, 0.0, 1.0))
        inside = (ly >= 0.0) & (ly <= 1.0) & (np.abs(lx) <= env)
        if not np.any(inside):
            continue
        edge = _smoothstep(0.0, 0.15, env - np.abs(lx)) * _smoothstep(0.0, 0.08, ly) * (1.0 - _smoothstep(0.92, 1.0, ly))
        flute = 0.5 + 0.5 * np.sin(lx * 14.0)
        shade = (0.84 + 0.16 * ly) * lit * (0.94 + 0.06 * flute)
        c = (petal_lo * (1.0 - ly[..., None]) + petal_hi * ly[..., None]) * shade[..., None]
        albedo[inside, :3] = np.clip(c[inside], 0.0, 0.97)
        albedo[inside, 3] = np.maximum(albedo[inside, 3], edge[inside])
        height[inside] = 0.50 + 0.35 * (1.0 - np.abs(lx[inside]) / np.maximum(env[inside], 0.05))
        ao[inside] = np.clip(0.78 + 0.22 * ly[inside], 0.72, 1.0)

    # Golden pollen heart peeking at center
    r_heart = np.sqrt((u / 0.24) ** 2 + ((v - 0.34) / 0.18) ** 2)
    h_mask = r_heart < 1.0
    albedo[h_mask, :3] = np.array([0.94, 0.72, 0.14], dtype=np.float32)
    albedo[h_mask, 3] = np.maximum(albedo[h_mask, 3], 1.0 - _smoothstep(0.75, 1.0, r_heart[h_mask]))

    normal = _height_to_normal(height, strength=3.0)
    orm = np.stack([ao, rough, np.zeros_like(ao)], axis=2)
    return _write_pbr_set(out_dir, slug, albedo, normal, orm)


def generate_all_pbr(materials_dir: Path) -> Dict[str, Dict[str, object]]:
    """Generate all aquatic PBR DDS texture sets and return materials.json entries."""
    materials_dir.mkdir(parents=True, exist_ok=True)
    records: Dict[str, Dict[str, object]] = {}

    pad = make_lilypad_pbr(materials_dir)
    records["OWN_AQUATIC_LILYPAD.TGA"] = {
        **pad,
        "two_sided": "flip",
        "foliage": {"anchor": "line", "wind": 0.0, "flutter": 0.0, "translucency": 0.26},
    }

    w_lotus = make_lotus_petal_pbr(materials_dir, "white")
    records["OWN_AQUATIC_LOTUS_WHITE.TGA"] = {
        **w_lotus,
        "two_sided": "flip",
        "foliage": {"anchor": "line", "wind": 0.0, "flutter": 0.0, "translucency": 0.65},
    }

    r_lotus = make_lotus_petal_pbr(materials_dir, "red")
    records["OWN_AQUATIC_LOTUS_RED.TGA"] = {
        **r_lotus,
        "two_sided": "flip",
        "foliage": {"anchor": "line", "wind": 0.0, "flutter": 0.0, "translucency": 0.62},
    }

    stamen = make_stamen_pbr(materials_dir)
    records["OWN_AQUATIC_LOTUS_STAMEN.TGA"] = {
        **stamen,
        "two_sided": "flip",
        "foliage": {"anchor": "line", "wind": 0.0, "flutter": 0.0, "translucency": 0.45},
    }

    stem = make_stem_pbr(materials_dir)
    records["OWN_AQUATIC_LILYPAD_STEM.TGA"] = {
        **stem,
    }

    wgrass = make_watergrass_pbr(materials_dir)
    records["OWN_AQUATIC_WATERGRASS.TGA"] = {
        **wgrass,
        "two_sided": "flip",
        "foliage": {"anchor": "line", "wind": 0.0, "flutter": 0.0, "translucency": 0.56},
    }

    cattail = make_cattail_pbr(materials_dir)
    records["OWN_AQUATIC_CATTAIL_REED.TGA"] = {
        **cattail,
    }

    # Chunk-baked aquatic texture upgrades (for world chunks like Second Waterfall 6_-5/6_-4)
    ch_pad = make_chunk_seerose_cutout_pbr(materials_dir)
    records["NW_MISC_SEEROSE_01.TGA"] = {
        **ch_pad,
        "two_sided": "flip",
        "foliage": {"anchor": "line", "wind": 0.0, "flutter": 0.0, "translucency": 0.46},
    }

    ch_w = make_chunk_blossom_cutout_pbr(materials_dir, "white")
    records["NW_MISC_SEEROSE_BLUETE_WEISS_01.TGA"] = {
        **ch_w,
        "two_sided": "flip",
        "foliage": {"anchor": "line", "wind": 0.0, "flutter": 0.0, "translucency": 0.65},
    }

    ch_r = make_chunk_blossom_cutout_pbr(materials_dir, "red")
    records["NW_MISC_SEEROSE_BLUETE_ROT_01.TGA"] = {
        **ch_r,
        "two_sided": "flip",
        "foliage": {"anchor": "line", "wind": 0.0, "flutter": 0.0, "translucency": 0.62},
    }

    return records


if __name__ == "__main__":
    import json

    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("/tmp/aquatic-pbr-test")
    recs = generate_all_pbr(out)
    print(json.dumps({k: v["albedo"] for k, v in recs.items()}, indent=2))
