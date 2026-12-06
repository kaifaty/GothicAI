"""Procedural PBR texture & 1024x1024 DXT5 foliage atlas generator for 3D Forest Undergrowth & Bushes.

Generates:
  - 4 high-resolution (1024x1024) DXT5 alpha-masked botanical PBR atlases (SpeedTree / KCD II style)
    with morphological RGB edge dilation (zero mip halo), per-leaf 3D tangent-space normals, and
    layered depth AO:
      * OWN_FOREST_TWIG_HAZEL.TGA   (branched hazel/beech leafy twig spray, ~30 serrated leaves)
      * OWN_FOREST_TWIG_DARK.TGA    (dense hawthorn/bramble twig spray + dark forest berry clusters)
      * OWN_FOREST_FERN_FROND.TGA   (26-pair double-pinnate lacy European woodland fern frond)
      * OWN_FOREST_CONIFER_BOUGH.TGA (branched evergreen spruce/fir bough with hundreds of needles)
  - 4 opaque DXT1 PBR sets for real 3D woody bush trunks, 5-segment grass blades, wildflowers, berries:
      * OWN_FOREST_BARK.TGA, OWN_FOREST_GRASS.TGA, OWN_FOREST_BLOSSOM.TGA, OWN_FOREST_BERRY.TGA
"""
from __future__ import annotations

import math
import sys
from pathlib import Path
from typing import Dict, Optional, Tuple

import numpy as np

REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT / "character-tool" / "src"))
from character_tool.body.dds import write_dds  # noqa: E402

ALPHA_MASK_MATERIALS: set[str] = {
    "OWN_FOREST_TWIG_HAZEL.TGA",
    "OWN_FOREST_TWIG_DARK.TGA",
    "OWN_FOREST_FERN_FROND.TGA",
    "OWN_FOREST_CONIFER_BOUGH.TGA",
}


def _smoothstep(edge0: float | np.ndarray, edge1: float | np.ndarray, x: np.ndarray) -> np.ndarray:
    diff = edge1 - edge0
    if isinstance(diff, np.ndarray):
        safe = np.where(np.abs(diff) < 1e-8, 1e-8, diff)
    else:
        safe = diff if abs(diff) >= 1e-8 else 1e-8
    t = np.clip((x - edge0) / safe, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _value_noise_2d(u: np.ndarray, v: np.ndarray, freq: int, seed: int) -> np.ndarray:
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
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5 * strength
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5 * strength
    n = np.stack([-dx, -dy, np.ones_like(height)], axis=2).astype(np.float32)
    n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-8)
    return n


def _dilate_rgba_edges(rgb: np.ndarray, alpha: np.ndarray, passes: int = 24) -> np.ndarray:
    """Bleed opaque edge colors outward into transparent texels to eliminate mipmap & filtering fringes."""
    out = rgb.copy()
    filled = alpha > 0.12
    for _ in range(passes):
        if filled.all():
            break
        acc = np.zeros_like(out)
        cnt = np.zeros(alpha.shape, dtype=np.float32)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (1, 1), (-1, 1), (1, -1)):
            s_fill = np.roll(np.roll(filled, dy, axis=0), dx, axis=1)
            s_rgb = np.roll(np.roll(out, dy, axis=0), dx, axis=1)
            w = s_fill.astype(np.float32)
            acc += s_rgb * w[..., None]
            cnt += w
        grow = (~filled) & (cnt > 0.0)
        if not grow.any():
            break
        out[grow] = acc[grow] / cnt[grow][..., None]
        filled[grow] = True
    return out


def _write_pbr_set(
    out_dir: Path,
    slug: str,
    albedo: np.ndarray,
    normal: np.ndarray,
    orm: np.ndarray,
    preview_dir: Optional[Path] = None,
) -> Dict[str, str]:
    sub = out_dir / slug
    sub.mkdir(parents=True, exist_ok=True)
    write_dds(sub / "albedo.dds", albedo.astype(np.float32))
    write_dds(sub / "normal.dds", normal.astype(np.float32), normal=True)
    write_dds(sub / "orm.dds", orm.astype(np.float32))
    if preview_dir is not None:
        try:
            from PIL import Image

            preview_dir.mkdir(parents=True, exist_ok=True)
            if albedo.shape[2] == 4:
                # Composite over dark neutral backdrop so cutout silhouette is immediately visible
                bg = np.array([0.15, 0.17, 0.19], dtype=np.float32)
                a = albedo[..., 3:4]
                vis = albedo[..., :3] * a + bg * (1.0 - a)
            else:
                vis = albedo[..., :3]
            img = Image.fromarray(np.clip(vis * 255.0, 0, 255).astype(np.uint8), mode="RGB")
            img.save(preview_dir / f"atlas_{slug}.png")
        except ImportError:
            pass
    return {
        "albedo": f"{slug}/albedo.dds",
        "normal": f"{slug}/normal.dds",
        "orm": f"{slug}/orm.dds",
    }


