"""Generate canonical 4-zone dynamic facial wrinkle maps for ICT-FaceKit heads.

Matches OpenGothic's SkinWrinkle contract
(reports/render-features/2026-12-01-skin-wrinkles/README.md, shader/materials/skin_wrinkle.glsl):
  - skin_wrinkle_mask.png   : RGBA 2048x1024 (left 1024x1024 = M_Face, right = M_BackHead zero).
                              R = forehead (browInnerUp / browOuterUp*),
                              G = glabella + radix nasi (browDown* / noseSneer*),
                              B = crows_feet + under-eye (eyeSquint* / cheekSquint*),
                              A = nasolabial + bunny lines (mouthSmile* / noseSneer*).
  - skin_wrinkle_normal.png : DXT5nm tangent normal (R=G=B=Y, A=X<=254) from a physical
                              multi-scale groove-plus-pillowing-ridge height field with subtle
                              anatomical asymmetry.

No separate wrinkle ORM is needed: OpenGothic's `applySkinWrinkle` derives crease cavity AO and
subtle crease darkening directly from `length(wn.xy) * w`, which stays strictly zero on smooth
skin and preserves the base skin's T-zone roughness without ever showing mask boundaries.

All coordinates are defined in canonical ICT M_Face UV space ([0..2048] x [0..2048], top-left origin)
and automatically scaled to the requested output resolution (default 2048x1024 -> 1024x1024 per half),
so the same module serves PC_HERO and any future ICT-FaceKit NPC.

Usage:
  python ict_wrinkles.py <out_dir> [--size 1024] [--age 1.0] [--seed 7]
"""
from __future__ import annotations

import os
import sys

import numpy as np


def default_wrinkle_zones() -> list[dict]:
    """Canonical 4-zone ARKit driver table for head.face.json (matches R, G, B, A mask order)."""
    return [
        {
            'name': 'forehead',
            'drivers': {
                'browInnerUp': 0.90,
                'browOuterUpLeft': 0.45,
                'browOuterUpRight': 0.45,
            },
        },
        {
            'name': 'glabella',
            'drivers': {
                'browDownLeft': 0.62,
                'browDownRight': 0.62,
                'noseSneerLeft': 0.25,
                'noseSneerRight': 0.25,
            },
        },
        {
            'name': 'crows_feet',
            'drivers': {
                'eyeSquintLeft': 0.58,
                'eyeSquintRight': 0.58,
                'cheekSquintLeft': 0.35,
                'cheekSquintRight': 0.35,
            },
        },
        {
            'name': 'nasolabial',
            'drivers': {
                'mouthSmileLeft': 0.58,
                'mouthSmileRight': 0.58,
                'noseSneerLeft': 0.42,
                'noseSneerRight': 0.42,
                'cheekSquintLeft': 0.20,
                'cheekSquintRight': 0.20,
            },
        },
    ]


def _smooth_noise(h: int, w: int, sigma: float, rng: np.random.Generator) -> np.ndarray:
    """Zero-mean unit-std smooth 2D noise field for organic crease waviness."""
    from scipy import ndimage
    n = ndimage.gaussian_filter(rng.standard_normal((h, w)).astype(np.float32), sigma=sigma)
    std = float(n.std())
    return n / max(std, 1e-6)


def _fold_profile(signed_dist: np.ndarray, sigma: float, ridge: float = 0.40) -> np.ndarray:
    """Two-scale compressed-dermis fold profile: soft broad cushion + finer central groove."""
    ad = np.abs(signed_dist)
    groove_core = np.exp(-0.5 * (ad / sigma) ** 2)
    groove_broad = 0.45 * np.exp(-0.5 * (ad / (1.85 * sigma)) ** 2)
    pillow = ridge * np.exp(-0.5 * ((ad - 2.05 * sigma) / (1.25 * sigma)) ** 2)
    return (-0.72 * groove_core - groove_broad + pillow).astype(np.float32)


