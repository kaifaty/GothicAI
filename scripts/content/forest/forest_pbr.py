"""Procedural PBR texture generator (albedo, DXT5nm normal, ORM DDS) for 3D Forest Undergrowth & Bushes.

Generates clean, high-resolution, Central European Gothic-palette botanical PBR maps for opaque 3D
woodland bushes, ferns, conifer shrubs, meadow grass tufts, and forest herbs. Uses engine-native
DXT1/DXT5nm DDS mip chains via character_tool (`character-tool/src/character_tool/body/dds.py`)
and enables built-in `FoliageWind::AnchorAuto` wind + backlit sun translucency SSS.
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


def make_bark_pbr(out_dir: Path, size: int = 512) -> Dict[str, str]:
    """Woody shrub / sapling twig bark (u = around stem, v = along stem length)."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u, v = xx, yy

    n_macro = _fbm(u, v, 4, 4, 1101)
    n_micro = _fbm(u, v, 24, 3, 1207)
    warp = (n_macro - 0.5) * 0.14
    ridges = np.power(0.5 + 0.5 * np.sin((u + warp) * 2.0 * math.pi * 14.0), 1.8)
    lenticels = _smoothstep(0.76, 0.92, _value_noise_2d(u, v * 3.0, 16, 1303))
    moss = _smoothstep(0.68, 0.88, n_macro * 0.7 + n_micro * 0.3) * (1.0 - 0.5 * v)

    crevice = np.array([0.14, 0.10, 0.07], dtype=np.float32)
    ridge = np.array([0.28, 0.22, 0.16], dtype=np.float32)
    lenticel = np.array([0.36, 0.30, 0.23], dtype=np.float32)
    lichen = np.array([0.19, 0.25, 0.12], dtype=np.float32)

    albedo = crevice * (1.0 - ridges[..., None]) + ridge * ridges[..., None]
    albedo = albedo * (1.0 - 0.25 * lenticels[..., None]) + lenticel * (0.25 * lenticels[..., None])
    albedo = albedo * (1.0 - 0.32 * moss[..., None]) + lichen * (0.32 * moss[..., None])
    albedo = np.clip(albedo * (0.86 + 0.26 * n_micro[..., None]), 0.0, 1.0)

    height = 0.25 + 0.48 * ridges + 0.15 * n_micro + 0.08 * lenticels
    normal = _height_to_normal(height, strength=5.0)

    ao = np.clip(0.58 + 0.38 * ridges, 0.52, 0.98)
    rough = np.clip(0.88 - 0.09 * ridges + 0.05 * moss, 0.74, 0.94)
    metal = np.zeros_like(ao)
    orm = np.stack([ao, rough, metal], axis=2)
    return _write_pbr_set(out_dir, "own-forest-bark", albedo, normal, orm)