# ---------------------------------------------------------------------------
# Botanical Atlas Canvas (Painter's Z-layered Albedo + Normal + ORM + Alpha)
# ---------------------------------------------------------------------------

class _AtlasCanvas:
    def __init__(self, size: int, seed: int) -> None:
        self.size = size
        yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
        self.u = xx
        self.v = yy  # painted bottom-up (v=0 base -> v=1 tip), flipped vertically in finalize() for DDS/glTF
        self.rgb = np.zeros((size, size, 3), dtype=np.float32)
        self.alpha = np.zeros((size, size), dtype=np.float32)
        self.normal = np.zeros((size, size, 3), dtype=np.float32)
        self.normal[..., 2] = 1.0
        self.ao = np.ones((size, size), dtype=np.float32)
        self.rough = np.full((size, size), 0.62, dtype=np.float32)
        self.n_macro = _fbm(self.u, self.v, 6, 4, seed)
        self.n_micro = _fbm(self.u, self.v, 28, 3, seed + 53)

    def paint_segment(
        self,
        p0: Tuple[float, float],
        p1: Tuple[float, float],
        r0: float,
        r1: float,
        col0: np.ndarray,
        col1: np.ndarray,
        rough: float = 0.84,
        ao_val: float = 0.72,
    ) -> None:
        """Rasterize a smooth tapered woody twig or fern rachis segment."""
        x0, y0 = p0
        x1, y1 = p1
        dx, dy = x1 - x0, y1 - y0
        l2 = max(dx * dx + dy * dy, 1e-8)
        rmax = max(r0, r1) + 4.0 / self.size
        ix0 = max(0, int((min(x0, x1) - rmax) * self.size))
        ix1 = min(self.size, int((max(x0, x1) + rmax) * self.size) + 2)
        iy0 = max(0, int((min(y0, y1) - rmax) * self.size))
        iy1 = min(self.size, int((max(y0, y1) + rmax) * self.size) + 2)
        if ix0 >= ix1 or iy0 >= iy1:
            return

        ux = self.u[iy0:iy1, ix0:ix1]
        vy = self.v[iy0:iy1, ix0:ix1]
        t = np.clip(((ux - x0) * dx + (vy - y0) * dy) / l2, 0.0, 1.0)
        px = x0 + dx * t
        py = y0 + dy * t
        ex = ux - px
        ey = vy - py
        dist = np.hypot(ex, ey)
        rad = r0 * (1.0 - t) + r1 * t
        aa = 1.6 / self.size
        cov = _smoothstep(rad + aa, rad - aa, dist)
        mask = cov > 0.02
        if not mask.any():
            return

        # Cylindrical normal across twig
        inv_r = 1.0 / np.maximum(rad, 1e-5)
        nx = np.clip(ex * inv_r, -0.85, 0.85)
        ny = np.clip(ey * inv_r, -0.85, 0.85)
        nz = np.sqrt(np.maximum(1.0 - nx * nx - ny * ny, 0.1))

        nm = self.n_micro[iy0:iy1, ix0:ix1]
        col = (col0 * (1.0 - t[..., None]) + col1 * t[..., None]) * (0.86 + 0.24 * nm[..., None])

        self._composite(iy0, iy1, ix0, ix1, cov, col, np.stack([nx, ny, nz], axis=2), np.full_like(cov, ao_val), np.full_like(cov, rough))

    def paint_serrated_leaf(
        self,
        base: Tuple[float, float],
        angle_rad: float,
        length: float,
        width: float,
        base_col: np.ndarray,
        mid_col: np.ndarray,
        tip_col: np.ndarray,
        vein_col: np.ndarray,
        teeth: int = 11,
        tooth_amp: float = 0.085,
        tilt_x: float = 0.0,
        tilt_y: float = 0.0,
        shade_mul: float = 1.0,
        ao_base: float = 0.82,
        rough_base: float = 0.60,
        edge_bronze: float = 0.0,
    ) -> None:
        """Rasterize one botanical serrated ovate woodland leaf with midrib, pinnate veins & 3D normal."""
        bx, by = base
        ca, sa = math.cos(angle_rad), math.sin(angle_rad)
        pad = max(length, width) * 1.18
        ix0 = max(0, int((bx - pad) * self.size))
        ix1 = min(self.size, int((bx + pad) * self.size) + 2)
        iy0 = max(0, int((by - pad) * self.size))
        iy1 = min(self.size, int((by + pad) * self.size) + 2)
        if ix0 >= ix1 or iy0 >= iy1:
            return

        dx = self.u[iy0:iy1, ix0:ix1] - bx
        dy = self.v[iy0:iy1, ix0:ix1] - by
        # Local leaf coordinates: s along length [0..1], w across half-width [-1..1]
        along = (dx * ca + dy * sa) / max(length, 1e-5)
        across = (-dx * sa + dy * ca) / max(width * 0.5, 1e-5)

        # Gentle organic midrib curvature
        curve = 0.07 * np.sin(np.clip(along, 0.0, 1.0) * math.pi) * (1.0 if tilt_x >= 0.0 else -1.0)
        w_rel = across - curve
        abs_w = np.abs(w_rel)

        # Ovate hazelnut/beech contour + serrated leaf teeth along upper 78% of margin
        s_clamped = np.clip(along, 0.0, 1.0)
        env = np.power(np.maximum(np.sin(np.power(s_clamped, 0.72) * math.pi), 0.0), 0.78)
        tooth = 1.0 + tooth_amp * np.sin(s_clamped * teeth * 2.0 * math.pi) * _smoothstep(0.14, 0.30, s_clamped) * (1.0 - _smoothstep(0.86, 1.0, s_clamped))
        half_profile = env * tooth

        # Signed distance to leaf boundary in normalized units
        aa = 2.4 / max(width * self.size, 10.0)
        inside_s = _smoothstep(-0.015, 0.025, along) * _smoothstep(1.015, 0.975, along)
        cov = _smoothstep(half_profile + aa, half_profile - aa, abs_w) * inside_s
        if not (cov > 0.02).any():
            return

        # Soft contact AO shadow cast onto whatever already lies beneath this leaf
        shadow_cov = _smoothstep(half_profile + 0.22, half_profile - 0.04, abs_w) * _smoothstep(-0.04, 0.06, along) * _smoothstep(1.06, 0.94, along)
        sub_ao = self.ao[iy0:iy1, ix0:ix1]
        sub_rgb = self.rgb[iy0:iy1, ix0:ix1]
        occ = 1.0 - 0.30 * shadow_cov * (1.0 - cov)
        sub_ao *= occ
        sub_rgb *= occ[..., None]

        # Botanical venation: crisp midrib + angled chevron lateral veins
        nm = self.n_micro[iy0:iy1, ix0:ix1]
        nM = self.n_macro[iy0:iy1, ix0:ix1]
        midrib = np.exp(-((w_rel * 13.0) ** 2)) * (1.0 - 0.55 * s_clamped)
        chevron = s_clamped * 7.5 - abs_w * 2.4 + (nM - 0.5) * 0.35
        lat_v = np.power(0.5 + 0.5 * np.cos(chevron * 2.0 * math.pi), 10.0) * _smoothstep(0.06, 0.22, abs_w) * (1.0 - 0.35 * _smoothstep(0.78, 1.0, s_clamped))
        veins = np.clip(midrib * 0.95 + lat_v * 0.58, 0.0, 1.0)

        # Leaf coloration: deep base -> lush mid -> sunlit tip + subtle russet margin
        g1 = _smoothstep(0.05, 0.55, s_clamped + (nM - 0.5) * 0.16)
        g2 = _smoothstep(0.52, 0.98, s_clamped + (nM - 0.5) * 0.14)
        col = base_col * (1.0 - g1[..., None]) + mid_col * g1[..., None]
        col = col * (1.0 - 0.62 * g2[..., None]) + tip_col * (0.62 * g2[..., None])
        if edge_bronze > 0.0:
            rim = _smoothstep(0.68, 0.96, abs_w / np.maximum(half_profile, 0.08))
            bronze = np.array([0.33, 0.20, 0.09], dtype=np.float32)
            col = col * (1.0 - edge_bronze * rim[..., None]) + bronze * (edge_bronze * rim[..., None])
        col = col * (1.0 - 0.28 * veins[..., None]) + vein_col * (0.28 * veins[..., None])
        col = np.clip(col * shade_mul * (0.88 + 0.22 * nm[..., None]), 0.0, 1.0)

        # Analytical 3D tangent-space normal: V-fold across midrib + pillow puff + per-leaf tilt
        fold_s = np.tanh(w_rel * 3.5) * 0.36
        puff = np.sin(chevron * 2.0 * math.pi) * 0.14
        # Rotate local leaf normal into atlas UV space
        ln_x = fold_s + puff * np.sign(w_rel)
        ln_y = (s_clamped - 0.45) * 0.22 - puff * 0.5
        nx = np.clip(ln_y * ca - ln_x * sa + tilt_x, -0.78, 0.78)
        ny = np.clip(ln_y * sa + ln_x * ca + tilt_y, -0.78, 0.78)
        nz = np.sqrt(np.maximum(1.0 - nx * nx - ny * ny, 0.18))

        ao = np.clip(ao_base + 0.16 * s_clamped - 0.10 * (1.0 - veins) * 0.35, 0.55, 0.98)
        rough = np.clip(rough_base - 0.06 * veins + 0.07 * (nM - 0.5), 0.50, 0.74)
        self._composite(iy0, iy1, ix0, ix1, cov, col, np.stack([nx, ny, nz], axis=2), ao, rough)

    def paint_berry(self, center: Tuple[float, float], radius: float) -> None:
        cx, cy = center
        pad = radius * 1.4
        ix0 = max(0, int((cx - pad) * self.size))
        ix1 = min(self.size, int((cx + pad) * self.size) + 2)
        iy0 = max(0, int((cy - pad) * self.size))
        iy1 = min(self.size, int((cy + pad) * self.size) + 2)
        if ix0 >= ix1 or iy0 >= iy1:
            return
        dx = (self.u[iy0:iy1, ix0:ix1] - cx) / max(radius, 1e-5)
        dy = (self.v[iy0:iy1, ix0:ix1] - cy) / max(radius, 1e-5)
        r = np.hypot(dx, dy)
        cov = _smoothstep(1.05, 0.85, r)
        if not (cov > 0.02).any():
            return
        nx = np.clip(dx * 0.85, -0.9, 0.9)
        ny = np.clip(dy * 0.85, -0.9, 0.9)
        nz = np.sqrt(np.maximum(1.0 - nx * nx - ny * ny, 0.1))
        col = np.zeros((*r.shape, 3), dtype=np.float32)
        col[..., 0] = 0.14 + 0.10 * nz
        col[..., 1] = 0.05 + 0.04 * nz
        col[..., 2] = 0.09 + 0.06 * nz
        self._composite(iy0, iy1, ix0, ix1, cov, col, np.stack([nx, ny, nz], axis=2), np.full_like(r, 0.85), np.full_like(r, 0.28))

    def _composite(
        self,
        iy0: int,
        iy1: int,
        ix0: int,
        ix1: int,
        cov: np.ndarray,
        col: np.ndarray,
        nrm: np.ndarray,
        ao: np.ndarray,
        rough: np.ndarray,
    ) -> None:
        a = cov[..., None]
        self.rgb[iy0:iy1, ix0:ix1] = self.rgb[iy0:iy1, ix0:ix1] * (1.0 - a) + col * a
        self.normal[iy0:iy1, ix0:ix1] = self.normal[iy0:iy1, ix0:ix1] * (1.0 - a) + nrm * a
        self.ao[iy0:iy1, ix0:ix1] = self.ao[iy0:iy1, ix0:ix1] * (1.0 - cov) + ao * cov
        self.rough[iy0:iy1, ix0:ix1] = self.rough[iy0:iy1, ix0:ix1] * (1.0 - cov) + rough * cov
        self.alpha[iy0:iy1, ix0:ix1] = np.clip(self.alpha[iy0:iy1, ix0:ix1] + cov * (1.0 - self.alpha[iy0:iy1, ix0:ix1]), 0.0, 1.0)

    def finalize(self) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
        rgb_dilated = _dilate_rgba_edges(self.rgb, self.alpha, passes=24)
        albedo_rgba = np.concatenate([np.clip(rgb_dilated, 0.0, 1.0), np.clip(self.alpha[..., None], 0.0, 1.0)], axis=2)
        nrm = self.normal / np.maximum(np.linalg.norm(self.normal, axis=2, keepdims=True), 1e-6)
        # Dilate normals slightly too so filtered edge normals stay valid
        nrm_dil = _dilate_rgba_edges(nrm * 0.5 + 0.5, self.alpha, passes=8) * 2.0 - 1.0
        nrm_dil /= np.maximum(np.linalg.norm(nrm_dil, axis=2, keepdims=True), 1e-6)
        orm = np.stack([np.clip(self.ao, 0.45, 1.0), np.clip(self.rough, 0.25, 0.94), np.zeros_like(self.ao)], axis=2)
        # Flip vertically so row 0 is tip (glTF v=0 / Blender UV v=1) and bottom row is base (glTF v=1 / Blender UV v=0)
        albedo_rgba = albedo_rgba[::-1].copy()
        nrm_dil = nrm_dil[::-1].copy()
        nrm_dil[..., 1] = -nrm_dil[..., 1]
        orm = orm[::-1].copy()
        return albedo_rgba, nrm_dil, orm