def _add_polyline_crease(
    height: np.ndarray,
    xs: np.ndarray,
    ys: np.ndarray,
    pts_2048: list[tuple[float, float]],
    sigma_2048: float,
    depth: float,
    taper: float = 0.26,
    ridge: float = 0.40,
) -> None:
    """Stamp an organic variable-depth curved crease defined by control points in 2048x2048 M_Face space."""
    pts = np.asarray(pts_2048, dtype=np.float32)
    seg_lens = np.linalg.norm(np.diff(pts, axis=0), axis=1)
    cum = np.concatenate([[0.0], np.cumsum(seg_lens)])
    total = float(cum[-1])
    if total < 1e-3:
        return
    n_samples = max(int(total / 4.0), 16)
    s_dense = np.linspace(0.0, total, n_samples, dtype=np.float32)
    cx = np.interp(s_dense, cum, pts[:, 0])
    cy = np.interp(s_dense, cum, pts[:, 1])
    t_dense = s_dense / total

    pad = sigma_2048 * 5.2
    x0, x1 = float(cx.min() - pad), float(cx.max() + pad)
    y0, y1 = float(cy.min() - pad), float(cy.max() + pad)
    h_img, w_img = height.shape
    ix0 = max(0, int(np.floor(x0 * w_img / 2048.0)))
    ix1 = min(w_img, int(np.ceil(x1 * w_img / 2048.0)) + 1)
    iy0 = max(0, int(np.floor(y0 * h_img / 2048.0)))
    iy1 = min(h_img, int(np.ceil(y1 * h_img / 2048.0)) + 1)
    if ix0 >= ix1 or iy0 >= iy1:
        return

    sub_x = xs[iy0:iy1, ix0:ix1]
    sub_y = ys[iy0:iy1, ix0:ix1]
    best_d2 = np.full(sub_x.shape, np.inf, dtype=np.float32)
    best_t = np.zeros(sub_x.shape, dtype=np.float32)

    for k in range(len(cx) - 1):
        ax, ay = float(cx[k]), float(cy[k])
        bx, by = float(cx[k + 1]), float(cy[k + 1])
        vx, vy = bx - ax, by - ay
        vv = vx * vx + vy * vy
        if vv < 1e-6:
            continue
        u = np.clip(((sub_x - ax) * vx + (sub_y - ay) * vy) / vv, 0.0, 1.0)
        dx = sub_x - (ax + u * vx)
        dy = sub_y - (ay + u * vy)
        d2 = dx * dx + dy * dy
        closer = d2 < best_d2
        if closer.any():
            best_d2[closer] = d2[closer]
            best_t[closer] = float(t_dense[k]) + u[closer] * float(t_dense[k + 1] - t_dense[k])

    dist = np.sqrt(best_d2)
    env = np.clip(best_t / max(taper, 1e-3), 0.0, 1.0) * np.clip((1.0 - best_t) / max(taper, 1e-3), 0.0, 1.0)
    env = env * env * (3.0 - 2.0 * env)
    sig_eff = sigma_2048 * (0.72 + 0.28 * env)
    dh = _fold_profile(dist, sig_eff, ridge=ridge)
    height[iy0:iy1, ix0:ix1] += dh * env * depth


def _mirror_pts(pts: list[tuple[float, float]], x_jitter: float = 0.0, y_jitter: float = 0.0) -> list[tuple[float, float]]:
    """Mirror 2048-space M_Face curve across midline x=1024 with optional natural asymmetry."""
    return [(2048.0 - x + x_jitter, y + y_jitter) for x, y in pts]


def _soft_ellipse(xs: np.ndarray, ys: np.ndarray, cx: float, cy: float, rx: float, ry: float, power: float = 2.0) -> np.ndarray:
    d = (((xs - cx) / rx) ** 2 + ((ys - cy) / ry) ** 2) ** (power * 0.5)
    w = np.clip((1.0 - d) / 0.38, 0.0, 1.0)
    return (w * w * (3.0 - 2.0 * w)).astype(np.float32)