def make_broadleaf_pbr(out_dir: Path, variant: str, size: int = 512) -> Dict[str, str]:
    """Ovate woodland shrub leaf (u = across width [0..1], v = petiole base 0 -> apex tip 1)."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u, v = xx, yy

    seed_base = 2101 if variant == "hazel" else 2501
    n_macro = _fbm(u, v, 5, 4, seed_base)
    n_micro = _fbm(u, v, 20, 3, seed_base + 73)

    dx_mid = np.abs(u - 0.5)
    midrib = np.exp(-((dx_mid * 18.0) ** 2)) * (1.0 - 0.55 * v)
    # Herringbone pinnate lateral veins sweeping upward from midrib to leaf margin
    chevron = v * 9.5 - dx_mid * 5.2 + (n_macro - 0.5) * 0.45
    lat_vein = np.power(0.5 + 0.5 * np.cos(chevron * 2.0 * math.pi), 10.0)
    lat_vein *= _smoothstep(0.03, 0.16, dx_mid) * (1.0 - 0.30 * _smoothstep(0.82, 1.0, v))
    veins = np.clip(midrib * 0.92 + lat_vein * 0.58, 0.0, 1.0)

    if variant == "hazel":
        # Rich warm Central European Khorinis hazel/beech woodland green (sRGB)
        base_col = np.array([0.145, 0.235, 0.055], dtype=np.float32)
        mid_col = np.array([0.235, 0.345, 0.082], dtype=np.float32)
        tip_col = np.array([0.325, 0.435, 0.105], dtype=np.float32)
        vein_col = np.array([0.365, 0.465, 0.125], dtype=np.float32)
        margin_col = np.array([0.33, 0.26, 0.095], dtype=np.float32)
        slug = "own-forest-leaf-hazel"
        rough_base = 0.62
    else:
        # Deeper warm woodland hawthorn / bramble olive-green with subtle warm bronze rim
        base_col = np.array([0.115, 0.195, 0.048], dtype=np.float32)
        mid_col = np.array([0.185, 0.285, 0.072], dtype=np.float32)
        tip_col = np.array([0.265, 0.365, 0.092], dtype=np.float32)
        vein_col = np.array([0.305, 0.400, 0.110], dtype=np.float32)
        margin_col = np.array([0.32, 0.21, 0.09], dtype=np.float32)
        slug = "own-forest-leaf-dark"
        rough_base = 0.58

    grad = _smoothstep(0.05, 0.92, v + (n_macro - 0.5) * 0.18)
    leaf = base_col * (1.0 - grad[..., None]) + mid_col * grad[..., None]
    tip_mask = _smoothstep(0.55, 0.98, v + (n_macro - 0.5) * 0.15)
    leaf = leaf * (1.0 - 0.55 * tip_mask[..., None]) + tip_col * (0.55 * tip_mask[..., None])
    rim_mask = _smoothstep(0.36, 0.49, dx_mid + (n_macro - 0.5) * 0.08)
    leaf = leaf * (1.0 - 0.28 * rim_mask[..., None]) + margin_col * (0.28 * rim_mask[..., None])

    albedo = leaf * (1.0 - 0.28 * veins[..., None]) + vein_col * (0.28 * veins[..., None])
    albedo = np.clip(albedo * (0.88 + 0.22 * n_micro[..., None]), 0.0, 1.0)

    # Slight pillow puff between lateral veins + crisp midrib
    pillow = 0.08 * np.sin(chevron * 2.0 * math.pi) * (1.0 - lat_vein)
    height = 0.46 + 0.30 * veins + pillow + 0.06 * n_micro
    normal = _height_to_normal(height, strength=4.2)

    ao = np.clip(0.76 + 0.20 * v - 0.10 * (1.0 - veins) * 0.4, 0.62, 0.98)
    rough = np.clip(rough_base - 0.06 * veins + 0.06 * (n_macro - 0.5), 0.52, 0.72)
    metal = np.zeros_like(ao)
    orm = np.stack([ao, rough, metal], axis=2)
    return _write_pbr_set(out_dir, slug, albedo, normal, orm)


def make_fern_pbr(out_dir: Path, size: int = 512) -> Dict[str, str]:
    """Pinnate woodland fern frond & pinna texture (u = across width, v = base -> tip)."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u, v = xx, yy

    n_macro = _fbm(u, v, 5, 4, 3101)
    n_micro = _fbm(u, v, 24, 3, 3209)

    dx_mid = np.abs(u - 0.5)
    rachis = np.exp(-((dx_mid * 20.0) ** 2)) * (1.0 - 0.45 * v)
    # Fine serrated pinnule ribs angled out from the pinna midvein
    pinnules = np.power(0.5 + 0.5 * np.cos((v * 18.0 - dx_mid * 6.0) * 2.0 * math.pi), 6.0)
    pinnules *= _smoothstep(0.03, 0.14, dx_mid)
    veins = np.clip(rachis * 0.95 + pinnules * 0.55, 0.0, 1.0)

    stem_col = np.array([0.14, 0.22, 0.048], dtype=np.float32)
    deep_col = np.array([0.135, 0.250, 0.052], dtype=np.float32)
    lush_col = np.array([0.225, 0.370, 0.078], dtype=np.float32)
    tip_col = np.array([0.335, 0.465, 0.105], dtype=np.float32)
    vein_col = np.array([0.340, 0.455, 0.115], dtype=np.float32)

    grad = _smoothstep(0.0, 0.88, v + (n_macro - 0.5) * 0.16)
    base = deep_col * (1.0 - grad[..., None]) + lush_col * grad[..., None]
    tip_m = _smoothstep(0.62, 0.98, v)
    base = base * (1.0 - 0.52 * tip_m[..., None]) + tip_col * (0.52 * tip_m[..., None])
    base = base * (1.0 - 0.35 * rachis[..., None]) + stem_col * (0.35 * rachis[..., None])
    albedo = base * (1.0 - 0.24 * veins[..., None]) + vein_col * (0.24 * veins[..., None])
    albedo = np.clip(albedo * (0.87 + 0.24 * n_micro[..., None]), 0.0, 1.0)

    height = 0.44 + 0.32 * rachis + 0.22 * pinnules + 0.07 * n_micro
    normal = _height_to_normal(height, strength=4.4)

    ao = np.clip(0.72 + 0.24 * v - 0.12 * (1.0 - pinnules) * 0.35, 0.58, 0.98)
    rough = np.clip(0.62 - 0.06 * veins + 0.06 * (n_macro - 0.5), 0.52, 0.72)
    metal = np.zeros_like(ao)
    orm = np.stack([ao, rough, metal], axis=2)
    return _write_pbr_set(out_dir, "own-forest-fern", albedo, normal, orm)