# ---------------------------------------------------------------------------
# 4 High-Res DXT5 Botanical Atlases
# ---------------------------------------------------------------------------

def make_twig_atlas_pbr(
    out_dir: Path,
    variant: str,
    size: int = 1024,
    preview_dir: Optional[Path] = None,
) -> Dict[str, str]:
    """Generate a dense branching leafy hazel or hawthorn/bramble twig spray atlas (1024x1024 DXT5)."""
    seed = 8101 if variant == "hazel" else 8501
    rng = np.random.default_rng(seed)
    c = _AtlasCanvas(size, seed)

    bark0 = np.array([0.20, 0.14, 0.09], dtype=np.float32)
    bark1 = np.array([0.27, 0.21, 0.13], dtype=np.float32)

    if variant == "hazel":
        slug = "own-forest-twig-hazel"
        # Calibrated directly to original Gothic 2 Khorinis NW_NATURE_LEAVE_01 / LEAVE_03 (H~63 deg warm golden-olive)
        base_col = np.array([0.175, 0.205, 0.042], dtype=np.float32)
        mid_col = np.array([0.310, 0.345, 0.078], dtype=np.float32)
        tip_col = np.array([0.445, 0.455, 0.148], dtype=np.float32)
        vein_col = np.array([0.470, 0.480, 0.165], dtype=np.float32)
        rough_base = 0.62
        edge_bronze = 0.14
        leaf_scale = 1.04
    else:
        slug = "own-forest-twig-dark"
        # Calibrated to Gothic 2 NW_NATURE_BRANCH_07 / MOWOBUSH01 / MOWOBUSH04 (warm deep forest-olive)
        base_col = np.array([0.115, 0.145, 0.038], dtype=np.float32)
        mid_col = np.array([0.210, 0.248, 0.068], dtype=np.float32)
        tip_col = np.array([0.320, 0.345, 0.110], dtype=np.float32)
        vein_col = np.array([0.350, 0.375, 0.128], dtype=np.float32)
        rough_base = 0.58
        edge_bronze = 0.26
        leaf_scale = 0.94

    # 1. Central slightly-wavy woody twig stem + 4 side branchlets
    spine = [
        (0.50, 0.01),
        (0.492, 0.22),
        (0.510, 0.46),
        (0.496, 0.70),
        (0.502, 0.91),
    ]
    rads = [0.014, 0.011, 0.0085, 0.0065, 0.0038]
    for i in range(len(spine) - 1):
        c.paint_segment(spine[i], spine[i + 1], rads[i], rads[i + 1], bark0, bark1)

    branchlets = [
        # (start_pt, end_pt, r0, r1, num_leaves_along)
        ((0.494, 0.18), (0.20, 0.38), 0.008, 0.0035, 5),
        ((0.498, 0.24), (0.80, 0.44), 0.008, 0.0035, 5),
        ((0.506, 0.42), (0.18, 0.66), 0.007, 0.0032, 5),
        ((0.504, 0.48), (0.82, 0.70), 0.007, 0.0032, 5),
        ((0.498, 0.66), (0.27, 0.84), 0.0055, 0.0028, 4),
        ((0.500, 0.69), (0.73, 0.86), 0.0055, 0.0028, 4),
    ]
    for b0, b1, r0, r1, _ in branchlets:
        c.paint_segment(b0, b1, r0, r1, bark0, bark1)

    # 2. Layer A (lower/background leaves, slightly darker interior AO for natural bush depth)
    def add_leaves_on_branch(b0: Tuple[float, float], b1: Tuple[float, float], n_leaves: int, depth_layer: int) -> None:
        dx, dy = b1[0] - b0[0], b1[1] - b0[1]
        base_ang = math.atan2(dy, dx)
        for k in range(n_leaves):
            frac = 0.22 + 0.76 * (k / max(n_leaves - 1, 1))
            px = b0[0] + dx * frac
            py = b0[1] + dy * frac
            side_sign = -1.0 if (k % 2 == 0) else 1.0
            ang = base_ang + side_sign * float(rng.uniform(0.52, 0.92)) + float(rng.uniform(-0.14, 0.14))
            sc = leaf_scale * (0.95 - 0.22 * frac) * float(rng.uniform(0.86, 1.15))
            shade = (0.82 if depth_layer == 0 else 1.0) * float(rng.uniform(0.88, 1.12))
            c.paint_serrated_leaf(
                base=(px, py),
                angle_rad=ang,
                length=0.175 * sc,
                width=0.118 * sc,
                base_col=base_col,
                mid_col=mid_col,
                tip_col=tip_col,
                vein_col=vein_col,
                teeth=10 if variant == "hazel" else 12,
                tooth_amp=0.052 if variant == "hazel" else 0.072,
                tilt_x=float(rng.uniform(-0.28, 0.28)),
                tilt_y=float(rng.uniform(-0.22, 0.22)),
                shade_mul=shade,
                ao_base=0.72 if depth_layer == 0 else 0.86,
                rough_base=rough_base,
                edge_bronze=edge_bronze,
            )
        # Terminal leaf at tip of each side branchlet
        c.paint_serrated_leaf(
            base=b1,
            angle_rad=base_ang + float(rng.uniform(-0.18, 0.18)),
            length=0.155 * leaf_scale,
            width=0.105 * leaf_scale,
            base_col=base_col,
            mid_col=mid_col,
            tip_col=tip_col,
            vein_col=vein_col,
            teeth=10,
            tooth_amp=0.09,
            tilt_x=float(rng.uniform(-0.2, 0.2)),
            tilt_y=float(rng.uniform(-0.2, 0.2)),
            shade_mul=float(rng.uniform(0.95, 1.10)),
            ao_base=0.88,
            rough_base=rough_base,
            edge_bronze=edge_bronze,
        )

    for idx, (b0, b1, _r0, _r1, n_l) in enumerate(branchlets):
        add_leaves_on_branch(b0, b1, n_l, depth_layer=0 if idx < 2 else 1)

    # 3. Main central stem leaves + dense lush crown leaves filling the heart of the spray
    for k in range(8):
        frac = 0.14 + 0.80 * (k / 7.0)
        px = 0.50 + float(rng.uniform(-0.015, 0.015))
        py = 0.08 + 0.82 * frac
        side = -1.0 if (k % 2 == 0) else 1.0
        ang = math.pi * 0.5 + side * float(rng.uniform(0.32, 0.88))
        sc = leaf_scale * (1.02 - 0.24 * frac) * float(rng.uniform(0.90, 1.14))
        c.paint_serrated_leaf(
            base=(px, py),
            angle_rad=ang,
            length=0.195 * sc,
            width=0.132 * sc,
            base_col=base_col,
            mid_col=mid_col,
            tip_col=tip_col,
            vein_col=vein_col,
            teeth=11,
            tooth_amp=0.09,
            tilt_x=float(rng.uniform(-0.25, 0.25)),
            tilt_y=float(rng.uniform(-0.20, 0.20)),
            shade_mul=float(rng.uniform(0.92, 1.12)),
            ao_base=0.88,
            rough_base=rough_base,
            edge_bronze=edge_bronze,
        )

    # Terminal crown apex leaves
    for off in (-0.30, 0.0, 0.30):
        c.paint_serrated_leaf(
            base=(0.50, 0.85),
            angle_rad=math.pi * 0.5 + off,
            length=0.150 * leaf_scale,
            width=0.102 * leaf_scale,
            base_col=mid_col,
            mid_col=tip_col,
            tip_col=np.clip(tip_col * 1.10, 0.0, 1.0),
            vein_col=vein_col,
            teeth=9,
            tooth_amp=0.08,
            tilt_x=off * 0.4,
            tilt_y=0.15,
            shade_mul=1.04,
            ao_base=0.92,
            rough_base=rough_base,
            edge_bronze=edge_bronze * 0.6,
        )

    # Dark wild blackberries nestled on the dark bramble/hawthorn twig
    if variant == "dark":
        for bx, by in ((0.44, 0.36), (0.57, 0.52), (0.39, 0.63), (0.61, 0.72)):
            for _ in range(4):
                c.paint_berry((bx + float(rng.uniform(-0.018, 0.018)), by + float(rng.uniform(-0.018, 0.018))), 0.015)

    albedo, normal, orm = c.finalize()
    return _write_pbr_set(out_dir, slug, albedo, normal, orm, preview_dir=preview_dir)