def generate_ict_wrinkles(out_dir: str, face_size: int = 1024, age: float = 1.0, seed: int = 7) -> dict[str, str]:
    """Generate skin_wrinkle_{mask,normal}.png into out_dir (width = 2*face_size, height = face_size)."""
    from PIL import Image

    os.makedirs(out_dir, exist_ok=True)
    S = int(face_size)
    W_full, H_full = 2 * S, S
    rng = np.random.default_rng(seed)

    gy, gx = np.mgrid[:S, :S].astype(np.float32)
    xs0 = (gx + 0.5) * (2048.0 / S)
    ys0 = (gy + 0.5) * (2048.0 / S)

    # Organic low-frequency domain warp for natural skin irregularity
    warp_x = _smooth_noise(S, S, sigma=S * 0.028, rng=rng) * 7.5 + _smooth_noise(S, S, sigma=S * 0.011, rng=rng) * 2.0
    warp_y = _smooth_noise(S, S, sigma=S * 0.028, rng=rng) * 7.0 + _smooth_noise(S, S, sigma=S * 0.011, rng=rng) * 1.8
    xs = xs0 + warp_x
    ys = ys0 + warp_y

    # ---- 1. Smooth anatomical zone masks (elliptical, non-overlapping: R + G + B + A <= 1.0)
    # R: Forehead (elliptical arch strictly above brows y~400, below hairline y~140)
    m_forehead = _soft_ellipse(xs0, ys0, 1024.0, 268.0, 505.0, 134.0, power=2.4)
    glab_top_cut = np.exp(-((xs0 - 1024.0) / 112.0) ** 2) * np.clip((ys0 - 332.0) / 52.0, 0.0, 1.0)
    m_forehead *= (1.0 - 0.90 * glab_top_cut)

    # G: Glabella & radix nasi (between eyebrows and top of nose bridge)
    m_glabella = _soft_ellipse(xs0, ys0, 1024.0, 508.0, 132.0, 148.0, power=2.2)

    # B: Periorbital (outer canthus crows feet + under-eye compression), excluding lids & brows
    m_crows_r = _soft_ellipse(xs0, ys0, 610.0, 612.0, 232.0, 145.0, power=2.0)
    m_crows_l = _soft_ellipse(xs0, ys0, 1438.0, 612.0, 232.0, 145.0, power=2.0)
    eye_r_cut = np.exp(-(((xs0 - 705.0) / 138.0) ** 2 + ((ys0 - 575.0) / 55.0) ** 2) ** 1.6)
    eye_l_cut = np.exp(-(((xs0 - 1343.0) / 138.0) ** 2 + ((ys0 - 575.0) / 55.0) ** 2) ** 1.6)
    brow_r_cut = np.exp(-(((xs0 - 715.0) / 190.0) ** 2 + ((ys0 - 445.0) / 62.0) ** 2) ** 1.5)
    brow_l_cut = np.exp(-(((xs0 - 1333.0) / 190.0) ** 2 + ((ys0 - 445.0) / 62.0) ** 2) ** 1.5)
    m_crows = np.clip(m_crows_r * (1.0 - eye_r_cut) * (1.0 - brow_r_cut) +
                      m_crows_l * (1.0 - eye_l_cut) * (1.0 - brow_l_cut), 0.0, 1.0)

    # A: Nasolabial folds + subtle nasal-flank bunny lines
    m_naso_r = np.maximum(
        _soft_ellipse(xs0, ys0, 748.0, 1058.0, 175.0, 290.0, power=2.0),
        _soft_ellipse(xs0, ys0, 912.0, 752.0, 78.0, 95.0, power=2.0),
    )
    m_naso_l = np.maximum(
        _soft_ellipse(xs0, ys0, 1300.0, 1058.0, 175.0, 290.0, power=2.0),
        _soft_ellipse(xs0, ys0, 1136.0, 752.0, 78.0, 95.0, power=2.0),
    )
    mouth_cut = np.exp(-(((xs0 - 1024.0) / 218.0) ** 2 + ((ys0 - 1135.0) / 168.0) ** 2) ** 1.8)
    nose_tip_cut = np.exp(-(((xs0 - 1024.0) / 104.0) ** 2 + ((ys0 - 845.0) / 92.0) ** 2) ** 1.8)
    m_naso = np.clip((m_naso_r + m_naso_l) * (1.0 - mouth_cut) * (1.0 - nose_tip_cut), 0.0, 1.0)

    # Enforce strict non-overlapping partition (sum <= 1.0 everywhere)
    m_glabella *= (1.0 - m_forehead * 0.90)
    m_crows *= (1.0 - np.clip(m_forehead + m_glabella, 0.0, 1.0))
    m_naso *= (1.0 - np.clip(m_forehead + m_glabella + m_crows, 0.0, 1.0))
    tot = m_forehead + m_glabella + m_crows + m_naso
    over = tot > 1.0
    if over.any():
        inv = 1.0 / tot[over]
        m_forehead[over] *= inv
        m_glabella[over] *= inv
        m_crows[over] *= inv
        m_naso[over] *= inv

    # ---- 2. Sculpt realistic, supple dermis height field per anatomical zone
    h_face = np.zeros((S, S), dtype=np.float32)
    amp = float(age)

    # --- Zone 0 (R): Forehead horizontal frontalis folds (supple M-arch cushions) ---
    h0 = np.zeros((S, S), dtype=np.float32)
    forehead_lines = [
        # (y_center, x_halfspan, arch_dip_at_mid, sigma, depth)
        (206.0, 325.0,  9.0, 11.0, 0.48),
        (256.0, 395.0, 13.0, 12.2, 0.88),
        (308.0, 410.0, 11.5, 11.8, 0.82),
        (352.0, 345.0,  6.5, 10.2, 0.42),
    ]
    for li, (yc, xh, dip, sig, dp) in enumerate(forehead_lines):
        pts = []
        for s_t in np.linspace(-1.0, 1.0, 17):
            px = 1024.0 + s_t * xh
            arch = -dip * np.exp(-((abs(s_t) - 0.56) / 0.30) ** 2) + 0.45 * dip * (s_t ** 2)
            asym = (2.6 if li % 2 == 0 else -2.0) * s_t
            pts.append((float(px), float(yc + arch + asym)))
        _add_polyline_crease(h0, xs, ys, pts, sigma_2048=sig, depth=dp * amp, taper=0.25)
    for yc, x0, x1, dp in [(232.0, 740.0, 1000.0, 0.24), (282.0, 1040.0, 1320.0, 0.26)]:
        pts = [(x0 + t * (x1 - x0), yc - 4.0 * np.sin(t * np.pi)) for t in np.linspace(0.0, 1.0, 9)]
        _add_polyline_crease(h0, xs, ys, pts, sigma_2048=8.5, depth=dp * amp, taper=0.32)
    h_face += h0 * m_forehead

    # --- Zone 1 (G): Glabella "11" vertical corrugator folds + transverse procerus radix creases ---
    h1 = np.zeros((S, S), dtype=np.float32)
    frown_r = [(980.0, 394.0), (987.0, 434.0), (994.0, 476.0), (1000.0, 514.0), (1005.0, 536.0)]
    frown_l = _mirror_pts(frown_r, x_jitter=3.0, y_jitter=-3.0)
    _add_polyline_crease(h1, xs, ys, frown_r, sigma_2048=11.0, depth=1.08 * amp, taper=0.26, ridge=0.46)
    _add_polyline_crease(h1, xs, ys, frown_l, sigma_2048=10.6, depth=1.00 * amp, taper=0.26, ridge=0.46)
    _add_polyline_crease(h1, xs, ys, [(1023.0, 418.0), (1025.0, 462.0), (1022.0, 502.0)],
                         sigma_2048=8.5, depth=0.40 * amp, taper=0.30)
    # Transverse procerus creases across nose root
    _add_polyline_crease(h1, xs, ys,
                         [(968.0, 550.0), (996.0, 543.0), (1024.0, 541.0), (1052.0, 543.0), (1080.0, 551.0)],
                         sigma_2048=9.8, depth=0.72 * amp, taper=0.28)
    _add_polyline_crease(h1, xs, ys,
                         [(978.0, 586.0), (1004.0, 580.0), (1024.0, 579.0), (1046.0, 581.0), (1070.0, 588.0)],
                         sigma_2048=8.8, depth=0.50 * amp, taper=0.28)
    h_face += h1 * m_glabella

    # --- Zone 2 (B): Crows feet (soft natural fan from outer canthus) + gentle under-eye arcs ---
    h2 = np.zeros((S, S), dtype=np.float32)
    crows_r_rays = [
        [(556.0, 548.0), (522.0, 534.0), (484.0, 518.0)],
        [(552.0, 566.0), (508.0, 564.0), (458.0, 562.0), (420.0, 563.0)],
        [(556.0, 582.0), (514.0, 596.0), (468.0, 616.0), (432.0, 636.0)],
        [(572.0, 600.0), (534.0, 624.0), (496.0, 654.0)],
    ]
    crows_depths = [0.42, 0.68, 0.64, 0.44]
    crows_sigmas = [8.2, 9.2, 9.0, 8.4]
    for ray, dp, sig in zip(crows_r_rays, crows_depths, crows_sigmas):
        _add_polyline_crease(h2, xs, ys, ray, sigma_2048=sig, depth=dp * amp, taper=0.28)
        _add_polyline_crease(h2, xs, ys, _mirror_pts(ray, x_jitter=2.0, y_jitter=3.0),
                             sigma_2048=sig, depth=dp * 0.95 * amp, taper=0.28)
    under_r_1 = [(595.0, 636.0), (658.0, 656.0), (725.0, 658.0), (788.0, 642.0)]
    under_r_2 = [(584.0, 672.0), (654.0, 696.0), (724.0, 698.0), (788.0, 676.0)]
    for arc, dp, sig in [(under_r_1, 0.46, 9.0), (under_r_2, 0.34, 9.5)]:
        _add_polyline_crease(h2, xs, ys, arc, sigma_2048=sig, depth=dp * amp, taper=0.30)
        _add_polyline_crease(h2, xs, ys, _mirror_pts(arc, x_jitter=-2.0, y_jitter=2.0),
                             sigma_2048=sig, depth=dp * amp, taper=0.30)
    h_face += h2 * m_crows

    # --- Zone 3 (A): Broad anatomical nasolabial folds + delicate nasal-flank bunny lines ---
    h3 = np.zeros((S, S), dtype=np.float32)
    naso_r_main = [
        (856.0, 862.0), (812.0, 916.0), (764.0, 984.0),
        (724.0, 1064.0), (700.0, 1148.0), (688.0, 1236.0),
    ]
    naso_r_sec = [
        (768.0, 944.0), (722.0, 1022.0), (684.0, 1106.0), (666.0, 1188.0),
    ]
    # Broad cheek-mound fold + finer inner crease
    _add_polyline_crease(h3, xs, ys, naso_r_main, sigma_2048=16.5, depth=0.95 * amp, taper=0.24, ridge=0.44)
    _add_polyline_crease(h3, xs, ys, _mirror_pts(naso_r_main, x_jitter=-3.0, y_jitter=4.0),
                         sigma_2048=16.5, depth=0.92 * amp, taper=0.24, ridge=0.44)
    _add_polyline_crease(h3, xs, ys, naso_r_sec, sigma_2048=11.0, depth=0.38 * amp, taper=0.30)
    _add_polyline_crease(h3, xs, ys, _mirror_pts(naso_r_sec, x_jitter=2.0, y_jitter=-3.0),
                         sigma_2048=11.0, depth=0.36 * amp, taper=0.30)
    # Subtle bunny lines on lateral nasal walls
    bunny_r_1 = [(946.0, 700.0), (916.0, 722.0), (886.0, 748.0)]
    bunny_r_2 = [(942.0, 742.0), (910.0, 766.0), (878.0, 794.0)]
    for bl, dp in [(bunny_r_1, 0.42), (bunny_r_2, 0.36)]:
        _add_polyline_crease(h3, xs, ys, bl, sigma_2048=8.5, depth=dp * amp, taper=0.30)
        _add_polyline_crease(h3, xs, ys, _mirror_pts(bl, x_jitter=1.0, y_jitter=2.0),
                             sigma_2048=8.5, depth=dp * amp, taper=0.30)
    h_face += h3 * m_naso

    # Subtle biological dermis modulation + light Gaussian polish to avoid any crisp synthetic edges
    from scipy import ndimage
    micro = 1.0 + 0.12 * _smooth_noise(S, S, sigma=S * 0.006, rng=rng)
    h_face = ndimage.gaussian_filter(h_face * micro, sigma=S / 1024.0 * 0.9)

    # ---- 3. Convert height field to OpenGothic tangent-space DXT5nm normal map
    # In main_gbuffer.frag mappedNormal(): T = +du (+col), B = +dv (+row in top-down image).
    # For height h(row, col) where h < 0 is a groove: nx = -dh/dcol, ny = -dh/drow.
    dh_dy, dh_dx = np.gradient(h_face)
    # Calibrated for photorealistic supple skin (~28-40 deg peak slope in deep glabella/forehead creases)
    slope_gain = 3.0 * (S / 1024.0)
    nx_f = -dh_dx * slope_gain
    ny_f = -dh_dy * slope_gain
    mag = np.sqrt(nx_f * nx_f + ny_f * ny_f)
    max_xy = 0.70
    scale = np.where(mag > max_xy, max_xy / np.maximum(mag, 1e-6), 1.0)
    nx_f *= scale
    ny_f *= scale

    # ---- 4. Assemble full 2:1 (W_full x H_full) maps (right half M_BackHead stays strictly neutral!)
    mask_rgba = np.zeros((H_full, W_full, 4), dtype=np.uint8)
    mask_rgba[:, :S, 0] = np.clip(np.round(m_forehead * 255.0), 0, 255).astype(np.uint8)
    mask_rgba[:, :S, 1] = np.clip(np.round(m_glabella * 255.0), 0, 255).astype(np.uint8)
    mask_rgba[:, :S, 2] = np.clip(np.round(m_crows * 255.0), 0, 255).astype(np.uint8)
    mask_rgba[:, :S, 3] = np.clip(np.round(m_naso * 255.0), 0, 255).astype(np.uint8)

    # DXT5nm: R=G=B=yb (Y), A=xb <= 254 (X); neutral right half = (128, 128, 128, 128)
    nrm_rgba = np.full((H_full, W_full, 4), 128, dtype=np.uint8)
    xb = np.clip(np.round((nx_f * 0.5 + 0.5) * 255.0), 0, 254).astype(np.uint8)
    yb = np.clip(np.round((ny_f * 0.5 + 0.5) * 255.0), 0, 255).astype(np.uint8)
    nrm_rgba[:, :S, 0] = yb
    nrm_rgba[:, :S, 1] = yb
    nrm_rgba[:, :S, 2] = yb
    nrm_rgba[:, :S, 3] = xb

    p_mask = os.path.join(out_dir, 'skin_wrinkle_mask.png')
    p_nrm = os.path.join(out_dir, 'skin_wrinkle_normal.png')
    Image.fromarray(mask_rgba, 'RGBA').save(p_mask)
    Image.fromarray(nrm_rgba, 'RGBA').save(p_nrm)
    print(
        f'WRINKLE MAPS ({W_full}x{H_full}, peak_xy={float(np.minimum(mag.max(), max_xy)):.2f}) -> '
        f'{p_mask}, {p_nrm}',
        flush=True,
    )
    return {'mask': p_mask, 'normal': p_nrm}


def main() -> None:
    args = sys.argv[1:]
    face_size = 1024
    age = 1.0
    seed = 7
    if '--size' in args:
        i = args.index('--size')
        face_size = int(args[i + 1])
        del args[i:i + 2]
    if '--age' in args:
        i = args.index('--age')
        age = float(args[i + 1])
        del args[i:i + 2]
    if '--seed' in args:
        i = args.index('--seed')
        seed = int(args[i + 1])
        del args[i:i + 2]
    if not args:
        sys.exit('usage: ict_wrinkles.py <out_dir> [--size 1024] [--age 1.0] [--seed 7]')
    generate_ict_wrinkles(os.path.abspath(os.path.expanduser(args[0])), face_size=face_size, age=age, seed=seed)


if __name__ == '__main__':
    main()