def make_conifer_pbr(out_dir: Path, size: int = 512) -> Dict[str, str]:
    """Evergreen spruce/juniper needle spray texture (u = across spray, v = shoot base -> tip)."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u, v = xx, yy

    n_macro = _fbm(u, v, 6, 4, 4101)
    n_micro = _fbm(u, v, 28, 3, 4211)

    dx_mid = np.abs(u - 0.5)
    twig = np.exp(-((dx_mid * 22.0) ** 2)) * (1.0 - 0.5 * v)
    # Dense herringbone pine/spruce needle cluster grooves
    needles = np.power(0.5 + 0.5 * np.cos((v * 26.0 - dx_mid * 16.0 + (n_macro - 0.5) * 0.8) * 2.0 * math.pi), 3.0)
    needles *= _smoothstep(0.02, 0.10, dx_mid)

    twig_col = np.array([0.25, 0.18, 0.10], dtype=np.float32)
    deep_needle = np.array([0.095, 0.165, 0.055], dtype=np.float32)
    mid_needle = np.array([0.155, 0.250, 0.078], dtype=np.float32)
    spring_tip = np.array([0.245, 0.355, 0.102], dtype=np.float32)

    albedo = deep_needle * (1.0 - needles[..., None]) + mid_needle * needles[..., None]
    tip_m = _smoothstep(0.68, 0.98, v + (n_macro - 0.5) * 0.14)
    albedo = albedo * (1.0 - 0.58 * tip_m[..., None]) + spring_tip * (0.58 * tip_m[..., None])
    albedo = albedo * (1.0 - 0.72 * twig[..., None]) + twig_col * (0.72 * twig[..., None])
    albedo = np.clip(albedo * (0.86 + 0.26 * n_micro[..., None]), 0.0, 1.0)

    height = 0.30 + 0.42 * needles + 0.22 * twig + 0.08 * n_micro
    normal = _height_to_normal(height, strength=4.8)

    ao = np.clip(0.56 + 0.38 * needles + 0.10 * v, 0.50, 0.98)
    rough = np.clip(0.64 - 0.06 * needles + 0.12 * twig, 0.54, 0.78)
    metal = np.zeros_like(ao)
    orm = np.stack([ao, rough, metal], axis=2)
    return _write_pbr_set(out_dir, "own-forest-conifer", albedo, normal, orm)


def make_grass_pbr(out_dir: Path, size: int = 512) -> Dict[str, str]:
    """Parallel-veined tall woodland fescue/sedge grass blade texture."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u, v = xx, yy

    n_macro = _fbm(u, v, 5, 4, 5101)
    n_micro = _fbm(u, v, 20, 3, 5209)

    # Parallel longitudinal vascular ribs along blade
    ribs = 0.5 + 0.5 * np.cos((u - 0.5) * 2.0 * math.pi * 12.0 + (n_macro - 0.5) * 0.6)
    keel = np.exp(-(((u - 0.5) * 14.0) ** 2))

    sheath = np.array([0.30, 0.25, 0.10], dtype=np.float32)
    mid = np.array([0.225, 0.325, 0.082], dtype=np.float32)
    tip = np.array([0.345, 0.430, 0.115], dtype=np.float32)
    rib_col = np.array([0.29, 0.39, 0.105], dtype=np.float32)

    g1 = _smoothstep(0.02, 0.32, v)
    g2 = _smoothstep(0.55, 0.98, v + (n_macro - 0.5) * 0.15)
    base = sheath * (1.0 - g1[..., None]) + mid * g1[..., None]
    base = base * (1.0 - 0.65 * g2[..., None]) + tip * (0.65 * g2[..., None])
    albedo = base * (1.0 - 0.20 * ribs[..., None]) + rib_col * (0.20 * ribs[..., None])
    albedo = np.clip(albedo * (0.88 + 0.22 * n_micro[..., None]), 0.0, 1.0)

    height = 0.42 + 0.24 * ribs + 0.24 * keel + 0.06 * n_micro
    normal = _height_to_normal(height, strength=3.8)

    ao = np.clip(0.65 + 0.32 * _smoothstep(0.0, 0.35, v), 0.60, 0.98)
    rough = np.clip(0.62 - 0.06 * ribs + 0.06 * (1.0 - g1), 0.52, 0.72)
    metal = np.zeros_like(ao)
    orm = np.stack([ao, rough, metal], axis=2)
    return _write_pbr_set(out_dir, "own-forest-grass", albedo, normal, orm)