def make_fern_frond_atlas_pbr(
    out_dir: Path,
    size: int = 1024,
    preview_dir: Optional[Path] = None,
) -> Dict[str, str]:
    """Generate a botanical 26-pair double-pinnate lacy woodland fern frond atlas (1024x1024 DXT5)."""
    rng = np.random.default_rng(9101)
    c = _AtlasCanvas(size, 9101)

    # Calibrated directly to original Gothic 2 NW_NATURE_FARN_01 (med RGB 0.35,0.36,0.13; hi80 0.52,0.53,0.26; H=62 deg)
    rachis0 = np.array([0.220, 0.210, 0.068], dtype=np.float32)
    rachis1 = np.array([0.340, 0.345, 0.115], dtype=np.float32)
    deep_col = np.array([0.205, 0.225, 0.055], dtype=np.float32)
    lush_col = np.array([0.335, 0.355, 0.118], dtype=np.float32)
    tip_col = np.array([0.475, 0.485, 0.210], dtype=np.float32)
    vein_col = np.array([0.455, 0.465, 0.190], dtype=np.float32)

    # Central gracefully tapered rachis (v = 0.00 .. 0.97)
    spine = [(0.50, 0.0), (0.498, 0.30), (0.503, 0.65), (0.500, 0.96)]
    rads = [0.010, 0.0075, 0.0045, 0.002]
    for i in range(len(spine) - 1):
        c.paint_segment(spine[i], spine[i + 1], rads[i], rads[i + 1], rachis0, rachis1, rough=0.66, ao_val=0.76)

    # 23 pairs of airy feathery bilateral pinnae with deeply serrated lacy pinnules matching NW_NATURE_FARN_01
    num_pairs = 23
    for k in range(num_pairs):
        frac = k / (num_pairs - 1)
        vy = 0.07 + 0.88 * frac
        env = math.sin(math.pow(frac, 0.56) * math.pi * 0.95 + 0.16)
        pinna_len = 0.45 * max(env, 0.07) * float(rng.uniform(0.95, 1.05))
        pinna_w = max(0.015, min(0.038, pinna_len * (0.125 + 0.030 * (1.0 - frac))))
        n_lobes = max(5, int(round(pinna_len * 36.0)))

        for sign in (-1.0, 1.0):
            # Pinnae sweep gracefully forward toward frond apex (~18..32 deg)
            sweep = 0.24 + 0.28 * frac + float(rng.uniform(-0.04, 0.04))
            ang = (0.0 + sweep) if sign > 0 else (math.pi - sweep)
            c.paint_serrated_leaf(
                base=(0.50 + sign * 0.003, vy),
                angle_rad=ang,
                length=pinna_len,
                width=pinna_w,
                base_col=deep_col,
                mid_col=lush_col,
                tip_col=tip_col,
                vein_col=vein_col,
                teeth=n_lobes,
                tooth_amp=0.32,  # deep feathery pinnule notches matching NW_NATURE_FARN_01!
                tilt_x=sign * 0.16,
                tilt_y=0.10,
                shade_mul=float(rng.uniform(0.92, 1.08)),
                ao_base=0.80 + 0.12 * frac,
                rough_base=0.62,
                edge_bronze=0.12 + 0.08 * frac,
            )

    # Delicate feathered terminal frond apex
    c.paint_serrated_leaf(
        base=(0.50, 0.93),
        angle_rad=math.pi * 0.5,
        length=0.075,
        width=0.036,
        base_col=lush_col,
        mid_col=tip_col,
        tip_col=tip_col,
        vein_col=vein_col,
        teeth=5,
        tooth_amp=0.20,
        shade_mul=1.04,
        ao_base=0.92,
        rough_base=0.60,
    )

    albedo, normal, orm = c.finalize()
    return _write_pbr_set(out_dir, "own-forest-fern-frond", albedo, normal, orm, preview_dir=preview_dir)


def make_conifer_bough_atlas_pbr(
    out_dir: Path,
    size: int = 1024,
    preview_dir: Optional[Path] = None,
) -> Dict[str, str]:
    """Generate a branched European spruce/fir evergreen bough atlas with hundreds of crisp needles."""
    rng = np.random.default_rng(9501)
    c = _AtlasCanvas(size, 9501)

    twig0 = np.array([0.25, 0.17, 0.10], dtype=np.float32)
    twig1 = np.array([0.32, 0.23, 0.14], dtype=np.float32)
    deep_n = np.array([0.105, 0.145, 0.042], dtype=np.float32)
    mid_n = np.array([0.195, 0.245, 0.068], dtype=np.float32)
    spring_n = np.array([0.320, 0.360, 0.108], dtype=np.float32)

    def paint_needled_shoot(p0: Tuple[float, float], p1: Tuple[float, float], r0: float, r1: float, n_pairs: int, n_len: float) -> None:
        dx, dy = p1[0] - p0[0], p1[1] - p0[1]
        ang0 = math.atan2(dy, dx)
        # First draw needles underneath, then twig, then upper needles for 3D cylindrical bough fullness
        for k in range(n_pairs):
            frac = 0.08 + 0.90 * (k / max(n_pairs - 1, 1))
            px = p0[0] + dx * frac
            py = p0[1] + dy * frac
            taper = 1.0 - 0.45 * (frac ** 1.4)
            col_tip = mid_n * (1.0 - frac) + spring_n * frac
            for sign in (-1.0, 1.0):
                n_ang = ang0 + sign * float(rng.uniform(0.45, 0.85))
                l_n = n_len * taper * float(rng.uniform(0.84, 1.16))
                e = (px + math.cos(n_ang) * l_n, py + math.sin(n_ang) * l_n)
                c.paint_segment((px, py), e, 0.0055, 0.0020, deep_n, col_tip, rough=0.60, ao_val=0.72 + 0.20 * frac)
        c.paint_segment(p0, p1, r0, r1, twig0, twig1, rough=0.84, ao_val=0.70)
        for k in range(0, n_pairs, 2):
            frac = 0.12 + 0.84 * (k / max(n_pairs - 1, 1))
            px = p0[0] + dx * frac
            py = p0[1] + dy * frac
            taper = 0.9 - 0.35 * frac
            col_tip = mid_n * (1.0 - frac) + spring_n * frac
            n_ang = ang0 + float(rng.uniform(-0.36, 0.36))
            l_n = n_len * 0.78 * taper
            e = (px + math.cos(n_ang) * l_n, py + math.sin(n_ang) * l_n)
            c.paint_segment((px, py), e, 0.0050, 0.0018, mid_n, col_tip, rough=0.58, ao_val=0.86)

    # Side branchlets + central leader shoot
    side_shoots = [
        ((0.50, 0.16), (0.14, 0.44), 0.009, 0.004, 24, 0.115),
        ((0.50, 0.18), (0.86, 0.46), 0.009, 0.004, 24, 0.115),
        ((0.50, 0.38), (0.16, 0.68), 0.008, 0.0035, 22, 0.105),
        ((0.50, 0.40), (0.84, 0.70), 0.008, 0.0035, 22, 0.105),
        ((0.50, 0.60), (0.26, 0.84), 0.007, 0.003, 18, 0.092),
        ((0.50, 0.62), (0.74, 0.86), 0.007, 0.003, 18, 0.092),
    ]
    for p0, p1, r0, r1, npairs, nlen in side_shoots:
        paint_needled_shoot(p0, p1, r0, r1, npairs, nlen)
    paint_needled_shoot((0.50, 0.02), (0.50, 0.94), 0.013, 0.004, 34, 0.110)

    albedo, normal, orm = c.finalize()
    return _write_pbr_set(out_dir, "own-forest-conifer-bough", albedo, normal, orm, preview_dir=preview_dir)