def make_blossom_pbr(out_dir: Path, size: int = 256) -> Dict[str, str]:
    """Soft cream/warm-gold woodland herb umbel & meadow seed plume texture."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u, v = xx, yy

    n_soft = _fbm(u, v, 6, 3, 6101)
    striation = 0.5 + 0.5 * np.sin((u - 0.5) * 32.0 + (n_soft - 0.5) * 2.0)

    heart = np.array([0.68, 0.56, 0.24], dtype=np.float32)
    petal = np.array([0.84, 0.80, 0.62], dtype=np.float32)
    tip = np.array([0.90, 0.87, 0.74], dtype=np.float32)

    g1 = _smoothstep(0.0, 0.45, v)
    g2 = _smoothstep(0.55, 1.0, v)
    albedo = heart * (1.0 - g1[..., None]) + petal * g1[..., None]
    albedo = albedo * (1.0 - 0.45 * g2[..., None]) + tip * (0.45 * g2[..., None])
    albedo = np.clip(albedo * (0.91 + 0.14 * striation[..., None]), 0.0, 1.0)

    height = 0.48 + 0.20 * striation + 0.12 * n_soft
    normal = _height_to_normal(height, strength=2.6)

    ao = np.clip(0.78 + 0.20 * v, 0.72, 0.98)
    rough = np.clip(0.50 - 0.08 * v, 0.38, 0.56)
    metal = np.zeros_like(ao)
    orm = np.stack([ao, rough, metal], axis=2)
    return _write_pbr_set(out_dir, "own-forest-blossom", albedo, normal, orm)


def make_berry_pbr(out_dir: Path, size: int = 256) -> Dict[str, str]:
    """Dark forest bramble blackberry/elderberry accent material."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u, v = xx, yy

    n_soft = _fbm(u, v, 8, 3, 7101)
    drupe = 0.5 + 0.5 * np.sin(u * 2.0 * math.pi * 6.0) * np.sin(v * 2.0 * math.pi * 6.0)

    dark = np.array([0.10, 0.045, 0.075], dtype=np.float32)
    bloom = np.array([0.22, 0.085, 0.135], dtype=np.float32)
    albedo = np.clip(dark * (1.0 - drupe[..., None]) + bloom * drupe[..., None] * (0.85 + 0.25 * n_soft[..., None]), 0.0, 1.0)

    height = 0.45 + 0.35 * drupe + 0.08 * n_soft
    normal = _height_to_normal(height, strength=3.4)

    ao = np.clip(0.72 + 0.25 * drupe, 0.65, 0.98)
    rough = np.clip(0.24 + 0.10 * (1.0 - drupe), 0.20, 0.36)
    metal = np.zeros_like(ao)
    orm = np.stack([ao, rough, metal], axis=2)
    return _write_pbr_set(out_dir, "own-forest-berry", albedo, normal, orm)