# ---------------------------------------------------------------------------
# 4 Opaque DXT1 PBR Sets (Woody Bark, Grass, Wildflower Blossom, Berry)
# ---------------------------------------------------------------------------

def make_bark_pbr(out_dir: Path, size: int = 512) -> Dict[str, str]:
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
    orm = np.stack([ao, rough, np.zeros_like(ao)], axis=2)
    return _write_pbr_set(out_dir, "own-forest-bark", albedo, normal, orm)


def make_grass_pbr(out_dir: Path, size: int = 512) -> Dict[str, str]:
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size
    u, v = xx, yy
    n_macro = _fbm(u, v, 5, 4, 5101)
    n_micro = _fbm(u, v, 20, 3, 5209)
    ribs = 0.5 + 0.5 * np.cos((u - 0.5) * 2.0 * math.pi * 12.0 + (n_macro - 0.5) * 0.6)
    keel = np.exp(-(((u - 0.5) * 14.0) ** 2))

    sheath = np.array([0.28, 0.23, 0.09], dtype=np.float32)
    mid = np.array([0.265, 0.295, 0.088], dtype=np.float32)
    tip = np.array([0.420, 0.425, 0.155], dtype=np.float32)
    rib_col = np.array([0.340, 0.355, 0.115], dtype=np.float32)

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
    orm = np.stack([ao, rough, np.zeros_like(ao)], axis=2)
    return _write_pbr_set(out_dir, "own-forest-grass", albedo, normal, orm)


def make_blossom_pbr(out_dir: Path, size: int = 256) -> Dict[str, str]:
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
    rough = np.clip(0.58 - 0.08 * v, 0.46, 0.64)
    orm = np.stack([ao, rough, np.zeros_like(ao)], axis=2)
    return _write_pbr_set(out_dir, "own-forest-blossom", albedo, normal, orm)


def make_berry_pbr(out_dir: Path, size: int = 256) -> Dict[str, str]:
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
    orm = np.stack([ao, rough, np.zeros_like(ao)], axis=2)
    return _write_pbr_set(out_dir, "own-forest-berry", albedo, normal, orm)


def generate_all_pbr(materials_dir: Path, atlas_size: int = 1024, preview_dir: Optional[Path] = None) -> Dict[str, dict]:
    """Generate all 8 forest undergrowth PBR DDS sets (4 DXT5 atlases + 4 DXT1 opaque)."""
    materials_dir.mkdir(parents=True, exist_ok=True)

    bark = make_bark_pbr(materials_dir)
    twig_hazel = make_twig_atlas_pbr(materials_dir, "hazel", size=atlas_size, preview_dir=preview_dir)
    twig_dark = make_twig_atlas_pbr(materials_dir, "dark", size=atlas_size, preview_dir=preview_dir)
    fern_frond = make_fern_frond_atlas_pbr(materials_dir, size=atlas_size, preview_dir=preview_dir)
    conifer_bough = make_conifer_bough_atlas_pbr(materials_dir, size=atlas_size, preview_dir=preview_dir)
    grass = make_grass_pbr(materials_dir)
    blossom = make_blossom_pbr(materials_dir)
    berry = make_berry_pbr(materials_dir)

    return {
        "OWN_FOREST_BARK.TGA": {
            **bark,
            "foliage": {"wind": 0.45, "flutter": 0.0, "translucency": 0.0, "anchor": "auto"},
        },
        "OWN_FOREST_TWIG_HAZEL.TGA": {
            **twig_hazel,
            "two_sided": "flip",
            "foliage": {"wind": 0.90, "flutter": 1.08, "translucency": 0.44, "anchor": "auto"},
        },
        "OWN_FOREST_TWIG_DARK.TGA": {
            **twig_dark,
            "two_sided": "flip",
            "foliage": {"wind": 0.85, "flutter": 1.00, "translucency": 0.38, "anchor": "auto"},
        },
        "OWN_FOREST_FERN_FROND.TGA": {
            **fern_frond,
            "two_sided": "flip",
            "foliage": {"wind": 1.00, "flutter": 1.15, "translucency": 0.48, "anchor": "auto"},
        },
        "OWN_FOREST_CONIFER_BOUGH.TGA": {
            **conifer_bough,
            "two_sided": "flip",
            "foliage": {"wind": 0.65, "flutter": 0.72, "translucency": 0.32, "anchor": "auto"},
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