def generate_all_pbr(materials_dir: Path) -> Dict[str, dict]:
    """Generate all 8 forest undergrowth PBR DDS sets and return materials.json entries."""
    materials_dir.mkdir(parents=True, exist_ok=True)

    bark = make_bark_pbr(materials_dir)
    leaf_hazel = make_broadleaf_pbr(materials_dir, "hazel")
    leaf_dark = make_broadleaf_pbr(materials_dir, "dark")
    fern = make_fern_pbr(materials_dir)
    conifer = make_conifer_pbr(materials_dir)
    grass = make_grass_pbr(materials_dir)
    blossom = make_blossom_pbr(materials_dir)
    berry = make_berry_pbr(materials_dir)

    return {
        "OWN_FOREST_BARK.TGA": {
            **bark,
            "foliage": {"wind": 0.45, "flutter": 0.0, "translucency": 0.0, "anchor": "auto"},
        },
        "OWN_FOREST_LEAF_HAZEL.TGA": {
            **leaf_hazel,
            "two_sided": "flip",
            "foliage": {"wind": 0.90, "flutter": 1.05, "translucency": 0.42, "anchor": "auto"},
        },
        "OWN_FOREST_LEAF_DARK.TGA": {
            **leaf_dark,
            "two_sided": "flip",
            "foliage": {"wind": 0.85, "flutter": 1.00, "translucency": 0.36, "anchor": "auto"},
        },
        "OWN_FOREST_FERN.TGA": {
            **fern,
            "two_sided": "flip",
            "foliage": {"wind": 1.00, "flutter": 1.15, "translucency": 0.48, "anchor": "auto"},
        },
        "OWN_FOREST_CONIFER.TGA": {
            **conifer,
            "two_sided": "flip",
            "foliage": {"wind": 0.65, "flutter": 0.70, "translucency": 0.30, "anchor": "auto"},
        },
        "OWN_FOREST_GRASS.TGA": {
            **grass,
            "two_sided": "flip",
            "foliage": {"wind": 1.05, "flutter": 1.20, "translucency": 0.44, "anchor": "auto"},
        },
        "OWN_FOREST_BLOSSOM.TGA": {
            **blossom,
            "two_sided": "flip",
            "foliage": {"wind": 0.90, "flutter": 1.05, "translucency": 0.38, "anchor": "auto"},
        },
        "OWN_FOREST_BERRY.TGA": {
            **berry,
            "foliage": {"wind": 0.75, "flutter": 0.35, "translucency": 0.0, "anchor": "auto"},
        },
    }
